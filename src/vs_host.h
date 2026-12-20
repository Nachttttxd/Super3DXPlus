/* The versus host in the app (LAN versus): tools/vs_server.py's lobby and the
 * race packets' relay on UDP NET_PORT (every interface). Everything
 * runs on the caller's thread: vs_host_poll reads what has arrived, never blocking. */
#ifndef VS_HOST_H
#define VS_HOST_H

#include <stdint.h>

/* open the host; owner: the host's
 * own player's id, the lobby's host whenever it is in; 0 on success */
int vs_host_open(uint32_t owner, int online); /* online: a random high port first, not the usual one; 2 + k: room port k first (NETWORK > HOST PORT FIXED) */
void vs_host_close(void);
/* the race's player `id` has loaded it (said LOADED since the GO, or its race packets are coming): 1, 0 not yet, -1 not in this lobby */
#define VS_HOST_LOADED 70 /* (menu.h MENU_VS_LOADED) */
int vs_host_loaded(uint32_t id);
int vs_host_is_open(void);
/* the UDP port it took (0 closed) */
int vs_host_port(void);
/* an online game's way through routers: the STUN server its socket asks its public address of (kept asked: the router's mapping stays), that
 * address once known, and a joiner's (from the online server) sent packets to for a few seconds, so its router lets the host's in */
void vs_host_stun(const char *ip, int port);
int vs_host_mapped(char ip[16], int *port);
void vs_host_punch(const char *ip, int port, double now);
/* serve what has arrived; `name`: the game's name in the LAN's answers */
void vs_host_poll(double now, const char *name);
/* FREE DRIVE: the host starts a race of its own machine alone (on 1) */
void vs_host_solo(int on);
/* the game's password (up to NET_PASS letters and digits; "" or NULL none): a new player's HELLO must carry it */
void vs_host_password(const char *pass);
/* the player `id` sent away and kept out (by its id, and its address unless this machine's) until the game closes; 0 it was not in */
int vs_host_kick(uint32_t id);

#endif
