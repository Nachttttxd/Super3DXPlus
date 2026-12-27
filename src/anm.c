#include "anm.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "gl.h"
#include "spriteids.h" /* PIC_<name>: the picture's id in this build (tools/sprids.py) */

typedef struct {
  uint16_t sprite, blend; /* 0 alpha, 1 added, 2 subtracted (clDrawBuffer::draw's modes 1, 3) */
  float a, b, c, d, x, y;   /* screen = (x, y) + [a c; b d] * (u, v) on 640x480 */
  int16_t mul[4], add[4];   /* colour transform: c * mul / 256 + add / 255 */
} anm_rec;

typedef struct {
  char name[48];
  uint32_t nframes, nrecs;
  uint32_t (*frames)[2]; /* start, count */
  anm_rec *recs;
} anm_anim;

static struct {
  /* Sprites are uploaded when first drawn and dropped when unused for a while, so only
   * the screens on show take texture memory (menu.bin holds about 60 MB of them). */
  GLuint *tex;
  long *offset;      /* of each sprite's pixels in menu.bin */
  uint32_t *zsize;   /* their zlib-packed size, 0 = raw */
  uint32_t *used;    /* clock of the last draw */
  uint32_t clock;
  FILE *file, *xfile; /* menu.bin, and the optional menu_extra.bin */
  uint8_t *ext;       /* 1: the sprite's pixels are in xfile */
  float (*size)[2];
  int *ids; /* the arcade's sprite id of each packed sprite */
  uint16_t (*cols)[2]; /* on a wide screen: its first and past-last columns with any opacity, once up */
  uint32_t nsprites, nanims;
  anm_anim *anims;
  GLuint prog;
  GLint u_mul, u_add, u_tex, u_view, u_xf;
  float edge; /* anm_view */
  float xf[3]; /* anm_xf: scale and move of the layout (1, 0, 0 as it is) */
  uint32_t wide_clock; /* the clock when a frame last drew out to the screen's sides */
} A;

static const float SCALE = 1024.0f / 640.0f;

/* the program, with the 1024-wide layout in the middle of a screen anm_view widens */
static void use_prog(void) {
  glUseProgram(A.prog);
  glUniform2f(A.u_view, 1.0f / (512.0f + A.edge), A.edge / (512.0f + A.edge) - 1.0f);
  glUniform3f(A.u_xf, A.xf[0], A.xf[1], A.xf[2]);
}

void anm_view(float edge) { A.edge = edge; }
void anm_xf(float s, float tx, float ty) { A.xf[0] = s, A.xf[1] = tx, A.xf[2] = ty; }
float anm_edge(void) { return A.edge; }

int anm_wide_drawn(void) { return A.edge > 0.0f && A.wide_clock == A.clock + 1; }

static int read_all(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }

/* the animations after the extras' sprites (optional: a file that ends there has none): a table of the sprite ids they use (their records
 * hold places in it), then the animations as menu.bin's */
static void extra_anims(FILE *f) {
  uint32_t nid, na;
  if (!read_all(f, &nid, 4) || nid > 30000) return;
  int *idm = malloc((nid ? nid : 1) * sizeof *idm);
  uint16_t *at = malloc((nid ? nid : 1) * sizeof *at);
  if (!idm || !at || !read_all(f, idm, nid * sizeof *idm) || !read_all(f, &na, 4) || na > 512) goto done;
  for (uint32_t k = 0; k < nid; ++k) {
    at[k] = 0xFFFF;
    for (uint32_t j = A.nsprites; j-- > 0;)
      if (A.ids[j] == idm[k]) { at[k] = (uint16_t)j; break; } /* (the last with the id: the extras') */
  }
  anm_anim *an = realloc(A.anims, (A.nanims + na) * sizeof *an);
  if (!an) goto done;
  A.anims = an;
  for (uint32_t k = 0; k < na; ++k) {
    anm_anim *a = &A.anims[A.nanims];
    memset(a, 0, sizeof *a);
    if (!read_all(f, a->name, 48) || !read_all(f, &a->nframes, 4) || !read_all(f, &a->nrecs, 4) || a->nframes > 65535 || a->nrecs > 1000000) break;
    a->name[47] = 0;
    a->frames = malloc((a->nframes ? a->nframes : 1) * sizeof *a->frames);
    a->recs = malloc((a->nrecs ? a->nrecs : 1) * sizeof *a->recs);
    if (!a->frames || !a->recs || !read_all(f, a->frames, a->nframes * sizeof *a->frames) || !read_all(f, a->recs, a->nrecs * sizeof *a->recs)) break;
    int ok = 1;
    for (uint32_t i = 0; i < a->nframes; ++i)
      if (a->frames[i][0] + a->frames[i][1] > a->nrecs) ok = 0;
    if (!ok) break;
    for (uint32_t i = 0; i < a->nrecs; ++i) a->recs[i].sprite = a->recs[i].sprite < nid ? at[a->recs[i].sprite] : 0xFFFF;
    A.nanims++;
  }
done:
  free(idm);
  free(at);
}

#define ANM_HALF 0x80000000u  /* (a sprite's zipped size with this bit: its picture at half the size, texture()) */
#define ANM_ZSIZE 0x7FFFFFFFu

/* menu_extra.bin (the same sprite table as menu.bin, no animations): the port's own art. A sprite whose id menu.bin
 * already has takes its place; the others are added. Missing or damaged, it is ignored. */
static void extra_load(const char *data_dir) {
  char path[1024], magic[4];
  snprintf(path, sizeof path, "%s/menu_extra.bin", data_dir);
  FILE *f = fopen(path, "rb");
  uint32_t n, total = A.nsprites;
  if (!f) return;
  if (!read_all(f, magic, 4) || memcmp(magic, "WMN3", 4) || !read_all(f, &n, 4) || n > 4096 || A.nsprites + n > 65535) goto bad;
  A.ext = calloc(A.nsprites + n, 1);
  A.tex = realloc(A.tex, (A.nsprites + n) * sizeof *A.tex);
  A.offset = realloc(A.offset, (A.nsprites + n) * sizeof *A.offset);
  A.zsize = realloc(A.zsize, (A.nsprites + n) * sizeof *A.zsize);
  A.used = realloc(A.used, (A.nsprites + n) * sizeof *A.used);
  A.size = realloc(A.size, (A.nsprites + n) * sizeof *A.size);
  A.ids = realloc(A.ids, (A.nsprites + n) * sizeof *A.ids);
  A.cols = realloc(A.cols, (A.nsprites + n) * sizeof *A.cols);
  if (!A.ext || !A.tex || !A.offset || !A.zsize || !A.used || !A.size || !A.ids || !A.cols) goto bad;
  for (uint32_t k = 0; k < n; ++k) {
    int id;
    uint16_t wh[2];
    uint32_t z;
    if (!read_all(f, &id, 4) || !read_all(f, wh, 4) || wh[0] > 2048 || wh[1] > 2048 || !read_all(f, &z, 4)) break;
    long off = ftell(f);
    if (fseek(f, z ? (long)(z & ANM_ZSIZE) : (long)wh[0] * wh[1] * 4, SEEK_CUR) != 0) break;
    uint32_t i = total;
    for (uint32_t j = 0; j < A.nsprites; ++j)
      if (A.ids[j] == id) { i = j; break; }
    if (i == total) total++;
    else if (A.tex[i]) glDeleteTextures(1, &A.tex[i]);
    A.tex[i] = 0, A.used[i] = 0, A.cols[i][0] = A.cols[i][1] = 0;
    A.ids[i] = id, A.offset[i] = off, A.zsize[i] = z, A.ext[i] = 1;
    A.size[i][0] = wh[0], A.size[i][1] = wh[1];
  }
  A.nsprites = total;
  A.xfile = f;
  extra_anims(f);
  return;
bad:
  fclose(f);
}

int anm_load(const char *data_dir) {
  static const char *vs =
    "attribute vec2 aPos; attribute vec2 aUV; varying vec2 vUV;\n"
    "uniform vec2 uView; uniform vec3 uXf;\n"
    "void main() { vUV = aUV; vec2 p = aPos * uXf.x + uXf.yz; gl_Position = vec4(p.x * uView.x + uView.y, 1.0 - p.y / 384.0, 0.0, 1.0); }\n";
  static const char *fs =
    "precision mediump float; uniform sampler2D uTex; uniform vec4 uMul, uAdd; varying vec2 vUV;\n"
    "void main() { gl_FragColor = clamp(texture2D(uTex, vUV) * uMul + uAdd, 0.0, 1.0); }\n";
  const char *attribs[] = { "aPos", "aUV" };
  A.prog = gl_compile_program(vs, fs, attribs, 2);
  if (!A.prog) return -1;
  A.u_mul = glGetUniformLocation(A.prog, "uMul");
  A.u_add = glGetUniformLocation(A.prog, "uAdd");
  A.u_tex = glGetUniformLocation(A.prog, "uTex");
  A.u_view = glGetUniformLocation(A.prog, "uView");
  A.u_xf = glGetUniformLocation(A.prog, "uXf");
  A.xf[0] = 1;

  char path[1024];
  snprintf(path, sizeof path, "%s/menu.bin", data_dir);
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  char magic[4];
  if (!read_all(f, magic, 4) || memcmp(magic, "WMN3", 4) || !read_all(f, &A.nsprites, 4) || A.nsprites > 65535) goto fail;
  A.tex = calloc(A.nsprites, sizeof *A.tex);
  A.offset = calloc(A.nsprites, sizeof *A.offset);
  A.zsize = calloc(A.nsprites, sizeof *A.zsize);
  A.used = calloc(A.nsprites, sizeof *A.used);
  A.size = calloc(A.nsprites, sizeof *A.size);
  A.ids = calloc(A.nsprites, sizeof *A.ids);
  A.cols = calloc(A.nsprites, sizeof *A.cols);
  for (uint32_t i = 0; i < A.nsprites; ++i) {
    uint16_t wh[2];
    if (!read_all(f, &A.ids[i], 4) || !read_all(f, wh, 4) || wh[0] > 2048 || wh[1] > 2048) goto fail;
    if (!read_all(f, &A.zsize[i], 4)) goto fail;
    A.offset[i] = ftell(f);
    if (fseek(f, A.zsize[i] ? (long)(A.zsize[i] & ANM_ZSIZE) : (long)wh[0] * wh[1] * 4, SEEK_CUR) != 0) goto fail;
    A.size[i][0] = wh[0];
    A.size[i][1] = wh[1];
  }
  if (!read_all(f, &A.nanims, 4) || A.nanims > 4096) goto fail;
  A.anims = calloc(A.nanims, sizeof *A.anims);
  for (uint32_t i = 0; i < A.nanims; ++i) {
    anm_anim *an = &A.anims[i];
    if (!read_all(f, an->name, 48) || !read_all(f, &an->nframes, 4) || !read_all(f, &an->nrecs, 4)) goto fail;
    an->name[47] = 0;
    an->frames = malloc(an->nframes * sizeof *an->frames);
    an->recs = malloc(an->nrecs * sizeof *an->recs);
    if (!an->frames || !an->recs || !read_all(f, an->frames, an->nframes * sizeof *an->frames) ||
        !read_all(f, an->recs, an->nrecs * sizeof *an->recs))
      goto fail;
    for (uint32_t k = 0; k < an->nframes; ++k)
      if (an->frames[k][0] + an->frames[k][1] > an->nrecs) goto fail;
  }
  A.file = f;
  extra_load(data_dir);
  return 0;
fail:
  fprintf(stderr, "menu.bin is damaged\n");
  fclose(f);
  A.nanims = 0;
  return -1;
}

/* the sprite's texture, uploaded from menu.bin on first use (0 if it cannot be read). A zipped sprite whose size has
 * ANM_HALF set holds its picture at half the size each way (tools/lite_data.py, Lite's smaller data): drawn at the full
 * size all the same, the texture's coordinates being 0..1 */
static GLuint texture(int i) {
  A.used[i] = A.clock;
  if (A.tex[i]) return A.tex[i];
  const int half = (A.zsize[i] & ANM_HALF) != 0;
  const uint32_t zs = A.zsize[i] & ANM_ZSIZE;
  const int tw = half ? ((int)A.size[i][0] + 1) / 2 : (int)A.size[i][0], th = half ? ((int)A.size[i][1] + 1) / 2 : (int)A.size[i][1];
  size_t n = (size_t)tw * (size_t)th * 4;
  unsigned char *px = malloc(n), *z = zs ? malloc(zs) : NULL;
  uLongf got = (uLongf)n;
  FILE *src = A.ext && A.ext[i] ? A.xfile : A.file;
  int ok = px && fseek(src, A.offset[i], SEEK_SET) == 0 &&
           (zs ? z && read_all(src, z, zs) && uncompress(px, &got, z, zs) == Z_OK && got == n
               : read_all(src, px, n));
  free(z);
  if (!ok) {
    free(px);
    return 0;
  }
  if (A.edge > 0.0f && !A.cols[i][1]) {
    int w = tw, h = th, c0 = w, c1 = 0, fw = (int)A.size[i][0];
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        if (px[((size_t)y * w + x) * 4 + 3] > 8) {
          if (x < c0) c0 = x;
          if (x + 1 > c1) c1 = x + 1;
        }
    if (half) c0 *= 2, c1 = c1 * 2 > fw ? fw : c1 * 2, w = fw; /* (the columns in the sprite's own size) */
    A.cols[i][0] = (uint16_t)(c0 < c1 ? c0 : 0), A.cols[i][1] = (uint16_t)(c0 < c1 ? c1 : w);
  }
  glGenTextures(1, &A.tex[i]);
  glBindTexture(GL_TEXTURE_2D, A.tex[i]);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)tw, (GLsizei)th, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, px);
  free(px);
  return A.tex[i];
}

/* the sprite's whole picture as a texture, uploaded on first use (0 if it cannot be); kept from anm_trim while asked for each frame */
unsigned anm_sprite_texture(int sprite) {
  return sprite >= 0 && (uint32_t)sprite < A.nsprites ? (unsigned)texture(sprite) : 0u;
}

void anm_trim(void) {
  A.clock++;
  if (A.clock % 60) return;
  for (uint32_t i = 0; i < A.nsprites; ++i)
    if (A.tex[i] && A.clock - A.used[i] > 180) {
      glDeleteTextures(1, &A.tex[i]);
      A.tex[i] = 0;
    }
}

/* the patched iOS SDK has no plain strcmp for armv7 */
static int same_name(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

void anm_preload(int anim) {
  if (anim < 0 || (uint32_t)anim >= A.nanims) return;
  const anm_anim *an = &A.anims[anim];
  for (uint32_t i = 0; i < an->nrecs; ++i)
    if (an->recs[i].sprite < A.nsprites) texture(an->recs[i].sprite);
}

int anm_warm_sprite(int sprite, int upload) {
  if (sprite < 0 || (uint32_t)sprite >= A.nsprites) return 0;
  if (A.tex[sprite]) {
    A.used[sprite] = A.clock;
    return 0;
  }
  if (!upload) return 0;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  static const float v[16] = { 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 1, 1 };
  glUniform4f(A.u_mul, 1, 1, 1, 0);
  glUniform4f(A.u_add, 0, 0, 0, 0);
  glBindTexture(GL_TEXTURE_2D, texture(sprite));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  return 1;
}

int anm_sprites(int anim, int *out, int max) {
  if (anim < 0 || (uint32_t)anim >= A.nanims) return 0;
  const anm_anim *an = &A.anims[anim];
  int n = 0;
  for (uint32_t i = 0; i < an->nrecs; ++i) {
    int s = an->recs[i].sprite, seen = s >= (int)A.nsprites;
    for (int k = 0; k < n && !seen; ++k) seen = out[k] == s;
    if (!seen && n < max) out[n++] = s;
  }
  return n;
}

int anm_sprite_id(int sprite) { return sprite >= 0 && (uint32_t)sprite < A.nsprites ? A.ids[sprite] : -1; }

int anm_find(const char *name) {
  for (uint32_t i = A.nanims; i-- > 0;) /* (the last of the name: menu_extra.bin's over menu.bin's, the restored Gemballa's six-maker select) */
    if (same_name(A.anims[i].name, name)) return (int)i;
  return -1;
}

int anm_frames(int anim) { return anim >= 0 && (uint32_t)anim < A.nanims ? (int)A.anims[anim].nframes : 0; }

/* a and b the same picture: menu.bin can hold an id twice (a font's sheet and its 32 x 32
 * template, both menu_f_28's 0x49), anm_sprite finding the first */
static int same_sprite(int a, int b) {
  return a == b || (a >= 0 && b >= 0 && (uint32_t)a < A.nsprites && (uint32_t)b < A.nsprites && A.ids[a] == A.ids[b]);
}

int anm_sprite(int arcade_id) {
  for (uint32_t i = 0; i < A.nsprites; ++i)
    if (A.ids[i] == arcade_id) return (int)i;
  return -1;
}

void anm_draw(int anim, int frame, float alpha) { anm_draw_ex(anim, frame, alpha, 0, 0, 0, 0); }

void anm_draw_ex(int anim, int frame, float alpha, float dx, float dy, const anm_swap *swap, int nswap) {
  anm_draw_xf(anim, frame, alpha, dx, dy, 1.0f, swap, nswap);
}

/* A screen wider than 4:3 (anm_view): the menus' bars go to its edges, as a 16:9 layout of the
 * arcade's would have them. The title bar (menu_p_title_bar, its lines all across) runs on from
 * both its ends; the bottom bar (menu_p_bottom_bar, a capsule wider than the screen, its
 * pattern two pixels across) takes its two ends out by the edge and its middle in between;
 * the time plate (menu_p_time_plate, cut by the 4:3's right edge) and what sits on it go
 * out to the screen's right; the black title row of the mileage and result screens (menu_p_milage_title_bar) is the same all
 * across but for its ends just outside the 4:3: its middle drawn out to the edges. Records of a frame that turn or skew are drawn as they are. */
enum { WIDE_NONE, WIDE_RIGHT, WIDE_TITLE_BAR, WIDE_BOTTOM_BAR, WIDE_ROW };

static int wide_kind(int sprite) {
  switch (A.ids[sprite]) {
  case PIC_menu_p_time_plate: case PIC_menu_p_time_time: case PIC_menu_p_time_dot_1: case PIC_menu_p_time_dot_2: case PIC_menu_p_time_dot_3:
    return WIDE_RIGHT;
  case PIC_menu_p_title_bar:
    return WIDE_TITLE_BAR;
  case PIC_menu_p_bottom_bar:
    return WIDE_BOTTOM_BAR;
  case PIC_menu_p_milage_title_bar:
    return WIDE_ROW;
  default:
    return WIDE_NONE;
  }
}

/* the edge on the 640x480 screen */
static float wide_edge(void) { return A.edge / SCALE; }

/* how far a record of `sprite` (the frame's own, before any swap) moves across */
static float wide_dx(const anm_rec *r, int sprite) {
  if (A.edge <= 0.0f || r->b != 0.0f || r->c != 0.0f || sprite < 0 || (uint32_t)sprite >= A.nsprites) return 0.0f;
  return wide_kind(sprite) == WIDE_RIGHT ? wide_edge() : 0.0f;
}

/* columns u0..u1 of the sprite drawn where its columns d0..d1 would be, at opacity f */
typedef struct { float u0, u1, d0, d1, f; } wide_piece;
#define WIDE_FADE 24 /* steps of a picture's edge fading out, over half a side */
#define WIDE_PIECES (1 + 2 * WIDE_FADE)

/* plain: the frame drawn where it was laid out (no move or scale): one with a picture right
 * up to a 4:3 edge (a full-bleed photo or band) has its edge column drawn on out across the
 * side, fading (a mirror would show its text and lights backwards) */
static int wide_pieces(const anm_rec *r, int sprite, int plain, wide_piece pc[WIDE_PIECES]) {
  float w = A.size[sprite][0];
  pc[0] = (wide_piece){ 0, w, 0, w, 1 };
  int own = r->sprite;
  if (A.edge <= 0.0f || r->b != 0.0f || r->c != 0.0f || r->a <= 0.0f || own >= (int)A.nsprites || own != sprite)
    return 1;
  float e = wide_edge(), x0 = r->x, x1 = r->x + r->a * w;
  switch (wide_kind(own)) {
  case WIDE_RIGHT:
    pc[0].d0 += e / r->a, pc[0].d1 += e / r->a;
    return 1;
  case WIDE_TITLE_BAR: {
    A.wide_clock = A.clock + 1;
    /* on past each end at the 4:3's edge or beyond: lines from just in from its left end (as
     * bright as there; its middle is a shade darker), drawn out */
    int n = 1;
    if (x0 <= 0.5f) pc[n++] = (wide_piece){ 8, 24, (-e - r->x) / r->a, 4.0f / r->a, 1 }; /* (over its lit end) */
    if (x1 >= 640.0f - 64.0f) pc[n++] = (wide_piece){ 8, 24, w, w + (640.0f + e - x1) / r->a, 1 };
    return n;
  }
  case WIDE_ROW: {
    float l = (-e - r->x) / r->a, rr = (640.0f + e - r->x) / r->a;
    A.wide_clock = A.clock + 1;
    pc[0] = (wide_piece){ 300, 700, 300, 700, 1 };
    pc[1] = (wide_piece){ 300, 310, l, 300, 1 };
    pc[2] = (wide_piece){ 690, 700, 700, rr, 1 };
    return 3;
  }
  case WIDE_BOTTOM_BAR: {
    A.wide_clock = A.clock + 1;
    /* an even shift keeps the two-pixel pattern unbroken where the pieces meet */
    float sh = 2.0f * floorf(e / 2.0f + 0.5f), c = w * 0.5f;
    if (sh > c * 0.4f) sh = c * 0.4f;
    pc[0] = (wide_piece){ 0, c, -sh, c - sh, 1 };
    pc[1] = (wide_piece){ c - sh, c + sh, c - sh, c + sh, 1 };
    pc[2] = (wide_piece){ c, w, c + sh, w + sh, 1 };
    return 3;
  }
  default: {
    if (!plain) return 1;
    if (r->a >= 4.0f && x0 <= 1.0f && x1 >= 639.0f) {
      /* a few texels stretched over the whole 4:3 (menu_p_bg_line, the attract's white and
       * black): over the whole screen */
      pc[0].d0 = (-e - r->x) / r->a, pc[0].d1 = (640.0f + e - r->x) / r->a;
      A.wide_clock = A.clock + 1;
      return 1;
    }
    /* by where its picture is in it (a 640-wide photo in a 1024 texture) */
    float u0 = A.cols[sprite][0], u1 = A.cols[sprite][1];
    if (r->a * (u1 - u0) < 560.0f) return 1; /* (a photo across the 4:3; a silhouette's would streak) */
    float c0 = r->x + r->a * u0, c1 = r->x + r->a * u1, k = 0.5f * e / r->a / WIDE_FADE;
    int n = 1;
    for (int i = 0; i < WIDE_FADE; ++i) {
      float f = 1.0f - ((float)i + 0.5f) / WIDE_FADE;
      /* a column a few in: the picture's own edge may be a lit line */
      if (fabsf(c0) < 4.0f) pc[n++] = (wide_piece){ u0 + 3.5f, u0 + 3.5f, u0 - k * (i + 1), u0 - k * i, f };
      if (fabsf(c1 - 640.0f) < 4.0f) pc[n++] = (wide_piece){ u1 - 3.5f, u1 - 3.5f, u1 + k * i, u1 + k * (i + 1), f };
    }
    return n;
  }
  }
}

void anm_draw_xf(int anim, int frame, float alpha, float dx, float dy, float zoom, const anm_swap *swap, int nswap) {
  anm_draw_xy(anim, frame, alpha, dx, dy, zoom, zoom, swap, nswap);
}
/* anm_tint: a colour change over every record drawn (c * mul + add, on the record's own), till set back with (1, 0) */
static struct { float mul, add; } TINT = { 1.0f, 0.0f };
void anm_tint(float mul, float add) { TINT.mul = mul, TINT.add = add; }


/* anm_window: only a frame's records from..to-1 are drawn (one card of a strip, menu.c's course select), till set back with (0, -1) */
static struct { int from, to; } WIN = { 0, -1 };
void anm_window(int from, int to) { WIN.from = from, WIN.to = to; }

int anm_frame_marks(int anim, int frame, int sprite, int *at, int max) {
  if (anim < 0 || (uint32_t)anim >= A.nanims || sprite < 0) return 0;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  const anm_rec *r = an->recs + an->frames[frame][0];
  int n = 0;
  for (uint32_t k = 0; k < an->frames[frame][1]; ++k, ++r)
    if (same_sprite(r->sprite, sprite) && n < max) at[n++] = (int)k;
  return n;
}

int anm_frame_records(int anim, int frame) {
  if (anim < 0 || (uint32_t)anim >= A.nanims) return 0;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  return (int)an->frames[frame][1];
}

void anm_draw_xy(int anim, int frame, float alpha, float dx, float dy, float sx, float sy, const anm_swap *swap,
                 int nswap) {
  if (anim < 0 || (uint32_t)anim >= A.nanims) return;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  /* the 3D renderer leaves its buffers bound and a third attribute on */
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  const anm_rec *r = an->recs + an->frames[frame][0];
  int blend = 0, plain = dx == 0.0f && dy == 0.0f && sx == 1.0f && sy == 1.0f;
  for (uint32_t k = 0; k < an->frames[frame][1]; ++k, ++r) {
    if (WIN.to >= 0 && ((int)k < WIN.from || (int)k >= WIN.to)) continue;
    int sprite = r->sprite;
    for (int i = 0; i < nswap; ++i)
      if (same_sprite(swap[i].from, sprite)) {
        sprite = swap[i].to; /* once: a template may be another's digit (TOTAL TIME's) */
        break;
      }
    if (sprite < 0 || (uint32_t)sprite >= A.nsprites) continue;
    float a = r->mul[3] / 256.0f * alpha;
    if (a <= 0.0f && r->add[3] <= 0) continue;
    float w = A.size[sprite][0];
    GLuint tx = texture(sprite); /* (first: its columns for wide_pieces) */
    wide_piece pc[WIDE_PIECES];
    int npc = wide_pieces(r, sprite, plain, pc);
    if (r->blend != blend) {
      /* the arcade's ONE, ONE: its fades scale the colour; here the alpha does */
      blend = r->blend;
      glBlendFunc(GL_SRC_ALPHA, blend ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
      glBlendEquation(blend == 2 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
    }
    glUniform4f(A.u_mul, r->mul[0] / 256.0f * TINT.mul, r->mul[1] / 256.0f * TINT.mul, r->mul[2] / 256.0f * TINT.mul, a);
    glUniform4f(A.u_add, r->add[0] / 255.0f + TINT.add, r->add[1] / 255.0f + TINT.add, r->add[2] / 255.0f + TINT.add, r->add[3] / 255.0f * alpha);
    glBindTexture(GL_TEXTURE_2D, tx);
    for (int p = 0; p < npc; ++p) {
      if (p && pc[p].f != pc[p - 1].f) {
        glUniform4f(A.u_mul, r->mul[0] / 256.0f * TINT.mul, r->mul[1] / 256.0f * TINT.mul, r->mul[2] / 256.0f * TINT.mul, a * pc[p].f);
        glUniform4f(A.u_add, r->add[0] / 255.0f + TINT.add, r->add[1] / 255.0f + TINT.add, r->add[2] / 255.0f + TINT.add,
                    r->add[3] / 255.0f * alpha * pc[p].f);
      }
      float h = A.size[sprite][1], v[16];
      static const float corner[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
      for (int i = 0; i < 4; ++i) {
        float u = pc[p].u0 + corner[i][0] * (pc[p].u1 - pc[p].u0), t = corner[i][1] * h;
        float q = pc[p].d0 + corner[i][0] * (pc[p].d1 - pc[p].d0);
        v[i * 4 + 0] = (dx + sx * (r->x + r->a * q + r->c * t)) * SCALE;
        v[i * 4 + 1] = (dy + sy * (r->y + r->b * q + r->d * t)) * SCALE;
        v[i * 4 + 2] = u / w;
        v[i * 4 + 3] = corner[i][1];
      }
      glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
      glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
  }
  if (blend) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
  }
}

int anm_sprite_rect(int anim, int frame, int sprite, float r[4]) {
  float a;
  return anm_sprite_rect_at(anim, frame, sprite, 0, r, &a);
}

int anm_sprite_rect_at(int anim, int frame, int sprite, int nth, float r[4], float *alpha) {
  if (anim < 0 || (uint32_t)anim >= A.nanims || sprite < 0 || (uint32_t)sprite >= A.nsprites) return 0;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  const anm_rec *rec = an->recs + an->frames[frame][0];
  for (uint32_t k = 0; k < an->frames[frame][1]; ++k, ++rec) {
    if (!same_sprite(rec->sprite, sprite) || nth-- > 0) continue;
    *alpha = rec->mul[3] / 256.0f;
    float w = A.size[rec->sprite][0], h = A.size[rec->sprite][1];
    float xs[2] = { rec->x, rec->x + rec->a * w + rec->c * h };
    float ys[2] = { rec->y, rec->y + rec->b * w + rec->d * h };
    float ox = wide_dx(rec, rec->sprite);
    r[0] = fminf(xs[0], xs[1]) + ox;
    r[2] = fmaxf(xs[0], xs[1]) + ox;
    r[1] = fminf(ys[0], ys[1]);
    r[3] = fmaxf(ys[0], ys[1]);
    return 1;
  }
  return 0;
}

int anm_sprite_xf(int anim, int frame, int sprite, float xf[6], float mul[4], float add[4]) {
  if (anim < 0 || (uint32_t)anim >= A.nanims || sprite < 0) return 0;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  const anm_rec *rec = an->recs + an->frames[frame][0];
  for (uint32_t k = 0; k < an->frames[frame][1]; ++k, ++rec) {
    if (!same_sprite(rec->sprite, sprite)) continue;
    const float v[6] = { rec->x, rec->y, rec->a, rec->b, rec->c, rec->d };
    for (int i = 0; i < 6; ++i) xf[i] = v[i];
    for (int i = 0; i < 4; ++i) mul[i] = rec->mul[i] / 256.0f, add[i] = rec->add[i] / 255.0f;
    return 1;
  }
  return 0;
}

float anm_sprite_alpha(int anim, int frame, int sprite) {
  if (anim < 0 || (uint32_t)anim >= A.nanims || sprite < 0) return 0.0f;
  const anm_anim *an = &A.anims[anim];
  if (frame < 0) frame = 0;
  if ((uint32_t)frame >= an->nframes) frame = (int)an->nframes - 1;
  const anm_rec *rec = an->recs + an->frames[frame][0];
  for (uint32_t k = 0; k < an->frames[frame][1]; ++k, ++rec)
    if (same_sprite(rec->sprite, sprite)) return rec->mul[3] / 256.0f;
  return 0.0f;
}

float anm_sprite_width(int sprite) {
  return sprite >= 0 && (uint32_t)sprite < A.nsprites ? A.size[sprite][0] : 0.0f;
}

float anm_sprite_height(int sprite) {
  return sprite >= 0 && (uint32_t)sprite < A.nsprites ? A.size[sprite][1] : 0.0f;
}

void anm_draw_sprite(int sprite, float x, float y, float alpha) {
  if (sprite < 0 || (uint32_t)sprite >= A.nsprites || alpha <= 0.0f) return;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  float x1 = x + A.size[sprite][0], y1 = y + A.size[sprite][1];
  const float v[16] = { x * SCALE, y * SCALE, 0, 0, x1 * SCALE, y * SCALE, 1, 0,
                        x * SCALE, y1 * SCALE, 0, 1, x1 * SCALE, y1 * SCALE, 1, 1 };
  glUniform4f(A.u_mul, 1, 1, 1, alpha);
  glUniform4f(A.u_add, 0, 0, 0, 0);
  glBindTexture(GL_TEXTURE_2D, texture(sprite));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void anm_draw_part(int sprite, const float src[4], const float dst[4], float alpha) {
  static const float add[4] = { 0, 0, 0, 0 };
  const float mul[4] = { 1, 1, 1, alpha };
  anm_draw_part_col(sprite, src, dst, mul, add);
}

void anm_draw_part_col(int sprite, const float src[4], const float dst[4], const float mul[4], const float add[4]) {
  if (sprite < 0 || (uint32_t)sprite >= A.nsprites || (mul[3] <= 0.0f && add[3] <= 0.0f)) return;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  float u0 = src[0] / A.size[sprite][0], v0 = src[1] / A.size[sprite][1];
  float u1 = src[2] / A.size[sprite][0], v1 = src[3] / A.size[sprite][1];
  float x0 = dst[0] * SCALE, y0 = dst[1] * SCALE, x1 = dst[2] * SCALE, y1 = dst[3] * SCALE;
  const float v[16] = { x0, y0, u0, v0, x1, y0, u1, v0, x0, y1, u0, v1, x1, y1, u1, v1 };
  glUniform4f(A.u_mul, mul[0], mul[1], mul[2], mul[3]);
  glUniform4f(A.u_add, add[0], add[1], add[2], add[3]);
  glBindTexture(GL_TEXTURE_2D, texture(sprite));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void sprite_xf(int sprite, const float xf[6], float alpha, int add) {
  if (sprite < 0 || (uint32_t)sprite >= A.nsprites || alpha <= 0.0f) return;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, add ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  float w = A.size[sprite][0], h = A.size[sprite][1], v[16];
  static const float corner[4][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
  for (int i = 0; i < 4; ++i) {
    float px = corner[i][0] * w, py = corner[i][1] * h;
    v[i * 4 + 0] = (xf[0] + xf[2] * px + xf[4] * py) * SCALE;
    v[i * 4 + 1] = (xf[1] + xf[3] * px + xf[5] * py) * SCALE;
    v[i * 4 + 2] = corner[i][0];
    v[i * 4 + 3] = corner[i][1];
  }
  glUniform4f(A.u_mul, 1, 1, 1, alpha);
  glUniform4f(A.u_add, 0, 0, 0, 0);
  glBindTexture(GL_TEXTURE_2D, texture(sprite));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void anm_draw_sprite_xf(int sprite, const float xf[6], float alpha) { sprite_xf(sprite, xf, alpha, 0); }
void anm_draw_sprite_add(int sprite, const float xf[6], float alpha) { sprite_xf(sprite, xf, alpha, 1); }

void anm_fill(float r, float g, float b, float a) {
  static int white = -2;
  if (white == -2) white = anm_sprite(841); /* atract_p_white */
  if (white < 0 || a <= 0.0f) return;
  use_prog();
  glUniform1i(A.u_tex, 0);
  glActiveTexture(GL_TEXTURE0);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  /* sample the middle of the white sprite so its edges don't show */
  const float x0 = -A.edge, x1 = 1024.0f + A.edge;
  const float v[16] = { x0, 0, 0.5f, 0.5f, x1, 0, 0.5f, 0.5f, x0, 768, 0.5f, 0.5f, x1, 768, 0.5f, 0.5f };
  glUniform4f(A.u_mul, r, g, b, a);
  glUniform4f(A.u_add, 0, 0, 0, 0);
  glBindTexture(GL_TEXTURE_2D, texture(white));
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, v);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, v + 2);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
