/* The save data as one file: see savedata.h.
 *
 * The file: "S3DXSAV1", a u32 count, then each file (u16 name length, its name relative to the save folder with '/', u32 length, u32 CRC-32,
 * u32 packed length, the bytes zlib-packed), then "END!". Little-endian. */
#include "savedata.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir_one(p) _mkdir(p)
#else
#define mkdir_one(p) mkdir(p, 0755)
#endif

#define MAGIC "S3DXSAV1"
#define FILES_MAX 4000
#define FILE_MAX (32L << 20)
#define TOTAL_MAX (128L << 20)
#define DEPTH_MAX 3

static void say(char *why, size_t n, const char *s) {
  if (why && n) snprintf(why, n, "%s", s);
}

/* the save's own files, by the name at the top of the folder: only these go out and come in. Android's save folder is its game data's too
 * (menu.bin and the rest beside garage1), so what is not listed here is left alone: not exported, not removed by an import, never written by
 * one. Out of the list: the exports, an import on its way, logs, this machine's own state (vk_pipelines.bin, gpu_lost, test.env ...) */
static int save_top(const char *top, size_t n) {
  static const char *const SAME[] = { "bindings", "ffb", "option", "ranking", "online", "slot", "timezone", "vs_server", "look.txt", "graphics",
                                      "controls.txt", "records", "ghosts", NULL };
  static const char *const STARTS[] = { "garage", "bindlayout", "records", NULL }; /* (garage1, garage1.bak, garage1.<time>.fewer; records1) */
  for (int i = 0; SAME[i]; ++i)
    if (strlen(SAME[i]) == n && !strncmp(top, SAME[i], n)) return 1;
  for (int i = 0; STARTS[i]; ++i) {
    const size_t k = strlen(STARTS[i]);
    if (n > k && !strncmp(top, STARTS[i], k)) return 1;
  }
  return 0;
}
static int left_out(const char *rel) {
  const char *slash = strchr(rel, '/');
  if (!save_top(rel, slash ? (size_t)(slash - rel) : strlen(rel))) return 1;
  const size_t n = strlen(rel);
  return n > 4 && !strcmp(rel + n - 4, ".tmp");
}

/* a name from an export kept to the save folder: letters, digits, . _ - and '/' between parts, no part "." or "..", not too deep */
static int name_ok(const char *s) {
  int depth = 0;
  const char *part = s;
  if (!*s || strlen(s) > 200) return 0;
  for (const char *c = s;; ++c) {
    if (*c == '/' || !*c) {
      const size_t pl = (size_t)(c - part);
      if (!pl || (pl == 1 && part[0] == '.') || (pl == 2 && part[0] == '.' && part[1] == '.')) return 0;
      if (++depth > DEPTH_MAX) return 0;
      if (!*c) break;
      part = c + 1;
      continue;
    }
    if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-')) return 0;
  }
  return !left_out(s);
}

static void put32(FILE *f, unsigned long v) {
  unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
  fwrite(b, 1, 4, f);
}
static int get32(FILE *f, unsigned long *v) {
  unsigned char b[4];
  if (fread(b, 1, 4, f) != 4) return 0;
  *v = b[0] | (unsigned long)b[1] << 8 | (unsigned long)b[2] << 16 | (unsigned long)b[3] << 24;
  return 1;
}

static unsigned char *read_all(const char *path, long *len) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char *b = n >= 0 && n <= FILE_MAX ? malloc((size_t)n + 1) : NULL;
  if (b && fread(b, 1, (size_t)n, f) != (size_t)n) free(b), b = NULL;
  fclose(f);
  if (b) *len = n;
  return b;
}

static void mkdirs(const char *path) { /* every folder of path (a file's: up to its last '/') */
  char p[1400];
  snprintf(p, sizeof p, "%s", path);
  for (char *c = p + 1; *c; ++c)
    if (*c == '/' || *c == '\\') {
      const char k = *c;
      *c = 0;
      mkdir_one(p);
      *c = k;
    }
}

/* ---- the save folder's files, walked ---- */
typedef struct {
  char (*rel)[204];
  int n;
} walk;
static void walk_dir(const char *root, const char *sub, int depth, walk *w) {
  char dir[1400];
  snprintf(dir, sizeof dir, "%s%s%s", root, sub[0] ? "/" : "", sub);
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && w->n < FILES_MAX) {
    if (e->d_name[0] == '.') continue;
    char rel[204], path[1400];
    if (snprintf(rel, sizeof rel, "%s%s%s", sub, sub[0] ? "/" : "", e->d_name) >= (int)sizeof rel) continue;
    if (left_out(rel)) continue;
    snprintf(path, sizeof path, "%s/%s", root, rel);
    struct stat st;
    if (stat(path, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      if (depth + 1 < DEPTH_MAX) walk_dir(root, rel, depth + 1, w);
    } else if (S_ISREG(st.st_mode) && name_ok(rel))
      snprintf(w->rel[w->n++], sizeof w->rel[0], "%s", rel);
  }
  closedir(d);
}

int savedata_export(const char *save_dir, const char *prefix, char *name, size_t name_n, char *why, size_t why_n) {
  walk w = { calloc(FILES_MAX, sizeof *w.rel), 0 };
  if (!w.rel) return say(why, why_n, "OUT OF MEMORY"), -1;
  walk_dir(save_dir, "", 0, &w);
  char dir[1100], path[1400], tmp[1400], nm[96];
  snprintf(dir, sizeof dir, "%s/exports", save_dir);
  mkdir_one(dir);
  const time_t t = time(NULL);
  struct tm tm = *localtime(&t);
  snprintf(nm, sizeof nm, "%s-%04d%02d%02d-%02d%02d%02d" SAVEDATA_EXT, prefix, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
  snprintf(path, sizeof path, "%s/%s", dir, nm);
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) {
    free(w.rel);
    return say(why, why_n, "THE EXPORTS FOLDER CANNOT BE WRITTEN"), -1;
  }
  fwrite(MAGIC, 1, 8, f);
  put32(f, (unsigned long)w.n);
  int ok = 1, files = 0;
  long total = 0;
  for (int i = 0; ok && i < w.n; ++i) {
    char src[1400];
    snprintf(src, sizeof src, "%s/%s", save_dir, w.rel[i]);
    long len = 0;
    unsigned char *b = read_all(src, &len);
    if (!b) { /* (gone since the walk, or too big: an empty file in its place keeps the count right) */
      b = malloc(1), len = 0;
      if (!b) { ok = 0; break; }
    }
    total += len;
    uLongf zl = compressBound((uLong)len);
    unsigned char *z = malloc(zl);
    ok = z && total <= TOTAL_MAX && compress2(z, &zl, b, (uLong)len, 6) == Z_OK;
    if (ok) {
      const size_t nl = strlen(w.rel[i]);
      const unsigned char l2[2] = { (unsigned char)nl, (unsigned char)(nl >> 8) };
      fwrite(l2, 1, 2, f);
      fwrite(w.rel[i], 1, nl, f);
      put32(f, (unsigned long)len);
      put32(f, crc32(0, b, (uInt)len));
      put32(f, (unsigned long)zl);
      fwrite(z, 1, zl, f);
      ++files;
    }
    free(z), free(b);
  }
  fwrite("END!", 1, 4, f);
  ok = ok && !ferror(f);
  ok = fclose(f) == 0 && ok;
  free(w.rel);
  remove(path);
  if (!ok || rename(tmp, path) != 0) {
    remove(tmp);
    return say(why, why_n, total > TOTAL_MAX ? "THE SAVE IS TOO BIG TO EXPORT" : "THE EXPORT COULD NOT BE WRITTEN"), -1;
  }
  char c[64];
  if (savedata_check(path, c, sizeof c) != files) {
    remove(path);
    return say(why, why_n, "THE EXPORT DID NOT READ BACK"), -1;
  }
  snprintf(name, name_n, "%s", nm);
  fprintf(stderr, "save data: exported %d files (%ld bytes) to exports/%s\n", files, total, nm);
  return 0;
}

/* an export read through: each file checked, and to `to` (a folder) when given; the count, or -1 */
static int read_export(const char *path, const char *to, char *why, size_t why_n, long *bytes) {
  FILE *f = fopen(path, "rb");
  if (!f) return say(why, why_n, "THE FILE CANNOT BE OPENED"), -1;
  char m[8];
  unsigned long n = 0;
  if (fread(m, 1, 8, f) != 8 || memcmp(m, MAGIC, 8) || !get32(f, &n) || n > FILES_MAX) {
    fclose(f);
    return say(why, why_n, "NOT A SUPER3DX+ SAVE FILE"), -1;
  }
  long total = 0;
  int ok = 1;
  for (unsigned long i = 0; ok && i < n; ++i) {
    unsigned char l2[2];
    char nm[204];
    unsigned long len = 0, crc = 0, zl = 0;
    ok = fread(l2, 1, 2, f) == 2;
    const size_t nl = ok ? (size_t)(l2[0] | l2[1] << 8) : 0;
    ok = ok && nl > 0 && nl < sizeof nm && fread(nm, 1, nl, f) == nl;
    if (ok) nm[nl] = 0;
    ok = ok && name_ok(nm) && get32(f, &len) && get32(f, &crc) && get32(f, &zl) && len <= (unsigned long)FILE_MAX && zl <= compressBound(FILE_MAX);
    total += ok ? (long)len : 0;
    ok = ok && total <= TOTAL_MAX;
    unsigned char *z = ok ? malloc(zl + 1) : NULL, *b = ok ? malloc(len + 1) : NULL;
    uLongf got = len;
    ok = ok && z && b && fread(z, 1, zl, f) == zl && uncompress(b, &got, z, zl) == Z_OK && got == len && crc32(0, b, (uInt)len) == crc;
    if (ok && to) {
      char out[1400];
      snprintf(out, sizeof out, "%s/%s", to, nm);
      mkdirs(out);
      FILE *o = fopen(out, "wb");
      ok = o && fwrite(b, 1, len, o) == len;
      if (o) ok = fclose(o) == 0 && ok;
    }
    free(z), free(b);
  }
  char end[4];
  ok = ok && fread(end, 1, 4, f) == 4 && !memcmp(end, "END!", 4);
  fclose(f);
  if (!ok) return say(why, why_n, to ? "THE FILE COULD NOT BE UNPACKED" : "THE FILE IS DAMAGED OR CUT SHORT"), -1;
  if (bytes) *bytes = total;
  return (int)n;
}

int savedata_check(const char *path, char *why, size_t why_n) { return read_export(path, NULL, why, why_n, NULL); }

static int by_when(const void *a, const void *b) {
  const savedata_file *x = a, *y = b;
  return x->when < y->when ? 1 : x->when > y->when ? -1 : strcmp(x->name, y->name);
}

int savedata_list(const char *save_dir, savedata_file out[SAVEDATA_LIST]) {
  char dir[1100];
  snprintf(dir, sizeof dir, "%s/exports", save_dir);
  DIR *d = opendir(dir);
  if (!d) return 0;
  savedata_file all[64];
  int n = 0;
  struct dirent *e;
  const size_t el = strlen(SAVEDATA_EXT);
  while ((e = readdir(d)) && n < 64) {
    const size_t nl = strlen(e->d_name);
    if (nl <= el || nl >= sizeof all[0].name || strcmp(e->d_name + nl - el, SAVEDATA_EXT)) continue;
    char path[1400];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
    snprintf(all[n].name, sizeof all[n].name, "%s", e->d_name);
    all[n].when = (long long)st.st_mtime, all[n].bytes = (long)st.st_size, all[n].files = -1;
    ++n;
  }
  closedir(d);
  qsort(all, (size_t)n, sizeof all[0], by_when);
  if (n > SAVEDATA_LIST) n = SAVEDATA_LIST;
  for (int i = 0; i < n; ++i) {
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", dir, all[i].name);
    long bytes = 0;
    all[i].files = read_export(path, NULL, NULL, 0, &bytes);
    if (all[i].files >= 0) all[i].bytes = bytes;
    out[i] = all[i];
  }
  return n;
}

int savedata_stage(const char *save_dir, const char *name, char *why, size_t why_n) {
  char path[1400], kept[96];
  if (strchr(name, '/') || strchr(name, '\\') || strstr(name, "..")) return say(why, why_n, "THAT FILE CANNOT BE USED"), -1;
  snprintf(path, sizeof path, "%s/exports/%s", save_dir, name);
  if (savedata_check(path, why, why_n) < 0) return -1;
  if (savedata_export(save_dir, "before-import", kept, sizeof kept, why, why_n) != 0) return -1; /* (the save as it is, kept first) */
  snprintf(path, sizeof path, "%s/import-pending", save_dir);
  FILE *f = fopen(path, "w");
  if (!f || fprintf(f, "%s\n", name) < 0 || fclose(f) != 0) return say(why, why_n, "THE SAVE FOLDER CANNOT BE WRITTEN"), -1;
  fprintf(stderr, "save data: %s to be imported at the next start (the save as it was: exports/%s)\n", name, kept);
  return 0;
}

static void remove_tree(const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char p[1400];
    struct stat st;
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    if (stat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
      if (depth < DEPTH_MAX + 1) remove_tree(p, depth + 1);
    } else
      remove(p);
  }
  closedir(d);
  rmdir(dir);
}

int savedata_apply_pending(const char *save_dir) {
  char pend[1100], name[128] = "", path[1400], tmp[1100], why[64] = "";
  snprintf(pend, sizeof pend, "%s/import-pending", save_dir);
  FILE *f = fopen(pend, "r");
  if (!f) return 0;
  if (!fgets(name, sizeof name, f)) name[0] = 0;
  fclose(f);
  name[strcspn(name, "\r\n")] = 0;
  remove(pend); /* (once only: a failure leaves the save as it is, not trying again every start) */
  if (!name[0] || strchr(name, '/') || strchr(name, '\\') || strstr(name, "..")) return -1;
  snprintf(path, sizeof path, "%s/exports/%s", save_dir, name);
  snprintf(tmp, sizeof tmp, "%s/import-tmp", save_dir);
  remove_tree(tmp, 0);
  mkdir_one(tmp);
  const int n = read_export(path, tmp, why, sizeof why, NULL);
  if (n < 0) {
    remove_tree(tmp, 0);
    fprintf(stderr, "save data: the import of %s failed (%s): the save is as it was\n", name, why);
    return -1;
  }
  /* the save's own files out (the exports, the logs and this machine's state stay), the export's in */
  walk w = { calloc(FILES_MAX, sizeof *w.rel), 0 }, in = { calloc(FILES_MAX, sizeof *in.rel), 0 };
  if (!w.rel || !in.rel) {
    free(w.rel), free(in.rel), remove_tree(tmp, 0);
    return -1;
  }
  walk_dir(save_dir, "", 0, &w);
  walk_dir(tmp, "", 0, &in);
  for (int i = 0; i < w.n; ++i) {
    snprintf(path, sizeof path, "%s/%s", save_dir, w.rel[i]);
    remove(path);
  }
  int bad = 0;
  for (int i = 0; i < in.n; ++i) {
    char from[1400];
    snprintf(from, sizeof from, "%s/%s", tmp, in.rel[i]);
    snprintf(path, sizeof path, "%s/%s", save_dir, in.rel[i]);
    mkdirs(path);
    if (rename(from, path) != 0) ++bad;
  }
  free(w.rel), free(in.rel);
  remove_tree(tmp, 0);
  fprintf(stderr, "save data: imported %s: %d files%s\n", name, n - bad, bad ? " (some could not be put in place: the save as it was is in exports/before-import-*)" : "");
  return bad ? -1 : 1;
}
