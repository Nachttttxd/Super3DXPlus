/* The ghost battle's store on this machine: see ghost.h and docs/GHOST.md. */
#include "ghost.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0777)
#endif

#include "cardb.h"
#include "ghostdb.h"
#include "cardkey.h"
#include "http.h"
#include "namedb.h"
#include "dressdb.h"
#include "runtail.h"

/* ---- the arcade's rules ---- */

/* the table at A(0x932c000) (its second column the horsepower, the third the level), by total tune */
int ghost_level(int tune) {
  static const signed char top[GHOST_LEVELS] = { 5, 12, 19, 24, 29, 30, 31, 32, 127 };
  int l = 0;
  while (l < GHOST_LEVELS - 1 && tune > top[l]) ++l;
  return l;
}

/* clV386CardData::getTargetLevelMenu: a card one step under the last level is on it from 100 Maxi Coins on */
int ghost_level_card(int tune, int coins) {
  int l = ghost_level(tune);
  return l == 7 && coins >= 100 ? 8 : l;
}

int ghost_level_hp(int level) {
  static const short hp[GHOST_LEVELS] = { 300, 400, 500, 600, 700, 800, 810, 815, 820 };
  return hp[level < 0 ? 0 : level >= GHOST_LEVELS ? GHOST_LEVELS - 1 : level];
}

/* level_to_point, the level taken down to the last of its steps */
/* the gem cars' levels to their next part: the arcade's ladder has one only every few levels (1, 5, 10, 15, ... 46, 50, 63), the others empty (kind 9) */
int ghost_gem_gap(int dress) {
  int n = 1;
  while (dress + n < 63 && DRESS_LADDER[1][dress + n][0] == 9) ++n;
  return n;
}

/* the gem cars' points are the arcade's split over the levels to the next part (the base only changes at a part's level): the port's full meter is
 * always a part (menu_dress_win goes on to it), at the arcade's pace, where the arcade's filled it again and again with nothing to show */
int ghost_points_base(int dress, int gem) {
  if (gem) return (dress < 10 ? 1000 : dress < 20 ? 500 : dress < 30 ? 340 : dress < 40 ? 250 : 200) / ghost_gem_gap(dress);
  static const struct { signed char from; short points; } step[] = { { 50, 50 }, { 46, 50 }, { 40, 25 }, { 35, 34 }, { 30, 50 }, { 25, 100 }, { 20, 100 },
                                                                     { 15, 100 }, { 10, 200 }, { 5, 200 }, { 1, 500 }, { 0, 1000 } };
  for (size_t i = 0; i < sizeof step / sizeof step[0]; ++i)
    if (dress >= step[i].from) return step[i].points;
  return 0;
}

/* clRaceResultConsole::point_calc */
int ghost_points(int dress, int gem, int no_parts, int level, int rival_level, int won, int rematch, int crown) {
  if (no_parts || dress >= 63) return 0;
  float k;
  if (rematch || crown) k = won ? 1.5f : 0.5f;
  else if (rival_level > level) k = won ? 1.5f : 0.5f;
  else if (rival_level == level) k = won ? 1.0f : 0.5f;
  else k = won && level - rival_level <= 3 ? 0.5f : 0.0f;
  return (int)(ghost_points_base(dress, gem) * k);
}

/* ---- the machine's data ---- */
#define REC 80 /* a ghosts.bin record */
#define N_LIST 10

typedef struct {
  unsigned id[2];
  int area, metres, fresh; /* fresh (the re-matches): not shown as a challenge yet */
  long long when;
} past;

typedef struct {
  unsigned id[2];
  int slot;
  int coins, gauge, plays, wins, tutorial;
  int since; /* battles since somebody last challenged it */
  int asked; /* somebody did when Ghost Battle was last opened */
  past hist[N_LIST], rem[N_LIST], found[N_LIST]; /* the ghosts raced, those owed a re-match, the players found by name: the latest first */
  int n_hist, n_rem, n_found;
  past met[N_LIST]; /* who raced this card's own ghost on this machine, metres > 0: the ghost won */
  int n_met, met_plays, met_wins;
} card;

static struct {
  char dir[1100], pack[1100];
  ghost *g;            /* every ghost there is: the pack's, the built-in ones' (an area each), this machine's */
  long *at;            /* the pack's runs' places in ghosts.bin */
  unsigned *zlen;      /* and their packed sizes */
  int n, cap;
  card *c;
  int nc, capc;
  struct { unsigned id[2]; long long when; int defences; } crown[GHOST_AREAS]; /* id 0: the arcade's first holder */
  int me;              /* the card driven's place in c, -1 none */
  ghost mine;
  int slot;
  int challenges;
  unsigned rng;
  unsigned char *run;
  size_t run_len;
} S;

static unsigned rnd(void) { /* xorshift32 */
  S.rng ^= S.rng << 13, S.rng ^= S.rng >> 17, S.rng ^= S.rng << 5;
  return S.rng;
}

static int same(const unsigned a[2], const unsigned b[2]) { return a[0] == b[0] && a[1] == b[1]; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void ghost_card_id(long long born, const char *label, unsigned id[2]) {
  /* two hashes over both; the top bit marks a card of the port's (a starter's number is under 1,000,000) */
  unsigned h = 2166136261u, k = 0x9E3779B9u;
  for (int i = 0; i < 8; ++i) {
    unsigned char b = (unsigned char)((unsigned long long)born >> (8 * i));
    h = (h ^ b) * 16777619u, k = (k ^ b) * 0x01000193u + 0x5bd1e995u;
  }
  for (const char *p = label; *p; ++p) h = (h ^ (unsigned char)*p) * 16777619u, k = (k ^ (unsigned char)*p) * 0x01000193u + 0x5bd1e995u;
  id[0] = h | 0x80000000u;
  id[1] = k;
}

static ghost *add_ghost(void) {
  if (S.n == S.cap) {
    int cap = S.cap ? 2 * S.cap : 4096;
    ghost *g = realloc(S.g, (size_t)cap * sizeof *g);
    if (g) S.g = g;
    long *a = realloc(S.at, (size_t)cap * sizeof *a);
    if (a) S.at = a;
    unsigned *z = realloc(S.zlen, (size_t)cap * sizeof *z);
    if (z) S.zlen = z;
    if (!g || !a || !z) return NULL;
    S.cap = cap;
  }
  S.at[S.n] = 0, S.zlen[S.n] = 0;
  return memset(&S.g[S.n++], 0, sizeof(ghost));
}

static void drop_ghost(int k) {
  size_t r = (size_t)(S.n - k - 1);
  memmove(&S.g[k], &S.g[k + 1], r * sizeof S.g[0]);
  memmove(&S.at[k], &S.at[k + 1], r * sizeof S.at[0]);
  memmove(&S.zlen[k], &S.zlen[k + 1], r * sizeof S.zlen[0]);
  S.n--;
}

static unsigned rd16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned rd32(const unsigned char *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void wr32(unsigned char *p, unsigned v) { wr16(p, v & 0xffff), wr16(p + 2, v >> 16); }

static int name_char(unsigned w) {
  for (int i = 0; i < NAMEDB_N; ++i)
    if (NAMEDB_WCHAR[i] == w) return i;
  return -1;
}

/* a name of UTF-16 characters, 0 past its end */
static void set_name(ghost *g, const unsigned short w[5]) {
  for (int i = 0, end = 0; i < 5; ++i) {
    int c = end || !w[i] ? -1 : name_char(w[i]);
    end |= c < 0;
    g->name[i] = (short)c;
  }
  for (int i = 4; i >= 0 && (g->name[i] < 0 || NAMEDB_WCHAR[g->name[i]] == 0x3000); --i) g->name[i] = -1; /* (without the blanks after it, as clNamePlate::setName: names stand centred) */
}

static int set_model(ghost *g, int model) {
  if (model < 0 || model >= GHOSTDB_MODELS || !GHOSTDB_MODEL[model].maker1) return 0;
  g->maker = (signed char)(GHOSTDB_MODEL[model].maker1 - 1);
  g->car = (signed char)GHOSTDB_MODEL[model].car;
  g->color = (signed char)GHOSTDB_MODEL[model].color;
  return 1;
}

static int model_of(const ghost *g) {
  for (int i = 0; i < GHOSTDB_MODELS; ++i)
    if (GHOSTDB_MODEL[i].maker1 == g->maker + 1 && GHOSTDB_MODEL[i].car == g->car && GHOSTDB_MODEL[i].color == g->color) return i;
  return 0;
}

/* a ghosts.bin record: tools/ghostpack.py. 0: not one this build can show (a car it has not) */
static int rec_read(ghost *g, const unsigned char *p) {
  unsigned short w[5];
  g->id[0] = rd32(p), g->id[1] = rd32(p + 4);
  for (int i = 0; i < 5; ++i) w[i] = (unsigned short)rd16(p + 8 + 2 * i);
  set_name(g, w);
  g->area = p[18], g->ramp = p[19], g->route = p[20], g->cls = (signed char)clampi(p[21], 0, 46);
  if (g->ramp >= GHOSTDB_RAMPS || GHOSTDB_RAMP[g->ramp].area != g->area || g->route >= GHOSTDB_RAMP[g->ramp].routes) return 0;
  if (!set_model(g, (int)rd16(p + 22))) return 0;
  const cardb_car *c = &CARDB_CARS[(int)g->maker][(int)g->car];
  g->ccolor = p[24] <= c->ncustom ? p[24] : 0;
  g->vinyl = p[25] < 100 ? p[25] : 0, g->bonnet = p[26] <= 3 ? p[26] : 0, g->wing = p[27] <= 4 ? p[27] : 0, g->aero = p[28] <= 3 ? p[28] : 0;
  g->mirror = p[29] <= 1 ? p[29] : 0, g->wheel = p[30], g->neon = p[31] <= 12 ? p[31] : 0;
  g->power = (unsigned char)clampi(p[32], 0, 24), g->handling = (unsigned char)clampi(p[33], 0, 24), g->dress = (unsigned char)clampi(p[34], 0, 63);
  g->title = (short)rd16(p + 36), g->wins = (int)rd16(p + 38), g->odo = (int)rd32(p + 40);
  g->cool_wild = p[44], g->smooth_rough = p[45];
  g->run_len = rd32(p + 56), g->when = rd32(p + 60), g->run_sum = rd32(p + 64);
  return 1;
}

static void rec_write(unsigned char *p, const ghost *g, unsigned at, unsigned zlen) {
  memset(p, 0, REC);
  wr32(p, g->id[0]), wr32(p + 4, g->id[1]);
  for (int i = 0; i < 5 && g->name[i] >= 0 && g->name[i] < NAMEDB_N; ++i) wr16(p + 8 + 2 * i, NAMEDB_WCHAR[g->name[i]]);
  p[18] = g->area, p[19] = g->ramp, p[20] = g->route, p[21] = (unsigned char)g->cls;
  wr16(p + 22, (unsigned)model_of(g));
  p[24] = g->ccolor, p[25] = g->vinyl, p[26] = g->bonnet, p[27] = g->wing, p[28] = g->aero, p[29] = g->mirror, p[30] = g->wheel, p[31] = g->neon;
  p[32] = g->power, p[33] = g->handling, p[34] = g->dress;
  wr16(p + 36, (unsigned)(g->title > 0 ? g->title : 0)), wr16(p + 38, (unsigned)clampi(g->wins, 0, 65535)), wr32(p + 40, (unsigned)g->odo);
  p[44] = g->cool_wild, p[45] = g->smooth_rough;
  wr32(p + 48, at), wr32(p + 52, zlen), wr32(p + 56, g->run_len), wr32(p + 60, (unsigned)g->when), wr32(p + 64, g->run_sum);
}

/* the starter ghosts */
static void pack_load(void) {
  unsigned char h[12], r[REC];
  FILE *f = fopen(S.pack, "rb");
  int cut = 0;
  if (!f) {
    fprintf(stderr, "ghosts: no %s, the built-in ghosts only\n", S.pack);
    return;
  }
  if (fread(h, 1, 12, f) == 12 && !memcmp(h, "MGG1", 4) && rd32(h + 4) == 1 && rd32(h + 8) <= 100000)
    for (unsigned i = 0; i < rd32(h + 8) && fread(r, 1, REC, f) == REC; ++i) {
      ghost *g = add_ghost();
      if (!g) break;
      if (!rec_read(g, r)) { S.n--, cut++; continue; }
      g->source = GHOST_STARTER;
      S.at[S.n - 1] = (long)rd32(r + 48), S.zlen[S.n - 1] = rd32(r + 52);
    }
  fclose(f);
  fprintf(stderr, "ghosts: %d starter runs, %d of cars this build has not\n", S.n, cut);
}

/* clTargetDefault's: the same car in every area. Where they start is the machine's to choose: always the same here */
static void builtin_add(void) {
  for (int i = 0; i < GHOSTDB_DEFAULTS; ++i)
    for (int a = 0; a < GHOST_AREAS; ++a) {
      ghost *g = add_ghost();
      if (!g) return;
      if (!set_model(g, GHOSTDB_DEFAULT[i].model)) { S.n--; continue; }
      g->source = GHOST_BUILTIN;
      g->id[0] = 1, g->id[1] = (unsigned)i;
      g->area = (unsigned char)a;
      unsigned h = (unsigned)(GHOSTDB_DEFAULT[i].number * 31 + i * 7 + a * 101) * 2654435761u, nr = 0, ramps[GHOSTDB_RAMPS];
      for (unsigned r = 0; r < GHOSTDB_RAMPS; ++r)
        if (GHOSTDB_RAMP[r].area == a) ramps[nr++] = r;
      g->ramp = (unsigned char)ramps[(h >> 8) % nr];
      g->route = (unsigned char)((h >> 20) % (unsigned)GHOSTDB_RAMP[g->ramp].routes);
      set_name(g, GHOSTDB_DEFAULT[i].name);
      g->title = GHOSTDB_DEFAULT[i].title, g->cls = (signed char)GHOSTDB_DEFAULT[i].cls;
      g->ccolor = GHOSTDB_DEFAULT[i].ccolor, g->vinyl = GHOSTDB_DEFAULT[i].vinyl, g->bonnet = GHOSTDB_DEFAULT[i].bonnet, g->wing = GHOSTDB_DEFAULT[i].wing;
      g->aero = GHOSTDB_DEFAULT[i].aero, g->mirror = GHOSTDB_DEFAULT[i].mirror, g->wheel = GHOSTDB_DEFAULT[i].wheel, g->neon = GHOSTDB_DEFAULT[i].neon;
      g->power = GHOSTDB_DEFAULT[i].power, g->handling = GHOSTDB_DEFAULT[i].handling, g->wins = GHOSTDB_DEFAULT[i].wins, g->odo = GHOSTDB_DEFAULT[i].odo;
    }
}

/* ---- this machine's files: save_dir/ghosts/cards (text: what each card has, and the crowns) and <number>-<area>.ghost (a ghosts.bin of one
 * record, the card's ghost there). The garage files know nothing of them, and a version from before the ghosts leaves them alone. Each is
 * written whole beside the old one and then takes its place. ---- */
static FILE *open_safe(const char *path, const char *mode) { /* (a write that was cut before the new file took the old one's place) */
  FILE *f = fopen(path, mode);
  if (!f) {
    char tmp[1300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, mode);
    if (f) {
      fclose(f);
      f = rename(tmp, path) == 0 ? fopen(path, mode) : NULL;
    }
  }
  return f;
}

static int put_file(const char *path, const void *data, size_t len, int keep_old) {
  char tmp[1300], bak[1300];
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  snprintf(bak, sizeof bak, "%s.bak", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) {
    fprintf(stderr, "ghosts: cannot write %s\n", tmp);
    return 0;
  }
  int ok = fwrite(data, 1, len, f) == len;
  ok &= fflush(f) == 0;
  ok &= fclose(f) == 0;
  if (!ok) {
    fprintf(stderr, "ghosts: writing %s failed, the old file kept\n", path);
    remove(tmp);
    return 0;
  }
  if (keep_old) remove(bak), rename(path, bak);
#ifdef _WIN32
  else remove(path); /* (Windows' rename does not replace) */
#endif
  if (rename(tmp, path) != 0) {
    fprintf(stderr, "ghosts: could not move %s in\n", path);
    return 0;
  }
  return 1;
}

static void own_path(char *out, size_t n, const unsigned id[2], int area) { snprintf(out, n, "%s/%08x%08x-%d.ghost", S.dir, id[0], id[1], area); }

static int find_card(const unsigned id[2]) {
  for (int i = 0; i < S.nc; ++i)
    if (same(S.c[i].id, id)) return i;
  return -1;
}

static card *add_card(const unsigned id[2], int slot) {
  int k = find_card(id);
  if (k >= 0) return &S.c[k];
  if (S.nc == S.capc) {
    int cap = S.capc ? 2 * S.capc : 64;
    card *c = realloc(S.c, (size_t)cap * sizeof *c);
    if (!c) return NULL;
    S.c = c, S.capc = cap;
  }
  card *c = memset(&S.c[S.nc++], 0, sizeof *c);
  c->id[0] = id[0], c->id[1] = id[1], c->slot = slot;
  return c;
}

static void put_list(FILE *f, const char *what, const past *p, int n) {
  for (int k = 0; k < n; ++k) fprintf(f, "%s %08x %08x %d %d %d %lld\n", what, p[k].id[0], p[k].id[1], p[k].area, p[k].metres, p[k].fresh, p[k].when);
}

static void cards_save(void) {
  static int kept;
  char path[1200], tmp[1300], bak[1300];
  snprintf(path, sizeof path, "%s/cards", S.dir);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  snprintf(bak, sizeof bak, "%s.bak", path);
  FILE *f = fopen(tmp, "w");
  if (!f) {
    fprintf(stderr, "ghosts: cannot write %s\n", tmp);
    return;
  }
  fprintf(f, "ghosts 1\n");
  for (int a = 0; a < GHOST_AREAS; ++a)
    if (S.crown[a].id[0]) fprintf(f, "crown %d %08x %08x %lld %d\n", a, S.crown[a].id[0], S.crown[a].id[1], S.crown[a].when, S.crown[a].defences);
  for (int i = 0; i < S.nc; ++i) {
    const card *c = &S.c[i];
    fprintf(f, "card %08x %08x %d %d %d %d %d %d %d %d\n", c->id[0], c->id[1], c->slot, c->coins, c->gauge, c->plays, c->wins, c->tutorial, c->since, c->asked);
    put_list(f, "raced", c->hist, c->n_hist);
    put_list(f, "rematch", c->rem, c->n_rem);
    put_list(f, "found", c->found, c->n_found);
    if (c->met_plays) fprintf(f, "metall %d %d\n", c->met_plays, c->met_wins);
    put_list(f, "met", c->met, c->n_met);
  }
  fprintf(f, "end\n");
  int bad = fflush(f) != 0 || ferror(f);
  bad |= fclose(f) != 0;
  if (bad) {
    fprintf(stderr, "ghosts: writing %s failed, the old file kept\n", path);
    remove(tmp);
    return;
  }
  if (!kept) kept = 1, remove(bak), rename(path, bak); /* (the first write of a run keeps what was loaded, as cards.bak) */
#ifdef _WIN32
  remove(path);
#endif
  if (rename(tmp, path) != 0) fprintf(stderr, "ghosts: could not move %s in\n", path);
}

static void cards_load(void) {
  char path[1200], line[256], what[16];
  snprintf(path, sizeof path, "%s/cards", S.dir);
  FILE *f = open_safe(path, "r");
  if (!f) return;
  card *c = NULL;
  while (fgets(line, sizeof line, f)) {
    unsigned id[2];
    int a, m, v[8];
    long long when;
    if (sscanf(line, "crown %d %x %x %lld %d", &a, &id[0], &id[1], &when, &m) == 5) {
      if (a >= 0 && a < GHOST_AREAS) S.crown[a].id[0] = id[0], S.crown[a].id[1] = id[1], S.crown[a].when = when, S.crown[a].defences = m;
    } else if (sscanf(line, "card %x %x %d %d %d %d %d %d %d %d", &id[0], &id[1], &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 10) {
      c = add_card(id, v[0]);
      if (!c) break;
      c->coins = clampi(v[1], 0, GHOST_COINS_MAX), c->gauge = clampi(v[2], 0, GHOST_GAUGE - 1), c->plays = v[3] < 0 ? 0 : v[3], c->wins = v[4] < 0 ? 0 : v[4];
      c->tutorial = v[5] != 0, c->since = v[6] < 0 ? 0 : v[6], c->asked = v[7] != 0;
    } else if (c && sscanf(line, "%15s %x %x %d %d %d %lld", what, &id[0], &id[1], &a, &m, &v[0], &when) == 7 && a >= 0 && a < GHOST_AREAS) {
      past p = { { id[0], id[1] }, a, m, v[0] != 0, when };
      if (!strcmp(what, "raced") && c->n_hist < N_LIST) c->hist[c->n_hist++] = p;
      if (!strcmp(what, "rematch") && c->n_rem < N_LIST) c->rem[c->n_rem++] = p;
      if (!strcmp(what, "found") && c->n_found < N_LIST) c->found[c->n_found++] = p;
      if (!strcmp(what, "met") && c->n_met < N_LIST) c->met[c->n_met++] = p;
    } else if (c && sscanf(line, "metall %d %d", &a, &m) == 2) c->met_plays = a < 0 ? 0 : a, c->met_wins = m < 0 ? 0 : m;
  }
  fclose(f);
}

static int find_ghost(const unsigned id[2], int area) {
  for (int i = 0; i < S.n; ++i)
    if (S.g[i].area == area && same(S.g[i].id, id)) return i;
  return -1;
}

/* the ghosts of the cards this machine knows */
static void own_load(void) {
  int n0 = S.n;
  for (int i = 0; i < S.nc; ++i)
    for (int a = 0; a < GHOST_AREAS; ++a) {
      char path[1200];
      unsigned char h[12 + REC];
      own_path(path, sizeof path, S.c[i].id, a);
      FILE *f = open_safe(path, "rb");
      if (!f) continue;
      ghost *g = add_ghost();
      if (!g) { fclose(f); return; }
      if (fread(h, 1, sizeof h, f) != sizeof h || memcmp(h, "MGG1", 4) || rd32(h + 4) != 1 || !rec_read(g, h + 12) || g->area != a || !same(g->id, S.c[i].id)) {
        fprintf(stderr, "ghosts: %s is damaged or of a car this build has not, left alone\n", path);
        S.n--;
      } else {
        g->source = GHOST_LOCAL;
        S.at[S.n - 1] = (long)rd32(h + 12 + 48), S.zlen[S.n - 1] = rd32(h + 12 + 52);
      }
      fclose(f);
    }
  if (S.nc) fprintf(stderr, "ghosts: %d card(s) of this machine, %d ghost(s)\n", S.nc, S.n - n0);
}

void ghost_init(const char *data_dir, const char *save_dir) {
  memset(&S, 0, sizeof S);
  S.me = -1;
  S.challenges = 1;
  S.rng = (unsigned)time(NULL) * 2654435761u | 1u;
  if (getenv("MT3DX_GHOST_SEED")) S.rng = (unsigned)atoi(getenv("MT3DX_GHOST_SEED")) | 1u; /* test: the same draws each time */
  snprintf(S.pack, sizeof S.pack, "%s/ghosts.bin", data_dir);
  snprintf(S.dir, sizeof S.dir, "%s/ghosts", save_dir);
  pack_load();
  builtin_add();
  make_dir(S.dir);
  cards_load();
  own_load();
}

void ghost_card(const ghost *me, int save_slot) {
  S.mine = *me;
  S.slot = save_slot;
  S.me = find_card(me->id);
  if (S.me >= 0) S.c[S.me].slot = save_slot;
}

/* the card driven's entry, made when there is something to keep */
static card *my_card(void) {
  if (S.me < 0) {
    card *c = add_card(S.mine.id, S.slot);
    if (!c) return NULL;
    S.me = (int)(c - S.c);
  }
  return &S.c[S.me];
}

static int online_crown_holder(int area); /* (-2: not online) */
/* who holds an area's crown: a place in S.g, -1 none (its car is not in this build) */
static int crown_holder(int area) {
  const int o = online_crown_holder(area);
  if (o != -2) return o;
  if (S.crown[area].id[0]) {
    int k = find_ghost(S.crown[area].id, area);
    if (k >= 0) return k;
  }
  unsigned id[2] = { 1, (unsigned)GHOSTDB_CROWN[area] };
  return find_ghost(id, area);
}

static int crowns_of(const unsigned id[2]) {
  int b = 0;
  for (int a = 0; a < GHOST_AREAS; ++a) {
    int h = crown_holder(a);
    b |= (h >= 0 && same(S.g[h].id, id)) << a;
  }
  return b;
}

static ghost *give(ghost_query *q, int k) {
  if (q->n >= GHOST_ROWS) return NULL;
  ghost *r = &q->row[q->n++];
  *r = S.g[k];
  r->crown = crown_holder(r->area) == k;
  return r;
}

static int review_k(int area);
static void q_level(ghost_query *q) {
  int *pick = malloc((size_t)(S.n ? S.n : 1) * sizeof *pick);
  if (!pick) return;
  if (review_k(q->area) >= 0) give(q, review_k(q->area)); /* (a run under review: first, whatever its level) */
  /* the recorded runs first, then the built-in ghosts make up the ten */
  for (int pass = 0; pass < 2; ++pass) {
    int np = 0;
    for (int i = 0; i < S.n; ++i) {
      const ghost *g = &S.g[i];
      if (g->area != q->area || (g->source == GHOST_BUILTIN) != pass || ghost_level(g->power + g->handling) != q->level || same(g->id, S.mine.id) ||
          g->source == GHOST_REVIEW)
        continue;
      pick[np++] = i;
    }
    for (int i = 0; i < np && q->n < GHOST_ROWS; ++i) {
      int j = i + (int)(rnd() % (unsigned)(np - i)), t = pick[i];
      pick[i] = pick[j], pick[j] = t;
      give(q, pick[i]);
    }
  }
  free(pick);
}

static void q_top(ghost_query *q) {
  for (int a = 0; a < GHOST_AREAS; ++a) {
    int k = crown_holder(a);
    if (k < 0) { q->state = GHOST_FAILED; return; }
    ghost *r = give(q, k);
    int set = S.crown[a].id[0] && same(S.crown[a].id, r->id);
    r->when = set ? S.crown[a].when : 0, r->defences = set ? S.crown[a].defences : 0;
  }
}

static void q_list(ghost_query *q, const past *p, int n, int any_area) {
  for (int i = 0; i < n; ++i) {
    int k = find_ghost(p[i].id, p[i].area);
    for (int a = 0; k < 0 && any_area && a < GHOST_AREAS; ++a) k = find_ghost(p[i].id, a);
    if (k < 0) continue; /* (gone since) */
    ghost *r = give(q, k);
    if (r) r->metres = p[i].metres, r->when = p[i].when;
  }
}

static void push(past *p, int *n, const unsigned id[2], int area, int metres, int fresh, int one_area) {
  for (int k = 0; k < *n; ++k)
    if (same(p[k].id, id) && (!one_area || p[k].area == area)) {
      memmove(&p[k], &p[k + 1], (size_t)(*n - k - 1) * sizeof *p);
      --*n;
      break;
    }
  if (*n == N_LIST) --*n;
  memmove(&p[1], &p[0], (size_t)*n * sizeof *p);
  p[0] = (past){ { id[0], id[1] }, area, metres, fresh, (long long)time(NULL) };
  ++*n;
}

static void q_player(ghost_query *q) {
  for (int a = 0; a < GHOST_AREAS; ++a) {
    int k = find_ghost(q->id, a);
    if (k >= 0) give(q, k);
  }
  if (q->n && q->level) { /* (found by name) */
    card *c = my_card();
    if (c) push(c->found, &c->n_found, q->id, q->row[0].area, 0, 0, 0), cards_save();
  }
}

/* a name without the blanks after it (the starters' are filled up with them) */
static int name_len(const short *s) {
  int n = 0;
  for (int k = 0; k < 5 && s[k] >= 0 && s[k] < NAMEDB_N; ++k)
    if (NAMEDB_WCHAR[s[k]] != 0x3000 && NAMEDB_WCHAR[s[k]] != ' ') n = k + 1;
  return n;
}

static void q_name(ghost_query *q) {
  const int len = name_len(q->name);
  for (int i = 0; i < S.n && q->n < GHOST_ROWS; ++i) {
    int no = same(S.g[i].id, S.mine.id) || !len || name_len(S.g[i].name) != len || memcmp(S.g[i].name, q->name, (size_t)len * sizeof q->name[0]);
    for (int k = 0; k < q->n; ++k) no |= same(q->row[k].id, S.g[i].id);
    if (!no) give(q, i);
  }
}

/* Ghost Battle was opened. A card whose ghost really was beaten (by another card of this machine) is challenged, once. A starter ghost does it
 * now and then (the port's own: the arcade's challenges come from real races only): one of the card's level, for an area where the card has a
 * ghost, at least three battles after the last, then one time in three, never twice running. */
static void q_challenge(ghost_query *q) {
  if (S.me < 0) return;
  card *c = &S.c[S.me];
  int asked = c->asked, k = -1;
  c->asked = 0;
  for (int i = c->n_rem; i-- > 0 && k < 0;)
    if (c->rem[i].fresh && find_ghost(c->rem[i].id, c->rem[i].area) >= 0) k = i;
  if (k < 0 && ((S.challenges && !asked && c->since >= 3 && rnd() % 3 == 0) || getenv("MT3DX_GHOST_CHALLENGE"))) { /* (test: each time) */
    int pick = -1, lv = ghost_level_card(S.mine.power + S.mine.handling, c->coins);
    unsigned n = 0;
    for (int i = 0; i < S.n; ++i) {
      const ghost *g = &S.g[i];
      if (g->source != GHOST_STARTER || ghost_level(g->power + g->handling) != lv || find_ghost(c->id, g->area) < 0 || crown_holder(g->area) == i) continue;
      int had = 0;
      for (int j = 0; j < c->n_rem; ++j) had |= c->rem[j].area == g->area && same(c->rem[j].id, g->id);
      if (!had && rnd() % ++n == 0) pick = i;
    }
    if (pick >= 0) push(c->rem, &c->n_rem, S.g[pick].id, S.g[pick].area, 20 + (int)(rnd() % 280), 1, 1), k = 0;
  }
  if (k >= 0) {
    ghost *r = give(q, find_ghost(c->rem[k].id, c->rem[k].area));
    r->metres = c->rem[k].metres, r->when = c->rem[k].when;
    c->rem[k].fresh = 0;
    c->since = 0;
    c->asked = 1;
  }
  if (k >= 0 || asked) cards_save();
}

static int review_run(const ghost *g);
int car_run_ok(const unsigned char *run, size_t len); /* (car.c) */
/* a run of this machine's (or one under review, as a server keeps it) as a server gives its runs out: with the stretch past the goal (src/runtail.h) */
static void tail_add(const ghost *g) {
  unsigned char *t = car_run_ok(S.run, S.run_len) ? run_tail(S.run, S.run_len, g->ramp, g->route) : NULL;
  if (t) free(S.run), S.run = t, S.run_len += 48 * RUN_TAIL;
}
static void q_run(ghost_query *q) {
  int k = find_ghost(q->who.id, q->who.area);
  free(S.run), S.run = NULL, S.run_len = 0;
  if (k < 0) { q->state = GHOST_FAILED; return; }
  const ghost *g = &S.g[k];
  if (!g->run_len) return;
  if (g->source == GHOST_REVIEW) {
    if (review_run(g)) q->run = S.run, q->run_len = S.run_len;
    return;
  }
  char path[1200];
  if (g->source == GHOST_LOCAL) own_path(path, sizeof path, g->id, g->area);
  else snprintf(path, sizeof path, "%s", S.pack);
  FILE *f = fopen(path, "rb");
  unsigned zlen = S.zlen[k];
  unsigned char *z = f && zlen && zlen < (8u << 20) ? malloc(zlen) : NULL;
  uLongf len = g->run_len;
  S.run = z && len < (32u << 20) ? malloc(len) : NULL;
  if (!S.run || fseek(f, S.at[k], SEEK_SET) != 0 || fread(z, 1, zlen, f) != zlen || uncompress(S.run, &len, z, zlen) != Z_OK || len != g->run_len ||
      (g->run_sum && g->run_sum != (unsigned)crc32(0, S.run, (uInt)len))) {
    fprintf(stderr, "ghosts: the run of %08x%08x in area %d could not be read: the game drives it\n", g->id[0], g->id[1], g->area);
    free(S.run), S.run = NULL;
  }
  free(z);
  if (f) fclose(f);
  if (S.run) S.run_len = len;
  if (S.run && g->source == GHOST_LOCAL) tail_add(g);
  q->run = S.run, q->run_len = S.run_len;
}

/* this card's ghost in the race's area is now this run (clTargetDataManager::update: whatever the one before was, won or lost) */
static int keep_own(const ghost_race *r) {
  ghost g = r->me;
  uLongf zlen = compressBound((uLong)r->run_len);
  unsigned char *b = malloc(12 + REC + zlen);
  if (!b) return 0;
  g.source = GHOST_LOCAL;
  g.when = (long long)time(NULL);
  g.run_len = (unsigned)r->run_len;
  g.run_sum = (unsigned)crc32(0, r->run, (uInt)r->run_len);
  g.crown = g.defences = g.metres = 0;
  if (compress2(b + 12 + REC, &zlen, r->run, (uLong)r->run_len, 6) != Z_OK) { free(b); return 0; }
  memcpy(b, "MGG1", 4), wr32(b + 4, 1), wr32(b + 8, 1);
  rec_write(b + 12, &g, 12 + REC, (unsigned)zlen);
  char path[1200];
  own_path(path, sizeof path, g.id, g.area);
  int ok = put_file(path, b, 12 + REC + zlen, 0);
  free(b);
  if (!ok) return 0;
  int k = find_ghost(g.id, g.area);
  if (k < 0) {
    if (!add_ghost()) return 0;
    k = S.n - 1;
  }
  S.g[k] = g, S.at[k] = 12 + REC, S.zlen[k] = (unsigned)zlen;
  return 1;
}

/* clRaceThread::finiTarget. Online (sv: the server's answer) the crown and the re-match are the server's to say, and this machine's lists of
 * others' cards are left alone. */
typedef struct { int on, crown, rematch_done; } served;
static void q_submit_as(ghost_query *q, const served *sv);
static void q_submit(ghost_query *q) {
  const served none = { 0, 0, 0 };
  q_submit_as(q, &none);
}
static void q_submit_as(ghost_query *q, const served *sv) {
  const ghost_race *r = q->race;
  const ghost *who = &q->who, *me = &r->me;
  ghost_reward *w = &q->reward;
  memset(w, 0, sizeof *w);
  card *c = my_card();
  if (!c) { q->state = GHOST_FAILED; return; }
  w->gauge0 = w->gauge1 = c->gauge;
  w->coins_total = c->coins;
  if (r->retired) { /* (nothing is given nor kept) */
    w->crowns = crowns_of(c->id);
    return;
  }
  const cardb_car *car = &CARDB_CARS[(int)me->maker][(int)me->car];
  int gem = !strncmp(CARDB_PACKS[cardb_base_pack(car->colors[0].pack)], "gem", 3);
  int r35 = strstr(car->label, "[R35]") != NULL || car->rival; /* (no part to win) */
  int crown = !r->tutorial && crown_holder(who->area) >= 0 && same(S.g[crown_holder(who->area)].id, who->id);
  const int crown_race = crown; /* (raced as the crown's: its points, whether or not it took it) */
  if (sv->on) crown = sv->crown; /* (the server's: it took the crown) */
  int lv = ghost_level_card(me->power + me->handling, c->coins), rlv = ghost_level(who->power + who->handling);

  c->plays++;
  c->since++;
  if (r->won) c->wins++;
  if (r->tutorial) c->tutorial = 1;

  /* the gauge: a level at most, what is over it lost */
  w->points = r->tutorial ? (r35 || me->dress >= 63 ? 0 : ghost_points_base(me->dress, gem)) : ghost_points(me->dress, gem, r35, lv, rlv, r->won, r->rematch, crown_race);
  if (w->points && c->gauge + w->points >= GHOST_GAUGE) {
    w->points = GHOST_GAUGE - c->gauge;
    w->gauge1 = GHOST_GAUGE;
    w->levels = 1;
    c->gauge = 0;
  } else w->gauge1 = c->gauge += w->points;

  if (!r->tutorial) {
    push(c->hist, &c->n_hist, who->id, who->area, r->won ? -r->metres : r->metres, 0, 0);
    /* on the re-match list: beaten, it comes off */
    w->rematch_done = sv->on && sv->rematch_done;
    for (int i = 0; i < c->n_rem && r->won && !sv->on; ++i)
      if (c->rem[i].area == who->area && same(c->rem[i].id, who->id)) {
        memmove(&c->rem[i], &c->rem[i + 1], (size_t)(c->n_rem - i - 1) * sizeof c->rem[0]);
        c->n_rem--;
        w->rematch_done = 1;
        break;
      }
    /* a card of this machine whose ghost was beaten is owed a re-match */
    int o = who->source == GHOST_LOCAL && !sv->on ? find_card(who->id) : -1;
    if (o >= 0 && &S.c[o] != c) {
      if (r->won) push(S.c[o].rem, &S.c[o].n_rem, c->id, who->area, r->metres, 1, 1);
      S.c[o].met_plays++, S.c[o].met_wins += !r->won;
      push(S.c[o].met, &S.c[o].n_met, c->id, who->area, r->won ? -r->metres : r->metres, 0, 1);
    }
    /* the card's own ghost, before the crown that needs it */
    if (r->run && r->run_len) w->kept = keep_own(r);
  }

  if (sv->on) {
    if (crown) w->crown = 1 + who->area;
  } else if (crown && r->won && w->kept) {
    w->crown = 1 + who->area;
    S.crown[who->area].id[0] = c->id[0], S.crown[who->area].id[1] = c->id[1];
    S.crown[who->area].when = (long long)time(NULL);
    S.crown[who->area].defences = 0;
  } else if (crown && !r->won && S.crown[who->area].id[0]) S.crown[who->area].defences++;
  w->crowns = crowns_of(c->id);

  /* the Maxi Coins */
  if (r->won) w->coins = w->crown ? (w->crowns == 0xff ? 10 : 3) : w->rematch_done ? 2 : 1;
  c->coins = w->coins_total = clampi(c->coins + w->coins, 0, GHOST_COINS_MAX);
  cards_save();
  fprintf(stderr, "ghosts: %s by %d m: %d coin(s), %d in all; gauge %d + %d%s%s%s (dress %d%s%s, level %d against %d%s%s%s)\n", r->won ? "won" : "lost", r->metres,
          w->coins, w->coins_total, w->gauge0, w->points, w->levels ? ", a part" : "", w->crown ? ", the crown" : "", w->kept || r->tutorial ? "" : ", no run kept",
          me->dress, gem ? ", gem" : "", r35 ? ", no parts" : "", lv, rlv, r->rematch ? ", re-match" : "", crown_race ? ", crown" : "", r->tutorial ? ", tutorial" : "");
}


/* ---- the online store: the questions asked of a server (server/src/index.js), its ghosts kept in S.g as GHOST_ONLINE (S.at: their card's place in
 * O.hex) ---- */
#define GHOST_SLOT 9 /* (http.h's) */
#define O_CARDS 512
static struct {
  int on;
  char url[80], tok[65], me[65]; /* me: this card's id there (its token's SHA-256) */
  char hex[O_CARDS][65];         /* the server's cards met */
  int n_hex;
  struct { int set; char card[65]; long long when; int defences, decay_h; unsigned starter[2]; } top[GHOST_AREAS]; /* the crowns, as last asked */
  int top_known;
  ghost_query *q;                /* the question under way */
  unsigned char *body;           /* a POST's */
  size_t body_len;
} O;

void ghost_online(const char *url, const char *token) {
  http_drop(GHOST_SLOT);
  O.q = NULL;
  O.on = url && *url && token && *token;
  O.top_known = 0;
  O.me[0] = 0;
  if (!O.on) { /* (the server's ghosts gone with it) */
    for (int i = S.n; i-- > 0;)
      if (S.g[i].source == GHOST_ONLINE) drop_ghost(i);
    O.n_hex = 0;
    return;
  }
  snprintf(O.url, sizeof O.url, "%s", url);
  snprintf(O.tok, sizeof O.tok, "%s", token);
  unsigned char h[32]; /* (the card's id there: its token's SHA-256, as the server makes it) */
  sha256(O.tok, strlen(O.tok), h);
  cardkey_hex(h, 32, O.me);
}
int ghost_is_online(void) { return O.on; }

/* a card of the server's: its number here (a ghost's id: 0x40000000 set, the top bit clear, so neither a starter's nor this machine's) */
static int o_card(const char *hex, unsigned id[2]) {
  int k = -1;
  for (int i = 0; i < O.n_hex && k < 0; ++i)
    if (!strcmp(O.hex[i], hex)) k = i;
  if (k < 0) {
    k = O.n_hex < O_CARDS ? O.n_hex++ : (int)(rnd() % O_CARDS); /* (full: one forgotten; its ghosts are asked for again when needed) */
    snprintf(O.hex[k], sizeof O.hex[k], "%s", hex);
  }
  unsigned a = 0, b = 0;
  sscanf(hex, "%8x%8x", &a, &b);
  id[0] = (a & 0x3fffffffu) | 0x40000000u, id[1] = b;
  return k;
}
static const char *o_hex_of(const ghost *g) {
  if (g->source != GHOST_ONLINE) return NULL;
  for (int i = 0; i < S.n; ++i)
    if (&S.g[i] == g || (S.g[i].source == GHOST_ONLINE && same(S.g[i].id, g->id) && S.g[i].area == g->area)) return S.at[i] >= 0 && S.at[i] < O.n_hex ? O.hex[S.at[i]] : NULL;
  /* (a copy of one: by its id) */
  for (int i = 0; i < O.n_hex; ++i) {
    unsigned id[2], a = 0, b = 0;
    sscanf(O.hex[i], "%8x%8x", &a, &b);
    id[0] = (a & 0x3fffffffu) | 0x40000000u, id[1] = b;
    if (same(id, g->id)) return O.hex[i];
  }
  return NULL;
}

static int online_crown_holder(int area) {
  if (!O.on) return -2;
  if (!O.top_known || !O.top[area].set) { /* (not asked yet, or none: as the server has it until a player takes it) */ /* (no player's: the arcade's first holder) */
    unsigned id[2] = { 1, (unsigned)GHOSTDB_CROWN[area] };
    return find_ghost(id, area);
  }
  if (O.me[0] && !strcmp(O.top[area].card, O.me)) return find_ghost(S.mine.id, area); /* (this card's: its own ghost) */
  unsigned id[2];
  o_card(O.top[area].card, id);
  return find_ghost(id, area);
}

/* ---- a little JSON: the server's answers are flat objects in arrays, numbers and hex strings ---- */
static const char *j_key(const char *a, const char *b, const char *key) {
  char k[40];
  snprintf(k, sizeof k, "\"%s\":", key);
  const size_t n = strlen(k);
  int depth = 0;
  for (const char *p = a; p + n <= b; ++p) {
    if (*p == '[' || *p == '{') ++depth;
    if (*p == ']' || *p == '}') --depth;
    if (depth == 0 && !memcmp(p, k, n)) return p + n; /* (this object's own, not one inside it) */
  }
  return NULL;
}
static int j_int(const char *a, const char *b, const char *key, long long *v) {
  const char *p = j_key(a, b, key);
  if (p && (!strncmp(p, "true", 4) || !strncmp(p, "false", 5))) { /* (a yes or no: 1 or 0) */
    *v = *p == 't';
    return 1;
  }
  if (!p || !(*p == '-' || (*p >= '0' && *p <= '9'))) return 0;
  *v = strtoll(p, NULL, 10);
  return 1;
}
static int j_str(const char *a, const char *b, const char *key, char *out, size_t n) {
  const char *p = j_key(a, b, key);
  if (!p || *p != '"') return 0;
  size_t i = 0;
  for (++p; p < b && *p != '"' && i + 1 < n; ++p) out[i++] = *p;
  out[i] = 0;
  return 1;
}
static int j_ints(const char *a, const char *b, const char *key, long long *v, int n) {
  const char *p = j_key(a, b, key);
  if (!p || *p != '[') return 0;
  int k = 0;
  for (++p; p < b && *p != ']' && k < n;) {
    char *e;
    v[k++] = strtoll(p, &e, 10);
    if (e == p) return 0;
    p = e;
    while (*p == ',' || *p == ' ') ++p;
  }
  return k;
}
/* the objects of the array `key` (the next after *at): 1 and [*a, *b) the object */
static int j_next(const char *body, const char *key, const char **at, const char **a, const char **b) {
  if (!*at) {
    const char *p = j_key(body + 1, body + strlen(body), key);
    if (!p || *p != '[') return 0;
    *at = p + 1;
  }
  const char *p = *at;
  while (*p == ',' || *p == ' ' || *p == '\n') ++p;
  if (*p == 'n' && !strncmp(p, "null", 4)) { /* (an empty place: a crown no player holds) */
    *a = *b = p, *at = p + 4;
    return 1;
  }
  if (*p != '{') return 0;
  int depth = 0;
  const char *q = p;
  for (; *q; ++q) {
    if (*q == '{' || *q == '[') ++depth;
    if ((*q == '}' || *q == ']') && --depth == 0) break;
  }
  if (!*q) return 0;
  *a = p + 1, *b = q, *at = q + 1;
  return 1;
}

/* a row of the server's: its ghost put in S.g (a starter's found there); NULL if it is none this build can show */
static int o_row(const char *a, const char *b) {
  long long v, nm[5], st[2];
  long long area = -1;
  j_int(a, b, "area", &area);
  if (area < 0 || area >= GHOST_AREAS) return -1;
  if (j_ints(a, b, "starter", st, 2) == 2) {
    unsigned id[2] = { (unsigned)st[0], (unsigned)st[1] };
    return find_ghost(id, (int)area);
  }
  char hex[65];
  if (!j_str(a, b, "card", hex, sizeof hex) || strlen(hex) != 64) return -1;
  ghost g;
  memset(&g, 0, sizeof g);
  const int ci = o_card(hex, g.id);
  g.source = GHOST_ONLINE, g.area = (unsigned char)area;
#define F(f, lo, hi) (j_int(a, b, #f, &v) && v >= (lo) && v <= (hi) ? v : 0)
  g.ramp = (unsigned char)F(ramp, 0, 21), g.route = (unsigned char)F(route, 0, 255);
  g.title = (short)F(title, -1, 32767), g.cls = (signed char)F(cls, 0, 46);
  g.maker = (signed char)F(maker, 0, CARDB_ALL - 1 + CARDB_MAKER0), g.car = (signed char)F(car, 0, 63), g.color = (signed char)F(color, 0, 63);
  g.ccolor = (unsigned char)F(ccolor, 0, 255), g.vinyl = (unsigned char)F(vinyl, 0, 255), g.bonnet = (unsigned char)F(bonnet, 0, 255);
  g.wing = (unsigned char)F(wing, 0, 255), g.aero = (unsigned char)F(aero, 0, 255), g.mirror = (unsigned char)F(mirror, 0, 255);
  g.wheel = (unsigned char)F(wheel, 0, 255), g.neon = (unsigned char)F(neon, 0, 255);
  g.power = (unsigned char)F(power, 0, 255), g.handling = (unsigned char)F(handling, 0, 255), g.dress = (unsigned char)F(dress, 0, 255);
  g.wins = (int)F(wins, 0, 1000000000), g.odo = (int)F(odo, 0, 1000000000);
  g.cool_wild = (unsigned char)F(cool_wild, 0, 255), g.smooth_rough = (unsigned char)F(smooth_rough, 0, 255);
  g.run_len = (unsigned)F(run_len, 0, 0x7fffffff), g.run_sum = (unsigned)F(run_sum, 0, 0xffffffffLL);
  g.when = F(when, 0, 0x7fffffffffffLL);
#undef F
  { /* (the server's makers are the arcade's: this build's, or the Z33 standing in for a maker it leaves out, the versus's way) */
    int mk, car;
    if (!cardb_from_wire(g.maker, g.car, &mk, &car)) return -1; /* (a car this build has not) */
    if (mk != g.maker - CARDB_MAKER0) g.color = 0, g.aero = g.wing = g.vinyl = g.bonnet = g.mirror = g.wheel = g.neon = 0, g.dress = 0;
    g.maker = (signed char)mk, g.car = (signed char)car;
    const cardb_car *c = &CARDB_CARS[mk][car]; /* (the parts as rec_read keeps a ghosts.bin's) */
    if (g.color >= c->ncolors) g.color = 0;
    if (g.ccolor > c->ncustom) g.ccolor = 0;
    if (g.vinyl >= 100) g.vinyl = 0;
    if (g.bonnet > 3) g.bonnet = 0;
    if (g.wing > 4) g.wing = 0;
    if (g.aero > 3) g.aero = 0;
    if (g.mirror > 1) g.mirror = 0;
    if (g.neon > 12) g.neon = 0;
    if (g.power > 24) g.power = 24;
    if (g.handling > 24) g.handling = 24;
    if (g.dress > 63) g.dress = 63;
  }
  /* the start ramp and route as a ghosts.bin's (rec_read): a ramp of another area, or a route past the ramp's, would start the ghost where the
   * course has no such place (anyone can post a ghost) */
  if (g.ramp >= GHOSTDB_RAMPS || GHOSTDB_RAMP[g.ramp].area != g.area || g.route >= GHOSTDB_RAMP[g.ramp].routes) return -1;
  for (int k = 0; k < 5; ++k) g.name[k] = -1;
  const int nn = j_ints(a, b, "name", nm, 5);
  for (int k = 0; k < nn; ++k) g.name[k] = (short)(nm[k] >= 0 && nm[k] < NAMEDB_N ? nm[k] : -1);
  int k = find_ghost(g.id, g.area);
  if (k < 0) {
    if (!add_ghost()) return -1;
    k = S.n - 1;
  }
  S.g[k] = g, S.at[k] = ci, S.zlen[k] = 0;
  return k;
}
/* a row given: the server's, with what goes with it in the list (the metres, when, the crown's defences) */
static void o_give(ghost_query *q, const char *a, const char *b) {
  const int k = o_row(a, b);
  if (k < 0) return;
  ghost *r = give(q, k);
  if (!r) return;
  long long v;
  if (j_int(a, b, "metres", &v)) r->metres = (int)v;
  if (j_int(a, b, "when", &v)) r->when = v;
  if (j_int(a, b, "defences", &v)) r->defences = (int)v;
}

static void o_get(ghost_query *q, const char *path) {
  char url[400];
  snprintf(url, sizeof url, "%s%s", O.url, path);
  char auth[80];
  snprintf(auth, sizeof auth, "Card %s", O.tok);
  http_start_auth(GHOST_SLOT, url, auth, NULL, NULL, 0);
  q->state = GHOST_WAIT;
  O.q = q;
}
static void o_post(ghost_query *q, const char *path, const char *ctype, const void *body, size_t len) {
  char url[400], auth[80];
  snprintf(url, sizeof url, "%s%s", O.url, path);
  snprintf(auth, sizeof auth, "Card %s", O.tok);
  http_start_auth(GHOST_SLOT, url, auth, ctype, body, len);
  q->state = GHOST_WAIT;
  O.q = q;
}

/* the ghost's JSON (the server's ghost fields), for a race */
static int o_ghost_json(char *out, size_t n, const ghost *g) {
  return snprintf(out, n,
                  "\"area\":%d,\"name\":[%d,%d,%d,%d,%d],\"ramp\":%d,\"route\":%d,\"title\":%d,\"cls\":%d,\"maker\":%d,\"car\":%d,\"color\":%d,\"ccolor\":%d,"
                  "\"vinyl\":%d,\"bonnet\":%d,\"wing\":%d,\"aero\":%d,\"mirror\":%d,\"wheel\":%d,\"neon\":%d,\"power\":%d,\"handling\":%d,\"dress\":%d,"
                  "\"wins\":%d,\"odo\":%d,\"cool_wild\":%d,\"smooth_rough\":%d",
                  g->area, g->name[0], g->name[1], g->name[2], g->name[3], g->name[4], g->ramp, g->route, g->title, g->cls < 0 ? 0 : g->cls, g->maker + CARDB_MAKER0, g->car, g->color,
                  g->ccolor, g->vinyl, g->bonnet, g->wing, g->aero, g->mirror, g->wheel, g->neon, g->power, g->handling, g->dress, g->wins < 0 ? 0 : g->wins,
                  g->odo < 0 ? 0 : g->odo, g->cool_wild, g->smooth_rough);
}

/* the race to the server: the run, who it was against, how it went; the answer says what the server made of it (o_answer) */
static void o_race(ghost_query *q) {
  const ghost_race *r = q->race;
  const ghost *who = &q->who;
  uLongf zlen = r->run && r->run_len ? compressBound((uLong)r->run_len) : 0;
  char js[1400], opp[120];
  const char *hex = o_hex_of(who);
  if (hex) snprintf(opp, sizeof opp, "\"opp\":\"%s\"", hex);
  else snprintf(opp, sizeof opp, "\"starter\":[%u,%u]", who->id[0], who->id[1]);
  int n = snprintf(js, sizeof js, "{\"won\":%d,\"metres\":%d,\"ms\":%d,\"rematch\":%d,\"crown\":%d,%s,\"run_len\":%u,\"run_sum\":%u,", r->won, r->metres, r->ms,
                   r->rematch, crown_holder(who->area) >= 0 && same(S.g[crown_holder(who->area)].id, who->id), opp, (unsigned)(r->run ? r->run_len : 0),
                   r->run ? (unsigned)crc32(0, r->run, (uInt)r->run_len) : 0u);
  n += o_ghost_json(js + n, sizeof js - (size_t)n, &r->me);
  n += snprintf(js + n, sizeof js - (size_t)n, "}");
  free(O.body);
  O.body = malloc((size_t)n + 1 + zlen);
  if (!O.body) { q->state = GHOST_FAILED; return; }
  memcpy(O.body, js, (size_t)n);
  O.body[n] = 0;
  if (zlen && compress2(O.body + n + 1, &zlen, r->run, (uLong)r->run_len, 6) != Z_OK) zlen = 0;
  O.body_len = (size_t)n + 1 + zlen;
  o_post(q, "/api/race", "application/octet-stream", O.body, O.body_len);
}

/* a question, online: 1 asked of the server (or answered here: a starter's run), 0 not one of the server's */
static int o_ask(ghost_query *q) {
  char p[200];
  switch (q->kind) {
  case GHOST_Q_LEVEL: snprintf(p, sizeof p, "/api/ghosts?area=%d&level=%d", q->area, q->level); o_get(q, p); return 1;
  case GHOST_Q_TOP: o_get(q, "/api/top"); return 1;
  case GHOST_Q_HISTORY: o_get(q, "/api/history"); return 1;
  case GHOST_Q_REMATCH: o_get(q, "/api/rematch"); return 1;
  case GHOST_Q_CHALLENGE: o_get(q, "/api/challenge"); return 1;
  case GHOST_Q_SEARCHED: o_get(q, "/api/searched"); return 1;
  case GHOST_Q_MET: o_get(q, "/api/met"); return 1;
  case GHOST_Q_NAME:
    snprintf(p, sizeof p, "/api/name?name=%d,%d,%d,%d,%d", q->name[0], q->name[1], q->name[2], q->name[3], q->name[4]);
    o_get(q, p);
    return 1;
  case GHOST_Q_PLAYER: {
    int k = -1;
    for (int a = 0; a < GHOST_AREAS && k < 0; ++a) k = find_ghost(q->id, a);
    const char *hex = k >= 0 ? o_hex_of(&S.g[k]) : NULL;
    if (!hex) return 0; /* (a starter: this machine's) */
    snprintf(p, sizeof p, "/api/player?card=%s&found=%d", hex, q->level != 0);
    o_get(q, p);
    return 1;
  }
  case GHOST_Q_RUN: {
    const char *hex = o_hex_of(&q->who);
    if (!hex) return 0; /* (a starter's, on this machine) */
    snprintf(p, sizeof p, "/api/run?card=%s&area=%d", hex, q->who.area);
    o_get(q, p);
    return 1;
  }
  case GHOST_Q_SUBMIT:
    if (q->race->retired || q->race->tutorial) return 0; /* (nothing to tell the server) */
    o_race(q);
    return 1;
  }
  return 0;
}

/* the server answered q: 1 good */
static int o_answer(ghost_query *q, int status, const char *body, size_t len) {
  const char *at = NULL, *a, *b;
  if (status != 200) {
    char why[64] = "";
    j_str(body + (len && body[0] == '{'), body + len, "error", why, sizeof why);
    fprintf(stderr, "ghosts: the server said %d to question %d%s%s\n", status, q->kind, why[0] ? ": " : "", why);
    return 0;
  }
  switch (q->kind) {
  case GHOST_Q_LEVEL: { /* the players' ghosts and the starters' of the level, shuffled; the built-in ghosts make up the ten */
    int pick[64], np = 0;
    if (review_k(q->area) >= 0) give(q, review_k(q->area)); /* (a run under review: first) */
    while (j_next(body, "ghosts", &at, &a, &b) && np < 32) {
      const int k = o_row(a, b);
      if (k >= 0) pick[np++] = k;
    }
    for (int i = 0; i < S.n && np < 64; ++i) {
      const ghost *g = &S.g[i];
      if (g->source == GHOST_STARTER && g->area == q->area && ghost_level(g->power + g->handling) == q->level) pick[np++] = i;
    }
    const int first = getenv("MT3DX_GHOST_ONLINE_FIRST") != NULL; /* test: the players' ghosts first, as the server gave them */
    for (int i = 0; i < np && q->n < GHOST_ROWS; ++i) {
      int j = first ? i : i + (int)(rnd() % (unsigned)(np - i)), t = pick[i];
      pick[i] = pick[j], pick[j] = t;
      give(q, pick[i]);
    }
    for (int i = 0; i < S.n && q->n < GHOST_ROWS; ++i) {
      const ghost *g = &S.g[i];
      if (g->source == GHOST_BUILTIN && g->area == q->area && ghost_level(g->power + g->handling) == q->level) give(q, i);
    }
    return 1;
  }
  case GHOST_Q_TOP: {
    int area = 0;
    memset(O.top, 0, sizeof O.top);
    while (area < GHOST_AREAS && j_next(body, "crowns", &at, &a, &b)) {
      if (a != b) {
        char hex[65];
        long long v;
        if (o_row(a, b) >= 0 && j_str(a, b, "card", hex, sizeof hex)) {
          O.top[area].set = 1;
          snprintf(O.top[area].card, sizeof O.top[area].card, "%s", hex);
          O.top[area].when = j_int(a, b, "since", &v) ? v : 0;
          O.top[area].defences = j_int(a, b, "defences", &v) ? (int)v : 0;
          O.top[area].decay_h = j_int(a, b, "hours", &v) && v >= 0 && v < 1000000 ? 1 + (int)v : 0;
        }
      }
      ++area;
    }
    O.top_known = 1;
    for (int k = 0; k < GHOST_AREAS; ++k) {
      const int h = crown_holder(k);
      if (h < 0) return 0;
      ghost *r = give(q, h);
      r->when = O.top[k].set ? O.top[k].when : 0, r->defences = O.top[k].set ? O.top[k].defences : 0, r->decay_h = O.top[k].set ? O.top[k].decay_h : 0;
    }
    return 1;
  }
  case GHOST_Q_RUN: {
    free(S.run), S.run = NULL, S.run_len = 0;
    uLongf n = q->who.run_len;
    S.run = n && n < (32u << 20) ? malloc(n) : NULL;
    if (!S.run || uncompress(S.run, &n, (const Bytef *)body, (uLong)len) != Z_OK || n != q->who.run_len ||
        (q->who.run_sum && q->who.run_sum != (unsigned)crc32(0, S.run, (uInt)n))) {
      fprintf(stderr, "ghosts: the server's run was not whole: the game drives the ghost\n");
      free(S.run), S.run = NULL;
      return 1; /* (no run: the race goes on with the game driving it) */
    }
    S.run_len = n;
    q->run = S.run, q->run_len = S.run_len;
    return 1;
  }
  case GHOST_Q_SUBMIT: {
    long long crown = 0, rem = 0;
    const char *in = body + (len && body[0] == '{'); /* (the object's own fields) */
    j_int(in, body + len, "crown", &crown);
    j_int(in, body + len, "rematch_done", &rem);
    const served sv = { 1, (int)crown, (int)rem };
    if (crown) { /* (the crowns as they are now: this card's) */
      O.top[q->who.area].set = 1;
      snprintf(O.top[q->who.area].card, sizeof O.top[q->who.area].card, "%s", O.me);
      O.top[q->who.area].when = (long long)time(NULL), O.top[q->who.area].defences = 0, O.top[q->who.area].decay_h = 0;
    }
    q_submit_as(q, &sv);
    /* the crown went to another card while this race ran: who has it now (the first win in takes it; this one may race them for it) */
    const char *t = j_key(in, body + len, "taken");
    if (t && *t == '{' && q->state != GHOST_FAILED) {
      int depth = 0;
      const char *e = t;
      for (; e < body + len; ++e) {
        if (*e == '{' || *e == '[') ++depth;
        if ((*e == '}' || *e == ']') && --depth == 0) break;
      }
      const int k = e < body + len ? o_row(t + 1, e) : -1;
      char hex[65];
      if (k >= 0 && j_str(t + 1, e, "card", hex, sizeof hex)) {
        long long v;
        const int a = S.g[k].area;
        O.top[a].set = 1;
        snprintf(O.top[a].card, sizeof O.top[a].card, "%s", hex);
        O.top[a].when = j_int(t + 1, e, "since", &v) ? v : 0;
        O.top[a].defences = j_int(t + 1, e, "defences", &v) ? (int)v : 0;
        O.top[a].decay_h = j_int(t + 1, e, "hours", &v) && v >= 0 && v < 1000000 ? 1 + (int)v : 0;
        q->reward.taken = 1;
        q->reward.holder = S.g[k];
        q->reward.holder.crown = 1;
        q->reward.holder.when = O.top[a].when, q->reward.holder.defences = O.top[a].defences, q->reward.holder.decay_h = O.top[a].decay_h;
        fprintf(stderr, "ghosts: the crown was taken by another card during the race\n");
      }
    }
    return q->state != GHOST_FAILED;
  }
  default: /* (the lists: rows with their metres and when) */
    while (j_next(body, "ghosts", &at, &a, &b)) o_give(q, a, b);
    if (q->kind == GHOST_Q_CHALLENGE && q->n) {
      card *c = my_card();
      if (c) c->since = 0, cards_save();
    }
    return 1;
  }
}

/* ---- a run to look at (MT3DX_GHOST_REVIEW=<file>, as a server's admin page gives it: the ghost as JSON, a 0 byte, the run, zlib): first in its
 * area's level list, to race it ---- */
static struct { int tried, k; unsigned char *z; size_t zlen; } R = { 0, -1, NULL, 0 };
static void review_load(void) {
  if (R.tried) return;
  R.tried = 1;
  const char *path = getenv("MT3DX_GHOST_REVIEW");
  if (!path) return;
  FILE *f = fopen(path, "rb");
  unsigned char *b = NULL;
  long n = 0;
  if (f && fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && n < (8 << 20) && fseek(f, 0, SEEK_SET) == 0 && (b = malloc((size_t)n + 1)) && fread(b, 1, (size_t)n, f) == (size_t)n) {
    b[n] = 0;
    unsigned char *cut = memchr(b, 0, (size_t)n);
    int k = cut ? o_row((const char *)b + (b[0] == '{'), (const char *)cut) : -1;
    if (k >= 0) {
      S.g[k].source = GHOST_REVIEW, S.g[k].id[0] = 2, S.g[k].id[1] = 1, S.at[k] = 0;
      R.k = k, R.zlen = (size_t)(b + n - (cut + 1));
      R.z = malloc(R.zlen ? R.zlen : 1);
      if (R.z) memcpy(R.z, cut + 1, R.zlen);
      fprintf(stderr, "ghosts: a run under review in area %d (%u bytes): first in its level list\n", S.g[k].area, S.g[k].run_len);
    } else
      fprintf(stderr, "ghosts: %s is not a ghost from a server's admin page\n", path);
  } else
    fprintf(stderr, "ghosts: %s could not be read\n", path);
  free(b);
  if (f) fclose(f);
}
static int review_k(int area) {
  review_load();
  for (int i = 0; i < S.n; ++i)
    if (S.g[i].source == GHOST_REVIEW && S.g[i].area == area) return i;
  return -1;
}
static int review_run(const ghost *g) {
  uLongf n = g->run_len;
  S.run = R.z && n && n < (32u << 20) ? malloc(n) : NULL;
  if (!S.run || uncompress(S.run, &n, R.z, (uLong)R.zlen) != Z_OK || n != g->run_len || (g->run_sum && g->run_sum != (unsigned)crc32(0, S.run, (uInt)n))) {
    fprintf(stderr, "ghosts: the run under review is not whole: the game drives the ghost\n");
    free(S.run), S.run = NULL;
    return 0;
  }
  S.run_len = n;
  tail_add(g);
  return 1;
}

void ghost_ask(ghost_query *q) {
  const card *c = S.me >= 0 ? &S.c[S.me] : NULL;
  q->state = GHOST_OK;
  q->n = 0;
  q->run = NULL, q->run_len = 0;
  if (O.q == q) http_drop(GHOST_SLOT), O.q = NULL; /* (a new question: the one under way forgotten) */
  if (O.on && o_ask(q)) return;
  switch (q->kind) {
  case GHOST_Q_LEVEL: q_level(q); break;
  case GHOST_Q_TOP: q_top(q); break;
  case GHOST_Q_HISTORY: if (c) q_list(q, c->hist, c->n_hist, 0); break;
  case GHOST_Q_REMATCH: if (c) q_list(q, c->rem, c->n_rem, 0); break;
  case GHOST_Q_NAME: q_name(q); break;
  case GHOST_Q_SEARCHED: if (c) q_list(q, c->found, c->n_found, 1); break;
  case GHOST_Q_PLAYER: q_player(q); break;
  case GHOST_Q_MET: {
    int k = find_card(q->id);
    if (k >= 0) q_list(q, S.c[k].met, S.c[k].n_met, 1);
    break;
  }
  case GHOST_Q_CHALLENGE: q_challenge(q); break;
  case GHOST_Q_RUN: q_run(q); break;
  case GHOST_Q_SUBMIT: q_submit(q); break;
  default: q->state = GHOST_FAILED;
  }
}

int ghost_poll(ghost_query *q) {
  if (q->state == GHOST_WAIT && O.q == q) {
    int status = 0;
    const char *body = NULL;
    size_t len = 0;
    const int r = http_poll(GHOST_SLOT, &status, &body, &len);
    if (r == 0) return GHOST_WAIT;
    O.q = NULL;
    q->state = GHOST_OK;
    if (r != 1 || !o_answer(q, status, body, len)) {
      if (r != 1) fprintf(stderr, "ghosts: the server did not answer question %d\n", q->kind);
      if (q->kind == GHOST_Q_SUBMIT) { /* (the race does not count online: this card's own coins and gauge as ever, no crown) */
        const served sv = { 1, 0, 0 };
        q->n = 0;
        q_submit_as(q, &sv);
        q->reward.crown = 0, q->reward.unsent = 1;
        fprintf(stderr, "ghosts: the race was not sent: it does not count online\n");
      } else
        q->state = GHOST_FAILED;
    }
    http_drop(GHOST_SLOT);
  }
  return q->state;
}

void ghost_card_stats(const unsigned id[2], ghost_stats *out) {
  memset(out, 0, sizeof *out);
  int k = find_card(id);
  if (k < 0) return;
  const card *c = &S.c[k];
  out->coins = c->coins, out->gauge = c->gauge, out->plays = c->plays, out->wins = c->wins, out->tutorial = c->tutorial;
  out->met_plays = c->met_plays, out->met_wins = c->met_wins;
  for (int a = 0; a < GHOST_AREAS; ++a)
    if (find_ghost(id, a) >= 0) out->ghosts |= 1u << a;
  out->crowns = (unsigned)crowns_of(id);
}

int ghost_own(const unsigned id[2], int area, ghost *out) {
  int k = find_ghost(id, area);
  if (k < 0) return 0;
  *out = S.g[k];
  out->crown = crown_holder(area) == k;
  return 1;
}

void ghost_set_tutorial(int done) {
  card *c = my_card();
  if (c && c->tutorial != done) c->tutorial = done, cards_save();
}

void ghost_set_challenges(int on) { S.challenges = on; }

static void forget(int k) {
  unsigned id[2] = { S.c[k].id[0], S.c[k].id[1] };
  for (int a = 0; a < GHOST_AREAS; ++a) {
    char path[1200];
    int g = find_ghost(id, a);
    if (same(S.crown[a].id, id)) memset(&S.crown[a], 0, sizeof S.crown[a]); /* (back to the arcade's) */
    if (g < 0) continue;
    own_path(path, sizeof path, id, a);
    remove(path);
    drop_ghost(g);
  }
  memmove(&S.c[k], &S.c[k + 1], (size_t)(S.nc - k - 1) * sizeof S.c[0]);
  S.nc--;
  S.me = S.me == k ? -1 : S.me > k ? S.me - 1 : S.me;
}

void ghost_forget_card(const unsigned id[2]) {
  int k = find_card(id);
  if (k < 0) return;
  forget(k);
  cards_save();
}

void ghost_forget_save(int save_slot) {
  int any = 0;
  for (int k = S.nc; k-- > 0;)
    if (S.c[k].slot == save_slot) forget(k), any = 1;
  if (any) cards_save();
}

/* ---- the card check's crowns (cardpages.h cp_ghost): which areas' crowns the card holds on the server, asked only as that page opens ---- */
#define CROWNS_SLOT 13 /* (http.h's: the server list 0-7, ghosts 9, rankings 10, lobbies 11, punching 12) */
static struct { int state; char me[65]; unsigned crowns; } CQ; /* state 0 none, 1 asked, 2 answered, 3 failed */

void ghost_crowns_ask(const char *url, const char *token) {
  http_drop(CROWNS_SLOT);
  CQ.state = 0, CQ.crowns = 0;
  if (!url || !*url || !token || !*token) return;
  unsigned char h[32];
  sha256(token, strlen(token), h);
  cardkey_hex(h, 32, CQ.me);
  char u[400], auth[80];
  snprintf(u, sizeof u, "%s/api/top", url);
  snprintf(auth, sizeof auth, "Card %s", token);
  if (http_start_auth(CROWNS_SLOT, u, auth, NULL, NULL, 0) == 0) CQ.state = 1;
  else CQ.state = 3;
  fprintf(stderr, "ghosts: asking the server which crowns the card holds%s\n", CQ.state == 1 ? "" : ": no client");
}

int ghost_crowns_poll(unsigned *crowns) {
  if (CQ.state == 1) {
    int status = 0;
    const char *body = NULL;
    size_t len = 0;
    const int r = http_poll(CROWNS_SLOT, &status, &body, &len);
    if (r == 0) return 0;
    CQ.state = 3;
    if (r == 1 && status == 200 && body) {
      char *z = malloc(len + 1); /* (the JSON helpers want a string) */
      if (z) {
        memcpy(z, body, len), z[len] = 0;
        const char *at = NULL, *a, *b;
        int area = 0;
        CQ.crowns = 0;
        while (area < GHOST_AREAS && j_next(z, "crowns", &at, &a, &b)) {
          char hex[65];
          if (a != b && j_str(a, b, "card", hex, sizeof hex) && !strcmp(hex, CQ.me)) CQ.crowns |= 1u << area;
          ++area;
        }
        free(z);
        CQ.state = 2;
        fprintf(stderr, "ghosts: the card holds the server's crowns 0x%02x\n", CQ.crowns);
      }
    } else fprintf(stderr, "ghosts: the server's crowns could not be read (%d, HTTP %d)\n", r, status);
    http_drop(CROWNS_SLOT);
  }
  if (CQ.state == 2 && crowns) *crowns = CQ.crowns;
  return CQ.state == 2 ? 1 : CQ.state == 3 ? -1 : CQ.state == 1 ? 0 : -2;
}
