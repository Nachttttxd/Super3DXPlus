/* The server browser (the online services' /api/lobby, server/): a hosted online game listed while its host wants it public, the list of those of
 * this build, and a listed one's room code to join by (the list never carries it: a code is the host's address). One request at a time, http.h's
 * slot 11. */
#ifndef LOBBY_H
#define LOBBY_H

#define LOBBY_MAX 50

typedef struct {
  char id[17];
  char name[25];
  int players, max, locked;
  int ping; /* the server's estimate from the two places (ms), -1 unknown */
} lobby_row;

/* the server (NULL or "": none) and the card's token for it (needed to list a game or join one), with its name (namedb.h's) and car for the hello
 * that makes the card known there */
void lobby_server(const char *url, const char *token, const short name[5], int maker, int car);
/* each frame while hosting a public game (its room code, players, max, password): listed, refreshed every 30 s and when these change */
void lobby_host(const char *name, const char *code, int players, int max, int locked, int build);
/* the hosted game off the list (once; nothing when it was not listed) */
void lobby_unhost(void);
/* the list fetched again for this build */
void lobby_refresh(int build);
/* the pace the server's last list asked for: the browser's own refresh (s, 0: only on REFRESH) and the least gap between two REFRESH presses; -1 not said */
void lobby_pace(int *list_s, int *refresh_s);
/* a listed game's code asked for */
void lobby_join(const char *id);

enum { LOBBY_NONE, LOBBY_LIST, LOBBY_CODE, LOBBY_FAILED };
/* each frame: LOBBY_LIST a new list in rows/n; LOBBY_CODE the code asked for (in code); LOBBY_FAILED a list or a join that failed (why: a short
 * line for the screen); else LOBBY_NONE */
int lobby_poll(lobby_row *rows, int *n, char code[24], char why[48]);

#endif
