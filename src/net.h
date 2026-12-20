/* The versus's client (a port extra): UDP to the versus server (tools/vs_server.py, or a LAN
 * game's host, vs_host.c); its lobby, and the
 * race packets of the arcade's cabinet link (car_set_versus) through it. And the LAN's games
 * found. Everything runs on the caller's thread: net_poll reads what has arrived, never
 * blocking. */
#ifndef NET_H
#define NET_H

#include <stdint.h>

#define NET_PORT 27015
#define NET_RAMPS 22 /* the join ramps (menu.h MENU_VS_RAMPS) a GO may name */
#define NET_PORT_TRIES 10 /* a host takes the first free port of NET_PORT .. NET_PORT + 9, or any if all are taken */
#define NET_PLAYERS 4
#define NET_NAME 16
#define NET_PROFILE 64
#define NET_FOUND 4
#define NET_PASS 8 /* a game's password: up to 8 letters and digits (0: none) */
/* why a host turned this machine away (net_refused) */
enum { NET_REFUSED_PASSWORD = 1, NET_REFUSED_KICKED, NET_REFUSED_FULL };

/* a player as the lobby shows it: its name and its own description of its car (net_profile) */
typedef struct {
  uint32_t id;
  int status; /* 0 in the lobby, 1 racing */
  char name[NET_NAME + 1];
  unsigned char profile[NET_PROFILE];
  int profile_len;
} net_player;

typedef struct {
  int connected;   /* the server has answered */
  int n, me, host; /* players; this one's and the host's place among them */
  net_player player[NET_PLAYERS];
} net_lobby;

/* a race the host started: the machines in it (this one's PCB id `pcb`), its start ramp, km and
 * random number */
typedef struct {
  uint32_t race;
  uint32_t seed;
  int ramp, km;
  int n, pcb;
  net_player player[NET_PLAYERS]; /* by PCB id */
  int song; /* the host's song + 2 for everyone's race (0: a host from before it) */
  int rules; /* the host's traffic (GAME SETTINGS): NET_RULE_*, 0 the arcade's */
} net_go;

/* the GO's rules: bit 0 no traffic, bits 1..3 its density (car.h CAR_DENSITY_*) */
#define NET_RULE_NO_TRAFFIC 1
#define NET_RULE_DENSITY(r) ((r) >> 1 & 7)

/* the host's hand-off (vs_host.h vs_host_handoff): the game moving to player `to`'s machine, with the host's settings (cfg, app.c vs_move_cfg) and,
 * once that machine's game is open, its room code or LAN address (code; "" until then). net_move: 1 and the latest once one came. The new host
 * sends its code with net_send_code (port: its game's; code: "" a LAN game, the host takes the address it sees) */
#define NET_MOVE_CFG 16
#define NET_MOVE_CODE 40
typedef struct {
  uint32_t to;
  unsigned char cfg[NET_MOVE_CFG];
  int cfg_len;
  char code[NET_MOVE_CODE];
} net_move_t;
int net_move(net_move_t *m);
void net_send_code(int port, const char *code);

/* open the client to the server at `host` (dotted IPv4); 0 on success */
int net_open(const char *host, int port, uint32_t id);
void net_close(void);
int net_is_open(void);
/* getting through routers (online services on, a game on the internet): the STUN server to learn this socket's public address by (the
 * online server tells it to the host, which sends a packet to it: its router lets the answers in); the address the online server has for
 * the host (tried with the room code's till one answers); TURN: the relay through which the host is reached when nothing else gets through */
void net_stun(const char *ip, int port);
int net_mapped(char ip[16], int *port);       /* 1 and this socket's public address once found */
void net_host_alt(const char *ip, int port);
void net_host_lan(const char *ip, int port);  /* the host's LAN address (the server's, for a joiner in the same house): tried too */
int net_heard(void);                          /* the host answered */
void net_relay(const char *ip, int port, const char *user, const char *pass);
int net_relay_state(char ip[16], int *port); /* 0 none, 1 asking, 2 up (the relay's address the host is told to send to), -1 failed */
int net_relayed(void);                       /* the host is heard through the relay */
/* read everything that has arrived; in the lobby say hello twice a second (status 0 lobby,
 * 1 racing) as `name` with `profile` */
void net_poll(double now, int status, const char *name, const unsigned char *profile, int profile_len);
const net_lobby *net_lobby_now(void);
/* seconds since the server last answered (large before it ever has) */
double net_silence(double now);
/* the host's start: the lobby races on `ramp` for `km`, everyone's BGM `song` and the traffic's `rules` (the GO's) */
void net_start(int ramp, int km, int song, int rules);
/* the host (an app's, vs_host) has closed its game: CLOSED came */
int net_host_closed(void);
/* the password every HELLO carries from now on (up to NET_PASS letters and digits; "" none) */
void net_set_password(const char *pass);
/* the host turned this machine away since net_open: NET_REFUSED_*, 0 not */
int net_refused(void);
/* a GO the server sent since the last call: 1 and *go filled in */
int net_take_go(net_go *go);
/* the race's packets: send this frame's; hand the newest received from each machine of the race to
 * car_link_deliver (the car_link_io's receive) */
void net_race_send(const unsigned char *packet, int len);
void net_race_receive(void);

/* The LAN's games: while on, ask the Wi-Fi who hosts (a broadcast a second) and keep the
 * answers; net_found_list copies them (their count) */
typedef struct {
  char ip[16];
  int port;
  char name[NET_NAME + 1];
  uint32_t id; /* its host's player */
  int n;       /* its players */
  double seen;
} net_found;
/* an online host's ports: 256 fixed ones (its room code says which in a byte) */
#define NET_ROOM_PORT(k) (20000 + 157 * (k))
/* a game's room code from its address and port: 8 letters and digits (XXXX-XXXX) for one of the NET_ROOM_PORT ports, else 15 digits; and the other way:
 * an address with dots (the usual port, or :port), a letter code or a 15 digit one; 0 on success */
void net_room_code(const char *ip, int port, char out[24]);
int net_room_parse(const char *text, char ip[16], int *port);
/* the device has a network connection: an interface up with an IPv4 address, other than loopback */
int net_has_network(void);
/* a random number from the system's own source (a player's id, a port) */
uint32_t net_random32(void);
void net_scan(double now, int on);
int net_found_list(net_found *out, int max);

#endif
