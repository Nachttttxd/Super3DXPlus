// A ghost's run as the game races it. The game records a ghost battle's run only up to the goal line (src/car.c ghost_save), so a ghost raced
// from it stops dead on the line and never counts as finished. The arcade's own runs go on past it: the car brakes to 120 km/h and cruises
// for 10 s or more. The server adds that stretch to every run it gives out: RUN_TAIL samples, braking at the arcade's rate. The stretch stays
// short of the next road area (the samples keep the last one's), which comes as soon as 26 m past the line on some routes.

export const RUN_TAIL = 190; // (9.5 s at 20 samples a second, the arcade's shortest)
const SAMPLE = 48,
  CRUISE = 33350, // mm/s: the arcade's speed after the goal
  BRAKE = 24000; // mm/s/s: its braking from race speed to that

// the metres a run may go past its goal line before the road's next area, by ramp (src/ghostdb.h's order) and the routes that allow more:
// the least seen in the arcade's runs past the goal, less 8 m (30 where it has none)
const TAIL_M = [54, 330, 318, 326, 171, 295, 17, 298, 333, 273, 334, 310, 326, 319, 38, 30, 30, 318, 351, 331, 316, 360];
const TAIL_ROUTE_M = {0: { 0: 229, 1: 228, 3: 321, 5: 360, 7: 55, 9: 360, 10: 353 }, 1: { 0: 360, 2: 360, 3: 360, 4: 360, 5: 360, 6: 360, 7: 360, 8: 360, 10: 360, 12: 358, 13: 359, 14: 332, 17: 346 }, 2: { 0: 348, 1: 348, 5: 330, 6: 357, 9: 360, 10: 340, 11: 360, 12: 360 }, 3: { 0: 360, 1: 360, 4: 360, 5: 344, 7: 360, 8: 343, 9: 330 }, 4: { 4: 320, 5: 325, 6: 360, 7: 322, 8: 357, 9: 347, 10: 339, 11: 353 }, 5: { 0: 346, 1: 343, 2: 331, 4: 320, 5: 334, 7: 343, 8: 360 }, 6: { 0: 348, 1: 336, 2: 360, 5: 356, 6: 360, 7: 331, 8: 360 }, 7: { 0: 324, 1: 355 }, 9: { 0: 355, 1: 354, 2: 354, 3: 314, 4: 322, 6: 360, 7: 360, 8: 321, 9: 329 }, 10: { 1: 360, 2: 360, 3: 360, 4: 360, 5: 360, 6: 360, 7: 359, 8: 348, 9: 356, 11: 340, 12: 360 }, 11: { 0: 360, 1: 360, 2: 357, 3: 360, 4: 360, 5: 360, 7: 360, 8: 336 }, 12: { 0: 342, 1: 330, 4: 348, 5: 360, 6: 360, 8: 335, 10: 339, 11: 340, 12: 333 }, 14: { 1: 39, 4: 39, 7: 39, 9: 347, 10: 327, 11: 337, 12: 338, 13: 335, 15: 278, 16: 277, 17: 278, 19: 277, 20: 277, 21: 267, 22: 278, 23: 337, 24: 349, 25: 340, 28: 351, 30: 338, 31: 349, 32: 323, 33: 343, 35: 336, 36: 347, 37: 70, 38: 72, 40: 70, 42: 71, 43: 70, 44: 71, 46: 360, 47: 359, 48: 360, 49: 360, 51: 275, 55: 360, 56: 360, 57: 360 }};

// the run with its tail; the length it will have (run_len + RUN_TAIL samples) is the game's check
export function servedLen(len) {
  return len ? len + SAMPLE * RUN_TAIL : 0;
}

export function addTail(run, ramp, route) {
  const v = new DataView(run.buffer, run.byteOffset, run.byteLength);
  const areas = v.getUint32(4, true),
    head = 24 + 4 * areas,
    step = v.getUint32(16 + 4 * areas, true),
    n = v.getUint32(20 + 4 * areas, true),
    m = n + RUN_TAIL;
  // the samples: bytes each the running sum of those before (mod 256), byte j of sample i at j * n + i
  const d = new Uint8Array(SAMPLE * n);
  let acc = 0;
  for (let i = 0; i < d.length; i++) d[i] = acc = (acc + run[head + i]) & 0xff;
  const out = new Uint8Array(SAMPLE * m);
  for (let j = 0; j < SAMPLE; j++) out.set(d.subarray(j * n, j * n + n), j * m);
  const last = new Uint8Array(SAMPLE),
    lv = new DataView(last.buffer);
  for (let j = 0; j < SAMPLE; j++) last[j] = d[j * n + n - 1];
  const dt = step / 60,
    room = Math.max(0, ((TAIL_ROUTE_M[ramp] || {})[route] ?? TAIL_M[ramp] ?? 30) - 2) * 1000;
  let odo = lv.getFloat32(0, true),
    spd = Math.max(0, lv.getFloat32(12, true)),
    went = 0;
  for (let i = n; i < m; i++) {
    const left = Math.max(0, room - went);
    let next = spd > CRUISE ? Math.max(CRUISE, spd - BRAKE * dt) : spd;
    next = Math.min(next, Math.sqrt(2 * BRAKE * left)); // (stopped by the end of its room)
    const move = Math.min(left, ((spd + next) / 2) * dt);
    went += move;
    spd = next;
    lv.setFloat32(0, odo + went, true);
    lv.setFloat32(12, spd, true);
    for (let j = 0; j < SAMPLE; j++) out[j * m + i] = last[j];
  }
  // the new file: the header with the new count, the samples coded again, the byte sum
  const len = head + SAMPLE * m + 4,
    b = new Uint8Array(len),
    bv = new DataView(b.buffer);
  b.set(run.subarray(0, head));
  bv.setUint32(20 + 4 * areas, m, true);
  let prev = 0;
  for (let i = 0; i < out.length; i++) (b[head + i] = (out[i] - prev) & 0xff), (prev = out[i]);
  let sum = 0;
  for (let i = 0; i < len - 4; i++) sum = (sum + b[i]) >>> 0;
  bv.setUint32(len - 4, sum, true);
  return b;
}
