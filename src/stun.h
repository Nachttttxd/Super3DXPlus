/* STUN and TURN on a game socket (RFC 5389 / 5766): the public address a UDP socket is seen at (a STUN binding), and a relay
 * (a TURN allocation) for when two players' routers will not let their packets through to each other. Nothing here opens a socket or
 * waits: the caller sends what turn_tick/stun_binding make and hands every packet from the STUN or TURN server to stun_got/turn_got.
 * The relay's channel carries the game's own packets to one peer (the host). */
#ifndef STUN_H
#define STUN_H

#include <stdint.h>

#include "netsock.h"

typedef void (*stun_send_fn)(const struct sockaddr_in *to, const unsigned char *b, int len);

/* a packet that is STUN (a binding's answer, a TURN reply or indication), by its magic cookie (a game packet's 'W' could be TURN's
 * ChannelData by its first byte: that is only looked for in what the TURN server sends) */
int stun_is(const unsigned char *b, int len);

/* a binding request (20 bytes) into out, its transaction id kept in tid */
int stun_binding(unsigned char out[20], unsigned char tid[12]);
/* a binding's answer for tid: the mapped address in *out, 1 */
int stun_binding_got(const unsigned char *b, int len, const unsigned char tid[12], struct sockaddr_in *out);

enum { TURN_OFF, TURN_ALLOCATING, TURN_BINDING, TURN_READY, TURN_FAILED };
typedef struct {
  int state; /* TURN_* */
  struct sockaddr_in server, peer, relayed; /* the TURN server, the one peer, the relay's address the peer sees */
  char user[128], pass[128], realm[128];
  unsigned char nonce[128];
  int nonce_len;
  unsigned char key[16]; /* MD5(user:realm:pass) */
  unsigned char tid[12];
  int pending, tries, kind; /* the request waiting for its answer (its STUN method), and how often it went */
  double sent, alloc_at, bind_at;
  uint16_t channel; /* bound to the peer (0x4000..) */
  int auth_tries;
  char why[48]; /* the failure, for the log */
} turn_client;

/* start an allocation on `server` with the credentials, for `peer` */
void turn_start(turn_client *t, const struct sockaddr_in *server, const char *user, const char *pass, const struct sockaddr_in *peer);
/* another peer (the host seen at another port): its channel bound anew */
void turn_set_peer(turn_client *t, const struct sockaddr_in *peer);
/* the requests due (the allocation, its channel, their refreshes, a retry) */
void turn_tick(turn_client *t, double now, stun_send_fn send);
/* a packet from the TURN server: 1 and the peer's payload in out (*n its length, *from the peer) when it carried one, else 0 */
int turn_got(turn_client *t, const unsigned char *b, int len, double now, unsigned char *out, int *n, struct sockaddr_in *from);
/* a game packet to the peer through the relay (ChannelData once bound) */
void turn_send(turn_client *t, const unsigned char *b, int len, stun_send_fn send);
/* the allocation let go (a Refresh of lifetime 0) */
void turn_stop(turn_client *t, stun_send_fn send);

#endif
