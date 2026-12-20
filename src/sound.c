#include "sound.h"
#include "sounddb.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- engine model, from nsAudio::engine_calc and the tables it reads ----
 * Each layer is a looped sample with a band (r0..r1 fade in, r2..r3 fade out)
 * and the rpm at which it plays at its recorded pitch. Gain is (w)^0.2778 of
 * the band weight w; pitch is 2^((rpm - base) / 3205). Each car type has its
 * sound set (src/sounddb.h), e.g. the tuned rotaries' rx714-717 engine and
 * rn_m11t2-14t2 muffler. */
typedef sounddb_band band;

static float band_gain(const band *b, float rpm) {
  float w;
  if (rpm < b->r0 || rpm > b->r3) return 0;
  if (rpm < b->r1) w = (rpm - b->r0) / (float)(b->r1 - b->r0);
  else if (rpm <= b->r2) w = 1;
  else w = (rpm - b->r3) / (float)(b->r2 - b->r3);
  return powf(w, 0.2778f);
}

static float band_pitch(const band *b, float rpm) { return exp2f((rpm - b->base) * 0.000312012f); }

/* ---- samples and voices ---- */

typedef struct {
  short *data;
  int n, rate;
} sample;

enum {
  S_ENG0, S_ENG1, S_ENG2, S_ENG3, S_MUF0, S_MUF1, S_MUF2, S_MUF3,
  S_SLIP, S_WALL, S_TURBIN, S_AIR, S_BRAKE, S_REV, S_CRASH1, S_CRASH4, S_VALVE, S_CURSOR, S_SELECT, S_CANCEL, S_START,
  S_TIME_COUNT, S_TIME_COUNT_LAST, S_TIME_EXTEND, S_FINISH, S_TURN, S_TURN2, S_TURN3, S_START321, S_START_GO, S_FINISH2, S_CUTIN2, S_TUNING_BAR,
  S_RESULT2, S_RESULT_PASS, S_APPROACH2, S_APPROACH3, S_TURN3_CUTIN,
  /* the story movies' shows' others (src/storydemo.h: snd_effect) */
  S_VALB2, S_VALB3, S_GYAP, S_DOOR_OPEN, S_DOOR_CLOSE, S_ENGINE_START, S_PHONE2, S_RYBAL_INTRO,
  /* the dress-up part worn's (menu.c tg_wear_step: SE 0x41, 0x1e), the class-up's and the
   * story tuning work's levelup (SE 0x34); the wheel worn's jack (0x47, 0x46) and wrench
   * (0x4a, 0x4b), the level 63 part's COMPLETE (0x48); the title select's titles coming in (0x30);
   * the versus stars' star landing (0x2c) and big star (0x38) */
  S_PARTS_EQUIP, S_TUNING, S_LEVELUP, S_JACK_UP, S_JACK_DOWN, S_TUNING1, S_TUNING2, S_PARTS_COMP, S_RANK, S_WIN, S_WIN_BIGSTAR,
  /* the turbo's other two turbines (S_TURBIN by the power tune) and the backfire's two */
  S_TURBIN2, S_TURBIN3, S_BACKFIRE1, S_BACKFIRE2,
  S_APPROACH4, S_APPROACH5, S_TURNING5, S_APPROACH6, S_ODO_COUNT, S_TURNING4, S_ERROR, /* (turning4: a player leaves a versus race; error: one leaves its lobby) approach6: the distance callouts' glint (5 km, 3 km remaining);  approach4: the versus' last stretch alarm; the 10 out run's beep as the rival's line is near (system_se/approach5, 0.3 s) */
  S_HANABI1, S_HANABI2, /* the fireworks' launch and burst (SE 0x2e, 0x2f: stagefx.c) */
  S_CRASH2, S_CRASH3, S_CRASH5, S_CRASH6, /* the hits' others (Mc_Req's one-shots 5, 6, 8, 50); data from before them: crash1's and crash4's in their place */
  S_OTHER1, S_OTHER2, /* the traffic's engines (the other bank 0x9320a00: other1 for five voices, other2 for three, the trucks') */
  S_BRAKE2, /* the brakes' other squeal (initializeLoop's table: a car whose Mc_Load brake choice is 9 or 10); data from before it: brake1 */
  S_COIN, S_COIN_FLASH, /* the Maxi Coin falling, and the flash it goes in (SE 0x50, 0x51); data from before them: silent */
  S_PARTS_GET, /* clSeqTgCrownGetThread::run's at its frame 47, as the crown comes in (SE 0x42); data from before it: silent */
  S_COUNT
};
/* every car type's engine and muffler loops (S_ENG0..S_MUF3 point into these) */
static sample ENGINE_SAMPLES[SOUNDDB_NSETS][8];
static const sounddb_set *engine_set = &SOUNDDB_SETS[0];
static const char *EFFECT_FILES[S_COUNT - S_SLIP] = { "slip", "wall", "turbin1", "air1", "brake1", "rx7_rev1", "crash1", "crash4", "valb1",
                                                      "cursor", "select", "cancel", "gamestart",
                                                      "ti_count", "ti_count2", "turning6", "finish1",
                                                      "turning", "turning2", "turning3", "start321", "start_go",
                                                      "finish2", "cutin2", "tuning_bar", "result2",
                                                      "result_pass", "approach2", "approach3", "turning3_cutin",
                                                      "valb2", "valb3", "gyap", "door_open", "door_close",
                                                      "engine_start", "phone2", "rybal_intro", "parts_equip",
                                                      "tuning", "levelup", "jack_up", "jack_down", "tuning1",
                                                      "tuning2", "parts_comp", "rank", "win", "win_bigstar",
                                                      "turbin2", "turbin3", "backfire1", "backfire2", "approach4", "approach5", "turning5", "approach6", "odo_count", "turning4", "error",
                                                      "hanabi1", "hanabi2", "crash2", "crash3", "crash5", "crash6", "other1", "other2", "brake2", "coin", "coin_flash", "parts_get" };
static sample SAMPLES[S_COUNT];

/* Loop voices map 1:1 to the first samples (to S_REV, the rotary's rev tone); one-shots get their own pool. */
#define N_LOOP (S_REV + 1)
#define N_SHOT 16

typedef struct {
  const sample *s;
  double pos;
  volatile float vol, pitch; /* targets, written by the game thread */
  volatile float pan;        /* -1 left .. 1 right (0: both sides as before) */
  float cur_vol;             /* ramped on the audio thread */
  volatile int seq;          /* one-shots: bumped to (re)start */
  int played_seq;
} voice;

static voice LOOPS[N_LOOP], SHOTS[N_SHOT];
/* the traffic's engines (yt::CSE::Ot_Req, yt::CSoundIdBank): five voices of other1 for the cars, three of other2 for the trucks (ECarType 0x2d),
 * each lent to one traffic car while it is within reach (car_state.tse's key, -1 free) */
#define N_OTHER 8
static voice OTHERS[N_OTHER];
static int other_key[N_OTHER] = { -1, -1, -1, -1, -1, -1, -1, -1 };
static voice BAR; /* the story result's points gauge counting (SE 0x43, looped till stopped) */
static int shot_next;

/* Minimal RIFF reader: PCM u8 or s16, mono. */
static int load_wav(sample *s, const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return -1;
  unsigned char hdr[12];
  int bits = 0, chans = 0, ok = -1;
  if (fread(hdr, 1, 12, f) == 12 && !memcmp(hdr, "RIFF", 4) && !memcmp(hdr + 8, "WAVE", 4)) {
    unsigned char ck[8];
    while (fread(ck, 1, 8, f) == 8) {
      unsigned size = ck[4] | ck[5] << 8 | ck[6] << 16 | (unsigned)ck[7] << 24;
      if (!memcmp(ck, "fmt ", 4)) {
        unsigned char fmt[16];
        if (size < 16 || fread(fmt, 1, 16, f) != 16) break;
        chans = fmt[2] | fmt[3] << 8;
        s->rate = fmt[4] | fmt[5] << 8 | fmt[6] << 16 | fmt[7] << 24;
        bits = fmt[14] | fmt[15] << 8;
        fseek(f, (long)(size - 16 + (size & 1)), SEEK_CUR);
      } else if (!memcmp(ck, "data", 4)) {
        if (chans != 1 || (bits != 8 && bits != 16)) break;
        unsigned char *raw = malloc(size);
        if (!raw || fread(raw, 1, size, f) != size) { free(raw); break; }
        s->n = (int)(size / (bits / 8));
        s->data = malloc(sizeof(short) * (size_t)s->n);
        for (int i = 0; i < s->n; ++i)
          s->data[i] = bits == 8 ? (short)((raw[i] - 128) << 8) : (short)(raw[2 * i] | raw[2 * i + 1] << 8);
        free(raw);
        ok = 0;
        break;
      } else {
        fseek(f, (long)(size + (size & 1)), SEEK_CUR);
      }
    }
  }
  fclose(f);
  return ok;
}

int snd_init(const char *data_dir) {
  char path[1024];
  int missing = 0;
  for (int i = S_SLIP; i < S_COUNT; ++i) {
    snprintf(path, sizeof path, "%s/sound/%s.wav", data_dir, EFFECT_FILES[i - S_SLIP]);
    if (load_wav(&SAMPLES[i], path) != 0 && i != S_REV && i != S_BRAKE && i < S_CRASH2) missing++; /* (the rev tone, the brakes and the other hits: data
                                                                                                 converted before they were added has none) */
  }
  { /* the other hits' samples missing: the nearest there is (crash2, 3, 6: crash1; crash5: crash4) */
    static const int MISS[4][2] = { { S_CRASH2, S_CRASH1 }, { S_CRASH3, S_CRASH1 }, { S_CRASH5, S_CRASH4 }, { S_CRASH6, S_CRASH1 } };
    int none = 0;
    for (int k = 0; k < 4; ++k)
      if (!SAMPLES[MISS[k][0]].n) SAMPLES[MISS[k][0]] = SAMPLES[MISS[k][1]], none++;
    if (none || !SAMPLES[S_BRAKE].n) fprintf(stderr, "sound: %d of the hits' samples and %s brake squeal missing (data converted before 1.1.2: run the setup again)\n", none, SAMPLES[S_BRAKE].n ? "not the" : "the");
  }
  for (int k = 0; k < SOUNDDB_NSETS; ++k)
    for (int i = 0; i < 8; ++i) {
      const char *name = i < 4 ? SOUNDDB_SETS[k].engine[i] : SOUNDDB_SETS[k].muffler[i - 4];
      snprintf(path, sizeof path, "%s/sound/engine/%s.wav", data_dir, name);
      if (load_wav(&ENGINE_SAMPLES[k][i], path) != 0) missing++;
    }
  for (int i = 0; i < N_LOOP; ++i) {
    LOOPS[i].s = &SAMPLES[i];
    LOOPS[i].pitch = 1;
  }
  snd_set_car(5, 24); /* the FD3S, tuned */
  return missing ? -1 : 0;
}

/* nsAudio's per car: the blow-off valve (clAudio::playLoop 4: the one-shot valb1..3 by the car's
 * ECarType, table 0x931be80) and the turbine (clAudio::loadTunedLoop: loop 1 turbin1..3 by the
 * power tune, at least 4 and at most 10: rows of 0x931bf40) */
static const unsigned char VALB_BY_TYPE[48] = {
  0, 1, 1, 0, 0, 0, 2, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0, 1, 0, 0, 1, 2, 2, 0,
  2, 0, 1, 0, 0, 1, 2, 0, 0, 2, 2, 0, 0, 2, 0, 0, 1, 2, 2, 0, 2, 2, 0, 0,
};
static int valb_sample = S_VALVE;

void snd_set_car(unsigned type, int power) {
  int v = type < 48 ? VALB_BY_TYPE[type] : 0;
  valb_sample = v == 0 ? S_VALVE : v == 1 ? S_VALB2 : S_VALB3;
  int p = power < 4 ? 4 : power > 10 ? 10 : power;
  LOOPS[S_TURBIN].s = &SAMPLES[p <= 3 ? S_TURBIN : p <= 6 ? S_TURBIN2 : S_TURBIN3];
  const unsigned char *by_type = power >= 8 ? SOUNDDB_BY_TYPE : SOUNDDB_BY_TYPE_STOCK;
  int k = type < SOUNDDB_NTYPES ? by_type[type] : 0;
  /* the audio thread reads each voice's sample pointer once per mix */
  for (int i = 0; i < 8; ++i) LOOPS[S_ENG0 + i].s = &ENGINE_SAMPLES[k][i];
  engine_set = &SOUNDDB_SETS[k];
}

/* a one-shot voice is still playing this sample (nsAudio SNDOneshotIsPlaying) */
static int shot_playing(int sample_id) {
  for (int i = 0; i < N_SHOT; ++i)
    if (SHOTS[i].s == &SAMPLES[sample_id] && SHOTS[i].s->n) return 1;
  return 0;
}

static void play_shot_sample(const sample *s, float vol, float pitch) {
  /* a free voice, else the next in turn (a sound still playing is not cut for a new one while another is free) */
  voice *v = &SHOTS[shot_next];
  for (int i = 0; i < N_SHOT; ++i) {
    voice *c = &SHOTS[(shot_next + i) % N_SHOT];
    if (!c->s) {
      v = c;
      shot_next = (shot_next + i) % N_SHOT;
      break;
    }
  }
  shot_next = (shot_next + 1) % N_SHOT;
  v->s = s;
  v->vol = vol;
  v->pitch = pitch;
  v->seq++;
}

static void play_shot(int sample_id, float vol, float pitch) { play_shot_sample(&SAMPLES[sample_id], vol, pitch); }

/* nsAudio's one-shot table gives the countdown's two volume 1.5, approach2 and 3 and the
 * 10-in-a-row's beaten one's cutin2 (SE 0x4c) 2.0, the rest 1.0 */
static volatile int car_muted;
void snd_menu(int which) {
  /* the route signs' chimes go with the car's mute (the 10-in-a-row's transitions) */
  if (car_muted && (which == SND_TURN || which == SND_TURN2 || which == SND_TURN3)) return;
  if (getenv("MT3DX_LOG")) fprintf(stderr, "snd_menu %d\n", which);
  int loud = which == SND_APPROACH2 || which == SND_APPROACH3 || which == SND_BEATEN;
  play_shot(which == SND_BEATEN ? S_CUTIN2 : which == SND_ALARM ? S_APPROACH4 : S_CURSOR + which,
            which == SND_START321 || which == SND_START_GO ? 1.2f : loud ? 1.6f : 0.8f, 1.0f);
}

void snd_effect(const char *wav, float vol) {
  for (int i = S_SLIP; i < S_COUNT; ++i) {
    /* (the patched iOS SDK has no plain strcmp for armv7) */
    const char *a = EFFECT_FILES[i - S_SLIP], *b = wav;
    while (*a && *a == *b) a++, b++;
    if (*a == *b) {
      play_shot(i, 0.8f * vol, 1.0f);
      return;
    }
  }
}

void snd_stop_effect(const char *wav) {
  for (int i = S_SLIP; i < S_COUNT; ++i) {
    const char *a = EFFECT_FILES[i - S_SLIP], *b = wav;
    while (*a && *a == *b) a++, b++;
    if (*a != *b) continue;
    for (int k = 0; k < N_SHOT; ++k)
      if (SHOTS[k].s == &SAMPLES[i]) SHOTS[k].vol = 0.0f;
    return;
  }
}

void snd_menu_loop(int which, int on) {
  if (which != SND_TUNING_BAR) return;
  if (on) {
    BAR.s = &SAMPLES[S_TUNING_BAR];
    BAR.pitch = 1.0f;
    BAR.seq++;
  }
  BAR.vol = on ? 0.8f : 0.0f;
}

/* ---- game-side control ---- */

static struct {
  float rpm;
  float accel, accel_target, accel_step; /* clAudioControl EngAccelOn/Off/ShiftUp/Down, 0..5000 */
  int throttle_on;
  float valve_cooldown, shot_cooldown;
  float tick;
  int valb_on, backfire_on, gyap_on, backfire_k;
  float valb_left; /* the valve's sound playing (Mc_Req: SNDIsPlayingValb) */
} E = { 1000, 1000, 1000, 1000, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

/* nsAudio's pitch: a one-shot's frequency is its playback rate over the wave's rate (OneshotSndReq
 * 0x853c0ac: freq / wave desc +4, 22050 for every race_se wave); a loop's is an offset from that rate
 * (LoopSndCtrl 0x853bed8: (22050 + freq, clamped 0..179999) / 22050) */
static float shot_pitch(float hz) { return hz > 0 ? hz / 22050.0f : 1.0f; }
static float loop_pitch(float off) {
  float f = 22050.0f + off;
  return (f < 0 ? 0 : f > 179999.0f ? 179999.0f : f) / 22050.0f;
}

static volatile float bal_engine = 1.0f, bal_turbo = 1.0f, bal_traffic = 0.6f, bal_tires = 1.0f;
static int rev_tone = 1;
#define REV_HZ 22000.0f /* (Mc_Req's SNDFrequencyRev(0x55f0)) */
#define REV_LEVEL 0.7f /* (the buzzer at 70% of the arcade's level, by request) */
void snd_set_rev_tone(int on) { rev_tone = on != 0; }
void snd_set_traffic(float level) { bal_traffic = level < 0 ? 0 : level > 2 ? 2 : level; }
void snd_set_tires(float level) { bal_tires = level < 0 ? 0 : level > 2 ? 2 : level; } /* (VOLUME > TIRES: the slip and brake squeals) */

/* VOLUME's sound of a channel as its level is set (issue 68), through the car's mix as in a race: a hit (CAR SOUNDS), a moment of the
 * car's engine at speed (ENGINE: its third loop, the mid revs), of the turbine's whine (TURBO), a traffic car's engine (TRAFFIC) */
void snd_preview(int which) {
  switch (which) {
  case SND_PREVIEW_CAR: play_shot(S_CRASH1, 0.73f, 1.0f); break;
  case SND_PREVIEW_ENGINE: {
    const sample *e = LOOPS[S_ENG2].s; /* (the car's: snd_set_car's set; its loop played once, a moment) */
    if (e && e->n) play_shot_sample(e, 0.73f * bal_engine, 1.0f);
    break;
  }
  case SND_PREVIEW_TURBO: play_shot(S_TURBIN3, 0.73f * 0.25f * bal_turbo, 1.0f); break;
  case SND_PREVIEW_TRAFFIC: play_shot(S_OTHER1, 0.73f * 1.1f * 0.8f * bal_traffic, loop_pitch(38000.0f)); break;
  case SND_PREVIEW_TIRES: play_shot(S_SLIP, 0.73f * 1.55f * 0.6f * bal_tires, 1.0f); break; /* (a squeal as a hard corner's) */
  }
}

void snd_set_balance(float engine, float turbo) {
  bal_engine = engine < 0 ? 0 : engine > 2 ? 2 : engine;
  bal_turbo = turbo < 0 ? 0 : turbo > 2 ? 2 : turbo;
}

void snd_update(car_state *car, const car_input *in, float dt) {
  /* throttle state and gear changes drive the muffler level like the arcade */
  int on = in->throttle > 0.1f;
  if (on && !E.throttle_on) { E.accel_target = 5000; E.accel_step = 1000; }
  if (!on && E.throttle_on) {
    E.accel_target = 1000; E.accel_step = 1000;
  }
  E.throttle_on = on;
  if (car->shift_event > 0) {
    E.accel = fmaxf(0, E.accel_target - 5000); E.accel_step = 400;
  } else if (car->shift_event < 0) {
    E.accel = fminf(5000, E.accel_target + 5000); E.accel_step = 8;
  }
  car->shift_event = 0;
  /* muffler_calc runs per 60 Hz tick */
  for (E.tick += dt; E.tick >= 1.0f / 60.0f; E.tick -= 1.0f / 60.0f) {
    if (E.accel > E.accel_target) E.accel = fmaxf(E.accel_target, E.accel - E.accel_step);
    else if (E.accel < E.accel_target) E.accel = fminf(E.accel_target, E.accel + E.accel_step);
  }
  E.valve_cooldown -= dt;
  E.shot_cooldown -= dt;

  E.rpm += (car->rpm - E.rpm) * fminf(1.0f, dt * 20.0f);
  float accel = E.accel / 5000.0f;
  /* The bands end at the highest rpm the arcade's engine reaches (r3, 9000 for most sets) and are silent past it: the port's physics goes past it (the limiter's
   * bounce, a car held in gear, the automatic gearbox's late shifts), and the whole engine went quiet there (the Evo VIII, on the automatic too). The level
   * is held at the top band's last value instead; the pitch goes on rising. */
  float top_e = 0, top_m = 0;
  for (int i = 0; i < 4; ++i) {
    if (engine_set->engine_bands[i].r0 < 10000 && engine_set->engine_bands[i].r3 > top_e) top_e = (float)engine_set->engine_bands[i].r3;
    if (engine_set->muffler_bands[i].r0 < 10000 && engine_set->muffler_bands[i].r3 > top_m) top_m = (float)engine_set->muffler_bands[i].r3;
  }
  const float rpm_e = top_e > 0 ? fminf(E.rpm, top_e) : E.rpm, rpm_m = top_m > 0 ? fminf(E.rpm, top_m) : E.rpm;
  for (int i = 0; i < 4; ++i) {
    LOOPS[S_ENG0 + i].vol = bal_engine * 0.30f * band_gain(&engine_set->engine_bands[i], rpm_e) * (0.55f + 0.45f * accel);
    LOOPS[S_ENG0 + i].pitch = band_pitch(&engine_set->engine_bands[i], E.rpm);
    LOOPS[S_MUF0 + i].vol = bal_engine * 0.34f * band_gain(&engine_set->muffler_bands[i], rpm_m) * accel;
    LOOPS[S_MUF0 + i].pitch = band_pitch(&engine_set->muffler_bands[i], E.rpm);
  }

  /* the arcade's own requests (car_se, yt::CSE::Mc_Req): the turbine and the wind as loops,
   * the blow-off valve once it is not playing, the backfire (backfire1, 2 by turns) and the
   * gyap as they come (the valve's sample by the car: snd_set_car; the R32's) */
  const car_se *se = &car->se;
  /* (the turbine's level against the engine: measured on a recording of the arcade's own Evo IX, fully tuned, at full
   * boost, its whine (5 to 6.5 kHz) sat 19 dB under the engine's 80 to 1500 Hz; with 0.73 here it sat 9 to 11 dB under:
   * a jet over the engine. 0.25 gives the arcade's balance) */
  LOOPS[S_TURBIN].vol = se->turbo ? bal_turbo * 0.25f * se->turbin_vol : 0.0f;
  LOOPS[S_TURBIN].pitch = loop_pitch(se->turbin_hz);
  LOOPS[S_AIR].vol = 0.73f * se->air_vol;
  LOOPS[S_AIR].pitch = loop_pitch(se->air_hz);
  /* the rotary's rev tone (Mc_Req: while +0x1d is set, SNDVolumeRev(+0x84 at the air's scale) and SNDFrequencyRev(22000) on loop 5,
   * race_se/rx7_rev1); off with REV TONE OFF (snd_set_rev_tone) */
  {
    static int was;
    const int on = se->rev && rev_tone;
    LOOPS[S_REV].vol = on ? bal_engine * 0.73f * REV_LEVEL * se->rev_vol : 0.0f;
    LOOPS[S_REV].pitch = loop_pitch(REV_HZ);
    if (on && !was) fprintf(stderr, "sound: rotary rev tone on (level %.2f, rpm %.0f)%s\n", se->rev_vol, car->rpm, SAMPLES[S_REV].n ? "" : " but rx7_rev1.wav is missing: convert the data again");
    was = on;
  }
  E.valb_left -= dt;
  if (se->valb && E.valb_left <= 0) {
    play_shot(valb_sample, 0.73f * 0.73f * se->valb_vol, 1.0f);
    E.valb_left = SAMPLES[valb_sample].rate > 0 ? (float)SAMPLES[valb_sample].n / (float)SAMPLES[valb_sample].rate : 0.5f;
  }
  if (se->backfire && !E.backfire_on) {
    int id = (E.backfire_k++ & 1) ? S_BACKFIRE1 : S_BACKFIRE2;
    play_shot(id, 0.73f * se->backfire_vol, shot_pitch(se->backfire_hz));
  }
  E.backfire_on = se->backfire;
  if (se->gyap && !E.gyap_on) play_shot(S_GYAP, 0.73f * se->gyap_vol, shot_pitch(se->gyap_hz));
  E.gyap_on = se->gyap;

  /* the tyres' squeal and the wall's scrape as the arcade's physics asks (Mc_Req: SNDVolumeSlip / SNDFrequencySlip, SNDVolumeWall /
   * SNDFrequencyWall, each level x 0.73), the squeal at its loop's own gain (the loop bank 0x9320a80: slip 1.55); before, the port's guess
   * from the car's slide and its wall contact */
  LOOPS[S_SLIP].vol = 0.73f * 1.55f * se->slip_vol * bal_tires;
  LOOPS[S_SLIP].pitch = loop_pitch(se->slip_hz);
  /* (the arcade's scrape comes of its wall contact record, CMachine +0xd4/+0xd5, which the port's own wall handling does not fill:
   * Set_SE_Effect_Reactive leaves +0x98 at 0. The port's contact stands in for it until that is known) */
  const float kmh = car_kmh(car);
  if (se->wall_vol > 0.0f) {
    LOOPS[S_WALL].vol = 0.73f * se->wall_vol;
    LOOPS[S_WALL].pitch = loop_pitch(se->wall_hz);
  } else {
    LOOPS[S_WALL].vol = car->wall_hit > 0 && kmh > 10 ? fminf(0.6f, 0.2f + kmh / 300.0f) : 0;
    LOOPS[S_WALL].pitch = 0.9f + 0.3f * fminf(1.0f, kmh / 250.0f);
  }
  /* the turbine and brake loops the car was given (car.c read_se: Mc_Load's choice; snd_set_car's from the power tune until it is known) */
  if (se->loop_b >= 0) LOOPS[S_TURBIN].s = &SAMPLES[se->loop_b <= 3 ? S_TURBIN : se->loop_b <= 6 ? S_TURBIN2 : S_TURBIN3];
  LOOPS[S_BRAKE].s = &SAMPLES[se->loop_c >= 9 && SAMPLES[S_BRAKE2].n ? S_BRAKE2 : S_BRAKE];
  {
    static int b_was = -2, c_was = -2;
    if (se->loop_b != b_was || se->loop_c != c_was)
      fprintf(stderr, "sound: the car's loops (Mc_Load %d %d): turbin%d, brake%d%s\n", se->loop_b, se->loop_c,
              se->loop_b < 0 ? 0 : se->loop_b <= 3 ? 1 : se->loop_b <= 6 ? 2 : 3, se->loop_c >= 9 ? 2 : 1,
              se->loop_c >= 9 && !SAMPLES[S_BRAKE2].n ? " (brake2.wav missing: brake1)" : "");
    b_was = se->loop_b, c_was = se->loop_c;
  }

  /* the brakes' squeal (Mc_Req: SNDVolumeBrake(+0x88 x 0.73), SNDFrequencyBrake(+0x8c) on the loop of race_se/brake1 or 2, its gain 1.6) */
  LOOPS[S_BRAKE].vol = 0.73f * 1.6f * se->brake_vol * bal_tires;
  LOOPS[S_BRAKE].pitch = loop_pitch(se->brake_hz);
  {
    static int was;
    const int on = se->brake_vol > (was ? 0.005f : 0.05f); /* (logged once a squeal is under way, not at each flicker near nothing) */
    if (on && !was && getenv("MT3DX_LOG")) fprintf(stderr, "sound: brake squeal (level %.2f, %+.0f Hz)%s\n", se->brake_vol, se->brake_hz, SAMPLES[S_BRAKE].n ? "" : " but brake1.wav is missing");
    was = on;
  }
  /* the traffic's engines (yt::CSE::Ot_Req for each car on the road, car.c read_traffic_se): its place against the listener (here the camera)
   * in the listener's frame (COtherSE's place is in 1/100 of the display's units); past 30000 of those its voice goes back to the bank
   * (CSoundIdBank::Back), within it one is lent (Rent: a truck's from other2's three, the rest from other1's five; none free, none heard).
   * SNDOtherSetPos (x x -0.00035, 0, z x -0.00065): OpenAL's default distance model, the level 1 / distance past 1 (about 1.5 m ahead,
   * 3 m to the side); SNDOtherSetFrequency its +0x10 (22050 + it, as the loops'), SNDOtherSetVolPer 0.73 x its +0xc */
  {
    int seen[N_OTHER] = { 0 };
    const float *V = car->cam_view;
    for (int k = 0; k < car->n_tse; ++k) {
      const float dx = car->tse[k].pos[0] * 0.01f - car->cam_pos[0], dy = car->tse[k].pos[1] * 0.01f - car->cam_pos[1],
                  dz = car->tse[k].pos[2] * 0.01f - car->cam_pos[2];
      const float lx = V[0] * dx + V[4] * dy + V[8] * dz, ly = V[1] * dx + V[5] * dy + V[9] * dz, lz = V[2] * dx + V[6] * dy + V[10] * dz;
      const int key = car->tse[k].key, truck = car->tse[k].type == 0x2d;
      int v = -1;
      for (int i = 0; i < N_OTHER; ++i)
        if (other_key[i] == key) v = i;
      if ((lx * lx + ly * ly + lz * lz) * 1e4f > 9e8f) continue; /* (out of reach: its voice, if any, is let go below) */
      if (v < 0)
        for (int i = truck ? 5 : 0; i < (truck ? 8 : 5); ++i)
          if (other_key[i] < 0) {
            v = i;
            other_key[i] = key;
            OTHERS[i].s = &SAMPLES[truck ? S_OTHER2 : S_OTHER1];
            OTHERS[i].cur_vol = 0.0f;
            if (getenv("MT3DX_LOG")) fprintf(stderr, "sound: traffic car %d (type %d) has voice %d (%s, %.0f m off)%s\n", key, car->tse[k].type, i, truck ? "other2" : "other1",
                                             sqrtf(lx * lx + lz * lz) * 0.1f, SAMPLES[truck ? S_OTHER2 : S_OTHER1].n ? "" : " but its wav is missing");
            break;
          }
      if (v < 0) continue;
      seen[v] = 1;
      const float ax = lx * 100.0f * 0.00035f, az = lz * 100.0f * 0.00065f, d = sqrtf(ax * ax + az * az);
      OTHERS[v].vol = 0.73f * car->tse[k].vol * bal_traffic / (d > 1.0f ? d : 1.0f); /* (VOLUME > TRAFFIC: bal_traffic) */
      OTHERS[v].pitch = loop_pitch(car->tse[k].hz);
      OTHERS[v].pan = d > 1e-3f ? fmaxf(-1.0f, fminf(1.0f, ax / fmaxf(d, 1.0f))) : 0.0f; /* (the camera's right: +x) */
    }
    for (int i = 0; i < N_OTHER; ++i)
      if (!seen[i]) OTHERS[i].vol = 0.0f, other_key[i] = -1;
  }
  /* the hits as the arcade's physics asks for them (Mc_Req's one-shots, issue 70: the port's own guess from the speed lost played crash4, the hard one,
   * for most hits): +0xc8 crash2 or crash3 (crash3 three frames in four) or crash6 (+0xd4 1), +0xd8 crash5, +0xe4 crash4, each while that one is not
   * still playing; +0xf0 crash1 (each time it is asked for: here at its flag's rise, as the backfire). What sets them (CMachine::Set_SE_Effect_Reactive):
   * +0xc8 a wall's (CMachine +0xd4) or a car's (+0x90) contact, +0xd4 = !SAreaData::CheckGuardRail at the car's place: crash6 is a wall with no guard
   * rail, crash2/3 a guard rail (a car's contact keeps the last wall's). +0xf0 is yt::CPassing's (CMachine +0x2a4): a car passed close by, crash1 at
   * 33000 Hz. None of them is a landing: the arcade has no landing sound of its own (one-shot table 0x9320b88: 4 crash1 .. 8 crash5, 50 crash6). */
  static unsigned hit_frame = ~0u;
  if (car->lamp_tick != hit_frame) { /* (once an arcade frame, as Mc_Req: a smooth motion's frames see one frame's request more than once) */
    static int f0_was;
    const unsigned frame = hit_frame = car->lamp_tick; /* (the arcade's frame counter: crash2 on one frame in four) */
    const int c8 = se->hit_kind == 1 ? S_CRASH6 : (frame & 3) == 0 ? S_CRASH2 : S_CRASH3;
    const int ids[3] = { c8, S_CRASH5, S_CRASH4 };
    for (int k = 0; k < 3; ++k)
      if (se->hit[k] && !shot_playing(ids[k])) {
        play_shot(ids[k], 0.73f * se->hit_vol[k], shot_pitch(se->hit_hz[k]));
        if (getenv("MT3DX_LOG")) fprintf(stderr, "sound: hit %d (crash%d) vol %.2f %.0f Hz\n", k, ids[k] == S_CRASH2 ? 2 : ids[k] == S_CRASH3 ? 3 : ids[k] == S_CRASH6 ? 6 : ids[k] == S_CRASH5 ? 5 : 4, se->hit_vol[k], se->hit_hz[k]);
      }
    if (se->hit[3] && !f0_was) {
      play_shot(S_CRASH1, 0.73f * se->hit_vol[3], shot_pitch(se->hit_hz[3]));
      if (getenv("MT3DX_LOG")) fprintf(stderr, "sound: hit 3 (crash1) vol %.2f %.0f Hz\n", se->hit_vol[3], se->hit_hz[3]);
    }
    f0_was = se->hit[3];
  }
  for (int k = 0; k < CAR_RIVALS; ++k) { /* a versus' other car's crash (car.c rival_impacts): heard as far as 80 m */
    if (car->rival_impact[k] <= 0.0f) continue;
    const float *b = car->rival_body[k] + 12, *p = car->pos;
    const float d = sqrtf((b[0] - p[0]) * (b[0] - p[0]) + (b[1] - p[1]) * (b[1] - p[1]) + (b[2] - p[2]) * (b[2] - p[2])) * 0.1f;
    const float near = 1.0f - d / 80.0f;
    if (near > 0.05f) play_shot(car->rival_impact[k] > 20.0f ? S_CRASH4 : S_CRASH1, fminf(1.0f, 0.4f + car->rival_impact[k] / 40.0f) * near, 1.0f);
    car->rival_impact[k] = 0.0f;
  }
  car->impact = 0;
}

void snd_quiet(void) {
  for (int i = 0; i < N_LOOP; ++i) LOOPS[i].vol = 0;
  for (int i = 0; i < N_OTHER; ++i) OTHERS[i].vol = 0, other_key[i] = -1;

}

/* ---- audio thread ---- */

/* the mixer's levels (OPTION > VOLUME): overall, the car's (engine, turbo, tyres, wall, crashes, backfire) and the front end's effects */
static volatile float vol_master = 1.0f, vol_car = 1.0f, vol_sfx = 1.0f;
void snd_car_mute(int on) { car_muted = on != 0; }
void snd_set_volume(float master, float car, float sfx) {
  vol_master = master < 0 ? 0 : master > 1 ? 1 : master;
  vol_car = car < 0 ? 0 : car > 1 ? 1 : car;
  vol_sfx = sfx < 0 ? 0 : sfx > 1 ? 1 : sfx;
}

/* whether a one-shot is the car's */
static int shot_is_car(const voice *v) {
  if (!v->s) return 0;
  long i = v->s - SAMPLES;
  if (i < 0 || i >= S_COUNT) return 1; /* (an engine set's) */
  return i <= S_VALVE || i == S_VALB2 || i == S_VALB3 || i == S_TURBIN2 || i == S_TURBIN3 || i == S_BACKFIRE1 || i == S_BACKFIRE2 ||
         (i >= S_CRASH2 && i <= S_CRASH6) || i == S_OTHER1 || i == S_OTHER2 || i == S_BRAKE2;
}

static void mix_voice(voice *v, float *acc, float *acc_r, int frames, int loop, float gain) {
  const sample *s = v->s;
  if (!s || !s->data || s->n < 2) return;
  float target = v->vol;
  if (target <= 0.0005f && v->cur_vol <= 0.0005f) { v->cur_vol = 0; return; }
  double step = (double)v->pitch * s->rate / SND_RATE;
  float g = v->cur_vol, dg = (target - g) / (float)frames;
  double pos = v->pos;
  /* (a voice to one side: equal power, the middle as loud as before on each side) */
  const float pan = v->pan, gl = pan == 0.0f ? 1.0f : 1.41421356f * cosf((pan + 1.0f) * 0.78539816f), gr = pan == 0.0f ? 1.0f : 1.41421356f * sinf((pan + 1.0f) * 0.78539816f);
  for (int i = 0; i < frames; ++i) {
    int p = (int)pos;
    if (p >= s->n - 1) {
      if (!loop) { v->s = NULL; break; }
      pos = fmod(pos, s->n - 1); /* also after a switch to a shorter sample */
      p = (int)pos;
    }
    float t = (float)(pos - p);
    const float x = gain * g * (s->data[p] + (s->data[p + 1] - s->data[p]) * t);
    acc[i] += gl * x;
    acc_r[i] += gr * x;
    g += dg;
    pos += step;
  }
  v->pos = pos;
  v->cur_vol = target;
}

void snd_mix(short *out, int frames) {
  static float acc[4096], acc_r[4096];
  while (frames > 0) {
    int n = frames > 4096 ? 4096 : frames;
    memset(acc, 0, sizeof(float) * (size_t)n);
    memset(acc_r, 0, sizeof(float) * (size_t)n);
    static float mute_g = 1.0f; /* (the car's mute ramped over a few blocks, no click) */
    mute_g += ((car_muted ? 0.0f : 1.0f) - mute_g) * 0.5f;
    float car = vol_master * vol_car * mute_g, sfx = vol_master * vol_sfx;
    for (int i = 0; i < N_LOOP; ++i) mix_voice(&LOOPS[i], acc, acc_r, n, 1, car);
    for (int i = 0; i < N_OTHER; ++i) mix_voice(&OTHERS[i], acc, acc_r, n, 1, car);
    if (BAR.played_seq != BAR.seq) { BAR.played_seq = BAR.seq; BAR.pos = 0; BAR.cur_vol = BAR.vol; }
    mix_voice(&BAR, acc, acc_r, n, 1, sfx);
    for (int i = 0; i < N_SHOT; ++i) {
      voice *v = &SHOTS[i];
      if (v->played_seq != v->seq) { v->played_seq = v->seq; v->pos = 0; v->cur_vol = v->vol; }
      if (v->s) mix_voice(v, acc, acc_r, n, 0, shot_is_car(v) ? car : sfx);
    }
    for (int i = 0; i < n; ++i) {
      out[2 * i] = (short)(32767.0f * tanhf(acc[i] * (1.0f / 32767.0f))); /* soft clip */
      out[2 * i + 1] = (short)(32767.0f * tanhf(acc_r[i] * (1.0f / 32767.0f)));
    }
    out += 2 * n;
    frames -= n;
  }
}
