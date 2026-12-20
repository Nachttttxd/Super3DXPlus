/* The versus host in the app (LAN versus): tools/vs_server.py's lobby and race
 * relay, the same protocol, on UDP NET_PORT on every interface (the host's own client comes in
 * through the loopback; the LAN's devices from the Wi-Fi, which find it by a DISCOVER
 * broadcast). */
#include "vs_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "car.h"
#include "net.h"
#include "netsock.h"
#include "stun.h"

enum { HELLO = 1, LOBBY, START, GO, RACE, BYE, DISCOVER, OFFER, CLOSED, PING, PONG, REFUSED /* (u8 why: net.h NET_REFUSED_*) */, PUNCH /* (to a joiner's router: taken for nothing) */, RACEZ /* (RACE with the car link packet deflated: net.c) */,
       MOVE /* (the game moving to another player's machine: vs_host_handoff) */, CODE /* (that player's new game's room code, to the host) */ };
#define BANS 16
#define TIMEOUT 6.0
#define TIMEOUT_RACING 20.0 /* a player loading or racing (status 1), or in PRACTICE (13, its own race's loading): its device may stall a while at the start */
#define TIMEOUT_RACED 5.0 /* a machine whose race packets had begun: gone once they stop (the others' cars must not coast on 20 s) */
#define RACES 4
#define PUNCHES 8
#define PUNCH_FOR 4.0 /* a joiner's address is sent to this long (its router opened by the host's packets: its own come in then) */
#define STUN_KEEP 20.0 /* the public address asked again this often: the router's mapping for the socket kept open */

typedef struct {
  struct sockaddr_in a; /* a UDP address */
} addr;

typedef struct {
  uint32_t id;
  addr from;
  int status;
  unsigned char name[NET_NAME];
  unsigned char profile[NET_PROFILE];
  int profile_len;
  double seen;
  int raced; /* its race packets are coming: a silence of TIMEOUT_RACED is its leaving (not a slow start) */
  int loaded; /* it has said LOADED since the GO (it may say 1 again a frame later, racing) */
} player;

static struct {
  net_fd fd;
  int open, port;
  uint32_t owner;
  player p[NET_PLAYERS];
  int n;
  int ramp, km, song, rules;
  uint32_t race_id;
  /* the races' machines (by PCB) as the players' ids, the newest RACES */
  uint32_t race[RACES], machine[RACES][NET_PLAYERS];
  int machines[RACES];
  int solo; /* (FREE DRIVE: a race of the host's machine alone) */
  char pass[NET_PASS]; /* the password ("": none) */
  uint32_t ban_id[BANS], ban_ip[BANS]; /* the players kicked: their ids and addresses (0: none), kept out till the game closes */
  int bans;
  /* getting through routers (an online game, online services on): this socket's public address (STUN), and the joiners being punched to */
  addr stun_srv, mapped;
  unsigned char stun_tid[12];
  int has_mapped;
  double stun_at;
  addr punch[PUNCHES];
  double punch_until[PUNCHES], punch_at;
  /* the hand-off (vs_host_handoff): stage 1 the next host asked to open its game (MOVE with no code), 2 its room code (or LAN address) sent to
   * everyone (MOVE with it), -1 no one took it */
  int move_stage;
  uint32_t move_to, move_tried[NET_PLAYERS];
  int move_tries;
  double move_t0, move_at;
  unsigned char move_cfg[VS_HOST_MOVE_CFG];
  int move_cfg_len;
  char move_code[VS_HOST_MOVE_CODE];
} H = { .fd = NET_NOFD };

void vs_host_solo(int on) { H.solo = on != 0; }

static void put32(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8), p[2] = (unsigned char)(v >> 16), p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void head(unsigned char *p, int kind) { p[0] = 'W', p[1] = 'V', p[2] = 1, p[3] = (unsigned char)kind; }

static int same(const addr *x, const addr *y) {
  return x->a.sin_addr.s_addr == y->a.sin_addr.s_addr && x->a.sin_port == y->a.sin_port;
}

static void send_to(const addr *to, const unsigned char *b, int len) {
  if (net_fd_ok(H.fd)) sendto(H.fd, (const char *)b, len, 0, (const struct sockaddr *)&to->a, sizeof to->a);
}

static int find(const addr *from) {
  for (int i = 0; i < H.n; ++i)
    if (same(&H.p[i].from, from)) return i;
  return -1;
}

static void lobby_to(int i) {
  unsigned char b[1024];
  head(b, LOBBY);
  b[4] = (unsigned char)H.n, b[5] = (unsigned char)i, b[6] = 0, b[7] = (unsigned char)H.ramp, b[8] = (unsigned char)H.km;
  put32(b + 9, H.race_id);
  int at = 13;
  for (int k = 0; k < H.n; ++k) {
    const player *q = &H.p[k];
    b[at] = (unsigned char)k;
    put32(b + at + 1, q->id);
    b[at + 5] = (unsigned char)q->status;
    memcpy(b + at + 6, q->name, NET_NAME);
    b[at + 6 + NET_NAME] = (unsigned char)q->profile_len;
    memcpy(b + at + 7 + NET_NAME, q->profile, (size_t)q->profile_len);
    at += 7 + NET_NAME + q->profile_len;
  }
  send_to(&H.p[i].from, b, at);
}

static void refuse(const addr *to, int why) {
  unsigned char b[5];
  head(b, REFUSED);
  b[4] = (unsigned char)why;
  send_to(to, b, sizeof b);
}

static void lobby_all(void) {
  for (int i = 0; i < H.n; ++i) lobby_to(i);
}

/* MOVE: u32 the next host's id, u8 the settings' length, the settings (app.c vs_move_cfg), u8 the code's length, the code ("": open your game and
 * send its code) */
static void move_to(int i) {
  unsigned char b[4 + 4 + 1 + VS_HOST_MOVE_CFG + 1 + VS_HOST_MOVE_CODE];
  head(b, MOVE);
  put32(b + 4, H.move_to);
  b[8] = (unsigned char)H.move_cfg_len;
  memcpy(b + 9, H.move_cfg, (size_t)H.move_cfg_len);
  int at = 9 + H.move_cfg_len;
  const size_t cl = H.move_stage == 2 ? strlen(H.move_code) : 0;
  b[at] = (unsigned char)cl;
  memcpy(b + at + 1, H.move_code, cl);
  send_to(&H.p[i].from, b, at + 1 + (int)cl);
}
/* the next host: the first player in join order (after this machine's own) not tried yet; 0 none */
static uint32_t move_next(void) {
  for (int k = 0; k < H.n; ++k) {
    int tried = H.p[k].id == H.owner;
    for (int t = 0; t < H.move_tries; ++t) tried |= H.move_tried[t] == H.p[k].id;
    if (!tried) return H.p[k].id;
  }
  return 0;
}
static void move_pick(double now) {
  H.move_to = move_next();
  if (!H.move_to) {
    H.move_stage = -1;
    fprintf(stderr, "versus host: no player could take the game\n");
    return;
  }
  if (H.move_tries < NET_PLAYERS) H.move_tried[H.move_tries++] = H.move_to;
  H.move_stage = 1, H.move_t0 = now, H.move_at = 0;
  fprintf(stderr, "versus host: handing the game to %08x\n", H.move_to);
}

static void drop(int i) {
  fprintf(stderr, "versus host: %.16s left\n", (const char *)H.p[i].name);
  memmove(&H.p[i], &H.p[i + 1], sizeof H.p[0] * (size_t)(H.n - i - 1));
  H.n--;
  lobby_all();
}

/* an address of this machine or of a home network (10/8, 172.16/12, 192.168/16, 169.254/16, 127/8) */
static int lan_addr(const addr *x) {
  uint32_t a = ntohl(x->a.sin_addr.s_addr);
  return a >> 24 == 127 || a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe;
}
/* a sender on one of this machine's own networks (a VPN's adapter, Radmin's 26.x.x.x, is one, issue 107: its addresses are no home network's),
 * the list looked at again every 5 s */
static int on_link(const addr *x, double now) {
  static uint32_t ip[16], mask[16];
  static int n;
  static double at = -1e9;
  if (now - at > 5.0 || now < at) n = net_ifs(ip, mask, 16), at = now;
  uint32_t a = ntohl(x->a.sin_addr.s_addr);
  for (int k = 0; k < n; ++k)
    if (mask[k] && mask[k] != 0xffffffffu && ((a ^ ip[k]) & mask[k]) == 0) return 1;
  return 0;
}
static int loopback_addr(const addr *x) { return ntohl(x->a.sin_addr.s_addr) >> 24 == 127; }

/* a player silent for this long may be taken over by a new address (a phone's Wi-Fi changing hands); before it, a packet in its name from
 * another address is thrown away: the ids are in every lobby packet, and without this anyone who sees one could take that player's place */
#define TAKEOVER_AFTER 3.0
#define RACE_PACKET_MAX (5 + CAR_LINK_PACKET + 3) /* race id, pcb and the car link packet, and the sender's round trip and flags */

static void got(const unsigned char *b, int len, const addr *from, double now, const char *name) {
  if (len < 4 || b[0] != 'W' || b[1] != 'V' || b[2] != 1) return;
  const unsigned char *p = b + 4;
  len -= 4;
  int i = find(from);
  switch (b[3]) {
  case DISCOVER: {
    /* only the home network (or one of this machine's own networks, a VPN's) is told of the game (and a search from the internet, with a forged
     * sender, cannot make this send it a larger answer than it asked with) */
    if (!lan_addr(from) && !on_link(from, now)) return;
    /* OFFER: u8 players, char name[16], u32 the host's own id (one host by two ways in, once) */
    unsigned char o[4 + 1 + NET_NAME + 4];
    head(o, OFFER);
    o[4] = (unsigned char)H.n;
    memset(o + 5, 0, NET_NAME);
    memcpy(o + 5, name, strlen(name) < NET_NAME ? strlen(name) : NET_NAME);
    put32(o + 5 + NET_NAME, H.owner);
    send_to(from, o, sizeof o);
    return;
  }
  case RACE:
  case RACEZ: { /* (relayed as they are: the host does not open them) */
    if (len < 5 || len > RACE_PACKET_MAX || i < 0) return;
    uint32_t race = get32(p);
    H.p[i].seen = now, H.p[i].raced = 1;
    for (int r = 0; r < RACES; ++r) {
      if (H.race[r] != race || !race) continue;
      int mine = 0; /* (only a machine of that race may send into it) */
      for (int k = 0; k < H.machines[r]; ++k) mine |= H.machine[r][k] == H.p[i].id;
      if (!mine) continue;
      for (int k = 0; k < H.machines[r]; ++k)
        for (int j = 0; j < H.n; ++j)
          if (j != i && H.p[j].id == H.machine[r][k]) send_to(&H.p[j].from, b, len + 4);
    }
    return;
  }
  case CODE: { /* u16 the new game's port, u8 the code's length, the code ("": a LAN game: its address as this host sees it) */
    if (H.move_stage != 1 || i < 0 || H.p[i].id != H.move_to || len < 3 || 3 + p[2] > len || p[2] >= VS_HOST_MOVE_CODE) return;
    const int port = p[0] | p[1] << 8;
    if (p[2]) {
      for (int k = 0; k < p[2]; ++k)
        if (p[3 + k] < 0x20 || p[3 + k] > 0x7e) return; /* (plain characters only: a code goes into the others' join field) */
      memcpy(H.move_code, p + 3, p[2]), H.move_code[p[2]] = 0;
    } else {
      char ip[16];
      inet_ntop(AF_INET, &from->a.sin_addr, ip, sizeof ip);
      if (port < 1 || port > 65535) return;
      snprintf(H.move_code, sizeof H.move_code, "%s:%d", ip, port);
    }
    H.move_stage = 2, H.move_t0 = now, H.move_at = 0;
    fprintf(stderr, "versus host: %.16s's game is ready: everyone sent to it\n", (const char *)H.p[i].name);
    return;
  }
  case HELLO: {
    if (len < 22) return;
    uint32_t id = get32(p);
    int n = p[5 + NET_NAME];
    if (len < 6 + NET_NAME + n) return;
    if (n > NET_PROFILE) n = NET_PROFILE;
    int k = -1;
    for (int j = 0; j < H.n; ++j)
      if (H.p[j].id == id) k = j;
    int changed = 0;
    /* the host's own player comes from this machine only (its id is in every OFFER and lobby packet: no one else can be the host) */
    if (id == H.owner && !loopback_addr(from)) return;
    if (k >= 0 && !same(&H.p[k].from, from) && now - H.p[k].seen < TAKEOVER_AFTER) return;
    for (int j = 0; j < H.n; ++j) /* (one socket, one player) */
      if (j != k && same(&H.p[j].from, from)) return;
    if (k < 0 && id != H.owner) { /* a new player: not one kicked, the password, room */
      const uint32_t ip = from->a.sin_addr.s_addr;
      for (int j = 0; j < H.bans; ++j)
        if (H.ban_id[j] == id || (H.ban_ip[j] && H.ban_ip[j] == ip)) {
          refuse(from, NET_REFUSED_KICKED);
          return;
        }
      const unsigned char *pw = len >= 6 + NET_NAME + n + NET_PASS ? p + 6 + NET_NAME + n : NULL;
      if (H.pass[0] && (!pw || memcmp(pw, H.pass, NET_PASS))) {
        refuse(from, NET_REFUSED_PASSWORD);
        return;
      }
      if (H.n >= NET_PLAYERS) {
        refuse(from, NET_REFUSED_FULL);
        return;
      }
    }
    if (k < 0) {
      if (H.n >= NET_PLAYERS) return;
      /* the host's own player first: it is the lobby's host (slot 0) */
      k = id == H.owner ? 0 : H.n;
      memmove(&H.p[k + 1], &H.p[k], sizeof H.p[0] * (size_t)(H.n - k));
      memset(&H.p[k], 0, sizeof H.p[k]);
      H.p[k].id = id;
      H.n++;
      changed = 1;
      fprintf(stderr, "versus host: %.16s joined (%d players)\n", (const char *)p + 5, H.n);
    }
    player *q = &H.p[k];
    changed |= !same(&q->from, from) || q->status != p[4] || memcmp(q->name, p + 5, NET_NAME) || q->profile_len != n ||
               memcmp(q->profile, p + 6 + NET_NAME, (size_t)n);
    q->from = *from;
    q->status = p[4];
    if (p[4] == VS_HOST_LOADED) q->loaded = 1;
    memcpy(q->name, p + 5, NET_NAME);
    q->profile_len = n;
    memcpy(q->profile, p + 6 + NET_NAME, (size_t)n);
    q->seen = now;
    if (changed) lobby_all();
    else lobby_to(k);
    return;
  }
  case START: {
    if (i != 0 || len < 2 || H.n < (H.solo ? 1 : 2)) return;
    H.ramp = p[0], H.km = p[1];
    H.song = len >= 3 ? p[2] : 0;
    H.rules = len >= 4 ? p[3] : 0;
    H.race_id = H.race_id + 1 ? H.race_id + 1 : 1;
    uint32_t seed = (uint32_t)rand() & 0x7fffffff;
    int r = (int)(H.race_id % RACES);
    H.race[r] = H.race_id;
    H.machines[r] = H.n;
    for (int k = 0; k < H.n; ++k) H.machine[r][k] = H.p[k].id, H.p[k].status = 1, H.p[k].raced = H.p[k].loaded = 0;
    fprintf(stderr, "versus host: race %u, ramp %d, %d km, %d players\n", H.race_id, H.ramp, H.km, H.n);
    for (int k = 0; k < H.n; ++k) {
      unsigned char g[1024];
      head(g, GO);
      put32(g + 4, H.race_id);
      put32(g + 8, seed);
      g[12] = (unsigned char)H.ramp, g[13] = (unsigned char)H.km, g[14] = (unsigned char)H.n, g[15] = (unsigned char)k;
      int at = 16;
      for (int j = 0; j < H.n; ++j) {
        const player *q = &H.p[j];
        g[at] = (unsigned char)j;
        put32(g + at + 1, q->id);
        memcpy(g + at + 5, q->name, NET_NAME);
        g[at + 5 + NET_NAME] = (unsigned char)q->profile_len;
        memcpy(g + at + 6 + NET_NAME, q->profile, (size_t)q->profile_len);
        at += 6 + NET_NAME + q->profile_len;
      }
      g[at++] = (unsigned char)H.song; /* everyone's BGM (an older client stops at the machines) */
      g[at++] = (unsigned char)H.rules; /* and the host's traffic (net.h NET_RULE_*) */
      for (int t = 0; t < 3; ++t) send_to(&H.p[k].from, g, at); /* said more than once: the first counts */
    }
    return;
  }
  case PING: { /* a client measuring its round trip: sent straight back */
    unsigned char r[64];
    if (len + 4 > (int)sizeof r || len < 8) return;
    memcpy(r, b, (size_t)(len + 4));
    r[3] = PONG;
    send_to(from, r, len + 4);
    return;
  }
  case BYE:
    if (i >= 0) drop(i);
    return;
  }
}

int vs_host_open(uint32_t owner, int online) {
  vs_host_close();
  if (net_sock_init() != 0) return -1;
  /* the first free port of the usual ones (a port a stale process holds is passed over), else any the system gives; the port is exclusive, so a
   * second socket can never share it and take the packets */
  net_fd fd = NET_NOFD;
  int port = 0;
  /* an online game takes a random high port of the room code's 256 first (NET_ROOM_PORT): scanners look at the usual one, and the code carries which */
  int tries = NET_PORT_TRIES + (online ? 20 : 0);
  for (int t = 0; t <= tries; ++t) {
    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (!net_fd_ok(fd)) return -1;
    net_fd_exclusive(fd);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    int want = online && t < 20 ? NET_ROOM_PORT(getenv("MT3DX_VSROOM") && t == 0 ? atoi(getenv("MT3DX_VSROOM")) % 256 : online >= 2 && t == 0 ? (online - 2) % 256 : (int)(net_random32() % 256)) : /* (test: MT3DX_VSROOM=k the first try) */ t - (online ? 20 : 0) < NET_PORT_TRIES ? NET_PORT + t - (online ? 20 : 0) : 0;
    a.sin_port = htons((uint16_t)want);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0) {
      net_len al = sizeof a;
      getsockname(fd, (struct sockaddr *)&a, &al);
      port = ntohs(a.sin_port);
      break;
    }
    net_fd_close(fd);
    fd = NET_NOFD;
  }
  if (!net_fd_ok(fd)) return -1;
  net_fd_nonblock(fd);
  memset(&H, 0, sizeof H);
  H.port = port;
  H.fd = fd;
  H.owner = owner;
  H.km = 13;
  H.open = 1;
  return 0;
}

void vs_host_close(void) {
  /* the others told the game is closed (a race of theirs ends with it), said more than once */
  unsigned char b[8];
  head(b, CLOSED);
  put32(b + 4, H.owner);
  for (int i = 0; H.open && i < H.n; ++i)
    for (int t = 0; H.p[i].id != H.owner && t < 3; ++t) send_to(&H.p[i].from, b, sizeof b);
  if (net_fd_ok(H.fd)) net_fd_close(H.fd);
  memset(&H, 0, sizeof H);
  H.fd = NET_NOFD;
}

int vs_host_is_open(void) { return H.open; }

int vs_host_loaded(uint32_t id) {
  for (int k = 0; H.open && k < H.n; ++k)
    if (H.p[k].id == id) return H.p[k].loaded || H.p[k].raced;
  return -1;
}

void vs_host_password(const char *pass) {
  memset(H.pass, 0, sizeof H.pass);
  for (int i = 0; pass && pass[i] && i < NET_PASS; ++i) H.pass[i] = pass[i] >= 'a' && pass[i] <= 'z' ? (char)(pass[i] - 32) : pass[i];
}

int vs_host_kick(uint32_t id) {
  if (!H.open || id == H.owner) return 0;
  for (int i = 0; i < H.n; ++i) {
    if (H.p[i].id != id) continue;
    const int b = H.bans < BANS ? H.bans++ : BANS - 1; /* (past 16, the newest takes the last place) */
    H.ban_id[b] = id;
    H.ban_ip[b] = loopback_addr(&H.p[i].from) ? 0 : H.p[i].from.a.sin_addr.s_addr; /* (this machine's own address never: the host's player comes from it) */
    for (int t = 0; t < 3; ++t) refuse(&H.p[i].from, NET_REFUSED_KICKED);
    fprintf(stderr, "versus host: %.16s kicked\n", (const char *)H.p[i].name);
    drop(i);
    return 1;
  }
  return 0;
}
int vs_host_port(void) { return H.open ? H.port : 0; }

static int to_addr(const char *ip, int port, addr *a) {
  memset(a, 0, sizeof *a);
  a->a.sin_family = AF_INET, a->a.sin_port = htons((uint16_t)port);
  return port > 0 && port < 65536 && inet_pton(AF_INET, ip, &a->a.sin_addr) == 1;
}

void vs_host_stun(const char *ip, int port) {
  if (H.open && to_addr(ip, port, &H.stun_srv)) H.stun_at = -1e9;
}
int vs_host_mapped(char ip[16], int *port) {
  if (!H.open || !H.has_mapped) return 0;
  inet_ntop(AF_INET, &H.mapped.a.sin_addr, ip, 16);
  *port = ntohs(H.mapped.a.sin_port);
  return 1;
}
void vs_host_punch(const char *ip, int port, double now) {
  addr a;
  if (!H.open || !to_addr(ip, port, &a)) return;
  int k = 0;
  for (int i = 0; i < PUNCHES; ++i) {
    if (same(&H.punch[i], &a)) { k = i; break; }
    if (H.punch_until[i] < H.punch_until[k]) k = i;
  }
  H.punch[k] = a, H.punch_until[k] = now + PUNCH_FOR;
  H.punch_at = -1e9;
}

/* the binding asked (again), the joiners punched to (a small packet a client takes for nothing: its router lets the host's packets in then) */
static void traverse(double now) {
  if (H.stun_srv.a.sin_port && now - H.stun_at > (H.has_mapped ? STUN_KEEP : 1.0)) {
    unsigned char q[20];
    stun_binding(q, H.stun_tid);
    send_to(&H.stun_srv, q, 20);
    H.stun_at = now;
  }
  if (now - H.punch_at < 0.2) return;
  H.punch_at = now;
  unsigned char b[8];
  head(b, PUNCH);
  put32(b + 4, H.owner);
  for (int i = 0; i < PUNCHES; ++i)
    if (H.punch_until[i] > now) send_to(&H.punch[i], b, sizeof b);
}

void vs_host_poll(double now, const char *name) {
  if (!H.open) return;
  unsigned char b[2048];
  for (;;) {
    addr from;
    memset(&from, 0, sizeof from);
    net_len al = sizeof from.a;
    net_ssize n = recvfrom(H.fd, (char *)b, sizeof b, 0, (struct sockaddr *)&from.a, &al);
    if (n <= 0) break;
    if (H.stun_srv.a.sin_port && same(&from, &H.stun_srv) && stun_is(b, (int)n)) {
      addr m;
      if (stun_binding_got(b, (int)n, H.stun_tid, &m.a)) {
        if (!H.has_mapped || !same(&m, &H.mapped)) fprintf(stderr, "versus host: public address found\n");
        H.mapped = m, H.has_mapped = 1;
      }
      continue;
    }
    got(b, (int)n, &from, now, name);
  }
  int dropped = 0;
  for (int i = H.n - 1; i >= 0; --i)
    if (now - H.p[i].seen > (H.p[i].status == 1 || H.p[i].status == VS_HOST_LOADED ? (H.p[i].raced ? TIMEOUT_RACED : TIMEOUT_RACING) : H.p[i].status == 13 ? TIMEOUT_RACING : TIMEOUT)) {
      fprintf(stderr, "versus host: %.16s timed out\n", (const char *)H.p[i].name);
      memmove(&H.p[i], &H.p[i + 1], sizeof H.p[0] * (size_t)(H.n - i - 1));
      H.n--;
      dropped = 1;
    }
  if (dropped) lobby_all();
  traverse(now);
  /* the hand-off: the next host asked (again every 0.3 s; 10 s without its code, or gone: the one after it), then everyone told its code */
  if (H.move_stage == 1) {
    int k = -1;
    for (int j = 0; j < H.n; ++j)
      if (H.p[j].id == H.move_to) k = j;
    if (k < 0 || now - H.move_t0 > 10.0) move_pick(now);
    else if (now - H.move_at >= 0.3) H.move_at = now, move_to(k);
  } else if (H.move_stage == 2 && now - H.move_at >= 0.3) {
    H.move_at = now;
    for (int j = 0; j < H.n; ++j) move_to(j);
  }
}

void vs_host_handoff(uint32_t to, const unsigned char *cfg, int cfg_len, double now) {
  if (!H.open || H.move_stage > 0) return;
  H.move_cfg_len = cfg_len < 0 ? 0 : cfg_len > VS_HOST_MOVE_CFG ? VS_HOST_MOVE_CFG : cfg_len;
  memcpy(H.move_cfg, cfg, (size_t)H.move_cfg_len);
  H.move_tries = 0;
  if (to && to != H.owner) {
    for (int k = 0; k < H.n; ++k)
      if (H.p[k].id == to) {
        H.move_to = to, H.move_tried[H.move_tries++] = to;
        H.move_stage = 1, H.move_t0 = now, H.move_at = 0;
        fprintf(stderr, "versus host: handing the game to %.16s\n", (const char *)H.p[k].name);
        return;
      }
  }
  move_pick(now);
}

int vs_host_handoff_state(char code[VS_HOST_MOVE_CODE], double *since) {
  if (code) snprintf(code, VS_HOST_MOVE_CODE, "%s", H.move_stage == 2 ? H.move_code : "");
  if (since) *since = H.move_t0;
  return H.open ? H.move_stage : 0;
}
