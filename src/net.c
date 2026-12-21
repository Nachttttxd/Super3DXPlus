/* The versus's client: see net.h and tools/vs_server.py (the protocol). */
#include "net.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <zlib.h>

#include "car.h"
#include "netdiag.h"
#include "netsock.h"
#include "stun.h"

enum { HELLO = 1, LOBBY, START, GO, RACE, BYE, DISCOVER, OFFER, CLOSED, REFUSED = 12 /* (after PING and PONG) */, RACEZ = 14 /* (after PUNCH) */, MOVE, CODE /* (vs_host.c's hand-off) */ };

/* RACEZ's car link packet: raw deflate (zlib), one stream kept and reset for each packet (no allocation a frame) */
static int race_deflate(const unsigned char *in, unsigned char *out, int cap) {
  static z_stream z;
  static int ready;
  if (!ready) {
    if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) return 0;
    ready = 1;
  } else if (deflateReset(&z) != Z_OK) {
    return 0;
  }
  z.next_in = (Bytef *)in, z.avail_in = CAR_LINK_PACKET;
  z.next_out = out, z.avail_out = (uInt)cap;
  if (deflate(&z, Z_FINISH) != Z_STREAM_END) return 0; /* (no room: it did not shrink) */
  return cap - (int)z.avail_out;
}

static int race_inflate(const unsigned char *in, int n, unsigned char *out) {
  static z_stream z;
  static int ready;
  if (!ready) {
    if (inflateInit2(&z, -15) != Z_OK) return -1;
    ready = 1;
  } else if (inflateReset(&z) != Z_OK) {
    return -1;
  }
  z.next_in = (Bytef *)in, z.avail_in = (uInt)n;
  z.next_out = out, z.avail_out = CAR_LINK_PACKET;
  return inflate(&z, Z_FINISH) == Z_STREAM_END && z.avail_out == 0 ? 0 : -1;
}
#define SCAN_EVERY 1.0
#define SCAN_GONE 4.0
#define HELLO_EVERY 0.5
#define PACKET_COUNT 0x34 /* SLxPacket: CLinx's frame count (older packets are dropped) */

static struct {
  net_fd fd; /* the server's UDP socket (not connected: the host may answer from another port, and the STUN and TURN servers come in on it too) */
  struct sockaddr_in host, alt, lan; /* (lan: the host's LAN address when the server says it is in this house) */
  /* the host's address (the room code's, then the one it was heard from), and the one the online server gave (0: none) */
  int locked; /* heard from the host: only its address now */
  /* getting through routers (online services on): the address this socket is seen at (STUN), and the relay (TURN) when that is not enough */
  struct sockaddr_in stun_srv, mapped;
  unsigned char stun_tid[12];
  int stun_tries, has_mapped;
  double stun_at;
  turn_client turn;
  int relayed; /* the host is heard through the relay */
  uint32_t id;
  double last_hello, last_heard, now;
  int last_status;
  int heard;
  net_lobby lobby;
  net_go go;
  int go_new;
  int closed; /* the host's CLOSED came */
  int refused; /* the host's REFUSED came: its reason (net.h NET_REFUSED_*) */
  net_move_t move; /* the host's latest MOVE (move.to 0: none) */
  char pass[NET_PASS]; /* the password the HELLOs carry */
  uint32_t race; /* the race this machine is in (0 none) */
  /* the newest race packet from each machine, not yet handed over */
  unsigned char rx[CAR_LINK_MACHINES][CAR_LINK_PACKET];
  int rx_new[CAR_LINK_MACHINES];
  uint32_t rx_count[CAR_LINK_MACHINES];
  int rx_any[CAR_LINK_MACHINES];
  int rx_ping[CAR_LINK_MACHINES]; /* each machine's own round trip to the host (ms) as its packets carry it after the car link packet; -1 none */
  double rx_ping_t[CAR_LINK_MACHINES];
  int rx_flash[CAR_LINK_MACHINES]; /* each machine's headlights flashing (off for this step), after the ping in its packets */
} N = { .fd = NET_NOFD };

static void put32(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8), p[2] = (unsigned char)(v >> 16), p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void head(unsigned char *p, int kind) { p[0] = 'W', p[1] = 'V', p[2] = 1, p[3] = (unsigned char)kind; }

static void send_raw(const struct sockaddr_in *to, const unsigned char *b, int len) {
  if (net_fd_ok(N.fd)) sendto(N.fd, (const char *)b, len, 0, (const struct sockaddr *)to, sizeof *to);
}
static int same_addr(const struct sockaddr_in *x, const struct sockaddr_in *y) { return x->sin_addr.s_addr == y->sin_addr.s_addr && x->sin_port == y->sin_port; }

/* to the host: through the relay once it is up (and the host not heard directly), else straight; till the host is heard, to the online server's
 * address for it too */
static void tx(const unsigned char *b, int len) {
  if (!net_fd_ok(N.fd)) return;
  if (N.turn.state == TURN_READY && (N.relayed || !N.locked)) turn_send(&N.turn, b, len, send_raw);
  if (N.relayed || (getenv("MT3DX_RELAY_NOW") && ntohl(N.host.sin_addr.s_addr) >> 24 != 127)) return; /* (test: the relay's way only) */
  send_raw(&N.host, b, len);
  if (!N.locked && N.alt.sin_port && !same_addr(&N.alt, &N.host)) send_raw(&N.alt, b, len);
  if (!N.locked && N.lan.sin_port && !same_addr(&N.lan, &N.host)) send_raw(&N.lan, b, len);
}

/* ---- measuring (netdiag.h) ---- */
enum { PING = 10, PONG };
static double mono(void) {
#ifdef _WIN32
  LARGE_INTEGER f, c;
  QueryPerformanceFrequency(&f);
  QueryPerformanceCounter(&c);
  return (double)c.QuadPart / (double)f.QuadPart;
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

/* the artificial bad connection: received packets wait in a queue for their time (MT3DX_NET_LAG) */
#define LAGQ 128
static struct {
  unsigned char b[2048];
  int n;
  double due;
} Q[LAGQ];
static int q_head, q_n;
static double lag_ms, lag_jit, lag_loss, lag_stall, stall_until, stall_next; /* (the fourth number: a stall of up to that many ms every 2 to 6 s, what comes in then held and let out together, as a bad Wi-Fi does) */
static int lag_init;
static void lag_setup(void) {
  if (lag_init) return;
  lag_init = 1;
  const char *e = getenv("MT3DX_NET_LAG");
  if (e) sscanf(e, "%lf,%lf,%lf,%lf", &lag_ms, &lag_jit, &lag_loss, &lag_stall);
  if (lag_ms > 0 || lag_loss > 0) fprintf(stderr, "versus net: artificial lag %.0f ms +-%.0f, loss %.0f%% of what this machine receives\n", lag_ms, lag_jit, lag_loss);
}

static struct {
  int n, lost, late, any, age_last, age_min, age_max;
  double last_t, gap_sum, gap_max;
  long age_sum;
  uint32_t last_count;
} St[CAR_LINK_MACHINES];
static double rtt = -1, ping_at, log_at;
static long tot_n, tot_lost, tot_late; /* the last race's packets from the others, all machines */
static double tot_gap_max;
static int log_forced; /* NETWORK OPTIONS' DETAILED NET LOG */
static uint32_t tx_count;
static double ema[CAR_LINK_MACHINES]; /* the age (frames) of each machine's data, smoothed over some packets */
static int ema_n[CAR_LINK_MACHINES];

void net_log_force(int on) { log_forced = on != 0; }
int net_log_on(void) {
  static int on = -1;
  if (on < 0) on = getenv("MT3DX_NETLOG") != NULL && getenv("MT3DX_NETLOG")[0] != '0';
  return on || log_forced;
}

/* a line for the network options: the last race's packets from the others, those that never came and those that came late, and the longest wait between two */
int net_stats_text(char *out, int n) {
  if (!tot_n) return snprintf(out, (size_t)n, "NO RACE YET, SO NO PACKET STATISTICS"), 0;
  return snprintf(out, (size_t)n, "LAST RACE: %ld PACKETS, %ld LOST, %ld LATE. LONGEST GAP: %.0f MS", tot_n, tot_lost, tot_late, tot_gap_max), 1;
}

int net_age_frames(int pcb) { return pcb >= 0 && pcb < CAR_LINK_MACHINES && St[pcb].any ? St[pcb].age_last : -1000; }
double net_rtt_ms(void) { return rtt; }

/* machine pcb's round trip to the host in ms (its race packets carry it); -1 if not known or it stopped coming */
static int tx_flash; /* this machine's, set by the race (net_set_flash) */
void net_set_flash(int off) { tx_flash = off != 0; }
int net_flash_of(int pcb) { return pcb >= 0 && pcb < CAR_LINK_MACHINES && N.rx_flash[pcb] && mono() - N.rx_ping_t[pcb] < 1.0; }

int net_ping_ms(int pcb) {
  if (pcb < 0 || pcb >= CAR_LINK_MACHINES || N.rx_ping[pcb] < 0 || mono() - N.rx_ping_t[pcb] > 4.0) return -1;
  return N.rx_ping[pcb];
}

/* how far ahead of machine pcb's clock this machine's race clock is, in frames (positive: ahead; the data's delay on the way taken off) */
double net_clock_ahead_frames(int pcb, int *valid) {
  int ok = pcb >= 0 && pcb < CAR_LINK_MACHINES && ema_n[pcb] >= 30 && rtt >= 0;
  if (valid) *valid = ok;
  return ok ? ema[pcb] - 0.5 * rtt * 0.06 : 0.0;
}

static void stat_race(int pcb, uint32_t count, double t) {
  typeof(St[0]) *s = &St[pcb];
  int age = (int)(int32_t)(tx_count - count);
  if (s->any) {
    double gap = (t - s->last_t) * 1000.0;
    int d = (int)(int32_t)(count - s->last_count);
    s->gap_sum += gap;
    if (gap > s->gap_max) s->gap_max = gap;
    if (gap > tot_gap_max) tot_gap_max = gap;
    if (d > 1) s->lost += d - 1, tot_lost += d - 1;
    if (d <= 0) s->late++, tot_late++;
  }
  tot_n++;
  if (!s->n || age < s->age_min) s->age_min = age;
  if (!s->n || age > s->age_max) s->age_max = age;
  ema[pcb] = ema_n[pcb]++ ? ema[pcb] + ((double)age - ema[pcb]) * 0.15 : (double)age;
  s->age_sum += age, s->age_last = age, s->n++, s->any = 1, s->last_t = t, s->last_count = count;
}

/* every 2 s of a race: what the others' packets were like (then the window starts again) */
static void stat_log(double t) {
  if (!N.race || t - log_at < 2.0) return;
  log_at = t;
  for (int k = 0; k < CAR_LINK_MACHINES; ++k) {
    if (!St[k].n) continue;
    NETLOG("versus net: from pcb %d: %d packets, age %d..%d (avg %.1f) frames, gap avg %.1f max %.0f ms, lost %d, late %d, rtt %.0f ms\n", k, St[k].n,
            St[k].age_min, St[k].age_max, (double)St[k].age_sum / (double)St[k].n, St[k].n > 1 ? St[k].gap_sum / (double)(St[k].n - 1) : 0.0, St[k].gap_max,
            St[k].lost, St[k].late, rtt);
    St[k].n = St[k].lost = St[k].late = 0, St[k].age_sum = 0, St[k].gap_sum = St[k].gap_max = 0;
    St[k].any = 0; /* (the next window's first packet has no gap to measure) */
  }
}

/* the binding's retries and the relay's requests */
static void traverse_tick(void) {
  const double t = mono();
  if (N.stun_srv.sin_port && !N.has_mapped && N.stun_tries < 6 && t - N.stun_at > 1.0) {
    unsigned char q[20];
    stun_binding(q, N.stun_tid);
    send_raw(&N.stun_srv, q, 20);
    N.stun_at = t, N.stun_tries++;
  }
  turn_tick(&N.turn, t, send_raw);
}

/* the host's next packet: one from the host (by its address, or another port of its address before it was heard), or the relay's from it; the
 * STUN and TURN servers' own answers taken here */
static int rx_raw(unsigned char *b, int max) {
  unsigned char tmp[2048];
  for (;;) {
    struct sockaddr_in from;
    net_len fl = sizeof from;
    net_ssize n = recvfrom(N.fd, (char *)tmp, sizeof tmp, 0, (struct sockaddr *)&from, &fl);
    if (n <= 0) return 0;
    if (N.stun_srv.sin_port && same_addr(&from, &N.stun_srv) && stun_is(tmp, (int)n)) {
      if (!N.has_mapped && stun_binding_got(tmp, (int)n, N.stun_tid, &N.mapped)) {
        N.has_mapped = 1, fprintf(stderr, "versus: this game's public address found\n");
        continue;
      }
      if (N.turn.state == TURN_OFF || !same_addr(&from, &N.turn.server)) continue; /* (the STUN and TURN servers may be one: the relay's reply) */
    }
    if (N.turn.state != TURN_OFF && same_addr(&from, &N.turn.server)) {
      struct sockaddr_in peer;
      int pn = 0;
      /* (from the host: its address in the code, or the one the server saw it at, which the relay was set up to: the two differ behind a
       * carrier-grade NAT, where the code can carry the router's inner address) */
      if (!turn_got(&N.turn, tmp, (int)n, mono(), b, &pn, &peer) || pn > max) continue;
      if (peer.sin_addr.s_addr != N.host.sin_addr.s_addr && !(N.alt.sin_port && peer.sin_addr.s_addr == N.alt.sin_addr.s_addr)) continue;
      if (!same_addr(&peer, &N.turn.peer)) turn_set_peer(&N.turn, &peer); /* (the host's router gave the relay another port: that one's channel) */
      if (!N.relayed && !N.locked) N.relayed = N.locked = 1, fprintf(stderr, "versus: the host is reached through the relay\n");
      if (!N.relayed) continue;
      return pn;
    }
    if (n > max || stun_is(tmp, (int)n)) continue;
    if (getenv("MT3DX_RELAY_NOW") && !N.locked && ntohl(N.host.sin_addr.s_addr) >> 24 != 127) continue; /* (test: nothing direct taken) */
    const int from_host = same_addr(&from, &N.host) || (N.alt.sin_port && same_addr(&from, &N.alt)) || (N.lan.sin_port && same_addr(&from, &N.lan));
    if (!from_host && (N.locked || from.sin_addr.s_addr != N.host.sin_addr.s_addr)) continue; /* (no one else's) */
    if (!N.locked) {
      N.host = from, N.locked = 1;
      if (!N.relayed && N.turn.state != TURN_OFF) fprintf(stderr, "versus: the host is reached directly\n");
    }
    if (N.relayed) continue; /* (the relay's way taken: one way only, the packets would come twice) */
    memcpy(b, tmp, (size_t)n);
    return (int)n;
  }
}

static int rx(unsigned char *b, int max) {
  if (!net_fd_ok(N.fd)) return 0;
  traverse_tick();
  lag_setup();
  if (lag_ms <= 0 && lag_loss <= 0 && lag_stall <= 0) return rx_raw(b, max);
  double t = mono();
  if (lag_stall > 0 && t >= stall_next) {
    stall_until = t + lag_stall * 1e-3 * (0.3 + 0.7 * (double)(rand() % 1000) / 1000.0);
    stall_next = stall_until + 2.0 + 4.0 * (double)(rand() % 1000) / 1000.0;
  }
  unsigned char tmp[2048];
  for (int n; (n = rx_raw(tmp, sizeof tmp)) > 0;) {
    if (lag_loss > 0 && (double)(rand() % 1000) < lag_loss * 10.0) continue;
    if (q_n >= LAGQ) continue;
    int at = (q_head + q_n++) % LAGQ;
    memcpy(Q[at].b, tmp, (size_t)n);
    Q[at].n = n;
    Q[at].due = t + (lag_ms + (lag_jit > 0 ? (double)(rand() % 2001 - 1000) / 1000.0 * lag_jit : 0.0)) * 1e-3;
    if (Q[at].due < stall_until) Q[at].due = stall_until + (double)(rand() % 100) * 1e-4; /* (held through the stall, then out together) */
  }
  for (int i = 0; i < q_n; ++i) { /* (the first that is due: a jitter can put a later one first) */
    int at = (q_head + i) % LAGQ;
    if (Q[at].due > t || Q[at].n > max) continue;
    int n = Q[at].n;
    memcpy(b, Q[at].b, (size_t)n);
    Q[at] = Q[q_head]; /* (the head's place filled by the one leaving: the order of the rest does not matter, each has its time) */
    q_head = (q_head + 1) % LAGQ, q_n--;
    return n;
  }
  return 0;
}

int net_open(const char *host, int port, uint32_t id) {
  net_close();
  memset(St, 0, sizeof St), memset(ema_n, 0, sizeof ema_n), q_n = q_head = 0, rtt = -1, ping_at = log_at = 0, tx_count = 0;
  if (net_sock_init() != 0) return -1;
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)port);
  if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
  net_fd fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (!net_fd_ok(fd)) return -1;
  net_fd_nonblock(fd);
  struct sockaddr_in any;
  memset(&any, 0, sizeof any);
  any.sin_family = AF_INET;
  if (bind(fd, (struct sockaddr *)&any, sizeof any) != 0) {
    net_fd_close(fd);
    return -1;
  }
  memset(&N, 0, sizeof N);
  N.fd = fd;
  N.host = a;
  N.locked = ntohl(a.sin_addr.s_addr) >> 24 == 127; /* (the host on this machine: its own answers only) */
  N.id = id;
  N.last_hello = -1e9;
  return 0;
}

void net_close(void) {
  if (!net_is_open()) return;
  unsigned char b[8];
  head(b, BYE);
  put32(b + 4, N.id);
  for (int i = 0; i < 3; ++i) tx(b, sizeof b); /* (three: one lost would leave this car on the others' roads until the 5 s timeout) */
  turn_stop(&N.turn, send_raw);
  if (net_fd_ok(N.fd)) net_fd_close(N.fd);
  memset(&N, 0, sizeof N);
  N.fd = NET_NOFD;
}

int net_is_open(void) { return net_fd_ok(N.fd); }

static int to_addr(const char *ip, int port, struct sockaddr_in *a) {
  memset(a, 0, sizeof *a);
  a->sin_family = AF_INET, a->sin_port = htons((uint16_t)port);
  return port > 0 && port < 65536 && inet_pton(AF_INET, ip, &a->sin_addr) == 1;
}
static void from_addr(const struct sockaddr_in *a, char ip[16], int *port) {
  inet_ntop(AF_INET, &a->sin_addr, ip, 16);
  *port = ntohs(a->sin_port);
}

void net_stun(const char *ip, int port) {
  if (!net_is_open() || !to_addr(ip, port, &N.stun_srv)) return;
  N.stun_tries = 0, N.stun_at = -1e9;
}
int net_mapped(char ip[16], int *port) {
  if (!N.has_mapped) return 0;
  from_addr(&N.mapped, ip, port);
  return 1;
}
void net_host_alt(const char *ip, int port) {
  struct sockaddr_in a;
  if (net_is_open() && !N.locked && to_addr(ip, port, &a)) N.alt = a;
}
void net_host_lan(const char *ip, int port) {
  struct sockaddr_in a;
  if (net_is_open() && !N.locked && to_addr(ip, port, &a)) N.lan = a, fprintf(stderr, "versus: the host is in this house: its LAN address tried too\n");
}
int net_heard(void) { return N.locked && N.heard; }
void net_relay(const char *ip, int port, const char *user, const char *pass) {
  struct sockaddr_in a;
  if (!net_is_open() || N.locked || !to_addr(ip, port, &a)) return;
  turn_start(&N.turn, &a, user, pass, N.alt.sin_port ? &N.alt : &N.host);
  fprintf(stderr, "versus: asking the relay\n");
}
int net_relay_state(char ip[16], int *port) {
  if (N.turn.state == TURN_READY || N.turn.state == TURN_BINDING) {
    from_addr(&N.turn.relayed, ip, port);
    return 2;
  }
  return N.turn.state == TURN_ALLOCATING ? 1 : N.turn.state == TURN_FAILED ? -1 : 0;
}
int net_relayed(void) { return N.relayed; }

const net_lobby *net_lobby_now(void) { return &N.lobby; }

double net_silence(double now) { return N.heard ? now - N.last_heard : 1e9; }

/* a player record: u32 id, u8 status (lobby only), char name[16], u8 n, profile[n] */
static int read_player(const unsigned char *p, int len, net_player *pl, int with_status) {
  int need = 4 + with_status + NET_NAME + 1;
  if (len < need) return -1;
  memset(pl, 0, sizeof *pl);
  pl->id = get32(p);
  pl->status = with_status ? p[4] : 1;
  memcpy(pl->name, p + 4 + with_status, NET_NAME);
  int n = p[need - 1];
  if (len < need + n) return -1;
  pl->profile_len = n > NET_PROFILE ? NET_PROFILE : n;
  memcpy(pl->profile, p + need, (size_t)pl->profile_len);
  return need + n;
}

static void got(const unsigned char *b, int len, double now) {
  if (len < 4 || b[0] != 'W' || b[1] != 'V' || b[2] != 1) return;
  const unsigned char *p = b + 4;
  len -= 4;
  if (b[3] == RACE || b[3] == RACEZ) {
    unsigned char raw[CAR_LINK_PACKET];
    const unsigned char *pk = p + 5, *tail;
    int tail_n;
    if (len < 5) return;
    uint32_t race = get32(p);
    int pcb = p[4];
    if (race != N.race || pcb < 0 || pcb >= CAR_LINK_MACHINES) return;
    if (b[3] == RACEZ) {
      if (len < 7) return;
      int zn = p[5] | p[6] << 8;
      if (zn < 1 || 7 + zn > len || race_inflate(p + 7, zn, raw) != 0) return; /* (anything that does not give one whole packet: dropped) */
      pk = raw, tail = p + 7 + zn, tail_n = len - 7 - zn;
    } else {
      if (len < 5 + CAR_LINK_PACKET) return;
      tail = p + 5 + CAR_LINK_PACKET, tail_n = len - 5 - CAR_LINK_PACKET;
    }
    uint32_t count = get32(pk + PACKET_COUNT);
    if (N.rx_any[pcb] && (int32_t)(count - N.rx_count[pcb]) < 0) return; /* came in late */
    memcpy(N.rx[pcb], pk, CAR_LINK_PACKET);
    if (tail_n >= 2) { /* (its round trip after the packet; 0xffff not measured yet) */
      int ms = tail[0] | tail[1] << 8;
      N.rx_ping[pcb] = ms == 0xffff ? -1 : ms, N.rx_ping_t[pcb] = mono();
      N.rx_flash[pcb] = tail_n >= 3 && tail[2] & 1;
    }
    N.rx_count[pcb] = count;
    stat_race(pcb, count, mono());
    N.rx_any[pcb] = N.rx_new[pcb] = 1;
    N.last_heard = now, N.heard = 1;
    return;
  }
  if (b[3] == PONG) { /* the host's answer to a PING: the time it carried */
    if (len >= 8) rtt = (double)(uint32_t)((uint32_t)(mono() * 1000.0) - get32(p + 4)) + (lag_ms > 0 ? lag_ms : 0.0); /* (the artificial lag delays what is received: the PING's way out had none, the other direction of a real link has it) */
    return;
  }
  if (b[3] == CLOSED) {
    N.closed = 1;
    return;
  }
  if (b[3] == MOVE) { /* the game moving to another machine (vs_host.c move_to): from the host's address only, as the rest */
    if (len < 6 || 5 + p[4] + 1 > len || p[4] > NET_MOVE_CFG) return;
    const int cl = p[5 + p[4]];
    if (cl >= NET_MOVE_CODE || 6 + p[4] + cl > len) return;
    net_move_t mv;
    memset(&mv, 0, sizeof mv);
    mv.to = get32(p);
    mv.cfg_len = p[4];
    memcpy(mv.cfg, p + 5, (size_t)mv.cfg_len);
    for (int k = 0; k < cl; ++k) {
      const unsigned char c = p[6 + p[4] + k];
      if (c < 0x20 || c > 0x7e) return;
      mv.code[k] = (char)c;
    }
    if (!mv.to) return;
    if (N.move.to != mv.to || strcmp(N.move.code, mv.code)) fprintf(stderr, "versus: the game moves to %08x%s\n", mv.to, mv.code[0] ? ", its game is ready" : "");
    N.move = mv;
    N.last_heard = now;
    return;
  }
  if (b[3] == REFUSED) { /* (from the host's address only: the socket is connected to it) */
    if (len >= 1 && p[0] >= NET_REFUSED_PASSWORD && p[0] <= NET_REFUSED_FULL) N.refused = p[0];
    return;
  }
  if (b[3] == LOBBY) {
    if (len < 9) return;
    net_lobby l;
    memset(&l, 0, sizeof l);
    l.connected = 1;
    l.n = p[0] > NET_PLAYERS ? NET_PLAYERS : p[0];
    l.me = p[1];
    l.host = p[2];
    if (l.n < 1 || l.me >= l.n || l.host >= l.n) return; /* (a lobby naming a place no one is in: from a bad host, thrown away) */
    int at = 9;
    for (int i = 0; i < l.n; ++i) {
      if (at + 1 > len) return;
      int k = read_player(p + at + 1, len - at - 1, &l.player[i], 1);
      if (k < 0) return;
      at += 1 + k;
    }
    N.lobby = l;
    N.last_heard = now, N.heard = 1;
    return;
  }
  if (b[3] == GO) {
    if (len < 12) return;
    net_go g;
    memset(&g, 0, sizeof g);
    g.race = get32(p);
    g.seed = get32(p + 4);
    g.ramp = p[8];
    g.km = p[9];
    g.n = p[10] > NET_PLAYERS ? NET_PLAYERS : p[10];
    g.pcb = p[11];
    if (g.n < 1 || g.pcb >= g.n || (g.ramp & 0x1f) >= NET_RAMPS || g.km < 1 || g.km > 99) return; /* (the numbers the race indexes with, checked here once; the ramp's top bit is the night zone, bit 6 the host's TIME LIMIT off, bit 5 its GO ALL OUT) */
    if (g.race == N.go.race || g.race == N.race) return; /* said again */
    int at = 12;
    for (int i = 0; i < g.n; ++i) {
      if (at + 1 > len) return;
      int pcb = p[at];
      net_player pl;
      int k = read_player(p + at + 1, len - at - 1, &pl, 0);
      if (k < 0 || pcb >= NET_PLAYERS) return;
      g.player[pcb] = pl;
      at += 1 + k;
    }
    if (at < len) g.song = p[at]; /* after the machines: a newer host's */
    if (at + 1 < len) g.rules = p[at + 1]; /* (the density is held to its range by car_set_vs_traffic) */
    N.go = g;
    N.go_new = 1;
    N.last_heard = now, N.heard = 1;
  }
}

void net_poll(double now, int status, const char *name, const unsigned char *profile, int profile_len) {
  if (!net_is_open()) return;
  N.now = now;
  unsigned char b[2048];
  for (int n; (n = rx(b, sizeof b)) > 0;) got(b, n, now);
  double mt = mono();
  if (mt - ping_at >= 1.0) { /* (the round trip to the host, once a second) */
    unsigned char pg[12];
    ping_at = mt;
    head(pg, PING);
    put32(pg + 4, N.id);
    put32(pg + 8, (uint32_t)(mt * 1000.0));
    tx(pg, sizeof pg);
  }
  stat_log(mt);
  /* twice a second, and at once on a new status (the area vote's card) */
  if (now - N.last_hello < HELLO_EVERY && status == N.last_status) return;
  N.last_hello = now;
  N.last_status = status;
  int pl = profile_len < 0 ? 0 : profile_len > NET_PROFILE ? NET_PROFILE : profile_len;
  unsigned char h[4 + 4 + 1 + NET_NAME + 1 + NET_PROFILE + NET_PASS];
  head(h, HELLO);
  put32(h + 4, N.id);
  h[8] = (unsigned char)status;
  memset(h + 9, 0, NET_NAME);
  if (name) memcpy(h + 9, name, strlen(name) < NET_NAME ? strlen(name) : NET_NAME);
  h[9 + NET_NAME] = (unsigned char)pl;
  if (pl) memcpy(h + 10 + NET_NAME, profile, (size_t)pl);
  memcpy(h + 10 + NET_NAME + pl, N.pass, NET_PASS); /* (the password after the profile: protocol 180; an older host reads up to the profile) */
  tx(h, 10 + NET_NAME + pl + NET_PASS);
}

void net_start(int ramp, int km, int song, int rules) {
  if (!net_is_open()) return;
  unsigned char b[8];
  head(b, START);
  b[4] = (unsigned char)ramp;
  b[5] = (unsigned char)km;
  b[6] = (unsigned char)song;
  b[7] = (unsigned char)rules;
  tx(b, sizeof b);
}

int net_host_closed(void) { return N.closed; }
int net_refused(void) { return N.refused; }
void net_set_password(const char *pass) {
  memset(N.pass, 0, sizeof N.pass);
  for (int i = 0; pass && pass[i] && i < NET_PASS; ++i) N.pass[i] = pass[i] >= 'a' && pass[i] <= 'z' ? (char)(pass[i] - 32) : pass[i];
}

int net_take_go(net_go *go) {
  if (!N.go_new) return 0;
  N.go_new = 0;
  *go = N.go;
  /* the race's packets from now on */
  N.race = N.go.race;
  memset(N.rx_new, 0, sizeof N.rx_new);
  memset(N.rx_any, 0, sizeof N.rx_any);
  for (int k = 0; k < CAR_LINK_MACHINES; ++k) N.rx_ping[k] = -1;
  tot_n = tot_lost = tot_late = 0, tot_gap_max = 0; /* (the statistics of this race) */
  /* The clock comparison starts over with the race. It kept the last race's: this machine's last frame (tx_count, 12008 at the end of a 3-minute race) against the host's new
   * race's first packets (frame 0) made it "12007 frames ahead", the versus' clock correction dropped every step, and a machine that takes no step sends no packet that would
   * set tx_count right: the race stood still at its start on both machines, for ever (whenever the host's first packet came before this machine's own). */
  memset(St, 0, sizeof St), memset(ema_n, 0, sizeof ema_n), memset(ema, 0, sizeof ema), tx_count = 0;
  return 1;
}

void net_race_send(const unsigned char *packet, int len) {
  if (!net_is_open() || !N.race || len > CAR_LINK_PACKET) return;
  unsigned char b[4 + 7 + CAR_LINK_PACKET + 3];
  put32(b + 4, N.race);
  b[8] = (unsigned char)N.go.pcb;
  if (len >= PACKET_COUNT + 4) tx_count = get32(packet + PACKET_COUNT); /* (this machine's frame, to measure the others' packets' age by) */
  { /* test: MT3DX_VSBADPKT: a packet in 50 with its place not a number and one in 50 with it 50 km away (the others drop them: car.c link_plausible).
     * (A packet every other frame instead of each was tried, Dec 20: the arcade's link stops the race at its countdown without one a frame.) */
    if (getenv("MT3DX_VSBADPKT") && len == CAR_LINK_PACKET && (tx_count % 50u == 0u || tx_count % 50u == 25u)) {
      static unsigned char bad[CAR_LINK_PACKET];
      memcpy(bad, packet, CAR_LINK_PACKET);
      float v;
      memcpy(&v, bad + 0x220 + 4, 4);
      v = tx_count % 50u == 0u ? NAN : v + 5.0e7f;
      memcpy(bad + 0x220 + 4, &v, 4);
      packet = bad;
    }
  }
  int ms = rtt < 0 ? 0xffff : rtt > 60000.0 ? 60000 : (int)(rtt + 0.5);
  /* RACEZ: the car link packet deflated (a fifth to a third of its 632 bytes: most of it is zeros or stays the same), each on its own, so a lost
   * one costs nothing more. A 3-player host sends four of these a frame: 1.2 Mbit/s up as RACE, which filled slow uploads (the to-do's ping spikes) */
  int zn = len == CAR_LINK_PACKET ? race_deflate(packet, b + 11, CAR_LINK_PACKET - 1) : 0, at;
  if (zn > 0) {
    head(b, RACEZ);
    b[9] = (unsigned char)zn, b[10] = (unsigned char)(zn >> 8);
    at = 11 + zn;
  } else { /* (it would not shrink: as it is) */
    head(b, RACE);
    memcpy(b + 9, packet, (size_t)len);
    at = 9 + len;
  }
  b[at] = (unsigned char)ms, b[at + 1] = (unsigned char)(ms >> 8); /* (this machine's round trip to the host, for the others' HUD) */
  b[at + 2] = (unsigned char)tx_flash; /* (and whether its headlights are flashing off) */
  tx(b, at + 3);
}

void net_race_receive(void) {
  if (!net_is_open()) return;
  unsigned char b[2048];
  for (int n; (n = rx(b, sizeof b)) > 0;) got(b, n, N.now);
  stat_log(mono());
  for (int k = 0; k < CAR_LINK_MACHINES; ++k)
    if (N.rx_new[k]) {
      car_link_deliver(k, N.rx[k], CAR_LINK_PACKET);
      N.rx_new[k] = 0;
    }
}

/* ---- the LAN's games: a DISCOVER to the Wi-Fi's broadcast address (and the loopback, for a
 * host on this machine: the harness) every SCAN_EVERY s, each host's OFFER kept till it has
 * been quiet SCAN_GONE s */
static struct {
  net_fd fd;
  double last;
  net_found found[NET_FOUND];
  int n;
} S = { .fd = NET_NOFD };

void net_scan(double now, int on) {
  if (!on) {
    if (net_fd_ok(S.fd)) net_fd_close(S.fd);
    memset(&S, 0, sizeof S);
    S.fd = NET_NOFD;
    return;
  }
  if (!net_fd_ok(S.fd)) {
    if (net_sock_init() != 0) return;
    S.fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (!net_fd_ok(S.fd)) return;
    int one = 1;
    setsockopt(S.fd, SOL_SOCKET, SO_BROADCAST, NET_SOCKOPT(&one), sizeof one);
    net_fd_nonblock(S.fd);
    S.last = -1e9;
  }
  unsigned char b[256];
  for (;;) {
    struct sockaddr_in from;
    net_len al = sizeof from;
    net_ssize n = recvfrom(S.fd, (char *)b, sizeof b, 0, (struct sockaddr *)&from, &al);
    if (n <= 0) break;
    if (n < 9 + NET_NAME || b[0] != 'W' || b[1] != 'V' || b[2] != 1 || b[3] != OFFER) continue;
    char ip[16] = { 0 };
    if (!inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip)) continue;
    uint32_t id = get32(b + 5 + NET_NAME);
    int k = 0;
    while (k < S.n && S.found[k].id != id) k++;
    if (k == S.n) {
      if (S.n >= NET_FOUND) continue;
      S.n++;
      memset(&S.found[k], 0, sizeof S.found[k]);
    }
    net_found *f = &S.found[k];
    /* (the loopback's answer only till the Wi-Fi's comes) */
    int loop = from.sin_addr.s_addr == htonl(INADDR_LOOPBACK);
    if (!f->ip[0] || !loop) memcpy(f->ip, ip, sizeof f->ip);
    f->id = id;
    f->port = ntohs(from.sin_port); /* (the host answers from its own port, which may not be the usual one) */
    memcpy(f->name, b + 5, NET_NAME);
    f->name[NET_NAME] = 0;
    f->n = b[4];
    f->seen = now;
  }
  for (int k = S.n - 1; k >= 0; --k)
    if (now - S.found[k].seen > SCAN_GONE) memmove(&S.found[k], &S.found[k + 1], sizeof S.found[0] * (size_t)(--S.n - k));
  if (now - S.last < SCAN_EVERY) return;
  S.last = now;
  unsigned char d[4];
  head(d, DISCOVER);
  struct sockaddr_in to;
  memset(&to, 0, sizeof to);
  to.sin_family = AF_INET;
  /* (255.255.255.255 leaves by one adapter only, Windows' first: each network's own broadcast address too, a VPN's (Radmin, Hamachi) among them, issue 107) */
  uint32_t ip[16], mask[16], bc[17];
  int nif = net_ifs(ip, mask, 16), nbc = 0;
  bc[nbc++] = INADDR_BROADCAST;
  for (int k = 0; k < nif; ++k) {
    if (!mask[k] || mask[k] == 0xffffffffu) continue; /* (a /32: no network to look in) */
    uint32_t a = ip[k] | ~mask[k];
    int dup = 0;
    for (int j = 0; j < nbc; ++j) dup |= bc[j] == a;
    if (!dup) bc[nbc++] = a;
  }
  for (int p = 0; p < NET_PORT_TRIES; ++p) { /* (a host on another port than the usual, its own taken: the ports it tries) */
    to.sin_port = htons((uint16_t)(NET_PORT + p));
    for (int j = 0; j < nbc; ++j) {
      to.sin_addr.s_addr = htonl(bc[j]);
      sendto(S.fd, (const char *)d, sizeof d, 0, (struct sockaddr *)&to, sizeof to);
    }
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(S.fd, (const char *)d, sizeof d, 0, (struct sockaddr *)&to, sizeof to);
  }
}

int net_found_list(net_found *out, int max) {
  int n = S.n < max ? S.n : max;
  memcpy(out, S.found, sizeof out[0] * (size_t)n);
  return n;
}

/* ---- the room code: a game's address and port. For one of the online host's ports (NET_ROOM_PORT) the address and the port's number in 40 bits,
 * 8 characters of Crockford's base 32 (no I, L, O or U: an I or L typed is a 1, an O a 0), shown XXXX-XXXX; for any other port (a router that
 * mapped another) the older 15 digits (ip * 65536 + port), which still parse. An address typed with its dots is the usual port's, or :port's */
static const char ROOM32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
void net_room_code(const char *ip, int port, char out[24]) {
  struct in_addr a;
  if (inet_pton(AF_INET, ip, &a) != 1) {
    out[0] = 0;
    return;
  }
  int k = (port - NET_ROOM_PORT(0)) / 157;
  if (k >= 0 && k < 256 && NET_ROOM_PORT(k) == port) {
    unsigned long long v = ((unsigned long long)ntohl(a.s_addr) << 8) | (unsigned)k;
    for (int i = 7; i >= 0; --i, v >>= 5) out[i] = ROOM32[v & 31];
    out[8] = 0;
    return;
  }
  unsigned long long v = ((unsigned long long)ntohl(a.s_addr) << 16) | (unsigned)(port & 0xffff);
  snprintf(out, 24, "%015llu", v);
}

/* a letter code's character's value, -1 none */
static int room32(char c) {
  if (c >= 'a' && c <= 'z') c = (char)(c - 32);
  if (c == 'I' || c == 'L') c = '1';
  if (c == 'O') c = '0';
  const char *p = c ? strchr(ROOM32, c) : NULL;
  return p ? (int)(p - ROOM32) : -1;
}

int net_has_network(void) {
  uint32_t ip[8], mask[8];
  if (net_sock_init() != 0) return 0;
  return net_ifs(ip, mask, 8) > 0;
}

int net_room_parse(const char *in, char ip[16], int *port) {
  char text[48];
  int n = 0;
  for (const char *s = in; *s && n < (int)sizeof text - 1; ++s)
    if (*s != ' ' && *s != '-') text[n++] = *s; /* (the code's dash, spaces) */
  text[n] = 0;
  if (strchr(text, '.')) {
    char addr[24];
    int p = NET_PORT;
    const char *colon = strchr(text, ':');
    size_t al = colon ? (size_t)(colon - text) : strlen(text);
    if (al >= sizeof addr) return -1;
    memcpy(addr, text, al);
    addr[al] = 0;
    if (colon) {
      p = 0;
      for (const char *s = colon + 1; *s; ++s) {
        if (*s < '0' || *s > '9' || p > 65535) return -1;
        p = p * 10 + (*s - '0');
      }
      if (p < 1 || p > 65535) return -1;
    }
    struct in_addr a;
    if (inet_pton(AF_INET, addr, &a) != 1) return -1;
    snprintf(ip, 16, "%s", addr);
    *port = p;
    return 0;
  }
  if (n == 8) { /* a letter code */
    unsigned long long v = 0;
    for (int i = 0; i < 8; ++i) {
      int d = room32(text[i]);
      if (d < 0) return -1;
      v = v << 5 | (unsigned)d;
    }
    struct in_addr a;
    a.s_addr = htonl((uint32_t)(v >> 8));
    if (!inet_ntop(AF_INET, &a, ip, 16)) return -1;
    *port = NET_ROOM_PORT((int)(v & 255));
    return 0;
  }
  if (n < 10 || n > 15) return -1;
  unsigned long long v = 0;
  for (int i = 0; i < n; ++i) {
    if (text[i] < '0' || text[i] > '9') return -1;
    v = v * 10 + (unsigned)(text[i] - '0');
  }
  if (v >> 48) return -1;
  struct in_addr a;
  a.s_addr = htonl((uint32_t)(v >> 16));
  if (!inet_ntop(AF_INET, &a, ip, 16)) return -1;
  *port = (int)(v & 0xffff);
  return *port > 0 ? 0 : -1;
}

/* a random number from the system (RtlGenRandom on Windows, /dev/urandom elsewhere); the clock and the process's id only if that fails */
#ifdef _WIN32
BOOLEAN WINAPI SystemFunction036(PVOID buffer, ULONG length);
#endif
uint32_t net_random32(void) {
  uint32_t v = 0;
  int ok = 0;
#ifdef _WIN32
  ok = SystemFunction036(&v, sizeof v) != 0;
#else
  FILE *f = fopen("/dev/urandom", "rb");
  if (f) {
    ok = fread(&v, sizeof v, 1, f) == 1;
    fclose(f);
  }
#endif
  if (!ok) v = (uint32_t)time(NULL) * 2654435761u ^ (uint32_t)clock();
  return v ? v : 1;
}

/* ---- the log's privacy: a log is attached to bug reports in public, so what could identify a player is taken out of it: public IPv4 addresses (a room code is a public
 * address in 15 digits), room codes, and the user's name in a path (C:\Users\name\...). Private LAN addresses (192.168.x.x, 10.x.x.x, 172.16-31.x.x, 169.254.x.x, 127.x.x.x) stay:
 * they say nothing about who the player is and are what a LAN problem is diagnosed from. The platforms scrub the last run's log file at the start (a crashed run too) and
 * their own at a clean exit (log_scrub_file); the log lines that name an address are masked where they are written (log_mask_ip) as well. ---- */
static int ip_is_private(int a, int b) {
  return a == 10 || a == 127 || a == 0 || a >= 224 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b <= 31) || (a == 169 && b == 254) || (a == 100 && b >= 64 && b <= 127);
}

/* a dotted address at in[i..]: its length (0 if not one), its first two numbers */
static int ip_at(const char *in, int i, int *a, int *b) {
  int v[4], k = i;
  for (int part = 0; part < 4; ++part) {
    int d = 0, n = 0;
    while (in[k] >= '0' && in[k] <= '9' && d < 4) n = n * 10 + (in[k++] - '0'), ++d;
    if (d < 1 || d > 3 || n > 255) return 0;
    v[part] = n;
    if (part < 3) {
      if (in[k] != '.') return 0;
      ++k;
    }
  }
  if (in[k] >= '0' && in[k] <= '9') return 0;
  if (in[k] == '.' && in[k + 1] >= '0' && in[k + 1] <= '9') return 0; /* (a longer version number) */
  *a = v[0], *b = v[1];
  return k - i;
}

static int digits_at(const char *in, int i, int n) {
  for (int k = 0; k < n; ++k)
    if (in[i + k] < '0' || in[i + k] > '9') return 0;
  return 1;
}
/* a letter room code as shown, XXXX-XXXX (capitals and digits of its alphabet) */
static int code32_at(const char *in, int i) {
  for (int k = 0; k < 9; ++k)
    if (k == 4 ? in[i + k] != '-' : !in[i + k] || !strchr(ROOM32, in[i + k])) return 0;
  char e = in[i + 9];
  return !((e >= '0' && e <= '9') || (e >= 'A' && e <= 'Z') || (e >= 'a' && e <= 'z'));
}

/* one line scrubbed into out (at most cap - 1 bytes) */
static void scrub_line(const char *in, char *out, size_t cap) {
  size_t o = 0;
  int n = (int)strlen(in);
  for (int i = 0; i < n && o + 24 < cap;) {
    char prev = i ? in[i - 1] : ' ';
    int word_start = !((prev >= '0' && prev <= '9') || prev == '.' || (prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z'));
    if (word_start && code32_at(in, i)) {
      o += (size_t)snprintf(out + o, cap - o, "[room code hidden]");
      i += 9;
      continue;
    }
    if (word_start && in[i] >= '0' && in[i] <= '9') {
      /* a room code: 5-5-5 digits, or 15 (a letter one: above) */
      if (digits_at(in, i, 5) && in[i + 5] == '-' && digits_at(in, i + 6, 5) && in[i + 11] == '-' && digits_at(in, i + 12, 5) && !(in[i + 17] >= '0' && in[i + 17] <= '9')) {
        o += (size_t)snprintf(out + o, cap - o, "[room code hidden]");
        i += 17;
        continue;
      }
      if (digits_at(in, i, 15) && !(in[i + 15] >= '0' && in[i + 15] <= '9')) {
        o += (size_t)snprintf(out + o, cap - o, "[room code hidden]");
        i += 15;
        continue;
      }
      int a = 0, b = 0, len = ip_at(in, i, &a, &b);
      if (len && !ip_is_private(a, b)) {
        o += (size_t)snprintf(out + o, cap - o, "[public ip hidden]");
        i += len;
        continue;
      }
    }
    /* Users\name or Users/name: the name hidden */
    if ((in[i] == 'U' || in[i] == 'u') && !strncmp(in + i + 1, "sers", 4) && (in[i + 5] == '\\' || in[i + 5] == '/')) {
      out[o++] = in[i];
      memcpy(out + o, "sers", 4), o += 4;
      out[o++] = in[i + 5];
      int k = i + 6;
      while (in[k] && in[k] != '\\' && in[k] != '/' && in[k] != '"' && in[k] != '\'' && in[k] != ' ' && in[k] != '\n' && in[k] != '\r') ++k;
      if (k > i + 6) o += (size_t)snprintf(out + o, cap - o, "<user>");
      i = k;
      continue;
    }
    out[o++] = in[i++];
  }
  out[o] = 0;
}

/* a log file scrubbed in place (a missing one is left alone); 0 when done */
int log_scrub_file(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (size <= 0 || size > 64L * 1024 * 1024) {
    fclose(f);
    return -1;
  }
  char *text = malloc((size_t)size + 1);
  if (!text || fread(text, 1, (size_t)size, f) != (size_t)size) {
    free(text);
    fclose(f);
    return -1;
  }
  fclose(f);
  text[size] = 0;
  char tmp[1300];
  snprintf(tmp, sizeof tmp, "%s.scrub", path);
  FILE *out = fopen(tmp, "wb");
  if (!out) {
    free(text);
    return -1;
  }
  char line[2048], clean[4096];
  for (char *p = text; *p;) {
    char *e = strchr(p, '\n');
    size_t len = e ? (size_t)(e - p) : strlen(p);
    if (len >= sizeof line) len = sizeof line - 1;
    memcpy(line, p, len);
    line[len] = 0;
    scrub_line(line, clean, sizeof clean);
    fputs(clean, out);
    if (e) fputc('\n', out);
    p = e ? e + 1 : p + strlen(p);
  }
  fclose(out);
  free(text);
  remove(path);
  return rename(tmp, path);
}

/* an address for a log line: kept if it is a private one, else hidden */
void log_mask_ip(const char *ip, char out[24]) {
  int a = 0, b = 0;
  if (ip && ip_at(ip, 0, &a, &b) && ip_is_private(a, b)) snprintf(out, 24, "%.20s", ip);
  else snprintf(out, 24, "[public ip hidden]");
}

int net_move(net_move_t *m) {
  if (!net_is_open() || !N.move.to) return 0;
  *m = N.move;
  return 1;
}

void net_send_code(int port, const char *code) {
  if (!net_is_open()) return;
  unsigned char b[4 + 3 + NET_MOVE_CODE];
  const size_t cl = code ? strlen(code) : 0;
  if (cl >= NET_MOVE_CODE) return;
  head(b, CODE);
  b[4] = (unsigned char)port, b[5] = (unsigned char)(port >> 8), b[6] = (unsigned char)cl;
  memcpy(b + 7, code, cl);
  tx(b, 7 + (int)cl);
}
