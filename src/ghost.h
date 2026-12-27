/* Ghost Versus Battle's data: who there is to race, their runs, and what a race gives (the arcade's clTargetDataManager, clTargetData and
 * clRaceThread::finiTarget). The menus ask through ghost_ask and look at the answer when ghost_poll says it is there; nothing outside ghost.c
 * knows where a ghost comes from. Today every answer is made on this machine (the arcade's own starter ghosts, data/ghosts.bin, and those of
 * this machine's cards, save_dir/ghosts); a store that asks a server takes the same calls and may take its time or fail (docs/GHOST.md). */
#ifndef GHOST_H
#define GHOST_H

#include <stddef.h>

#define GHOST_AREAS 8     /* clEffAreaType: 0 C1, 1 New Belt Line, 2 Wangan, 3 Yokohane, 4 Nagoya, 5 Osaka, 6 Hakone, 7 Fukuoka */
#define GHOST_ROWS 10     /* the most an answer lists */
#define GHOST_LEVELS 9    /* 0 (300 HP) .. 8 (820 HP) */
#define GHOST_GAUGE 1000  /* the dress-up points that make a level */
#define GHOST_COINS_MAX 999999

enum { GHOST_STARTER = 1, GHOST_BUILTIN, GHOST_LOCAL, GHOST_ONLINE, GHOST_REVIEW }; /* where a ghost comes from (BUILTIN: the arcade's own without a run;
                                                                                  REVIEW: a server's run downloaded from its admin page, MT3DX_GHOST_REVIEW) */

/* One player's ghost in one area: what the card was when it drove it */
typedef struct {
  unsigned id[2];            /* the player (the card); never changes */
  unsigned char source, area, ramp, route; /* ramp: src/ghostdb.h GHOSTDB_RAMP's place, 0 .. 21 */
  short name[5];             /* namedb.h's characters, -1 past its end */
  short title;
  signed char cls;           /* 0 N .. 46 SSS */
  signed char maker, car, color; /* src/cardb.h */
  unsigned char ccolor, vinyl, bonnet, wing, aero, mirror, wheel, neon; /* menu.h's numbers */
  unsigned char power, handling, dress;
  int wins, odo;             /* ghost battles won, km */
  unsigned char cool_wild, smooth_rough;
  long long when;            /* the run's time (time_t), 0 unknown; in a HISTORY the race's, in a REMATCH the defeat's, in a TOP the crown's */
  int metres;                /* HISTORY, REMATCH: how far this ghost was ahead (> 0: it won) */
  int crown;                 /* it holds its area's crown */
  int defences;              /* TOP: the races the crown was kept in */
  int decay_h;               /* TOP from a server: 1 + the hours it counts the crown as held (the arcade's crown ghost weakens from 48 to 288; the owner can
                              * add hours or stop the clock), 0: counted from when */
  unsigned run_len, run_sum; /* the recorded run's, 0: none, the game drives it */
} ghost;

/* ghost_ask's questions */
enum {
  GHOST_Q_LEVEL,     /* level, area: up to ten ghosts of that power level, shuffled */
  GHOST_Q_TOP,       /* the crown holders: row[a] area a's */
  GHOST_Q_HISTORY,   /* the last ghosts raced */
  GHOST_Q_REMATCH,   /* those that beat this card's ghost, until they are beaten */
  GHOST_Q_NAME,      /* name: the players called so (a row each, their first area's) */
  GHOST_Q_SEARCHED,  /* the players found by name lately */
  GHOST_Q_PLAYER,    /* id: this player's ghosts, a row an area (found by name: remembered for SEARCHED with `level` set) */
  GHOST_Q_MET,       /* id: the cards that raced this one's ghost, the latest first (metres > 0: the ghost won) */
  GHOST_Q_CHALLENGE, /* is someone waiting to race this card again? one row, or none */
  GHOST_Q_RUN,       /* who: that ghost's run (run, run_len), none if it has none */
  GHOST_Q_SUBMIT     /* who, race: a race that was run; reward is what it gave */
};

typedef struct {
  int won, retired;
  int rematch;     /* it was raced as a re-match */
  int tutorial;    /* the first one, which only counts for the gauge and a coin */
  int metres;      /* between the two at the end */
  int ms;          /* the race's time */
  ghost me;        /* this card as it raced: ramp, route and area the race's */
  const unsigned char *run; /* what it drove (car_ghost_run), NULL none */
  size_t run_len;
} ghost_race;

typedef struct {
  int coins, coins_total;       /* Maxi Coins: given, and the card's now */
  int points;                   /* dress-up points (as far as a full gauge takes) */
  int gauge0, gauge1;           /* the gauge before and after, 0 .. 1000 (full: a level, and the next race starts from 0) */
  int levels;                   /* dress-up levels gained: 0 or 1 */
  int crown;                    /* 1 + the area whose crown this race took, 0 none */
  int crowns;                   /* the areas held now, a bit each */
  int rematch_done;             /* a re-match was won */
  int kept;                     /* this card's ghost was kept for the area */
  int taken;                    /* online: the crown raced for went to another card while this race ran (holder: theirs now, to race for it) */
  int unsent;                   /* online: the server did not take the race: its coins and gauge kept here, no crown */
  ghost holder;
} ghost_reward;

enum { GHOST_IDLE, GHOST_WAIT, GHOST_OK, GHOST_FAILED };

typedef struct {
  int kind, level, area;
  short name[5];
  unsigned id[2];
  ghost who;
  const ghost_race *race;
  /* the answer */
  int state; /* GHOST_*; the rest is good once OK */
  int n;
  ghost row[GHOST_ROWS];
  const unsigned char *run; /* RUN: ghost.c's, good until the next RUN */
  size_t run_len;
  ghost_reward reward;
} ghost_query;

/* Opens the store: data_dir has ghosts.bin (none: the built-in ghosts only), save_dir/ghosts this machine's. */
void ghost_init(const char *data_dir, const char *save_dir);
/* A card's number, from when it was made and its car: the same on every build and after any copy of the save */
void ghost_card_id(long long born, const char *label, unsigned id[2]);
/* The card driven from now on (its present state: what a ghost of it would say) and the save it is in */
void ghost_card(const ghost *me, int save_slot);
/* Asks; the answer is there when ghost_poll(q) is no longer GHOST_WAIT. One question at a time: a new one forgets the one under way. */
void ghost_ask(ghost_query *q);
int ghost_poll(ghost_query *q);

/* What a card has (zeros for one that never raced a ghost); crowns and ghosts: the areas it holds and has a ghost in, a bit each */
typedef struct { int coins, gauge, plays, wins, tutorial, met_plays, met_wins; unsigned crowns, ghosts; } ghost_stats;
void ghost_card_stats(const unsigned id[2], ghost_stats *out);
/* The card's own ghost in an area: 0 if it has none */
int ghost_own(const unsigned id[2], int area, ghost *out);
/* The card driven has seen the tutorial */
void ghost_set_tutorial(int done);
/* Starter ghosts may challenge (the option; an online store never has them do it) */
void ghost_set_challenges(int on);
/* Forget what the cards of a deleted save, or one deleted card, had */
void ghost_forget_save(int save_slot);
void ghost_forget_card(const unsigned id[2]);

/* The online store (docs/GHOST.md): from now on the questions go to the server at `url` as the card with this token (src/cardkey.h); NULL: this
 * machine's store. Online, the crowns, the re-matches, the history and the ghosts raced are the server's; the coins, the gauge and the plays stay
 * the card's own. Starter ghosts still come up among the players'. */
void ghost_online(const char *url, const char *token);
int ghost_is_online(void);
/* The crowns a card holds on a server (/api/top), asked on their own (the card check's page): ask, then poll: 1 answered (*crowns a bit an area),
 * 0 still asking, -1 no answer, -2 nothing asked */
void ghost_crowns_ask(const char *url, const char *token);
int ghost_crowns_poll(unsigned *crowns);
/* The arcade's rules, on their own */
int ghost_level(int tune);                  /* the power level of a total tune 0 .. 48: GetTargetRank */
int ghost_level_card(int tune, int coins);  /* and a card's (getTargetLevelMenu: 820 HP from 100 coins on) */
int ghost_level_hp(int level);
int ghost_points_base(int dress, int gem);  /* level_to_point (the gem cars': split over ghost_gem_gap) */
int ghost_gem_gap(int dress);
int ghost_points(int dress, int gem, int no_parts, int level, int rival_level, int won, int rematch, int crown);

#endif
