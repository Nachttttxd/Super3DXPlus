/* Time attack's online ranking (the server's /api/ta, server/): each course's top ten, shown on the ranking screen in place of the machine's while
 * the online services are on, and the player's run sent at the goal (the server keeps a card's best per course and car). */
#ifndef TARANK_H
#define TARANK_H

#include <stddef.h>

/* a run that reached the goal, as sent */
typedef struct {
  int course;            /* src/car.h's course, 0..CAR_COURSES-1 */
  int ms;
  int sections[8], n_sections; /* each section's ms */
  int top_kmh;
  short name[5];         /* namedb.h's, -1 past its end */
  int maker, car, color, power, handling, cls;
  const unsigned char *run; /* the recorded run (car_ta_run), copied; NULL none */
  size_t run_len;
} tarank_run;

/* the server to use (url NULL or "": off: the machine's ranking comes back); a change fetches the ranking again */
void tarank_set(const char *url);
/* a run sent with the card's token (after a hello for the card); the ranking is fetched again once it is in */
void tarank_submit(const tarank_run *r, const char *token);
/* a row of the server's ranking */
typedef struct {
  int course, ms, maker, car, power, handling, cls;
  short name[5];
} tarank_row;
/* each frame: the requests' answers. 1 when a new ranking came in (*rows, *n: every course's top ten, by course then time), -1 when it is off
 * again (the machine's to be shown), else 0 */
int tarank_poll(const tarank_row **rows, int *n);
/* where the last run sent stands on its course's board (the server's answer): its best in any car rank of of, its best in this car car_rank of
 * car_of (0: none); kept: it was the card's new best in that car; flagged: held for a moderator (no places). 1 once per run answered */
typedef struct {
  int rank, of, car_rank, car_of, kept, flagged;
} tarank_place;
int tarank_placed(tarank_place *p);

#endif
