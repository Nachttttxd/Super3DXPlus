/* Getting through routers with the online server's help: see punch.h. */
#include "punch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "http.h"
#include "netsock.h"

#ifdef _WIN32
#define PUNCH_THREAD_FN DWORD WINAPI
#else
#include <pthread.h>
#define PUNCH_THREAD_FN void *
#endif

#define SLOT 12
#define HOST_REFRESH 30.0

enum { IDLE, HELLO, HOST, POLL, UNHOST, JOIN, RELAY };
static struct {
  char url[100], auth[80];
  char hello[128];
  int phase, hello_done;
  double now;
  /* the host */
  int host_on, host_due, unhost_due;
  char host_code[24], host_ip[16], host_lan[16];
  int host_port, host_lan_port;
  double host_sent, poll_at, poll_every;
  char joiner_ip[8][16];
  int joiner_port[8], joiners;
  /* a joiner */
  int join_due, relay_due;
  char join_code[24], join_ip[16];
  int join_port;
} P = { .poll_every = 2.0 };

void punch_server(const char *url, const char *token, const short name[5], int maker, int car) {
  const char *u = url && url[0] ? url : "";
  snprintf(P.hello, sizeof P.hello, "{\"name\":[%d,%d,%d,%d,%d],\"maker\":%d,\"car\":%d}", name[0], name[1], name[2], name[3], name[4], maker, car);
  if (!strcmp(u, P.url) && (!token || !strcmp(P.auth + 5, token))) return;
  http_drop(SLOT);
  P.phase = IDLE, P.hello_done = 0;
  snprintf(P.url, sizeof P.url, "%s", u);
  snprintf(P.auth, sizeof P.auth, "Card %s", token ? token : "");
}

/* ---- names looked up on a thread (getaddrinfo can take seconds) ---- */
#define NAMES 4
static struct {
  char name[64], ip[16];
  volatile int state; /* 0 none, 1 looking, 2 found, -1 not found */
} R[NAMES];

static PUNCH_THREAD_FN resolver(void *arg) {
  const int k = (int)(intptr_t)arg;
  struct addrinfo hint, *res = NULL;
  memset(&hint, 0, sizeof hint);
  hint.ai_family = AF_INET, hint.ai_socktype = SOCK_DGRAM;
  int ok = 0;
  if (getaddrinfo(R[k].name, NULL, &hint, &res) == 0 && res) {
    ok = inet_ntop(AF_INET, &((struct sockaddr_in *)res->ai_addr)->sin_addr, R[k].ip, sizeof R[k].ip) != NULL;
    freeaddrinfo(res);
  }
  R[k].state = ok ? 2 : -1;
  return 0;
}

int punch_resolve(const char *name, char ip[16]) {
  int k = 0;
  for (; k < NAMES && (R[k].state == 0 || strcmp(R[k].name, name)); ++k) {}
  if (k == NAMES) { /* (a new name: a free place, else the oldest failure's) */
    for (k = 0; k < NAMES && R[k].state != 0; ++k) {}
    if (k == NAMES)
      for (k = 0; k < NAMES && R[k].state != -1; ++k) {}
    if (k == NAMES || net_sock_init() != 0) return -1;
    snprintf(R[k].name, sizeof R[k].name, "%s", name);
    R[k].state = 1;
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, resolver, (void *)(intptr_t)k, 0, NULL);
    if (!t) R[k].state = -1;
    else CloseHandle(t);
#else
    pthread_t t;
    if (pthread_create(&t, NULL, resolver, (void *)(intptr_t)k) != 0) R[k].state = -1;
    else pthread_detach(t);
#endif
  }
  if (R[k].state == 2) {
    memcpy(ip, R[k].ip, 16);
    return 1;
  }
  if (R[k].state == -1) {
    R[k].state = 0; /* (asked again next time: the network may be back) */
    return -1;
  }
  return 0;
}

/* ---- the host ---- */
void punch_host(const char *code, const char *ip, int port, const char *lan, int lan_port) {
  if (!P.url[0]) return;
  if (!lan) lan = "";
  if (!P.host_on || strcmp(code, P.host_code) || strcmp(ip, P.host_ip) || port != P.host_port || strcmp(lan, P.host_lan) || lan_port != P.host_lan_port) {
    snprintf(P.host_code, sizeof P.host_code, "%s", code);
    snprintf(P.host_ip, sizeof P.host_ip, "%s", ip);
    snprintf(P.host_lan, sizeof P.host_lan, "%s", lan);
    P.host_port = port, P.host_lan_port = lan_port, P.host_due = 1, P.host_on = 1, P.unhost_due = 0, P.poll_at = 0;
    fprintf(stderr, "punch: hosting under the room code\n");
  }
}
void punch_unhost(void) {
  if (P.host_on) P.host_on = 0, P.host_due = 0, P.unhost_due = 1, P.joiners = 0;
}
int punch_take_joiner(char ip[16], int *port) {
  if (!P.joiners) return 0;
  --P.joiners;
  memcpy(ip, P.joiner_ip[P.joiners], 16);
  *port = P.joiner_port[P.joiners];
  return 1;
}

/* ---- a joiner ---- */
void punch_join(const char *code, const char *ip, int port) {
  snprintf(P.join_code, sizeof P.join_code, "%s", code);
  snprintf(P.join_ip, sizeof P.join_ip, "%s", ip ? ip : "");
  P.join_port = port, P.join_due = 1;
}
void punch_relay(const char *code) {
  snprintf(P.join_code, sizeof P.join_code, "%s", code);
  P.relay_due = 1;
}

/* ---- the server ---- */
static void post(int phase, const char *path, const char *body) {
  char url[180];
  snprintf(url, sizeof url, "%s%s", P.url, path);
  P.phase = phase;
  if (http_start_auth(SLOT, url, P.auth, "application/json", body, strlen(body))) P.phase = IDLE;
}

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
static int j_num(const char *p, const char *e, const char *key, double *out) {
  char k[24];
  snprintf(k, sizeof k, "\"%s\":", key);
  const size_t kl = strlen(k);
  for (const char *q = p; q + kl < e; ++q)
    if (!memcmp(q, k, kl)) {
      if (!strncmp(q + kl, "true", 4)) *out = 1;
      else if (!strncmp(q + kl, "false", 5) || !strncmp(q + kl, "null", 4)) *out = 0;
      else *out = strtod(q + kl, NULL);
      return 1;
    }
  return 0;
}
/* the server got no answer: why, when the client knows (issue 147) */
static void unreachable(char *why, size_t n) {
  const int w = http_last_why();
  if (w) snprintf(why, n, "CANNOT REACH THE SERVER: %s", http_why_text(w));
  else snprintf(why, n, "THE ONLINE SERVER CANNOT BE REACHED");
}

static int ip_ok(const char *ip) {
  unsigned char a[4];
  return inet_pton(AF_INET, ip, a) == 1;
}

int punch_poll(double now, punch_answer *a) {
  P.now = now;
  memset(a, 0, sizeof *a);
  if (!P.url[0]) {
    if (P.join_due || P.relay_due) { /* (no server: nothing to ask) */
      const int relay = P.relay_due;
      P.join_due = P.relay_due = 0;
      snprintf(a->why, sizeof a->why, "ONLINE SERVICES ARE OFF");
      return relay ? PUNCH_NO_RELAY : PUNCH_NO_HOST;
    }
    return PUNCH_NONE;
  }
  if (P.phase == IDLE) {
    char body[256];
    const int want = P.host_due || P.unhost_due || P.join_due || P.relay_due || (P.host_on && now >= P.poll_at);
    if (!want) return PUNCH_NONE;
    if (!P.hello_done && !P.unhost_due) {
      post(HELLO, "/api/hello", P.hello);
    } else if (P.unhost_due) {
      P.unhost_due = 0;
      snprintf(body, sizeof body, "{\"code\":\"%s\"}", P.host_code);
      post(UNHOST, "/api/punch/close", body);
    } else if (P.relay_due) {
      P.relay_due = 0;
      snprintf(body, sizeof body, "{\"code\":\"%s\"}", P.join_code);
      post(RELAY, "/api/relay", body);
    } else if (P.join_due) {
      P.join_due = 0;
      if (P.join_ip[0]) snprintf(body, sizeof body, "{\"code\":\"%s\",\"ip\":\"%s\",\"port\":%d}", P.join_code, P.join_ip, P.join_port);
      else snprintf(body, sizeof body, "{\"code\":\"%s\"}", P.join_code);
      post(JOIN, "/api/punch/join", body);
    } else if (P.host_due || (P.host_on && now - P.host_sent > HOST_REFRESH)) {
      P.host_due = 0, P.host_sent = now, P.poll_at = now + P.poll_every;
      if (P.host_lan[0] && P.host_lan_port > 0)
        snprintf(body, sizeof body, "{\"code\":\"%s\",\"ip\":\"%s\",\"port\":%d,\"lan\":\"%s\",\"lan_port\":%d}", P.host_code, P.host_ip, P.host_port, P.host_lan, P.host_lan_port);
      else snprintf(body, sizeof body, "{\"code\":\"%s\",\"ip\":\"%s\",\"port\":%d}", P.host_code, P.host_ip, P.host_port);
      post(HOST, "/api/punch/host", body);
    } else if (P.host_on && now >= P.poll_at) {
      P.poll_at = now + P.poll_every;
      snprintf(body, sizeof body, "{\"code\":\"%s\"}", P.host_code);
      post(POLL, "/api/punch/poll", body);
    }
    return PUNCH_NONE;
  }
  int st = 0;
  const char *body = NULL;
  size_t len = 0;
  const int r = http_poll(SLOT, &st, &body, &len);
  if (r == 0) return PUNCH_NONE;
  const int phase = P.phase;
  P.phase = IDLE;
  const int ok = r == 1 && st == 200 && body;
  const char *e = body ? body + len : NULL;
  double v = 0;
  if (ok && j_num(body, e, "next", &v) && v >= 1 && v <= 120) P.poll_every = v; /* (the server sets the pace: slower under load) */
  if (phase == HELLO) {
    P.hello_done = ok;
    if (!ok) {
      fprintf(stderr, "punch: hello failed (%d)\n", r == 1 ? st : 0);
      const int joining = P.join_due || P.relay_due, relay = P.relay_due;
      P.join_due = P.relay_due = 0, P.host_due = 0, P.host_sent = now, P.poll_at = now + 10;
      if (joining) {
        unreachable(a->why, sizeof a->why);
        return relay ? PUNCH_NO_RELAY : PUNCH_NO_HOST;
      }
    }
    return PUNCH_NONE;
  }
  if (phase == HOST || phase == UNHOST) {
    if (phase == HOST && !ok) {
      fprintf(stderr, "punch: registering failed (%d)\n", r == 1 ? st : 0);
      P.host_sent = now - HOST_REFRESH + 5.0; /* (tried again in 5 s: another game's old entry for the code runs out) */
    }
    if (phase == HOST && ok && j_num(body, e, "off", &v) && v) P.poll_every = 60; /* (the server's punching switched off: hardly asked) */
    return PUNCH_NONE;
  }
  if (phase == POLL) {
    if (!ok) {
      if (r == 1 && st == 404) P.host_due = 1; /* (the server forgot the game: registered again) */
      return PUNCH_NONE;
    }
    const char *p = strstr(body, "\"joins\"");
    while (p && P.joiners < 8 && (p = memchr(p, '{', (size_t)(e - p))) != NULL) {
      const char *end = memchr(p, '}', (size_t)(e - p));
      if (!end) break;
      char ip[16];
      double port = 0;
      if (j_str(p, end, "ip", ip, sizeof ip) && j_num(p, end, "port", &port) && ip_ok(ip) && port > 0 && port < 65536) {
        memcpy(P.joiner_ip[P.joiners], ip, 16);
        P.joiner_port[P.joiners++] = (int)port;
        fprintf(stderr, "punch: a player is joining\n");
      }
      p = end + 1;
    }
    return PUNCH_NONE;
  }
  if (phase == JOIN) {
    double port = 0, relay = 0;
    if (ok && j_str(body, e, "ip", a->ip, sizeof a->ip) && j_num(body, e, "port", &port) && ip_ok(a->ip) && port > 0 && port < 65536) {
      a->port = (int)port;
      j_num(body, e, "relay", &relay);
      a->relay_ok = relay != 0;
      double lp = 0;
      if (j_str(body, e, "lan", a->lan, sizeof a->lan) && j_num(body, e, "lan_port", &lp) && ip_ok(a->lan) && lp > 0 && lp < 65536) a->lan_port = (int)lp;
      else a->lan[0] = 0;
      return PUNCH_HOST_ADDR;
    }
    if (r != 1) unreachable(a->why, sizeof a->why);
    else snprintf(a->why, sizeof a->why, st == 404 ? "THE SERVER DOES NOT KNOW THAT GAME" : "THE SERVER SAID NO (%d)", st);
    return PUNCH_NO_HOST;
  }
  /* RELAY */
  double port = 0;
  if (ok && j_str(body, e, "host", a->turn_host, sizeof a->turn_host) && j_num(body, e, "port", &port) && port > 0 && port < 65536 &&
      j_str(body, e, "username", a->user, sizeof a->user) && j_str(body, e, "credential", a->pass, sizeof a->pass)) {
    a->turn_port = (int)port;
    return PUNCH_RELAY;
  }
  char err[40] = "";
  if (r == 1 && body) j_str(body, e, "error", err, sizeof err);
  if (r != 1) unreachable(a->why, sizeof a->why);
  else if (st == 503) snprintf(a->why, sizeof a->why, "THE RELAY IS OFF ON THIS SERVER");
  else if (st == 429) snprintf(a->why, sizeof a->why, "RELAY LIMIT REACHED FOR TODAY");
  else snprintf(a->why, sizeof a->why, "NO RELAY (%d%s%s)", st, err[0] ? ": " : "", err);
  for (char *c = a->why; *c; ++c)
    if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
  fprintf(stderr, "punch: no relay (%d)\n", r == 1 ? st : 0);
  return PUNCH_NO_RELAY;
}
