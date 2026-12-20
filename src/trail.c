/* The tail lamps' light trails: the arcade's CTailLampTrail (Export 0x86213fc Main, 0x8621ecc Draw) and clCarLampSource::update
 * (0x8626380, the facing test). See trail.h. Positions from src/traildb.h (tools/traildb.py). */
#include "trail.h"

#include <math.h>
#include <string.h>

#include "traildb.h"

#define RING 20           /* CTailLampTrail's ring: 20 bars a lamp */
#define ALPHA0 0.8f       /* a new bar's (0x9781f00) */
#define FADE 0.1f         /* a frame's fade (0x9781f04, times the speed: 1 for a lamp in view) */
#define FACING 0.6f       /* clCarLampSource::update: the lamp faces the camera over this (0x93d02ac) */
#define NEAR_Z -1.0f      /* (a bar behind or at the camera is not drawn) */

typedef struct {
  float a[3], b[3]; /* the bar's ends in the camera's space */
  float alpha;
  int seg;          /* bars of one run (the lamp seen throughout) join */
} bar;

typedef struct {
  bar ring[RING];
  int first, n;
  int seg, was_on; /* the run's number; the lamp was facing last frame (its newest bar is that frame's) */
} lamp_trail;

static lamp_trail T[TRAIL_SLOTS][2];

void trail_reset(void) { memset(T, 0, sizeof T); }

static void mul_point(const float *m, const float *p, float *out) { /* (GL column-major: m * (p, 1)) */
  for (int j = 0; j < 3; ++j) out[j] = m[j] * p[0] + m[4 + j] * p[1] + m[8 + j] * p[2] + m[12 + j];
}

void trail_step(int s, const float body[16], int pack, int aero, const float view[16], int on) {
  if (s < 0 || s >= TRAIL_SLOTS) return;
  const int n_packs = (int)(sizeof TRAIL_HAS / sizeof TRAIL_HAS[0]);
  const int ok = pack >= 0 && pack < n_packs && aero >= 0 && aero <= 3 && TRAIL_HAS[pack][aero];
  /* the camera's place (the view's inverse translation) */
  float eye[3];
  for (int k = 0; k < 3; ++k) eye[k] = -(view[4 * k] * view[12] + view[4 * k + 1] * view[13] + view[4 * k + 2] * view[14]);
  for (int l = 0; l < 2; ++l) {
    lamp_trail *t = &T[s][l];
    /* CTailLampTrail::Main: the bars fade, the faded ones go (the oldest first) */
    for (int i = 0; i < t->n; ++i) t->ring[(t->first + i) % RING].alpha -= FADE;
    while (t->n && t->ring[t->first].alpha <= 0.0f) t->first = (t->first + 1) % RING, t->n--;
    if (!ok || !on) {
      if (t->was_on) t->seg++;
      t->was_on = 0;
      continue;
    }
    const float *tf = TRAIL_TF[pack][aero][l]; /* x, y, z axes, place: in the car's space */
    float place[3], up[3], fwd[3];
    for (int j = 0; j < 3; ++j) {
      place[j] = body[j] * tf[9] + body[4 + j] * tf[10] + body[8 + j] * tf[11] + body[12 + j];
      up[j] = body[j] * tf[3] + body[4 + j] * tf[4] + body[8 + j] * tf[5];
      fwd[j] = body[j] * tf[6] + body[4 + j] * tf[7] + body[8 + j] * tf[8];
    }
    /* the lamp faces the camera: the way back from the car against the way to the eye */
    float d[3] = { eye[0] - place[0], eye[1] - place[1], eye[2] - place[2] };
    float dl = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), fl = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
    int facing = dl > 1e-3f && fl > 1e-6f && -(d[0] * fwd[0] + d[1] * fwd[1] + d[2] * fwd[2]) / (dl * fl) > FACING;
    if (!facing) {
      if (t->was_on) t->seg++;
      t->was_on = 0;
      continue;
    }
    t->was_on = 1;
    if (t->n == RING) t->first = (t->first + 1) % RING, t->n--; /* (full: the oldest makes way) */
    bar *b = &t->ring[(t->first + t->n) % RING];
    t->n++;
    const float h = TRAIL_H[pack];
    float pa[3], pb[3];
    for (int j = 0; j < 3; ++j) pa[j] = place[j] + h * up[j], pb[j] = place[j] - h * up[j];
    mul_point(view, pa, b->a);
    mul_point(view, pb, b->b);
    b->alpha = ALPHA0;
    b->seg = t->seg;
  }
}

static render_vertex V[TRAIL_SLOTS * 2 * (RING - 1) * 4];

static void put(render_vertex *v, const float *p, float alpha) {
  memcpy(v->pos, p, sizeof v->pos);
  v->uv[0] = v->uv[1] = 0.5f;
  v->rgba[0] = 255, v->rgba[1] = 0, v->rgba[2] = 0;
  v->rgba[3] = (uint8_t)(fminf(1.0f, fmaxf(0.0f, alpha)) * 255.0f + 0.5f);
}

/* a run's bar i as drawn: alpha of the way to it from the one before (a lamp no longer seen leaves its bars where they are), shaken as the view */
static bar drawn_bar(const lamp_trail *t, int i, float alpha, const float *D) {
  bar b = t->ring[(t->first + i) % RING];
  if (t->was_on && i > 0 && alpha < 1.0f) {
    const bar *p = &t->ring[(t->first + i - 1) % RING];
    if (p->seg == b.seg)
      for (int k = 0; k < 3; ++k) b.a[k] = p->a[k] + (b.a[k] - p->a[k]) * alpha, b.b[k] = p->b[k] + (b.b[k] - p->b[k]) * alpha;
  }
  if (D) {
    const bar s = b;
    for (int r = 0; r < 3; ++r) {
      b.a[r] = D[3 * r] * s.a[0] + D[3 * r + 1] * s.a[1] + D[3 * r + 2] * s.a[2];
      b.b[r] = D[3 * r] * s.b[0] + D[3 * r + 1] * s.b[1] + D[3 * r + 2] * s.b[2];
    }
  }
  return b;
}

void trail_draw(const mat4 *proj, float alpha, const float *shake, render_params *rp) {
  int q = 0;
  for (int s = 0; s < TRAIL_SLOTS; ++s)
    for (int l = 0; l < 2; ++l) {
      const lamp_trail *t = &T[s][l];
      for (int i = 0; i + 1 < t->n; ++i) {
        const bar d0 = drawn_bar(t, i, alpha, shake), d1 = drawn_bar(t, i + 1, alpha, shake), *b0 = &d0, *b1 = &d1;
        if (b0->seg != b1->seg) continue;
        if (b0->a[2] > NEAR_Z || b1->a[2] > NEAR_Z) continue;
        render_vertex *v = V + 4 * q++;
        put(v + 0, b0->a, b0->alpha);
        put(v + 1, b1->a, b1->alpha);
        put(v + 2, b1->b, b1->alpha);
        put(v + 3, b0->b, b0->alpha);
      }
    }
  if (q) render_sprites(proj, V, q, render_white_tex(), rp);
}
