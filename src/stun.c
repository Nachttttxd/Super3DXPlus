/* STUN and TURN on a game socket: see stun.h. */
#include "stun.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"

#define COOKIE 0x2112A442u
enum { BINDING = 0x001, ALLOCATE = 0x003, REFRESH = 0x004, SEND = 0x006, DATA = 0x007, CHANNEL_BIND = 0x009 };
enum { A_MAPPED = 0x0001, A_USERNAME = 0x0006, A_INTEGRITY = 0x0008, A_ERROR = 0x0009, A_CHANNEL = 0x000C, A_LIFETIME = 0x000D, A_PEER = 0x0012,
       A_DATA = 0x0013, A_REALM = 0x0014, A_NONCE = 0x0015, A_RELAYED = 0x0016, A_TRANSPORT = 0x0019, A_XMAPPED = 0x0020 };
#define LIFETIME 600     /* the allocation's (s), refreshed at half */
#define BIND_REFRESH 240 /* a channel lasts 600 s, its permission 300: both kept up from here */
#define RETRY 0.5
#define TRIES 8

/* ---- SHA-1, MD5 and HMAC-SHA1 (the long-term credential's key and MESSAGE-INTEGRITY) ---- */
static uint32_t rol(uint32_t x, int n) { return x << n | x >> (32 - n); }

static void sha1(const unsigned char *m, size_t len, unsigned char out[20]) {
  uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
  const size_t total = ((len + 8) / 64 + 1) * 64;
  for (size_t off = 0; off < total; off += 64) {
    unsigned char blk[64];
    for (int i = 0; i < 64; ++i) {
      const size_t at = off + (size_t)i;
      blk[i] = at < len ? m[at] : at == len ? 0x80 : 0;
    }
    if (off + 64 == total)
      for (int i = 0; i < 8; ++i) blk[63 - i] = (unsigned char)((uint64_t)len * 8 >> (8 * i));
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
      else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
      else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
      else f = b ^ c ^ d, k = 0xCA62C1D6;
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d, d = c, c = rol(b, 30), b = a, a = t;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
  }
  for (int i = 0; i < 20; ++i) out[i] = (unsigned char)(h[i / 4] >> (24 - 8 * (i % 4)));
}

static void md5(const unsigned char *m, size_t len, unsigned char out[16]) {
  static const uint32_t K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122,
    0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6,
    0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60,
    0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039,
    0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
  static const int R[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                             4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };
  uint32_t h[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
  const size_t total = ((len + 8) / 64 + 1) * 64;
  for (size_t off = 0; off < total; off += 64) {
    unsigned char blk[64];
    for (int i = 0; i < 64; ++i) {
      const size_t at = off + (size_t)i;
      blk[i] = at < len ? m[at] : at == len ? 0x80 : 0;
    }
    if (off + 64 == total)
      for (int i = 0; i < 8; ++i) blk[56 + i] = (unsigned char)((uint64_t)len * 8 >> (8 * i));
    uint32_t w[16];
    for (int i = 0; i < 16; ++i) w[i] = blk[4 * i] | (uint32_t)blk[4 * i + 1] << 8 | (uint32_t)blk[4 * i + 2] << 16 | (uint32_t)blk[4 * i + 3] << 24;
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 64; ++i) {
      uint32_t f;
      int g;
      if (i < 16) f = (b & c) | (~b & d), g = i;
      else if (i < 32) f = (d & b) | (~d & c), g = (5 * i + 1) % 16;
      else if (i < 48) f = b ^ c ^ d, g = (3 * i + 5) % 16;
      else f = c ^ (b | ~d), g = (7 * i) % 16;
      const uint32_t t = d;
      d = c, c = b, b = b + rol(a + f + K[i] + w[g], R[i]), a = t;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d;
  }
  for (int i = 0; i < 16; ++i) out[i] = (unsigned char)(h[i / 4] >> (8 * (i % 4)));
}

static void hmac_sha1(const unsigned char *key, size_t klen, const unsigned char *m, size_t len, unsigned char out[20]) {
  unsigned char k[64] = { 0 }, ipad[64], opad[64], inner[20];
  if (klen > 64) sha1(key, klen, k);
  else memcpy(k, key, klen);
  for (int i = 0; i < 64; ++i) ipad[i] = k[i] ^ 0x36, opad[i] = k[i] ^ 0x5c;
  unsigned char *buf = malloc(64 + len > 84 ? 64 + len : 84);
  if (!buf) return;
  memcpy(buf, ipad, 64), memcpy(buf + 64, m, len);
  sha1(buf, 64 + len, inner);
  memcpy(buf, opad, 64), memcpy(buf + 64, inner, 20);
  sha1(buf, 84, out);
  free(buf);
}

/* ---- messages ---- */
static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8), p[1] = (unsigned char)v; }
static unsigned get16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static void put32be(unsigned char *p, uint32_t v) { p[0] = (unsigned char)(v >> 24), p[1] = (unsigned char)(v >> 16), p[2] = (unsigned char)(v >> 8), p[3] = (unsigned char)v; }

typedef struct {
  unsigned char b[1400];
  int n;
} msg;

static void m_head(msg *m, unsigned type, const unsigned char tid[12]) {
  put16(m->b, type), put16(m->b + 2, 0), put32be(m->b + 4, COOKIE);
  memcpy(m->b + 8, tid, 12);
  m->n = 20;
}
static void m_attr(msg *m, unsigned type, const void *v, int len) {
  if (m->n + 4 + len + 3 > (int)sizeof m->b) return;
  put16(m->b + m->n, type), put16(m->b + m->n + 2, (unsigned)len);
  memcpy(m->b + m->n + 4, v, (size_t)len);
  m->n += 4 + len;
  while (m->n & 3) m->b[m->n++] = 0;
  put16(m->b + 2, (unsigned)(m->n - 20));
}
static void m_xaddr(msg *m, unsigned type, const struct sockaddr_in *a) {
  unsigned char v[8] = { 0, 1 };
  const uint16_t port = ntohs(a->sin_port);
  const uint32_t ip = ntohl(a->sin_addr.s_addr);
  put16(v + 2, port ^ (COOKIE >> 16));
  put32be(v + 4, ip ^ COOKIE);
  m_attr(m, type, v, 8);
}
/* USERNAME, REALM, NONCE and MESSAGE-INTEGRITY last */
static void m_auth(msg *m, const turn_client *t) {
  m_attr(m, A_USERNAME, t->user, (int)strlen(t->user));
  m_attr(m, A_REALM, t->realm, (int)strlen(t->realm));
  m_attr(m, A_NONCE, t->nonce, t->nonce_len);
  put16(m->b + 2, (unsigned)(m->n - 20 + 24)); /* (the length counts the integrity attribute while it is worked out) */
  unsigned char mac[20];
  hmac_sha1(t->key, 16, m->b, (size_t)m->n, mac);
  m_attr(m, A_INTEGRITY, mac, 20);
}

static void new_tid(unsigned char tid[12]) {
  for (int i = 0; i < 12; i += 4) {
    const uint32_t r = net_random32();
    memcpy(tid + i, &r, 4);
  }
}

int stun_is(const unsigned char *b, int len) {
  return len >= 20 && (b[0] & 0xc0) == 0 && b[4] == 0x21 && b[5] == 0x12 && b[6] == 0xa4 && b[7] == 0x42;
}

/* an attribute of a STUN message: its value and length, or NULL */
static const unsigned char *attr(const unsigned char *b, int len, unsigned type, int *alen) {
  int end = 20 + (int)get16(b + 2);
  if (end > len) end = len;
  for (int at = 20; at + 4 <= end;) {
    const int t = (int)get16(b + at), l = (int)get16(b + at + 2);
    if (at + 4 + l > end) break;
    if ((unsigned)t == type) {
      if (alen) *alen = l;
      return b + at + 4;
    }
    at += 4 + ((l + 3) & ~3);
  }
  return NULL;
}
static int xaddr(const unsigned char *v, int l, int xored, struct sockaddr_in *out) {
  if (!v || l < 8 || v[1] != 1) return 0;
  uint16_t port = (uint16_t)get16(v + 2);
  uint32_t ip = (uint32_t)v[4] << 24 | (uint32_t)v[5] << 16 | (uint32_t)v[6] << 8 | v[7];
  if (xored) port ^= (uint16_t)(COOKIE >> 16), ip ^= COOKIE;
  memset(out, 0, sizeof *out);
  out->sin_family = AF_INET, out->sin_port = htons(port), out->sin_addr.s_addr = htonl(ip);
  return 1;
}

int stun_binding(unsigned char out[20], unsigned char tid[12]) {
  msg m;
  new_tid(tid);
  m_head(&m, BINDING, tid);
  memcpy(out, m.b, 20);
  return 20;
}

int stun_binding_got(const unsigned char *b, int len, const unsigned char tid[12], struct sockaddr_in *out) {
  if (len < 20 || get16(b) != 0x0101 || memcmp(b + 8, tid, 12)) return 0;
  int l = 0;
  const unsigned char *v = attr(b, len, A_XMAPPED, &l);
  if (v) return xaddr(v, l, 1, out);
  v = attr(b, len, A_MAPPED, &l);
  return v ? xaddr(v, l, 0, out) : 0;
}

/* ---- TURN ---- */
static void fail(turn_client *t, const char *why) {
  t->state = TURN_FAILED, t->pending = 0;
  snprintf(t->why, sizeof t->why, "%s", why);
  fprintf(stderr, "relay: %s\n", why);
}

void turn_start(turn_client *t, const struct sockaddr_in *server, const char *user, const char *pass, const struct sockaddr_in *peer) {
  memset(t, 0, sizeof *t);
  t->server = *server, t->peer = *peer;
  snprintf(t->user, sizeof t->user, "%s", user);
  snprintf(t->pass, sizeof t->pass, "%s", pass);
  t->state = TURN_ALLOCATING, t->channel = 0x4000;
}

void turn_set_peer(turn_client *t, const struct sockaddr_in *peer) {
  if (t->peer.sin_addr.s_addr == peer->sin_addr.s_addr && t->peer.sin_port == peer->sin_port) return;
  t->peer = *peer;
  t->channel = (uint16_t)(t->channel < 0x4ffe ? t->channel + 1 : 0x4000); /* (a channel is bound to one address for its life: a new one) */
  if (t->state == TURN_READY || t->state == TURN_BINDING) t->state = TURN_BINDING, t->bind_at = 0, t->pending = 0;
}

static void request(turn_client *t, unsigned kind, double now, stun_send_fn send, int fresh) {
  msg m;
  if (fresh) new_tid(t->tid), t->tries = 0;
  m_head(&m, kind, t->tid);
  if (kind == ALLOCATE) {
    const unsigned char udp[4] = { 17, 0, 0, 0 };
    m_attr(&m, A_TRANSPORT, udp, 4);
    unsigned char life[4];
    put32be(life, LIFETIME);
    m_attr(&m, A_LIFETIME, life, 4);
  } else if (kind == REFRESH) {
    unsigned char life[4];
    put32be(life, t->state == TURN_OFF ? 0 : LIFETIME);
    m_attr(&m, A_LIFETIME, life, 4);
  } else if (kind == CHANNEL_BIND) {
    unsigned char ch[4] = { 0 };
    put16(ch, t->channel);
    m_attr(&m, A_CHANNEL, ch, 4);
    m_xaddr(&m, A_PEER, &t->peer);
  }
  if (t->nonce_len) m_auth(&m, t);
  send(&t->server, m.b, m.n);
  t->pending = 1, t->kind = (int)kind, t->sent = now, t->tries++;
}

void turn_tick(turn_client *t, double now, stun_send_fn send) {
  if (t->state == TURN_OFF || t->state == TURN_FAILED) return;
  if (t->pending) {
    if (now - t->sent < RETRY * (t->tries < 4 ? 1 : 2)) return;
    if (t->tries >= TRIES) {
      fail(t, t->kind == ALLOCATE ? "NO ANSWER FROM THE RELAY" : "THE RELAY STOPPED ANSWERING");
      return;
    }
    request(t, (unsigned)t->kind, now, send, 0); /* (the same transaction again) */
    return;
  }
  if (t->state == TURN_ALLOCATING) request(t, ALLOCATE, now, send, 1);
  else if (t->state == TURN_BINDING || now - t->bind_at > BIND_REFRESH) request(t, CHANNEL_BIND, now, send, 1);
  else if (now - t->alloc_at > LIFETIME / 2) request(t, REFRESH, now, send, 1);
}

int turn_got(turn_client *t, const unsigned char *b, int len, double now, unsigned char *out, int *n, struct sockaddr_in *from) {
  if (t->state == TURN_OFF) return 0;
  if (len >= 4 && b[0] >= 0x40 && b[0] <= 0x7f) { /* ChannelData: the peer's packet on its channel */
    const int l = (int)get16(b + 2);
    if ((uint16_t)get16(b) != t->channel || l > len - 4) return 0;
    memcpy(out, b + 4, (size_t)l);
    *n = l, *from = t->peer;
    return 1;
  }
  if (len < 20) return 0;
  const unsigned type = get16(b), method = (type & 0x000f) | ((type & 0x00e0) >> 1) | ((type & 0x3e00) >> 2), cls = (type & 0x0110);
  if (cls == 0x0010 && method == DATA) { /* a Data indication: a peer not on the channel (the host seen at another port) */
    int pl = 0, dl = 0;
    const unsigned char *pv = attr(b, len, A_PEER, &pl), *dv = attr(b, len, A_DATA, &dl);
    if (!pv || !dv || !xaddr(pv, pl, 1, from)) return 0;
    memcpy(out, dv, (size_t)dl);
    *n = dl;
    return 1;
  }
  if (!t->pending || memcmp(b + 8, t->tid, 12)) return 0;
  t->pending = 0;
  if (cls == 0x0110) { /* an error */
    int el = 0;
    const unsigned char *ev = attr(b, len, A_ERROR, &el);
    const int code = ev && el >= 4 ? ev[2] * 100 + ev[3] : 0;
    int rl = 0, nl = 0;
    const unsigned char *rv = attr(b, len, A_REALM, &rl), *nv = attr(b, len, A_NONCE, &nl);
    if ((code == 401 || code == 438) && nv && t->auth_tries++ < 4) { /* the credentials asked for (or a new nonce): the same again, signed */
      if (rv && rl < (int)sizeof t->realm) {
        memcpy(t->realm, rv, (size_t)rl), t->realm[rl] = 0;
        char kin[400];
        const int kl = snprintf(kin, sizeof kin, "%s:%s:%s", t->user, t->realm, t->pass);
        md5((const unsigned char *)kin, (size_t)(kl < (int)sizeof kin ? kl : (int)sizeof kin - 1), t->key);
      }
      if (nl <= (int)sizeof t->nonce) memcpy(t->nonce, nv, (size_t)nl), t->nonce_len = nl;
      return 0; /* (sent again, signed, at the next tick: nothing pending) */
    }
    char why[48];
    snprintf(why, sizeof why, code == 401 ? "THE RELAY TURNED THE KEY DOWN" : code == 486 ? "THE RELAY IS BUSY" : "THE RELAY SAID NO (%d)", code);
    if (method == ALLOCATE || code == 401 || code == 437) fail(t, why);
    else fprintf(stderr, "relay: request %u refused (%d)\n", method, code);
    return 0;
  }
  t->auth_tries = 0;
  if (method == ALLOCATE) {
    int rl = 0;
    const unsigned char *rv = attr(b, len, A_RELAYED, &rl);
    if (!rv || !xaddr(rv, rl, 1, &t->relayed)) {
      fail(t, "THE RELAY GAVE NO ADDRESS");
      return 0;
    }
    t->alloc_at = now, t->state = TURN_BINDING;
    fprintf(stderr, "relay: allocated\n");
  } else if (method == CHANNEL_BIND) {
    if (t->state == TURN_BINDING) fprintf(stderr, "relay: channel %04x bound\n", t->channel);
    t->bind_at = now, t->state = TURN_READY;
  } else if (method == REFRESH) {
    t->alloc_at = now;
  }
  return 0;
}

void turn_send(turn_client *t, const unsigned char *b, int len, stun_send_fn send) {
  if (t->state != TURN_READY || len > 1300) return;
  unsigned char c[1310];
  put16(c, t->channel), put16(c + 2, (unsigned)len);
  memcpy(c + 4, b, (size_t)len);
  int n = 4 + len;
  while (n & 3) c[n++] = 0; /* (padded to 4: some servers want it over UDP too) */
  send(&t->server, c, n);
}

void turn_stop(turn_client *t, stun_send_fn send) {
  if (t->state == TURN_READY || t->state == TURN_BINDING) {
    t->state = TURN_OFF;
    request(t, REFRESH, 0, send, 1);
  }
  t->state = TURN_OFF, t->pending = 0;
}
