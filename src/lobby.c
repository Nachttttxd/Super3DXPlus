/* The server browser: see lobby.h. */
#include "lobby.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "http.h"

#define SLOT 11
#define REFRESH_S 30 /* (a hosted game's listing refreshed this often, till the server says its own pace: its answer's "refresh") */

enum { IDLE, HELLO, HOST, UNHOST, LIST, JOIN };
static struct {
  char url[100], auth[80];
  int phase, hello_done;
  char hello[128];
  /* the hosted game: wanted listed, as last sent */
  int host_on, host_due, listed;
  char name[25], code[24];
  int players, max, locked, build;
  time_t sent;
  int unhost_due, list_due, list_build, join_due;
  char join_id[17];
  int refresh, pace_list, pace_press; /* the server's pace: the listing's refresh (0: REFRESH_S); the browser's own refresh and REFRESH gap (-1: not said) */
} L = { .pace_list = -1, .pace_press = -1 };

void lobby_server(const char *url, const char *token, const short name[5], int maker, int car) {
  const char *u = url && url[0] ? url : "";
  snprintf(L.hello, sizeof L.hello, "{\"name\":[%d,%d,%d,%d,%d],\"maker\":%d,\"car\":%d}", name[0], name[1], name[2], name[3], name[4], maker, car);
  if (!strcmp(u, L.url) && (!token || !strcmp(L.auth + 5, token))) return;
  http_drop(SLOT);
  L.phase = IDLE, L.hello_done = 0, L.listed = 0;
  snprintf(L.url, sizeof L.url, "%s", u);
  snprintf(L.auth, sizeof L.auth, "Card %s", token ? token : "");
}

void lobby_host(const char *name, const char *code, int players, int max, int locked, int build) {
  if (!L.url[0]) return;
  const int changed = !L.host_on || strcmp(name, L.name) || strcmp(code, L.code) || players != L.players || max != L.max || locked != L.locked || build != L.build;
  L.host_on = 1, L.unhost_due = 0;
  if (changed || time(NULL) - L.sent >= (L.refresh >= 20 && L.refresh <= 80 ? L.refresh : REFRESH_S)) {
    if (changed) snprintf(L.name, sizeof L.name, "%s", name), snprintf(L.code, sizeof L.code, "%s", code), L.players = players, L.max = max, L.locked = locked, L.build = build;
    L.host_due = 1;
  }
}

void lobby_unhost(void) {
  if (L.host_on) L.host_on = 0, L.host_due = 0, L.unhost_due = L.listed;
}

void lobby_refresh(int build) { L.list_due = 1, L.list_build = build; }

void lobby_pace(int *list_s, int *refresh_s) {
  if (list_s) *list_s = L.pace_list;
  if (refresh_s) *refresh_s = L.pace_press;
}

void lobby_join(const char *id) {
  snprintf(L.join_id, sizeof L.join_id, "%s", id);
  L.join_due = 1;
}

static void post(int phase, const char *path, const char *body) {
  char url[160];
  snprintf(url, sizeof url, "%s%s", L.url, path);
  L.phase = phase;
  if (http_start_auth(SLOT, url, L.auth, "application/json", body, strlen(body))) L.phase = IDLE;
}
static void get(int phase, const char *path, int auth) {
  char url[160];
  snprintf(url, sizeof url, "%s%s", L.url, path);
  L.phase = phase;
  if (http_start_auth(SLOT, url, auth ? L.auth : NULL, NULL, NULL, 0)) L.phase = IDLE;
}

/* a JSON string value after "key": in [p, e), plain characters only */
static int j_str(const char *p, const char *e, const char *key, char *out, size_t n) {
  char k[24];
  snprintf(k, sizeof k, "\"%s\":\"", key);
  const size_t kl = strlen(k);
  for (const char *q = p; q + kl < e; ++q)
    if (!memcmp(q, k, kl)) {
      q += kl;
      size_t i = 0;
      for (; q < e && *q != '"' && i + 1 < n; ++q)
        if (*q >= 0x20 && *q < 0x7f && *q != '\\') out[i++] = *q;
      out[i] = 0;
      return 1;
    }
  return 0;
}
static int j_num(const char *p, const char *e, const char *key, int *out) {
  char k[24];
  snprintf(k, sizeof k, "\"%s\":", key);
  const size_t kl = strlen(k);
  for (const char *q = p; q + kl < e; ++q)
    if (!memcmp(q, k, kl)) {
      if (!strncmp(q + kl, "null", 4)) return 0;
      if (!strncmp(q + kl, "true", 4)) *out = 1;
      else if (!strncmp(q + kl, "false", 5)) *out = 0;
      else *out = (int)strtol(q + kl, NULL, 10);
      return 1;
    }
  return 0;
}

static void say_failed(char why[48], int r, int st, const char *body) {
  char err[40] = "";
  if (r == 1 && body) j_str(body, body + strlen(body), "error", err, sizeof err);
  if (r != 1) snprintf(why, 48, http_last_why() ? "CANNOT REACH THE SERVER: %s" : "THE SERVER CANNOT BE REACHED", http_why_text(http_last_why())); /* (issue 147) */
  else if (st == 404) snprintf(why, 48, "THAT GAME HAS CLOSED");
  else if (st == 409) snprintf(why, 48, "THAT GAME IS FULL");
  else if (st == 426) snprintf(why, 48, "UPDATE THE GAME TO USE THE SERVER BROWSER");
  else if (st == 503 && !strcmp(err, "off")) snprintf(why, 48, "ONLINE VERSUS IS OFF ON THIS SERVER FOR NOW");
  else snprintf(why, 48, "THE SERVER SAID NO (%d%s%s)", st, err[0] ? ": " : "", err);
  for (char *c = why; *c; ++c)
    if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
}

int lobby_poll(lobby_row *rows, int *n, char code[24], char why[48]) {
  if (!L.url[0]) return LOBBY_NONE;
  if (L.phase == IDLE) {
    char body[256];
    if (L.unhost_due) L.unhost_due = 0, L.listed = 0, post(UNHOST, "/api/lobby/close", "{}");
    else if ((L.host_due || L.join_due) && !L.hello_done) {
      /* (the server knows a card once it has said hello: the ghost battle's and time attack's do, a new card may not have) */
      post(HELLO, "/api/hello", L.hello);
    } else if (L.host_due && L.host_on) {
      L.host_due = 0, L.sent = time(NULL);
      snprintf(body, sizeof body, "{\"name\":\"%s\",\"code\":\"%s\",\"players\":%d,\"max\":%d,\"locked\":%s,\"build\":%d}", L.name, L.code, L.players, L.max,
               L.locked ? "true" : "false", L.build);
      post(HOST, "/api/lobby", body);
    } else if (L.join_due) {
      L.join_due = 0;
      snprintf(body, sizeof body, "/api/lobby/join?id=%s", L.join_id);
      get(JOIN, body, 1);
    } else if (L.list_due) {
      L.list_due = 0;
      snprintf(body, sizeof body, "/api/lobbies?build=%d", L.list_build);
      get(LIST, body, 0);
    }
    return LOBBY_NONE;
  }
  int st = 0;
  const char *body = NULL;
  size_t len = 0;
  const int r = http_poll(SLOT, &st, &body, &len);
  if (r == 0) return LOBBY_NONE;
  const int phase = L.phase;
  L.phase = IDLE;
  const int ok = r == 1 && st == 200 && body;
  if (phase == HELLO) {
    L.hello_done = ok;
    if (!ok) { /* (no hello: what waited on it fails; the listing tried again at its next refresh) */
      L.join_due = 0, L.host_due = 0, L.sent = time(NULL);
      say_failed(why, r, st, body);
      fprintf(stderr, "lobby: hello failed (%d)\n", r == 1 ? st : 0);
      return LOBBY_FAILED;
    }
    return LOBBY_NONE;
  }
  if (phase == HOST) {
    if (ok && !L.listed) fprintf(stderr, "lobby: listed in the server browser\n");
    else if (!ok) fprintf(stderr, "lobby: listing failed (%d)\n", r == 1 ? st : 0);
    L.listed = ok;
    int v;
    if (ok && j_num(body, body + len, "refresh", &v) && v != L.refresh) L.refresh = v, fprintf(stderr, "lobby: the listing refreshed every %d s (the server's pace)\n", v);
    return LOBBY_NONE;
  }
  if (phase == UNHOST) {
    fprintf(stderr, "lobby: off the list\n");
    return LOBBY_NONE;
  }
  if (!ok) {
    say_failed(why, r, st, body);
    fprintf(stderr, "lobby: %s failed (%s)\n", phase == JOIN ? "join" : "the list", why);
    return LOBBY_FAILED;
  }
  if (phase == JOIN) return j_str(body, body + len, "code", code, 24) ? LOBBY_CODE : LOBBY_FAILED;
  /* the list */
  const char *e = body + len, *p = strstr(body, "\"lobbies\"");
  *n = 0;
  if (!p) { /* (not the server's list: a Wi-Fi sign-in page, a proxy's error page; said as such, not as an empty list) */
    snprintf(why, 48, "THE SERVER'S ANSWER WAS NOT A LIST");
    fprintf(stderr, "lobby: the list failed (the answer was not a list, %u bytes)\n", (unsigned)len);
    return LOBBY_FAILED;
  }
  while (p && *n < LOBBY_MAX && (p = memchr(p, '{', (size_t)(e - p))) != NULL) {
    const char *end = memchr(p, '}', (size_t)(e - p));
    if (!end) break;
    lobby_row *o = &rows[*n];
    memset(o, 0, sizeof *o);
    if (j_str(p, end, "id", o->id, sizeof o->id) && j_str(p, end, "name", o->name, sizeof o->name) && j_num(p, end, "players", &o->players) &&
        j_num(p, end, "max", &o->max)) {
      j_num(p, end, "locked", &o->locked);
      o->ping = -1;
      j_num(p, end, "ping", &o->ping);
      ++*n;
    }
    p = end + 1;
  }
  int v;
  if (j_num(body, e, "list_s", &v)) L.pace_list = v;
  if (j_num(body, e, "refresh_s", &v)) L.pace_press = v;
  fprintf(stderr, "lobby: %d games listed\n", *n);
  return LOBBY_LIST;
}
