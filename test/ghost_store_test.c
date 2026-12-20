/* The ghost battle's store on its own (src/ghost.c): the rules against the arcade's tables, then two cards that race, win crowns, owe each other
 * re-matches, and find it all again after a restart. Fails with the line that was wrong.
 * build: cc -Isrc test/ghost_store_test.c src/ghost.c -lz
 * run:   ./a.out <a data dir with ghosts.bin> <an empty folder> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ghost.h"
#include "namedb.h"

static int bad, done;
#define CHECK(x) do { ++done; if (!(x)) printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x), ++bad; } while (0)

static ghost me_of(const char *car, int power, int handling, int dress, unsigned id[2]) {
  ghost g;
  memset(&g, 0, sizeof g);
  ghost_card_id(1700000000LL + car[0], car, g.id);
  id[0] = g.id[0], id[1] = g.id[1];
  for (int i = 0; i < 5; ++i) g.name[i] = (short)(i < 3 ? car[0] % 40 + i : -1);
  g.maker = 1, g.car = 2, g.color = 1;
  g.power = (unsigned char)power, g.handling = (unsigned char)handling, g.dress = (unsigned char)dress;
  return g;
}

static unsigned char RUN[5000];

static ghost_reward submit(const ghost *me, const ghost *who, int won, int rematch) {
  ghost_query q = { 0 };
  ghost_race r = { 0 };
  q.kind = GHOST_Q_SUBMIT;
  q.who = *who;
  q.race = &r;
  r.won = won, r.rematch = rematch, r.metres = 42, r.me = *me;
  r.me.area = who->area, r.me.ramp = who->ramp, r.me.route = who->route;
  r.run = RUN, r.run_len = sizeof RUN;
  ghost_ask(&q);
  CHECK(ghost_poll(&q) == GHOST_OK);
  return q.reward;
}

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  for (size_t i = 0; i < sizeof RUN; ++i) RUN[i] = (unsigned char)(i * 7 + i / 50);

  /* the rules */
  static const short lv[] = { 0, 0, 5, 0, 6, 1, 12, 1, 13, 2, 19, 2, 20, 3, 24, 3, 25, 4, 29, 4, 30, 5, 31, 6, 32, 7, 33, 8, 35, 8, 48, 8 };
  for (size_t i = 0; i < sizeof lv / sizeof *lv; i += 2) CHECK(ghost_level(lv[i]) == lv[i + 1]);
  CHECK(ghost_level_card(32, 99) == 7 && ghost_level_card(32, 100) == 8);
  static const short base[] = { 0, 1000, 1, 500, 4, 500, 5, 200, 14, 200, 15, 100, 29, 100, 30, 50, 35, 34, 40, 25, 46, 50, 62, 50 };
  for (size_t i = 0; i < sizeof base / sizeof *base; i += 2) CHECK(ghost_points_base(base[i], 0) == base[i + 1]);
  CHECK(ghost_points(1, 0, 0, 2, 3, 1, 0, 0) == 750 && ghost_points(1, 0, 0, 2, 3, 0, 0, 0) == 250);
  CHECK(ghost_points(1, 0, 0, 3, 3, 1, 0, 0) == 500 && ghost_points(1, 0, 0, 3, 3, 0, 0, 0) == 250);
  CHECK(ghost_points(1, 0, 0, 5, 2, 1, 0, 0) == 250 && ghost_points(1, 0, 0, 5, 1, 1, 0, 0) == 0 && ghost_points(1, 0, 0, 5, 2, 0, 0, 0) == 0);
  CHECK(ghost_points(5, 0, 0, 8, 1, 1, 1, 0) == 300 && ghost_points(5, 0, 0, 8, 8, 0, 0, 1) == 100);
  CHECK(ghost_points(5, 0, 1, 1, 1, 1, 0, 0) == 0 && ghost_points(63, 0, 0, 1, 1, 1, 0, 0) == 0);

  ghost_init(argv[1], argv[2]);
  ghost_query q = { 0 };
  for (int l = 0; l < GHOST_LEVELS; ++l)
    for (int a = 0; a < GHOST_AREAS; ++a) {
      q.kind = GHOST_Q_LEVEL, q.level = l, q.area = a;
      ghost_ask(&q);
      CHECK(q.n == GHOST_ROWS);
      for (int i = 0; i < q.n; ++i) {
        CHECK(q.row[i].area == a && ghost_level(q.row[i].power + q.row[i].handling) == l && q.row[i].name[0] >= 0);
        for (int j = 0; j < i; ++j) CHECK(memcmp(q.row[i].id, q.row[j].id, 8));
      }
    }

  /* every run in the pack unpacks (a few a level) */
  int runs = 0;
  for (int k = 0; k < 60; ++k) {
    q.kind = GHOST_Q_LEVEL, q.level = k % GHOST_LEVELS, q.area = k % GHOST_AREAS;
    ghost_ask(&q);
    for (int i = 0; i < q.n; ++i) {
      static ghost_query r;
      r.kind = GHOST_Q_RUN, r.who = q.row[i];
      ghost_ask(&r);
      CHECK(r.state == GHOST_OK && (r.run_len == q.row[i].run_len));
      runs += r.run != NULL;
    }
  }
  CHECK(runs > 50);

  q.kind = GHOST_Q_TOP;
  ghost_ask(&q);
  CHECK(q.state == GHOST_OK && q.n == GHOST_AREAS);
  for (int a = 0; a < q.n; ++a) CHECK(q.row[a].area == a && q.row[a].crown);
  ghost top[GHOST_ROWS];
  memcpy(top, q.row, sizeof top);

  /* card A: wins a race, then the eight crowns */
  unsigned ida[2], idb[2];
  ghost a = me_of("Alpha", 0, 0, 0, ida), b = me_of("Bravo", 24, 10, 1, idb);
  ghost_stats st;
  ghost_card_stats(ida, &st);
  CHECK(!st.coins && !st.plays && !st.ghosts && !st.crowns);
  ghost_card(&a, 1);
  q.kind = GHOST_Q_LEVEL, q.level = 0, q.area = 3;
  ghost_ask(&q);
  ghost first = q.row[0];
  ghost_reward w = submit(&a, &first, 1, 0);
  CHECK(w.coins == 1 && w.coins_total == 1 && w.levels == 1 && w.gauge1 == 1000 && w.kept && !w.crown);
  a.dress = 1;
  w = submit(&a, &first, 0, 0);
  CHECK(!w.coins && w.points == 250 && w.gauge0 == 0 && w.gauge1 == 250 && !w.levels);
  q.kind = GHOST_Q_HISTORY;
  ghost_ask(&q);
  CHECK(q.n == 1 && !memcmp(q.row[0].id, first.id, 8) && q.row[0].metres == 42);
  a.power = 24, a.handling = 10, a.dress = 40;
  for (int k = 0; k < GHOST_AREAS; ++k) {
    w = submit(&a, &top[k], 1, 0);
    CHECK(w.crown == 1 + k && w.coins == (k == 7 ? 10 : 3) && w.crowns == (2 << k) - 1);
  }
  CHECK(w.coins_total == 1 + 21 + 10);
  ghost own;
  CHECK(ghost_own(ida, 5, &own) && own.crown && own.source == GHOST_LOCAL && own.run_len == sizeof RUN);

  /* card B, another save's: beats A's ghost, so A is challenged once and may race it again */
  ghost_card(&b, 2);
  q.kind = GHOST_Q_NAME;
  memcpy(q.name, a.name, sizeof q.name);
  ghost_ask(&q);
  CHECK(q.n == 1 && !memcmp(q.row[0].id, ida, 8));
  q.kind = GHOST_Q_PLAYER, q.level = 1, q.id[0] = ida[0], q.id[1] = ida[1];
  ghost_ask(&q);
  CHECK(q.n == GHOST_AREAS);
  ghost prey = q.row[2];
  q.kind = GHOST_Q_RUN, q.who = prey;
  ghost_ask(&q);
  CHECK(q.run_len == sizeof RUN && q.run && !memcmp(q.run, RUN, sizeof RUN));
  w = submit(&b, &prey, 0, 0);
  CHECK(!w.crown && !w.coins);
  w = submit(&b, &prey, 1, 0);
  CHECK(w.crown == 1 + prey.area && w.coins == 3);

  q.kind = GHOST_Q_NAME; /* a starter, found with or without the blanks its name is filled up with */
  int short_names = 0;
  for (int k = 0; k < GHOST_AREAS; ++k) {
    memcpy(q.name, top[k].name, sizeof q.name);
    ghost_ask(&q);
    CHECK(q.n >= 1);
  }
  for (int lv = 0; lv < 10; ++lv) {
    ghost_query l = { 0 };
    l.kind = GHOST_Q_LEVEL, l.level = lv, l.area = 2;
    ghost_ask(&l);
    for (int k = 0; k < l.n; ++k) {
      int e = 5;
      memcpy(q.name, l.row[k].name, sizeof q.name);
      while (e > 0 && (q.name[e - 1] < 0 || NAMEDB_WCHAR[q.name[e - 1]] == 0x3000)) q.name[--e] = -1;
      short_names += e < 5;
      CHECK(e == 5 || l.row[k].name[e] < 0); /* (none shown with them) */
      ghost_ask(&q);
      CHECK(q.n >= 1 && !memcmp(q.row[0].name, l.row[k].name, (size_t)e * sizeof q.name[0]));
    }
  }
  CHECK(short_names > 0);

  /* a restart */
  ghost_init(argv[1], argv[2]);
  q.kind = GHOST_Q_TOP;
  ghost_ask(&q);
  CHECK(!memcmp(q.row[prey.area].id, idb, 8) && !memcmp(q.row[0].id, ida, 8));
  ghost_card(&b, 2);
  q.kind = GHOST_Q_SEARCHED;
  ghost_ask(&q);
  CHECK(q.n == 1 && !memcmp(q.row[0].id, ida, 8));
  ghost_card(&a, 1);
  ghost_card_stats(ida, &st);
  CHECK(st.coins == 32 && st.gauge == 250 + 8 * 37 && st.ghosts == 0xff && st.crowns == (0xff & ~(1u << prey.area)) && st.wins == 9 && st.plays == 10);
  CHECK(st.met_plays == 2 && st.met_wins == 1);
  q.kind = GHOST_Q_MET, q.id[0] = ida[0], q.id[1] = ida[1];
  ghost_ask(&q);
  CHECK(q.n == 1 && !memcmp(q.row[0].id, idb, 8) && q.row[0].metres == -42);
  q.kind = GHOST_Q_CHALLENGE;
  ghost_ask(&q);
  CHECK(q.n == 1 && !memcmp(q.row[0].id, idb, 8) && q.row[0].crown && q.row[0].metres == 42);
  ghost foe = q.row[0];
  ghost_ask(&q);
  CHECK(q.n == 0);
  q.kind = GHOST_Q_REMATCH;
  ghost_ask(&q);
  CHECK(q.n == 1);
  w = submit(&a, &foe, 1, 1);
  CHECK(w.rematch_done && w.crown == 1 + prey.area && w.coins == 10);
  ghost_ask(&q);
  CHECK(q.n == 0);

  /* the starters' challenges: never twice running, none before three battles, none when off */
  int asks = 0, last = 0, twice = 0, early = 0;
  for (int i = 0; i < 400; ++i) {
    ghost_query c = { 0 };
    int since = i % 4;
    c.kind = GHOST_Q_CHALLENGE;
    ghost_ask(&c);
    if (c.n) ++asks, twice += last, early += 0;
    last = c.n != 0;
    if (c.n) {
      ghost_ask(&c);
      CHECK(!c.n); /* straight after */
      last = 0;
      for (int k = 0; k < 2; ++k) submit(&a, &first, 1, 0);
      ghost_ask(&c);
      early += c.n;
    }
    (void)since;
    submit(&a, &first, 1, 0);
  }
  printf("%d challenges in 400 visits\n", asks);
  CHECK(asks > 20 && asks < 200 && !twice && !early);
  ghost_set_challenges(0);
  for (int i = 0; i < 100; ++i) {
    ghost_query c = { 0 };
    c.kind = GHOST_Q_CHALLENGE;
    submit(&a, &first, 1, 0);
    ghost_ask(&c);
    CHECK(!c.n);
  }

  /* the save deleted: its ghosts go, its crowns go back to the arcade's */
  ghost_forget_save(1);
  ghost_card_stats(ida, &st);
  CHECK(!st.coins && !st.ghosts && !st.crowns);
  ghost_init(argv[1], argv[2]);
  q.kind = GHOST_Q_TOP;
  ghost_ask(&q);
  for (int k = 0; k < GHOST_AREAS; ++k) CHECK(!memcmp(q.row[k].id, top[k].id, 8));
  ghost_card_stats(idb, &st);
  CHECK(st.coins == 3 && st.ghosts == 1u << prey.area);

  printf("%d checks, %d failed\n", done, bad);
  return bad != 0;
}
