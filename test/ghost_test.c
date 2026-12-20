/* A ghost battle's race without a window: the arcade's pilot drives the player's car (WMMT_PILOT=1), the ghost its recorded run.
 * Build: as rival_test.c. Arguments: data dir, the ghost's pack (CARDB_PACKS index: its tyres), ECarType, power, handling, ERamp, route (0..1),
 * the run's file ("-" none), the player's power and handling, frames, [the file the player's run goes to].
 * The race ends at its goal; WMMT_GHOST_KM makes it shorter. The last line is what a script checks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/car.h"
#include "../src/cardb.h"

#ifdef GHOST_TEST_STUBS
int net_flash_of(int a) { (void)a; return 0; }
int net_log_on(void) { return 0; }
void net_set_flash(int a) { (void)a; }
#endif

int main(int argc, char **argv) {
  char err[256];
  if (argc < 12) { puts("ghost_test data pack type power handling ramp route run|- mypower myhandling frames [out]"); return 1; }
  if (car_init(argv[1], err, sizeof err)) { puts(err); return 1; }
  int pack = atoi(argv[2]);
  car_ghost g = { .type = (unsigned)atoi(argv[3]), .power = atoi(argv[4]), .handling = atoi(argv[5]), .ramp = atoi(argv[6]), .rate = (float)atof(argv[7]) };
  for (int i = 0; i < 6; ++i) g.tyres[i] = CARDB_TYRES[pack][i];
  g.spokes = (int)CARDB_TYRES[pack][6];
  g.tutorial = getenv("TUTORIAL") != NULL;
  g.crown = getenv("CROWN") != NULL;
  unsigned char *run = NULL;
  if (strcmp(argv[8], "-")) {
    FILE *f = fopen(argv[8], "rb");
    if (!f) { puts("no run"); return 1; }
    run = malloc(8 << 20);
    g.run_len = fread(run, 1, 8 << 20, f), g.run = run;
    fclose(f);
  }
  car_spec me = CAR_SPEC_FD3S;
  me.power = atoi(argv[9]), me.handling = atoi(argv[10]);
  static car_state c;
  car_set_rivals(NULL, 0);
  car_set_ghost(&g);
  if (car_start(&c, 0, 0, &me)) { puts("start failed"); return 1; }
  car_input in = { 0 };
  in.throttle = 1.0f;
  int frames = atoi(argv[11]), shown = 0, after = 0, i;
  for (i = 0; i < frames; ++i) {
    car_update(&c, &in);
    shown += c.rival_shown[0] != 0;
    if (i % 600 == 0)
      printf("%5d state %d cd %.1f time %.1f left %.1f remain %.0f gap %.1f | me %.0f %.0f %3.0f km/h | ghost %d %.0f %.0f\n", i, c.race.play_state, (double)c.race.countdown,
             (double)c.race.total, (double)c.race.time_left, (double)c.race.remain, (double)c.race.gap, (double)c.pos[0], (double)c.pos[2], (double)car_kmh(&c), c.rival_shown[0],
             (double)c.rival_body[0][12], (double)c.rival_body[0][14]);
    if (c.race.over && ++after > 130) break;
  }
  size_t n = 0;
  const unsigned char *r = car_ghost_run(&n);
  if (argc > 12 && r) {
    FILE *f = fopen(argv[12], "wb");
    if (f) fwrite(r, 1, n, f), fclose(f);
  }
  printf("END frames %d over %d state %d time %.3f left %.1f gap %.1f won %d shown %d run %d\n", i, c.race.over, c.race.play_state, (double)c.race.total, (double)c.race.time_left,
         (double)c.race.gap, c.race.won, shown, (int)n);
  free(run);
  return 0;
}
