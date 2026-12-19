/* Getting players through their routers with the online server's help (no port to forward): the host tells the server the public address
 * its game socket is seen at (STUN) under its room code; a joiner asks the server for it and leaves its own, which the host then sends a few
 * packets to (each router lets the other's packets in: "hole punching"). When that does not get through, the server hands the joiner
 * credentials for a relay (TURN), if the relay is on: the server's owner can switch it off, and it goes off by itself past its monthly
 * limit (server/README.md). HTTP slot 12; nothing here blocks (the names are looked up on a thread). */
#ifndef PUNCH_H
#define PUNCH_H

#define PUNCH_STUN_HOST "stun.cloudflare.com"
#define PUNCH_STUN_PORT 3478

/* the online server (NULL: none, everything off) and this card's hello, as lobby_server */
void punch_server(const char *url, const char *token, const short name[5], int maker, int car);

/* a host name's IPv4 address, looked up on a thread: 1 and ip once known, 0 still looking, -1 not found */
int punch_resolve(const char *name, char ip[16]);

/* the host: its room code (net_room_code's, no dashes) and public address registered, kept fresh; the joiners' addresses as they come */
/* (lan, lan_port: its address in the house, "" none; the server hands it only to a joiner behind the same public address, whose router may not
 * loop the public one back) */
void punch_host(const char *code, const char *ip, int port, const char *lan, int lan_port);
void punch_unhost(void);
int punch_take_joiner(char ip[16], int *port);

/* a joiner: the host's address asked for by its code, this socket's address left for the host ("" none yet); answered by punch_poll */
void punch_join(const char *code, const char *ip, int port);
/* the relay's credentials asked for */
void punch_relay(const char *code);

enum { PUNCH_NONE, PUNCH_HOST_ADDR, PUNCH_NO_HOST, PUNCH_RELAY, PUNCH_NO_RELAY };
typedef struct {
  char ip[16];
  int port;
  int relay_ok;             /* PUNCH_HOST_ADDR: the server would give a relay */
  char lan[16];             /* PUNCH_HOST_ADDR: the host's LAN address when it is in this house ("" not) */
  int lan_port;
  char turn_host[64];       /* PUNCH_RELAY: the relay and its credentials */
  int turn_port;
  char user[128], pass[128];
  char why[48];             /* PUNCH_NO_HOST / PUNCH_NO_RELAY: for the screen */
} punch_answer;
/* the server's answers, one a call (PUNCH_NONE: nothing new); called every frame while hosting or joining online */
int punch_poll(double now, punch_answer *a);

#endif
