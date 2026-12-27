/* A ghost battle run's stretch past the goal (server/src/runtail.js does the same to the runs it gives out). The game records a run only up to the
 * goal line (car.c ghost_save), so a ghost raced from it stopped dead on the line and never counted as finished. The arcade's runs go on: the car
 * brakes to 120 km/h and cruises for 10 s or more. RUN_TAIL samples of that are added, braking at the arcade's rate, and kept short of the road's
 * next area (the samples keep the last one's): the metres a ramp's routes allow past the goal, the least the arcade's own runs show, less 8 m. */
#ifndef RUNTAIL_H
#define RUNTAIL_H

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RUN_TAIL 190 /* (9.5 s at 20 samples a second, the arcade's shortest) */

static const short RUNTAIL_RAMP_M[22] = { 54, 330, 318, 326, 171, 295, 17, 298, 333, 273, 334, 310, 326, 319, 38, 30, 30, 318, 351, 331, 316, 360 };
static const unsigned char RUNTAIL_ROUTE[][3] = { /* ramp, route, metres / 2 where a route allows more than its ramp's */
  { 0, 0, 114 },
  { 0, 1, 114 },
  { 0, 3, 160 },
  { 0, 5, 180 },
  { 0, 7, 27 },
  { 0, 9, 180 },
  { 0, 10, 176 },
  { 1, 0, 180 },
  { 1, 2, 180 },
  { 1, 3, 180 },
  { 1, 4, 180 },
  { 1, 5, 180 },
  { 1, 6, 180 },
  { 1, 7, 180 },
  { 1, 8, 180 },
  { 1, 10, 180 },
  { 1, 12, 179 },
  { 1, 13, 179 },
  { 1, 14, 166 },
  { 1, 17, 173 },
  { 2, 0, 174 },
  { 2, 1, 174 },
  { 2, 5, 165 },
  { 2, 6, 178 },
  { 2, 9, 180 },
  { 2, 10, 170 },
  { 2, 11, 180 },
  { 2, 12, 180 },
  { 3, 0, 180 },
  { 3, 1, 180 },
  { 3, 4, 180 },
  { 3, 5, 172 },
  { 3, 7, 180 },
  { 3, 8, 171 },
  { 3, 9, 165 },
  { 4, 4, 160 },
  { 4, 5, 162 },
  { 4, 6, 180 },
  { 4, 7, 161 },
  { 4, 8, 178 },
  { 4, 9, 173 },
  { 4, 10, 169 },
  { 4, 11, 176 },
  { 5, 0, 173 },
  { 5, 1, 171 },
  { 5, 2, 165 },
  { 5, 4, 160 },
  { 5, 5, 167 },
  { 5, 7, 171 },
  { 5, 8, 180 },
  { 6, 0, 174 },
  { 6, 1, 168 },
  { 6, 2, 180 },
  { 6, 5, 178 },
  { 6, 6, 180 },
  { 6, 7, 165 },
  { 6, 8, 180 },
  { 7, 0, 162 },
  { 7, 1, 177 },
  { 9, 0, 177 },
  { 9, 1, 177 },
  { 9, 2, 177 },
  { 9, 3, 157 },
  { 9, 4, 161 },
  { 9, 6, 180 },
  { 9, 7, 180 },
  { 9, 8, 160 },
  { 9, 9, 164 },
  { 10, 1, 180 },
  { 10, 2, 180 },
  { 10, 3, 180 },
  { 10, 4, 180 },
  { 10, 5, 180 },
  { 10, 6, 180 },
  { 10, 7, 179 },
  { 10, 8, 174 },
  { 10, 9, 178 },
  { 10, 11, 170 },
  { 10, 12, 180 },
  { 11, 0, 180 },
  { 11, 1, 180 },
  { 11, 2, 178 },
  { 11, 3, 180 },
  { 11, 4, 180 },
  { 11, 5, 180 },
  { 11, 7, 180 },
  { 11, 8, 168 },
  { 12, 0, 171 },
  { 12, 1, 165 },
  { 12, 4, 174 },
  { 12, 5, 180 },
  { 12, 6, 180 },
  { 12, 8, 167 },
  { 12, 10, 169 },
  { 12, 11, 170 },
  { 12, 12, 166 },
  { 14, 1, 19 },
  { 14, 4, 19 },
  { 14, 7, 19 },
  { 14, 9, 173 },
  { 14, 10, 163 },
  { 14, 11, 168 },
  { 14, 12, 169 },
  { 14, 13, 167 },
  { 14, 15, 139 },
  { 14, 16, 138 },
  { 14, 17, 139 },
  { 14, 19, 138 },
  { 14, 20, 138 },
  { 14, 21, 133 },
  { 14, 22, 139 },
  { 14, 23, 168 },
  { 14, 24, 174 },
  { 14, 25, 170 },
  { 14, 28, 175 },
  { 14, 30, 169 },
  { 14, 31, 174 },
  { 14, 32, 161 },
  { 14, 33, 171 },
  { 14, 35, 168 },
  { 14, 36, 173 },
  { 14, 37, 35 },
  { 14, 38, 36 },
  { 14, 40, 35 },
  { 14, 42, 35 },
  { 14, 43, 35 },
  { 14, 44, 35 },
  { 14, 46, 180 },
  { 14, 47, 179 },
  { 14, 48, 180 },
  { 14, 49, 180 },
  { 14, 51, 137 },
  { 14, 55, 180 },
  { 14, 56, 180 },
  { 14, 57, 180 }
};

/* the run (run_len bytes, checked by car_run_ok) with its tail: a new buffer of run_len + 48 * RUN_TAIL bytes, NULL if out of memory */
static unsigned char *run_tail(const unsigned char *run, size_t run_len, int ramp, int route) {
  uint32_t areas, step, n;
  memcpy(&areas, run + 4, 4);
  const size_t head = 24 + 4 * (size_t)areas;
  memcpy(&step, run + 16 + 4 * areas, 4), memcpy(&n, run + 20 + 4 * areas, 4);
  const uint32_t m = n + RUN_TAIL;
  const size_t len = head + 48 * (size_t)m + 4;
  unsigned char *b = malloc(len), *d = malloc(48 * (size_t)m);
  if (!b || !d || len != run_len + 48 * RUN_TAIL) {
    free(b), free(d);
    return NULL;
  }
  unsigned acc = 0; /* (bytes each the running sum of those before, byte j of sample i at j * n + i) */
  for (uint32_t j = 0; j < 48; ++j)
    for (uint32_t i = 0; i < n; ++i) acc = (acc + run[head + (size_t)j * n + i]) & 0xffu, d[(size_t)j * m + i] = (unsigned char)acc;
  unsigned char last[48];
  for (int j = 0; j < 48; ++j) last[j] = d[(size_t)j * m + n - 1];
  float odo, spd;
  memcpy(&odo, last, 4), memcpy(&spd, last + 12, 4);
  double room = ramp >= 0 && ramp < 22 ? RUNTAIL_RAMP_M[ramp] : 30;
  for (size_t k = 0; k < sizeof RUNTAIL_ROUTE / sizeof RUNTAIL_ROUTE[0]; ++k)
    if (RUNTAIL_ROUTE[k][0] == ramp && RUNTAIL_ROUTE[k][1] == route) room = 2.0 * RUNTAIL_ROUTE[k][2];
  room = (room > 2 ? room - 2 : 0) * 1000.0;
  const double dt = step / 60.0, CRUISE = 33350, BRAKE = 24000;
  double v = spd > 0 ? spd : 0, went = 0;
  for (uint32_t i = n; i < m; ++i) {
    const double left = room - went > 0 ? room - went : 0;
    double next = v > CRUISE ? (v - BRAKE * dt > CRUISE ? v - BRAKE * dt : CRUISE) : v;
    if (next > sqrt(2 * BRAKE * left)) next = sqrt(2 * BRAKE * left); /* (stopped by the end of its room) */
    double move = (v + next) / 2 * dt;
    went += move < left ? move : left;
    v = next;
    float o = (float)(odo + went), s = (float)v;
    memcpy(last, &o, 4), memcpy(last + 12, &s, 4);
    for (int j = 0; j < 48; ++j) d[(size_t)j * m + i] = last[j];
  }
  memcpy(b, run, head);
  memcpy(b + 20 + 4 * areas, &m, 4);
  unsigned prev = 0;
  for (size_t i = 0; i < 48 * (size_t)m; ++i) b[head + i] = (unsigned char)((d[i] - prev) & 0xffu), prev = d[i];
  uint32_t sum = 0;
  for (size_t i = 0; i + 4 < len; ++i) sum += b[i];
  memcpy(b + len - 4, &sum, 4);
  free(d);
  return b;
}

#endif
