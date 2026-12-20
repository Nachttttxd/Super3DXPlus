/* ---- CARD PAGES (included by menu.c): the card check's eight pages, "Card data confirmed (n/8)". Page 1 is draw_card (the machine
 * registration); the others are drawn here from the arcade's own layouts (menu_extra.bin's animations: tools/extrapack.py EXTRA_ANIMS),
 * with the figures the port keeps and the arcade's fonts for them (EXF: the ASCII glyphs of fonts 1, 2 and 5). A page has no more than
 * what the port has to show; the rest is as an empty card's (zeros, dashes). View change steps through the pages, the gas confirms.
 * 2 story mode, 3 ghost versus battle, 4 its record, 5 10 out run, 6 versus player, 7 time attack (the settings are on the Car / Settings discs). ---- */
enum { CP_REG, CP_STORY, CP_GHOST, CP_GHOST_REC, CP_TEN, CP_VS, CP_TA, CP_TOOLS, CP_N }; /* (CP_TOOLS: the port's own page 8, cp_tools) */

static const int CP_TITLE[CP_N] = { JID(0x1db2), JID(0x1db3), JID(0x1db4), JID(0x1db5), JID(0x1db6), JID(0x1db7), JID(0x1db8), JID(0x1db8) };

/* the top bar's "Card data confirmed (n/5)" of page k (menu_extra.bin's titles 9 .. 15 after EX_TITLE_BASE, wherever ex_at finds it; the
 * arcade's "(n/9)" without them. Issue 55: this one still asked for 110100 after the titles moved to 116100, so pages 2 on showed "(n/9)") */
static int cp_title_sprite(int k) {
  int s = anm_sprite(ex_at(110100) + 9 + k);
  return s >= 0 ? s : anm_sprite(CP_TITLE[k]);
}

static struct {
  int waku[CP_N];            /* each page's frame (its title tab and labels) */
  int chara, line, crown, lv, point, mask, time, stop;
} CP;

static void cardpages_init(void) {
  static const char *const WAKU[CP_N] = { NULL, "menu_g_cardcheck_2_waku", "menu_g_cardcheck_3_waku", "menu_layout_cardcheck_14_waku",
    "menu_g_cardcheck_4_waku", "menu_g_cardcheck_5_waku", "menu_g_cardcheck_6_waku", NULL };
  for (int k = 1; k < CP_N; ++k) CP.waku[k] = WAKU[k] ? anm_find(WAKU[k]) : -1;
  CP.chara = anm_find("menu_g_cardcheck_2_chara"), CP.line = anm_find("menu_g_cardcheck_2_line");
  CP.crown = anm_find("menu_layout_cardcheck_3_crown"), CP.lv = anm_find("menu_g_cardcheck_4_lv");
  CP.point = anm_find("menu_g_cardcheck_5_point"), CP.mask = anm_find("menu_g_cardcheck_6_mask"), CP.time = anm_find("menu_g_cardcheck_6_time");
  CP.stop = anm_find("menu_g_cardcheck_6_scrollstop");
}

/* a string in the arcade's font 1, 2 or 5 (menu_extra.bin): from the top left (x, y) of its cells on the 640 x 480 screen; returns where it ends */
#define EXF_BASE 120000
static const unsigned char EXF_ADV[8] = { 7, 8, 8, 12, 16, 16, 16, 18 };
static float ex_width(int font, const char *s) { return (float)strlen(s) * (float)EXF_ADV[font]; }
static float ex_text(int font, const char *s, float x, float y, float alpha) {
  for (; *s; ++s, x += (float)EXF_ADV[font]) {
    if (*s <= ' ' || *s > '~') continue;
    anm_draw_sprite(anm_sprite(EXF_BASE + 100 * font + (*s - ' ')), x, y, alpha);
  }
  return x;
}
static void ex_text_right(int font, const char *s, float xr, float y, float alpha) { ex_text(font, s, xr - ex_width(font, s), y, alpha); }
static const char *const GB_AREA_NAME[GHOST_AREAS] = { "C1 area", "New Belt Line", "Wangan area", "Yokohane area", "Nagoya area", "Osaka area", "Hakone area", "Fukuoka area" };
static const unsigned short GB_AREA_JP[GHOST_AREAS][8] = { /* Ｃ１エリア 新環状エリア 湾岸線エリア 横羽線エリア 名古屋エリア 大阪エリア 箱根エリア 福岡エリア */
  { 0xff23, 0xff11, 0x30a8, 0x30ea, 0x30a2 },
  { 0x65b0, 0x74b0, 0x72b6, 0x30a8, 0x30ea, 0x30a2 },
  { 0x6e7e, 0x5cb8, 0x7dda, 0x30a8, 0x30ea, 0x30a2 },
  { 0x6a2a, 0x7fbd, 0x7dda, 0x30a8, 0x30ea, 0x30a2 },
  { 0x540d, 0x53e4, 0x5c4b, 0x30a8, 0x30ea, 0x30a2 },
  { 0x5927, 0x962a, 0x30a8, 0x30ea, 0x30a2 },
  { 0x7bb1, 0x6839, 0x30a8, 0x30ea, 0x30a2 },
  { 0x798f, 0x5ca1, 0x30a8, 0x30ea, 0x30a2 },
};
/* the same as the Japan build says it (the table at 0x1396934), in the titles' glyphs of font 1 (16 px a character) or 5 (28): how wide it is at
 * scale k, or 0 where they are not there (the Export build); drawn from the left x about cy, with a > 0 */
static float jp_text(int font, const unsigned short *s, float x, float cy, float k, float a) {
  const int base = font == 5 ? TITLE_GLYPH5 : TITLE_GLYPH1;
  const float adv = (font == 5 ? 28.0f : 16.0f) * k;
  int n = 0, g[16], sp;
  for (; n < 16 && s[n]; ++n)
    if ((g[n] = title_glyph_of(s[n])) < 0 || anm_sprite(base + g[n]) < 0) return 0.0f;
  for (int i = 0; i < n && a > 0.0f; ++i) {
    sp = anm_sprite(base + g[i]);
    const float xf[6] = { x + adv * (float)i, cy - 0.5f * k * anm_sprite_height(sp), k, 0, 0, k };
    anm_draw_sprite_xf(sp, xf, a);
  }
  return adv * (float)n;
}

/* whether this build's menu_extra.bin has the pages' art */
static int cardpages_ok(void) { return CP.waku[CP_GHOST] >= 0 && CP.time >= 0 && anm_sprite(EXF_BASE + 500 + ('0' - ' ')) >= 0; }

static void cp_anim(int anim, int frame, float fade, const anm_swap *sw, int n) {
  if (anim >= 0) anm_draw_ex(anim, frame, fade, 0, 0, sw, n);
}
static void cp_sprite(int id, float x, float y, float a) { anm_draw_sprite(anm_sprite(id), x, y, a); }

/* the figures of the card shown (own[k]) */
typedef struct { int mk, sl; const menu_own *o; } cp_car;
static cp_car cp_of(const menu_state *m) {
  const menu_own *o = &m->own[m->own_sel >= 0 ? m->own_sel : 0];
  return (cp_car){ o->maker, menu_own_slot(o), o };
}

/* ---- 3: the ghost versus battle: the dress-up level, the Maxi Coins, the results, the crowns held (src/ghost.h) ---- */
static void cp_ghost(const menu_state *m, float fade) {
  static const int WAKU[GHOST_AREAS] = { PIC_menu_p_card_crown_S_waku_C1, PIC_menu_p_card_crown_S_waku_sk, PIC_menu_p_card_crown_S_waku_wg, PIC_menu_p_card_crown_S_waku_yk,
                                         PIC_menu_p_card_crown_S_waku_ng, PIC_menu_p_card_crown_S_waku_os, PIC_menu_p_card_crown_S_waku_hk, PIC_menu_p_card_crown_S_waku_fk };
  static const int S[GHOST_AREAS] = { PIC_menu_p_card_crown_S_C1, PIC_menu_p_card_crown_S_sk, PIC_menu_p_card_crown_S_wg, PIC_menu_p_card_crown_S_yk,
                                      PIC_menu_p_card_crown_S_ng, PIC_menu_p_card_crown_S_os, PIC_menu_p_card_crown_S_hk, PIC_menu_p_card_crown_S_fk };
  cp_car c = cp_of(m);
  unsigned id[2];
  ghost_stats st;
  menu_own_id(c.o, id);
  ghost_card_stats(id, &st);
  unsigned online; /* (the server's crowns, asked as the page opened: they are the ones that count online) */
  const int asked = ghost_crowns_poll(&online);
  if (asked == 1) st.crowns = online;
  cp_anim(CP.waku[CP_GHOST], 0, fade, NULL, 0);
  if (asked == 0) ex_text(2, "Checking the server...", 380.0f, 99.0f, fade * (0.6f + 0.4f * (float)(m->clock / 20 % 2)));
  anm_swap sw[GHOST_AREAS];
  int n = 0;
  for (int a = 0; a < GHOST_AREAS; ++a)
    if (st.crowns >> a & 1) sw[n++] = (anm_swap){ anm_sprite(WAKU[a]), anm_sprite(S[a]) };
  cp_anim(CP.crown, 0, fade, sw, n);
  char t[48];
  snprintf(t, sizeof t, "LV. %d", m->dress_lv[c.mk][c.sl]);
  ex_text(5, t, 222.0f, 157.0f, fade);
  snprintf(t, sizeof t, "%d", st.coins);
  ex_text(5, t, 222.0f, 265.0f, fade);
  static const unsigned short RACES[2] = { 0x6226 }, WINS[2] = { 0x52dd }; /* (the Japan build's counters) */
  if (jp_text(5, RACES, 0, 0, 1, 0) > 0.0f && jp_text(5, WINS, 0, 0, 1, 0) > 0.0f) {
    snprintf(t, sizeof t, "%d", st.plays);
    float x = ex_text(5, t, 222.0f, 212.0f, fade) + 2.0f;
    x += jp_text(5, RACES, x, 224.0f, 0.85f, fade) + 10.0f;
    snprintf(t, sizeof t, "%d", st.wins);
    jp_text(5, WINS, ex_text(5, t, x, 212.0f, fade) + 2.0f, 224.0f, 0.85f, fade);
    return;
  }
  snprintf(t, sizeof t, "%d races %d wins", st.plays, st.wins);
  ex_text(5, t, 222.0f, 212.0f, fade);
}

/* ---- 4: the card's own ghosts' record on this machine: who raced them, the latest 8 ---- */
static const int CP_DIGITS[10] = { JID(0x0488), JID(0x0489), JID(0x048a), JID(0x048b), JID(0x048c), JID(0x048d), JID(0x048e), JID(0x048f), JID(0x0490), JID(0x0491) };
static const int CP_DOTS[8] = { JID(0x06b4), JID(0x06b5), JID(0x06b6), JID(0x06b7), JID(0x06b8), JID(0x06b9), JID(0x06ba), JID(0x06bb) };

static void cp_ghost_rec(const menu_state *m, float fade) {
  /* the layout's digit sprites and placeholders are out; the figures are ours */
  anm_swap sw[22];
  int n = 0;
  for (int k = 0; k < 10; ++k) sw[n++] = (anm_swap){ anm_sprite(CP_DIGITS[k]), -1 };
  sw[n++] = (anm_swap){ anm_sprite(JID(0x17f5)), -1 };
  sw[n++] = (anm_swap){ anm_sprite(JID(0x17f6)), -1 };
  for (int k = 0; k < 8; ++k) sw[n++] = (anm_swap){ anm_sprite(CP_DOTS[k]), -1 };
  cp_anim(CP.waku[CP_GHOST_REC], 0, fade, sw, n);
  unsigned id[2];
  ghost_stats st;
  menu_own_id(cp_of(m).o, id);
  ghost_card_stats(id, &st);
  char t[48];
  snprintf(t, sizeof t, "%d", st.met_plays);
  ex_text_right(5, t, 420.0f, 130.0f, fade);
  snprintf(t, sizeof t, "%d", st.met_wins);
  ex_text_right(5, t, 562.0f, 130.0f, fade);
  static const float COLX[5] = { 35.0f, 105.0f, 287.0f, 405.0f, 475.0f };
  static const char *const DASH[5] = { "----", "-----------", "-------", "----", "--------" };
  static ghost_query q;
  q.kind = GHOST_Q_MET, q.id[0] = id[0], q.id[1] = id[1];
  ghost_ask(&q);
  int rows = ghost_poll(&q) == GHOST_OK ? q.n : 0;
  for (int r = 0; r < 8; ++r) {
    float y = 170.0f + 24.0f * (float)r;
    if (r >= rows) {
      for (int k = 0; k < 5; ++k) ex_text(5, DASH[k], COLX[k], y, fade * 0.55f);
      continue;
    }
    const ghost *g = &q.row[r];
    time_t w = (time_t)g->when;
    const struct tm *tm = localtime(&w);
    ex_text(5, g->metres > 0 ? "WIN" : "LOSE", COLX[0], y, fade);
    float x = COLX[1];
    for (int k = 0; k < 5 && g->name[k] >= 0; ++k, x += 28.0f * 0.7f) {
      const float xf[6] = { x, y + 4.0f, 0.7f, 0, 0, 0.7f };
      anm_draw_sprite_xf(anm_sprite(NAME_GLYPH5 + g->name[k]), xf, fade);
    }
    if (jp_text(1, GB_AREA_JP[g->area & 7], COLX[2], y + 12.0f, 1.0f, fade) <= 0.0f) ex_text(2, GB_AREA_NAME[g->area & 7], COLX[2], y + 4.0f, fade);
    if (is_r35(&CARDB_CARS[g->maker][g->car])) snprintf(t, sizeof t, "%d/%d", g->power, g->handling);
    else snprintf(t, sizeof t, "%dHP", car_tune_hp(CARDB_CARS[g->maker][g->car].hp, g->power));
    ex_text(2, t, COLX[3], y + 4.0f, fade);
    if (tm) {
      snprintf(t, sizeof t, "%02d/%02d/%02d", (tm->tm_year + 1900) % 100, tm->tm_mon + 1, tm->tm_mday);
      ex_text(2, t, COLX[4], y + 4.0f, fade);
    }
  }
}


/* ---- 5: 10 out run: the medal of each level (1 to 10) of the courses the card page shows (the arcade's 8) ---- */
static const int CP_MEDAL[4] = { JID(0x0eda), JID(0x1586), JID(0x1587), JID(0x0ed9) }; /* none, bronze, silver, gold */
static const int CP_LV[10] = { JID(0x08ab), JID(0x08ac), JID(0x08ad), JID(0x08ae), JID(0x08af), JID(0x08b0), JID(0x08b1), JID(0x08b2), JID(0x08b3), JID(0x08b4) };
static const int CP_TEN_ID[8] = { 0, 1, 2, 3, 4, 5, 7, 8 }; /* the arcade's rows: Tokyo's six, Hanshin (Osaka), Hakone */
static void cp_ten(const menu_state *m, float fade) {
  cp_car c = cp_of(m);
  cp_anim(CP.waku[CP_TEN], 0, fade, NULL, 0);
  for (int r = 0; r < 8; ++r)
    for (int lv = 0; lv < 10; ++lv) {
      int v = m->ten_car[c.mk][c.sl][CP_TEN_ID[r]][lv];
      float x = 206.0f + 40.0f * (float)lv - 32.0f, y = 152.0f + 29.7f * (float)r - 16.0f;
      cp_sprite(CP_MEDAL[v < 0 ? 0 : v > 3 ? 3 : v], x, y, fade);
      cp_sprite(CP_LV[lv], x, y, fade);
    }
}

/* ---- 6: versus: the races and outruns, the driving style (the point stays at the middle: none kept) ---- */
static void cp_vs(const menu_state *m, float fade, int clock) {
  cp_car c = cp_of(m);
  cp_anim(CP.waku[CP_VS], 0, fade, NULL, 0);
  cp_sprite(JID(0x08b5), -15.0f, 141.0f, fade);
  cp_sprite(JID(0x0ace), 334.0f, 142.0f, fade);
  char t[48];
  snprintf(t, sizeof t, "%d Races", m->vs_count_car[c.mk][c.sl]);
  ex_text(5, t, 79.0f, 171.0f, fade);
  snprintf(t, sizeof t, "%d Outruns", m->vs_wins_car[c.mk][c.sl]);
  ex_text(5, t, 79.0f, 208.0f, fade);
  if (CP.point >= 0) anm_draw_ex(CP.point, clock % 60, fade, 459.0f, 267.0f, NULL, 0);
}

/* ---- 7: time attack: the player's best on every course, the list scrolling down by itself and round (the challenge button stops it); the
 * window is the frame's own: the rows run under the mask ---- */
/* menu_p_card_4_stageNN (0x0edb + NN - 1), by car.c's course: the arcade's labels are by stage (and read Wangan's and Yokohane's ways the other way
 * round from their starts: issue 73), the list indexed them by course id (Nagoya's row read Hanshin's). Hakone's full run has no label of its own:
 * its card's name (-1 here) */
static const int CP_STAGE[CAR_COURSES] = { JID(0x0edb), JID(0x0edc), JID(0x0edd), JID(0x0ede), JID(0x0ee0), JID(0x0ee2), JID(0x0ee8), JID(0x0ee3),
                                           JID(0x0ee9), -1, JID(0x0ee6), JID(0x0ee7), JID(0x0edf), JID(0x0ee1), JID(0x0ee5), JID(0x0ee4) };
#define CP_TA_PITCH 62.0f
static void cp_ta_row(int k, float y, float fade) {
  if (k >= 0 && k < CAR_COURSES && CP_STAGE[k] >= 0) cp_sprite(CP_STAGE[k], 39.0f, y - 2.0f, fade);
  else cp_sprite(PIC_menu_p_course_name_10a, 39.0f, y - 2.0f, fade); /* (Hakone) */
  cp_sprite(JID(0x06e8), 25.0f, y + 22.0f, fade);
  int ms = app_best_ms(k);
  char t[32];
  if (ms > 0) snprintf(t, sizeof t, "%d'%02d\"%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
  else snprintf(t, sizeof t, "-'--\"---");
  ex_text(5, t, 182.0f, y, fade);
  if (ms > 0) ex_text(2, "[Your car]", 392.0f, y + 6.0f, fade);
}

static void cp_ta(const menu_state *m, int clock, float fade) {
  static float off;
  float total = CP_TA_PITCH * (float)N_COURSES;
  if (!m->card_row) off += 0.45f; /* (card_row: the scrolling stopped) */
  if (off >= total) off -= total;
  cp_anim(CP.waku[CP_TA], 0, fade, NULL, 0);
  for (int k = 0; k < N_COURSES; ++k)
    for (int lap = 0; lap < 2; ++lap) {
      float y = 141.0f + CP_TA_PITCH * (float)k - off + (lap ? total : 0.0f);
      if (y > 118.0f && y < 392.0f) cp_ta_row(car_card_course(k), y, fade); /* (the course select's order) */
    }
  cp_anim(CP.mask, 0, fade, NULL, 0);
  /* the scroll bar's knob, along the bar with how far the list has gone, its button glowing (the anim's 30 frames) */
  cp_sprite(JID(0x1b57), 580.0f, 135.0f, fade); /* the bar stays; the knob (the anim) goes along it */
  anm_swap bar = { anm_sprite(JID(0x1b57)), -1 };
  if (CP.stop >= 0) anm_draw_ex(CP.stop, clock % 30, fade, 0, 165.0f + 195.0f * off / total - 270.0f, &bar, 1);
}

/* ---- 2: story mode: the division's twenty episodes, the cleared ones with their rival and the ramp, and the rounds and chapters ---- */
static int st_index(int loop, int n);
/* the card's picture and ramp name of each story index (the arcade's switch at 0x88db000, tools-wsl/storyswitch2.py): 128 x 64 cut-outs, drawn on the panel */
static const int CP_ST[111] = {
  JID(0x0847), JID(0x0848), JID(0x0849), JID(0x084a), JID(0x084b), JID(0x084c),
  JID(0x084d), JID(0x084e), JID(0x084f), JID(0x0850), JID(0x0851), JID(0x0852),
  JID(0x0853), JID(0x0854), JID(0x0855), JID(0x0856), JID(0x0857), JID(0x0858),
  JID(0x0859), JID(0x085a), JID(0x085b), JID(0x085c), JID(0x085d), JID(0x085e),
  JID(0x085f), JID(0x0860), JID(0x0861), JID(0x0862), JID(0x0863), JID(0x0864),
  JID(0x0865), JID(0x0866), JID(0x0867), JID(0x0868), JID(0x0869), JID(0x086a),
  JID(0x086b), JID(0x086c), JID(0x086d), JID(0x086e), JID(0x086f), JID(0x0870),
  JID(0x0871), JID(0x0872), JID(0x0873), JID(0x0874), JID(0x0875), JID(0x0876),
  JID(0x0877), JID(0x0878), JID(0x0879), JID(0x087a), JID(0x087b), JID(0x087c),
  JID(0x087d), JID(0x087e), JID(0x087f), JID(0x0880), JID(0x0881), JID(0x0882),
  JID(0x0883), JID(0x0884), JID(0x0885), JID(0x0886), JID(0x0887), JID(0x0888),
  JID(0x0889), JID(0x088a), JID(0x088b), JID(0x088c), JID(0x088d), JID(0x088e),
  JID(0x088f), JID(0x0890), JID(0x0891), JID(0x0892), JID(0x0893), JID(0x0894),
  JID(0x0895), JID(0x0896), JID(0x0ac1), JID(0x0ac2), JID(0x0ac3), JID(0x0ac4),
  JID(0x0ac5), JID(0x0ac6), JID(0x0ac7), JID(0x0ac8), JID(0x0ac9), JID(0x0aca),
  JID(0x0897), JID(0x0898), JID(0x0899), JID(0x089a), JID(0x089b), JID(0x089c),
  JID(0x089d), JID(0x089e), JID(0x089f), JID(0x08a0), JID(0x0848), JID(0x08a2),
  JID(0x08a3), JID(0x08a4), JID(0x08a5), JID(0x08a6), JID(0x08a7), JID(0x08a8),
  JID(0x08a9), JID(0x0ac0), JID(0x1a51)
};
static const int CP_RAMP_OF[111] = {
  JID(0x1c22), JID(0x1c28), JID(0x1c1d), JID(0x1c2b), JID(0x1c23), JID(0x1b52),
  JID(0x1c18), JID(0x1c27), JID(0x1c24), JID(0x1c16), JID(0x1c16), JID(0x1c19),
  JID(0x1c22), JID(0x1c23), JID(0x1c25), JID(0x1c22), JID(0x1c20), JID(0x1c20),
  JID(0x1c18), JID(0x1c1a), JID(0x1c1d), JID(0x1c1a), JID(0x1c16), JID(0x1c18),
  JID(0x1c20), JID(0x1c1a), JID(0x1c21), JID(0x1c28), JID(0x1c18), JID(0x1c20),
  JID(0x1c17), JID(0x1c20), JID(0x1c24), JID(0x1c18), JID(0x1c23), JID(0x1b52),
  JID(0x1c1d), JID(0x1c1b), JID(0x1c23), JID(0x1c1f), JID(0x1b52), JID(0x1b51),
  JID(0x1b51), JID(0x1b51), JID(0x1c27), JID(0x1c1b), JID(0x1c1d), JID(0x1c20),
  JID(0x1c1b), JID(0x1c1e), JID(0x1b52), JID(0x1c27), JID(0x1c1b), JID(0x1c2a),
  JID(0x1c2b), JID(0x1c18), JID(0x1c24), JID(0x1c29), JID(0x1c1e), JID(0x1c1b),
  JID(0x1c17), JID(0x1c1c), JID(0x1c28), JID(0x1c1b), JID(0x1c26), JID(0x1c23),
  JID(0x1c22), JID(0x1c28), JID(0x1c1b), JID(0x1c1d), JID(0x1c17), JID(0x1c1b),
  JID(0x1c21), JID(0x1c18), JID(0x1c24), JID(0x1c28), JID(0x1c1b), JID(0x1c18),
  JID(0x1c16), JID(0x1c1f), JID(0x1c23), JID(0x1c27), JID(0x1c24), JID(0x1b52),
  JID(0x1c1f), JID(0x1b52), JID(0x1c26), JID(0x1c1b), JID(0x1c16), JID(0x1c1e),
  JID(0x1c16), JID(0x1c29), JID(0x1c25), JID(0x1c1e), JID(0x1c1d), JID(0x1c1f),
  JID(0x1c27), JID(0x1c20), JID(0x1c1e), JID(0x1c17), JID(0x1c27), JID(0x1c22),
  JID(0x1c16), JID(0x1b52), JID(0x1b51), JID(0x1c20), JID(0x1c2c), JID(0x1c18),
  JID(0x1c27), JID(0x1c17), JID(0x1c17)
};

static void cp_story(const menu_state *m, float fade) {
  cp_car c = cp_of(m);
  int div = m->st_div_car[c.mk][c.sl], bits = m->st_bits_car[c.mk][c.sl], loop = div / 5, dv = div % 5;
  if (getenv("MT3DX_CP_STREAK")) ((menu_state *)m)->st_streak_car[c.mk][c.sl] = (short)atoi(getenv("MT3DX_CP_STREAK")); /* test: this win streak */
  if (getenv("MT3DX_CP_BITS")) bits = atoi(getenv("MT3DX_CP_BITS")), div = getenv("MT3DX_CP_DIV") ? atoi(getenv("MT3DX_CP_DIV")) : 0, loop = div / 5, dv = div % 5; /* test: these episodes cleared */
  cp_anim(CP.waku[CP_STORY], 0, fade, NULL, 0);
  for (int k = 0; k < 20; ++k) {
    int n = 20 * dv + k, done = (bits >> k) & 1;
    float cx = 103.0f + 108.0f * (float)(k % 5), cy = 167.0f + 60.0f * (float)(k / 5);
    int row = st_index(loop, n);
    int pic = row >= 0 && row < 111 && CP_ST[row] >= 0 ? anm_sprite(CP_ST[row]) : -1;
    cp_sprite(JID(0x17ff), cx - 65.0f, cy - 34.0f, fade); /* the panel (its visible part is the middle 86 x 46) */
    if (done && pic >= 0) {
      anm_draw_sprite(pic, cx - 64.0f, cy - 32.0f, fade);
    } else {
      cp_sprite(JID(0x1a51), cx - 64.0f, cy - 32.0f, fade); /* the "?" */
    }
    char t[16];
    snprintf(t, sizeof t, "%d", loop * 100 + n + 1);
    ex_text(1, t, cx - 38.0f, cy + 2.0f, fade);
    if (done && row >= 0 && row < 111 && CP_RAMP_OF[row] >= 0) cp_sprite(CP_RAMP_OF[row], cx - 64.0f, cy + 22.0f, fade); /* (the ramp's name under the tile) */
  }
  int cleared = 20 * div + __builtin_popcount((unsigned)bits & 0xfffff);
  char t[24];
  /* the two boxes: the win streak (getStorySuccessiveVictoryCount: the episodes won in a row, the story's own count since the arcade's later
   * layout, issue 11; the rounds this page told before are not shown) and the chapters cleared */
  ex_text(2, "Win streak", 380.0f, 99.0f, fade);
  cp_sprite(JID(0x0abd), 380.0f, 115.0f, fade); /* "Chapters cleared" */
  ex_text(2, "wins", 566.0f, 99.0f, fade);
  cp_sprite(JID(0x11ef), 566.0f, 115.0f, fade); /* "Chapter" */
  snprintf(t, sizeof t, "%d", m->st_streak_car[c.mk][c.sl]);
  ex_text_right(2, t, 562.0f, 100.0f, fade);
  snprintf(t, sizeof t, "%d", cleared > 10000 ? 10000 : cleared);
  ex_text_right(2, t, 568.0f, 121.0f, fade);
}

/* the page shown: the common ground (as the registration's), its frame and figures, the top bar with its "(n/7)" and the bottom bar */
static void draw_card_page(const menu_state *m, int clock, float fade, int bars, void (*draw3d)(void *), void *ctx) {
  draw_back(ID.bg_carsel, clock % 240, fade);
  anm_draw(ID.line, clock % anm_frames(ID.line), fade);
  if (draw3d) draw3d(ctx); /* (the car turning behind the page's layer, page 8's rows too) */
  switch (m->card_page) {
  case CP_STORY: cp_story(m, fade); break;
  case CP_GHOST: cp_ghost(m, fade); break;
  case CP_GHOST_REC: cp_ghost_rec(m, fade); break;
  case CP_TEN: cp_ten(m, fade); break;
  case CP_VS: cp_vs(m, fade, clock); break;
  case CP_TA: cp_ta(m, clock, fade); break;
  default: break;
  }
  anm_swap title = { anm_sprite(T_TOPBAR_MES), cp_title_sprite(m->card_page) };
  draw_topbar(bars, fade, &title);
  draw_bottom(bars, fade);
}

/* ---- 8: the port's own (no arcade page): the story's progress and the dress-up parts of the card, the car turning behind them as on the other pages.
 * STORY CHAPTER SET (a set of 20 episodes: the story goes on from its first) lists the sets up to the furthest reached (cstorymax) and on to the end of
 * the car's story (the 100th episode from where it started: set 5, 81-100, a stock car's; set 10, 181-200, a fully tuned one's, which starts at 101),
 * those not reached grey: OK on one does nothing, but the fifth OK in a row opens it (SND_TIME_EXTEND, as FREE DRIVE: a hidden way to skip ahead).
 * UNLOCK ALL PARTS: every dress-up part won (dress_lv 63, as the setting's ALL PARTS). Both ask for a second OK; BACK or another row cancels it. The
 * card is confirmed from the other pages (the gas there). ---- */
enum { CPT_SET, CPT_PARTS, CPT_ROWS };
/* (the two buttons in the middle between the top bar, 144 px down, and the bottom bar, 640: 1024 x 768) */
static void cpt_rect(int row, float r[4]) { r[0] = 192.0f, r[1] = 392.0f - 74.0f + 84.0f * (float)row, r[2] = 640.0f, r[3] = 64.0f; }
static int cpt_hit(float x, float y) {
  for (int i = 0; i < CPT_ROWS; ++i) {
    float r[4];
    cpt_rect(i, r);
    if (x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]) return i;
  }
  return -1;
}
static int cpt_max_set(const menu_state *m) {
  cp_car c = cp_of(m);
  int d = m->st_max_div_car[c.mk][c.sl], now = m->st_div_car[c.mk][c.sl];
  return d > now ? d : now;
}
/* the sets listed: those reached, and on to the end of the car's story (its 100th episode) */
static int cpt_sets(const menu_state *m) {
  cp_car c = cp_of(m);
  const int end = m->tune_full[c.mk][c.sl] ? 9 : 4, max = cpt_max_set(m);
  return (max > end ? max : end) + 1;
}
static void cpt_set_name(int d, char *s, int n) {
  const int first = d / 5 * 100 + d % 5 * 20 + 1;
  snprintf(s, (size_t)n, "%d-%d", first, first + 19);
}
static void cp_tools_draw(const menu_state *m, float screen_w, float screen_h) {
  cp_car c = cp_of(m);
  const int rival = cardb_is_rival(c.mk, c.o->car), parts_all = m->dress_lv[c.mk][c.sl] >= 63, max = cpt_max_set(m);
  char l[CPT_ROWS][64], set[32];
  cpt_set_name(m->card_set, set, sizeof set);
  snprintf(l[CPT_SET], sizeof l[0], "STORY CHAPTER SET  <  %s  >", set);
  snprintf(l[CPT_PARTS], sizeof l[0], rival ? "NO PARTS FOR THIS CAR" : parts_all ? "ALL PARTS UNLOCKED" : "UNLOCK ALL PARTS");
  hud_ui_begin(screen_w, screen_h);
  for (int i = 0; i < CPT_ROWS; ++i) {
    float r[4];
    cpt_rect(i, r);
    const int sel = m->card_row == i, off = (i == CPT_PARTS && (rival || parts_all)) || (i == CPT_SET && m->card_set > max);
    hud_ui_rect(r[0], r[1], r[2], r[3], 0.9f, 0.9f, 0.9f, 0.92f); /* (the car turns behind: the buttons are see-through) */
    hud_ui_button(r[0], r[1], r[2], r[3], sel);
    const float px = fminf(3.2f, (r[2] - 32.0f) / hud_ui_text_width(l[i], 1.0f)), g = off ? 0.55f : 1.0f;
    hud_ui_text(l[i], r[0] + 0.5f * (r[2] - hud_ui_text_width(l[i], px)), r[1] + 0.5f * (r[3] - 7.0f * px), px, g, g, g, 0.95f);
  }
  char note[96] = "";
  if (m->card_ask == 1 + CPT_SET) snprintf(note, sizeof note, "PRESS OK AGAIN TO GO TO CHAPTERS %s. BACK: CANCEL", set);
  else if (m->card_ask == 1 + CPT_PARTS) snprintf(note, sizeof note, "PRESS OK AGAIN TO UNLOCK EVERY PART. BACK: CANCEL");
  if (note[0]) {
    const float px = fminf(2.4f, 900.0f / hud_ui_text_width(note, 1.0f));
    hud_ui_text(note, 0.5f * (1024.0f - hud_ui_text_width(note, px)), 560.0f, px, 1.0f, 0.85f, 0.3f, 0.95f);
  }
  hud_ui_end();
}
/* the page's input: 0 (the card is confirmed from the other pages); *used: the input was the page's (not a page change) */
static int cp_tools_step(menu_state *m, int dx, int dy, int ok, int back, int *used) {
  cp_car c = cp_of(m);
  const int max = cpt_max_set(m), sets = cpt_sets(m);
  *used = 1;
  if (back && m->card_ask) { snd_menu(SND_CANCEL); m->card_ask = 0; return 0; }
  if (back) { *used = 0; return 0; }
  if (dy) {
    m->card_row = (m->card_row + (dy > 0 ? 1 : CPT_ROWS - 1)) % CPT_ROWS;
    m->card_ask = m->card_knock = 0;
    snd_menu(SND_CURSOR);
    return 0;
  }
  if (dx && m->card_row == CPT_SET) {
    m->card_set = (m->card_set + (dx > 0 ? 1 : sets - 1)) % sets;
    m->card_ask = m->card_knock = 0;
    snd_menu(SND_CURSOR);
    return 0;
  }
  if (!ok) { *used = 0; return 0; }
  const int rival = cardb_is_rival(c.mk, c.o->car);
  if (m->card_row == CPT_PARTS && (rival || m->dress_lv[c.mk][c.sl] >= 63)) { snd_effect("error", 1.0f); return 0; }
  if (m->card_row == CPT_SET && m->card_set > max) { /* (a set not reached: the fifth OK in a row opens it) */
    m->card_ask = 0;
    if (++m->card_knock < 5) { snd_effect("error", 1.0f); return 0; }
    m->card_knock = 0;
    menu_story_max(m, c.mk, c.sl);
    m->st_max_div_car[c.mk][c.sl] = (signed char)m->card_set, m->st_max_bits_car[c.mk][c.sl] = 0;
    m->garage_changed = 1;
    snd_menu(SND_TIME_EXTEND);
    fprintf(stderr, "card: chapter set %d opened\n", m->card_set);
    return 0;
  }
  if (m->card_ask != 1 + m->card_row) { m->card_ask = 1 + m->card_row; snd_menu(SND_CURSOR); return 0; }
  m->card_ask = 0;
  menu_story_max(m, c.mk, c.sl); /* (the furthest set kept first) */
  if (m->card_row == CPT_SET) {
    const int d = m->card_set;
    m->st_div = d;
    m->st_bits = d == m->st_max_div_car[c.mk][c.sl] ? m->st_max_bits_car[c.mk][c.sl] : 0;
    m->st_div_car[c.mk][c.sl] = m->st_div, m->st_bits_car[c.mk][c.sl] = m->st_bits;
    m->st_bonus_car[c.mk][c.sl] &= (unsigned char)~8; /* (a new run from this set: the losses before it no longer stand between it and the undefeated bonuses) */
    fprintf(stderr, "card: the story set to %d (episodes cleared 0x%x), the furthest %d\n", m->st_div, m->st_bits, m->st_max_div_car[c.mk][c.sl]);
  } else {
    m->dress_lv[c.mk][c.sl] = 63;
    fprintf(stderr, "card: every dress-up part unlocked\n");
  }
  m->garage_changed = 1;
  snd_menu(SND_SELECT);
  return 0;
}
