/* ---- GHOST VERSUS BATTLE (included by menu.c): the arcade's target mode. MENU_GHOST is all of its screens before the race, one step each (GB_*,
 * m->gb.step); MENU_VS_MATCH the two cars coming in (clRaceThread::TgMatchingInformationMove); MENU_GHOST_GET what a race gave. Everything about the
 * ghosts themselves is asked of the store (src/ghost.h), whose answers may take their time or fail: a step that needs one waits (gb_ask).
 * - SEARCH, seqTgSearchSelect: by level, battle history, who defeated you, card name (menu_layout_tg_search, 100 frames a disc as the mode select);
 *   _grayout with the lock's picture over those with nothing behind them.
 * - the strips (clMenuSpinBox over 321 frame layouts: LEVEL menu_layout_tg_lv, RIVAL _tg_vs_sel, TOP _tg_area_sel, HISTORY _tg_rival_sel, REMATCH
 *   _tg_revenge_sel, SEARCHED _tg_rireki): an item's frame says its place and size; a step of the strip runs each item's frames to the next place.
 * - AREA, menu_layout_tg_vs_course: the eight areas' cards, by the menu's order.
 * - DECIDE, RivalDataDisp: the rival's plate, its area and start.
 * - CHALLENGE, seqTgRevengeYesNo: somebody's ghost beat this card's and waits for it.
 * - TUTORIAL: the first time (once a save). ---- */
enum { GB_LOAD, GB_TUTORIAL, GB_CHALLENGE, GB_SEARCH, GB_LEVEL, GB_AREA, GB_RIVAL, GB_TOP, GB_HISTORY, GB_REMATCH, GB_NAMESUB, GB_NAMES, GB_SEARCHED, GB_DECIDE };
enum { GB_FLOW_LEVEL, GB_FLOW_HISTORY, GB_FLOW_REMATCH, GB_FLOW_NAME, GB_FLOW_CHALLENGE };
enum { GB_NOTE_NONE, GB_NOTE_EMPTY, GB_NOTE_NAME, GB_NOTE_FAILED };
enum { GB_DUE_REMATCH = 1, GB_DUE_PARTS = 2, GB_DUE_CROWN = 4, GB_DUE_COINS = 8 };
#define GB_RAMPS 22
#define GB_DECIDE_STRIP 50 /* the chosen item's frames 180..229 */
#define GB_NOTE_LEN 150
#define GB_MAIL_LEN 110    /* Challenge received! before its question */

/* the areas' cards by the menu's order, and an area's place in it (nsMenuCheck::menuOrderFromAreaID) */
static const signed char GB_ORDER[GHOST_AREAS] = { 0, 1, 2, 3, 4, 5, 7, 6 };
static int gb_place(int area) { return area == 6 ? 7 : area == 7 ? 6 : area; }

/* each start's pictures (src/ghostdb.h GHOSTDB_RAMP's order): the course, the ramp on the title page and on the rival's data, the title page's photo
 * (morning, night) */
static const int GB_RAMP_PIC[GB_RAMPS][5] = {
  { PIC_menu_p_pre_course_s01, PIC_menu_p_pre_ramp_01ab, PIC_menu_p_pre_decide_ramp_01ab, PIC_menu_p_pre_back_01A, PIC_menu_p_pre_back_01A_n },
  { PIC_menu_p_pre_course_s02, PIC_menu_p_pre_ramp_01ab, PIC_menu_p_pre_decide_ramp_01ab, PIC_menu_p_pre_back_01B, PIC_menu_p_pre_back_01B_n },
  { PIC_menu_p_pre_course_s01, PIC_menu_p_pre_ramp_02a, PIC_menu_p_pre_decide_ramp_02a, PIC_menu_p_pre_back_02A, PIC_menu_p_pre_back_02A_n },
  { PIC_menu_p_pre_course_s02, PIC_menu_p_pre_ramp_03b, PIC_menu_p_pre_decide_ramp_03b, PIC_menu_p_pre_back_03B, PIC_menu_p_pre_back_03B_n },
  { PIC_menu_p_pre_course_s03, PIC_menu_p_pre_ramp_04a, PIC_menu_p_pre_decide_ramp_04a, PIC_menu_p_pre_back_04A, PIC_menu_p_pre_back_04A_n },
  { PIC_menu_p_pre_course_s04, PIC_menu_p_pre_ramp_05b, PIC_menu_p_pre_decide_ramp_05b, PIC_menu_p_pre_back_05B, PIC_menu_p_pre_back_05B_n },
  { PIC_menu_p_pre_course_s06, PIC_menu_p_pre_ramp_06a, PIC_menu_p_pre_decide_ramp_06a, PIC_menu_p_pre_back_06A, PIC_menu_p_pre_back_06A_n },
  { PIC_menu_p_pre_course_s05, PIC_menu_p_pre_ramp_07b, PIC_menu_p_pre_decide_ramp_07b, PIC_menu_p_pre_back_07B, PIC_menu_p_pre_back_07B_n },
  { PIC_menu_p_pre_course_s06, PIC_menu_p_pre_ramp_08ab, PIC_menu_p_pre_decide_ramp_08ab, PIC_menu_p_pre_back_08A, PIC_menu_p_pre_back_08A_n },
  { PIC_menu_p_pre_course_s05, PIC_menu_p_pre_ramp_08ab, PIC_menu_p_pre_decide_ramp_08ab, PIC_menu_p_pre_back_08B, PIC_menu_p_pre_back_08B_n },
  { PIC_menu_p_pre_course_s08, PIC_menu_p_pre_ramp_09b, PIC_menu_p_pre_decide_ramp_09b, PIC_menu_p_pre_back_09B, PIC_menu_p_pre_back_09B_n },
  { PIC_menu_p_pre_course_s07, PIC_menu_p_pre_ramp_10a, PIC_menu_p_pre_decide_ramp_10a, PIC_menu_p_pre_back_10A, PIC_menu_p_pre_back_10A_n },
  { PIC_menu_p_pre_course_s07, PIC_menu_p_pre_ramp_11ab, PIC_menu_p_pre_decide_ramp_11ab, PIC_menu_p_pre_back_11A, PIC_menu_p_pre_back_11A_n },
  { PIC_menu_p_pre_course_s08, PIC_menu_p_pre_ramp_11ab, PIC_menu_p_pre_decide_ramp_11ab, PIC_menu_p_pre_back_11B, PIC_menu_p_pre_back_11B_n },
  { PIC_menu_p_pre_course_s09, PIC_menu_p_pre_ramp_12, PIC_menu_p_pre_decide_ramp_12, PIC_menu_p_pre_back_12, PIC_menu_p_pre_back_12_n },
  { PIC_menu_p_pre_course_s10, PIC_menu_p_pre_ramp_13a, PIC_menu_p_pre_decide_ramp_13a, PIC_menu_p_pre_back_13A, PIC_menu_p_pre_back_13A_n },
  { PIC_menu_p_pre_course_s11, PIC_menu_p_pre_ramp_13b, PIC_menu_p_pre_decide_ramp_13b, PIC_menu_p_pre_back_13B, PIC_menu_p_pre_back_13B_n },
  { PIC_menu_p_pre_course_s14, PIC_menu_p_pre_ramp_14, PIC_menu_p_pre_decide_ramp_14, PIC_menu_p_pre_back_14, PIC_menu_p_pre_back_14_n },
  { PIC_menu_p_pre_course_s15, PIC_menu_p_pre_ramp_15, PIC_menu_p_pre_decide_ramp_15, PIC_menu_p_pre_back_15, PIC_menu_p_pre_back_15_n },
  { PIC_menu_p_pre_course_s16, PIC_menu_p_pre_ramp_16, PIC_menu_p_pre_decide_ramp_16, PIC_menu_p_pre_back_16, PIC_menu_p_pre_back_16_n },
  { PIC_menu_p_pre_course_s15, PIC_menu_p_pre_ramp_17, PIC_menu_p_pre_decide_ramp_17, PIC_menu_p_pre_back_17, PIC_menu_p_pre_back_17_n },
  { PIC_menu_p_pre_course_s16, PIC_menu_p_pre_ramp_18, PIC_menu_p_pre_decide_ramp_18, PIC_menu_p_pre_back_18, PIC_menu_p_pre_back_18_n },
};
/* by area */
static const int GB_AREA_PIC[GHOST_AREAS] = { PIC_menu_p_pre_decide_area_1, PIC_menu_p_pre_decide_area_2, PIC_menu_p_pre_decide_area_3, PIC_menu_p_pre_decide_area_4,
                                              PIC_menu_p_pre_decide_area_7, PIC_menu_p_pre_decide_area_5, PIC_menu_p_pre_decide_area_6, PIC_menu_p_pre_decide_area_8 };
static const int GB_CROWN_R[GHOST_AREAS] = { PIC_menu_p_R_crown_c1, PIC_menu_p_R_crown_sk, PIC_menu_p_R_crown_wg, PIC_menu_p_R_crown_yk,
                                             PIC_menu_p_R_crown_ng, PIC_menu_p_R_crown_os, PIC_menu_p_R_crown_hk, PIC_menu_p_R_crown_fk };
static const int GB_CROWN_L[GHOST_AREAS] = { PIC_menu_p_crown_L_C1, PIC_menu_p_crown_L_sk, PIC_menu_p_crown_L_wg, PIC_menu_p_crown_L_yk,
                                             PIC_menu_p_crown_L_ng, PIC_menu_p_crown_L_os, PIC_menu_p_crown_L_hk, PIC_menu_p_crown_L_fk };
static const int GB_CROWN_MES[GHOST_AREAS] = { PIC_menu_p_crown_mes_C1, PIC_menu_p_crown_mes_sk, PIC_menu_p_crown_mes_wg, PIC_menu_p_crown_mes_yk,
                                               PIC_menu_p_crown_mes_ng, PIC_menu_p_crown_mes_os, PIC_menu_p_crown_mes_hk, PIC_menu_p_crown_mes_fk };
static const int GB_CANT[GHOST_AREAS] = { PIC_menu_p_carsel_cant_select, PIC_menu_p_carsel_cant_select_2, PIC_menu_p_carsel_cant_select_3, PIC_menu_p_carsel_cant_select_4,
                                          PIC_menu_p_carsel_cant_select_7, PIC_menu_p_carsel_cant_select_5, PIC_menu_p_carsel_cant_select_6, PIC_menu_p_carsel_cant_select_8 };

static struct {
  int ready;
  int search, grayout, search2, tutorial, bubble, banner, course, course2, head_area, head_name, crown, dot, ring, arrows, lv, lv_arrow, lv_your, decide, decide_crown;
  int ch_bg, ch_mail, yn, yn_area, yn_crown;
  int pre, vs, vs2, vs3, cars, pre_crown, pre_revenge;
  int bar, moji, rematch_title;
  int cg_bg, cg_waku, cg_title, cg_a, cg_b, cg_one, cg_all;
  int mx_bg, mx_title, mx_car, mx_finish[4];
} GB;

/* the strips' layouts: the horsepower's and the area's templates, whether the items have their cars */
typedef struct { const char *name; int anim, power, area, car; } gb_strip;
static gb_strip GB_STRIP[] = {
  { "menu_layout_tg_vs_sel", -1, PIC_menu_f_16_font, -1, 1 },
  { "menu_layout_tg_area_sel", -1, PIC_menu_f_16_2_font, PIC_menu_f_16_1_font, 1 },
  { "menu_layout_tg_rival_sel", -1, PIC_menu_f_16_font, -1, 1 },
  { "menu_layout_tg_revenge_sel", -1, PIC_menu_f_16_3_font, PIC_menu_f_16_2_font, 1 },
  { "menu_layout_tg_rireki", -1, -1, -1, 0 },
};
static gb_strip *gb_strip_of(const menu_state *m) {
  switch (m->gb.step) {
  case GB_RIVAL: return &GB_STRIP[0];
  case GB_TOP: return &GB_STRIP[1];
  case GB_HISTORY: case GB_NAMES: return &GB_STRIP[2];
  case GB_REMATCH: return &GB_STRIP[3];
  case GB_SEARCHED: return &GB_STRIP[4];
  }
  return NULL;
}

static void gb_init(void) {
  if (GB.ready) return;
  GB.ready = 1;
  GB.search = anm_find("menu_layout_tg_search"), GB.grayout = anm_find("menu_layout_tg_search_grayout"), GB.search2 = anm_find("menu_layout_tg_search_2");
  GB.tutorial = anm_find("menu_layout_tg_tutorial"), GB.bubble = anm_find("menu_p_tutorial_bunsin01_07"), GB.banner = anm_find("menu_p_tutorial_bunsin00");
  GB.course = anm_find("menu_layout_tg_vs_course"), GB.course2 = anm_find("menu_layout_tg_vs_course2");
  GB.head_area = anm_find("menu_layout_tg_vs"), GB.head_name = anm_find("menu_layout_tg_name");
  GB.crown = anm_find("menu_layout_tg_rival_crown"), GB.dot = anm_find("menu_layout_tg_rival_3D");
  GB.ring = anm_find("menu_layout_tg_rival_ring2"), GB.arrows = anm_find("menu_layout_tg_rival");
  GB.lv = anm_find("menu_layout_tg_lv"), GB.lv_arrow = anm_find("menu_layout_tg_lv_arrow"), GB.lv_your = anm_find("menu_layout_tg_lv_yourlv");
  GB.decide = anm_find("menu_layout_car_tg_decide"), GB.decide_crown = anm_find("menu_g_car_tg_decide_crown");
  GB.ch_bg = anm_find("menu_layout_challenge_bg"), GB.ch_mail = anm_find("menu_layout_challenge_mail");
  GB.yn = anm_find("menu_layout_tg_revenge_yn"), GB.yn_area = anm_find("menu_layout_tg_revenge_yn_area"), GB.yn_crown = anm_find("menu_layout_tg_revenge_yn_crown");
  GB.pre = anm_find("menu_layout_pre_tg"), GB.vs = anm_find("menu_p_pre_tg_rival_vs"), GB.vs2 = anm_find("menu_p_pre_tg_rival_vs_2"), GB.vs3 = anm_find("menu_p_pre_tg_rival_vs_3"), GB.cars = anm_find("menu_p_pre_tg_rival_car");
  GB.pre_crown = anm_find("menu_p_pre_tg_rival_crown"), GB.pre_revenge = anm_find("menu_p_pre_tg_rival_revenge");
  GB.bar = anm_find("menu_g_finish_tg_bar"), GB.moji = anm_find("menu_g_finish_tg_moji"), GB.rematch_title = anm_find("menu_g_finish_tg_revenge_title");
  GB.cg_bg = anm_find("menu_g_crown_bg"), GB.cg_waku = anm_find("menu_g_crown_waku"), GB.cg_title = anm_find("menu_g_crown_get_title");
  GB.cg_a = anm_find("menu_layout_crown_get_a"), GB.cg_b = anm_find("menu_layout_crown_get_b"), GB.cg_one = anm_find("menu_layout_crown_saikyo");
  GB.cg_all = anm_find("menu_layout_crown_saikyo_all");
  GB.mx_bg = anm_find("menu_g_mx_coin_bg"), GB.mx_title = anm_find("menu_layout_mx_coin_title");
  GB.mx_car = anm_find("menu_layout_mx_coin_car");
  GB.mx_finish[0] = anm_find("menu_g_mx_coin_finish_1"), GB.mx_finish[1] = anm_find("menu_g_mx_coin_finish_100");
  GB.mx_finish[2] = anm_find("menu_g_mx_coin_finish_1000"), GB.mx_finish[3] = anm_find("menu_g_mx_coin_finish_10000");
  for (size_t i = 0; i < sizeof GB_STRIP / sizeof GB_STRIP[0]; ++i) GB_STRIP[i].anim = anm_find(GB_STRIP[i].name);
}

/* whether this data has the mode's art (menu_extra.bin of an older setup has not: the mode is not offered) */
static int gb_ok(void) {
  gb_init();
  return GB.search >= 0 && GB.lv >= 0 && GB.course >= 0 && GB.decide >= 0 && GB.pre >= 0 && GB_STRIP[0].anim >= 0 && ID.game >= 0;
}

/* ---- the ghosts ---- */
static int gb_car_ok(const ghost *g) { return g->maker >= 0 && g->maker < CARDB_ALL && g->car >= 0 && g->car < CARDB_NCARS[g->maker]; }
static const cardb_car *gb_car(const ghost *g) { return gb_car_ok(g) ? &CARDB_CARS[g->maker][g->car] : &CARDB_CARS[0][0]; }
static const cardb_color *gb_color(const ghost *g) { return gb_car_ok(g) ? color_of(g->maker, g->car, g->color, g->ccolor) : &CARDB_CARS[0][0].colors[0]; }
void menu_ghost_look(const ghost *g, int *pack, int *paint) {
  const cardb_color *c = gb_color(g);
  *pack = c->pack, *paint = c->paint;
}

void menu_ghost_me(const menu_state *m, ghost *me) {
  int mk = m->maker, sl = menu_slot(m), k = menu_own_find(m, mk, m->car, sl / MENU_GARAGE_CARS), p, h;
  ghost_stats st;
  memset(me, 0, sizeof *me);
  if (k >= 0) menu_own_id(&m->own[k], me->id);
  else ghost_card_id(0, CARDB_CARS[mk][m->car].label, me->id); /* (a test without saves) */
  ghost_card_stats(me->id, &st);
  me->source = GHOST_LOCAL;
  memcpy(me->name, k >= 0 ? m->own[k].name : m->name, sizeof me->name);
  me->title = (short)menu_title(m);
  me->cls = (signed char)m->class_car[mk][sl];
  me->maker = (signed char)mk, me->car = (signed char)m->car, me->color = (signed char)m->color;
  me->ccolor = (unsigned char)m->ccolor[mk][sl], me->vinyl = (unsigned char)m->vinyl[mk][sl], me->bonnet = (unsigned char)m->bonnet[mk][sl];
  me->wing = (unsigned char)m->wing[mk][sl], me->aero = (unsigned char)m->aero[mk][sl], me->mirror = (unsigned char)m->mirror[mk][sl];
  me->wheel = (unsigned char)m->wheel[mk][sl], me->neon = (unsigned char)m->neon[mk][sl];
  menu_tune(m, &p, &h);
  me->power = (unsigned char)p, me->handling = (unsigned char)h;
  me->dress = (unsigned char)m->dress_lv[mk][sl];
  me->wins = st.wins;
  me->odo = k >= 0 ? (int)(m->own[k].odo / 1000.0) : 0;
  me->when = (long long)time(NULL);
}

/* ---- moving about ---- */
static void gb_go(menu_state *m, int step, int sel) {
  int bars = m->screen != MENU_GHOST && m->screen != MENU_NAME;
  go(m, MENU_GHOST);
  if (getenv("MT3DX_LOG")) fprintf(stderr, "ghost menu: step %d, item %d, %d on the list\n", step, sel, m->gb.n);
  m->game = MENU_GAME_GHOST;
  m->gb.step = step;
  m->gb.wait = 0;
  m->sel = sel;
  m->card_t = 0;
  m->slide = 0;
  m->music = 1;
  if (bars) m->bars = 1;
}
int app_card_token(int card, char out[65]);
/* a question to the store (its fields set in m->gb.q before); `next` takes the answer (gb_answer) */
static void gb_ask(menu_state *m, int kind, int next) {
  m->gb.q.kind = kind;
  m->gb.wait = 1 + next;
  m->gb.waited = 0;
  ghost_ask(&m->gb.q);
}
static void gb_note(menu_state *m, int note) { m->gb.note = note, m->gb.note_t = GB_NOTE_LEN; }

/* into the mode (the mode select's disc) */
static void gb_enter(menu_state *m) {
  gb_init();
  menu_ghost_me(m, &m->gb.me);
  ghost_card(&m->gb.me, m->save_slot);
  /* the online services on: the server's store, as this card (its key made the first time); else this machine's */
  m->gb.online = m->gb.fail = m->gb.taken = 0;
  if (MENU_SRV_GB(m) && !MENU_GATED(m, MENU_OFF_GB) && !m->srv.gate_offline && m->srv.sel >= 0 && m->srv.sel < m->srv.n && m->srv.list[m->srv.sel].url[0]) {
    const int k = menu_own_find(m, m->maker, m->car, menu_slot(m) / MENU_GARAGE_CARS);
    char tok[65];
    if (k >= 0 && app_card_token(k, tok)) {
      ghost_online(m->srv.list[m->srv.sel].url, tok);
      m->gb.online = 1;
    }
  }
  if (!m->gb.online) ghost_online(NULL, NULL);
  fprintf(stderr, "ghost battle: %s ghosts\n", m->gb.online ? "online" : "this machine's");
  ghost_stats st;
  ghost_card_stats(m->gb.me.id, &st);
  m->gb.card_level = ghost_level_card(m->gb.me.power + m->gb.me.handling, st.coins);
  m->gb.level = m->gb.card_level;
  m->gb.rematch = m->gb.tutorial = m->gb.note_t = 0;
  m->gb.has_history = m->gb.has_rematch = 0;
  int seen = st.tutorial || st.plays || m->save_skip;
  for (int k = 0; k < m->n_own && !seen; ++k) { /* (the tutorial: once a save) */
    unsigned id[2];
    menu_own_id(&m->own[k], id);
    ghost_card_stats(id, &st);
    seen = st.tutorial || st.plays;
  }
  if (getenv("MT3DX_GHOST_TUTORIAL")) seen = !atoi(getenv("MT3DX_GHOST_TUTORIAL")); /* (a test: shown or not) */
  gb_go(m, seen ? GB_LOAD : GB_TUTORIAL, 0);
  if (seen) gb_ask(m, GHOST_Q_CHALLENGE, GB_CHALLENGE);
}

static int gb_first_area(const menu_state *m) { /* the area cards' first one that can be chosen */
  for (int k = 0; k < GHOST_AREAS; ++k)
    if (m->gb.area_mask >> GB_ORDER[k] & 1) return k;
  return 0;
}

static void gb_area_open(menu_state *m, int sel) {
  gb_go(m, GB_AREA, sel);
  m->gb.pos = sel <= 3 ? sel : sel >= GHOST_AREAS - 3 ? sel - (GHOST_AREAS - 6) : 3;
}

/* the answer is in: on to what it was asked for */
static void gb_answer(menu_state *m, int next) {
  ghost_query *q = &m->gb.q;
  if (q->kind == GHOST_Q_CHALLENGE) {
    /* (what is behind the search's other discs is asked in the same go) */
    m->gb.who = q->row[0];
    m->gb.n = q->n;
    gb_ask(m, GHOST_Q_HISTORY, GB_LOAD);
    return;
  }
  if (next == GB_LOAD && q->kind == GHOST_Q_HISTORY) {
    m->gb.has_history = q->n > 0;
    gb_ask(m, GHOST_Q_REMATCH, GB_LOAD);
    return;
  }
  if (next == GB_LOAD) {
    m->gb.has_rematch = q->n > 0;
    gb_go(m, m->gb.n > 0 ? GB_CHALLENGE : GB_SEARCH, 0);
    return;
  }
  if (next == GB_TUTORIAL) { /* the first rival: the first with a run */
    int k = 0;
    while (k < q->n && !q->row[k].run_len) ++k;
    if (!q->n) {
      gb_go(m, GB_SEARCH, 0);
      return;
    }
    m->gb.who = q->row[k < q->n ? k : 0];
    m->gb.tutorial = 1, m->gb.rematch = 0, m->gb.flow = GB_FLOW_LEVEL;
    m->song = 1 + rand() % (bgm_lines(m) - 2);
    go(m, MENU_PRE);
    return;
  }
  if (q->kind == GHOST_Q_PLAYER) {
    m->gb.area_mask = 0;
    for (int k = 0; k < q->n; ++k)
      if (q->row[k].area < GHOST_AREAS) m->gb.areas[q->row[k].area] = q->row[k], m->gb.area_mask |= 1u << q->row[k].area;
    if (!m->gb.area_mask) {
      gb_note(m, GB_NOTE_EMPTY);
      gb_go(m, m->gb.step, m->gb.step == GB_NAMESUB ? 0 : m->gb.list_sel);
      return;
    }
    gb_area_open(m, gb_first_area(m));
    return;
  }
  if (!q->n) { /* nobody */
    int step = m->gb.step;
    gb_note(m, q->kind == GHOST_Q_NAME ? GB_NOTE_NAME : GB_NOTE_EMPTY);
    if (step == GB_AREA) gb_area_open(m, gb_place(m->gb.area));
    else gb_go(m, step, step == GB_SEARCH ? m->gb.flow : step == GB_LEVEL ? m->gb.level : step == GB_NAMESUB ? q->kind == GHOST_Q_SEARCHED : 0);
    return;
  }
  m->gb.n = q->n;
  memcpy(m->gb.list, q->row, sizeof m->gb.list);
  if (q->kind == GHOST_Q_TOP) /* (its rows are by area: the menu's order) */
    for (int k = 0; k < GHOST_AREAS; ++k) m->gb.list[k] = q->row[GB_ORDER[k]];
  if (q->kind == GHOST_Q_NAME) {
    m->gb.names_n = q->n;
    if (q->n == 1) { /* one player called so: their areas at once */
      memcpy(q->id, m->gb.list[0].id, sizeof q->id);
      q->level = 1;
      m->gb.list_sel = 0;
      gb_ask(m, GHOST_Q_PLAYER, GB_AREA);
      return;
    }
  }
  gb_go(m, next, 0);
}

/* a rival chosen: its data */
static void gb_rival(menu_state *m, const ghost *g, int rematch) {
  int from = m->gb.step;
  m->gb.who = *g;
  m->gb.rematch = rematch;
  /* (issue 138: a crash right after this; the log says which ghost it was) */
  fprintf(stderr, "ghost menu: rival picked: source %d area %d ramp %d route %d, maker %d car %d colour %d, power %d handling %d, dress %d aero %d wing %d wheel %d neon %d, run %u bytes%s\n",
          g->source, g->area, g->ramp, g->route, g->maker, g->car, g->color, g->power, g->handling, g->dress, g->aero, g->wing, g->wheel, g->neon, g->run_len, rematch ? ", rematch" : "");
  m->gb.tutorial = 0;
  if (from != GB_AREA) m->gb.list_sel = m->sel;
  gb_go(m, GB_DECIDE, 0);
  m->gb.back_to = from;
}

static int gb_is_discs(const menu_state *m) { return m->gb.step == GB_SEARCH || m->gb.step == GB_NAMESUB || m->gb.step == GB_CHALLENGE; }
static int gb_is_strip(const menu_state *m) { return m->gb.step == GB_LEVEL || gb_strip_of(m) != NULL; }
static int gb_count(const menu_state *m) {
  return m->gb.step == GB_SEARCH ? 4 : gb_is_discs(m) ? 2 : m->gb.step == GB_LEVEL ? GHOST_LEVELS + (m->gb.card_level >= GHOST_LEVELS - 1)
         : m->gb.step == GB_AREA ? GHOST_AREAS : gb_is_strip(m) ? m->gb.n : 1;
}
/* what cannot be chosen: an empty history, nobody to take revenge on, an area the player has no ghost in */
static int gb_locked(const menu_state *m, int k) {
  if (m->gb.step == GB_SEARCH) return (k == 1 && !m->gb.has_history) || (k == 2 && !m->gb.has_rematch);
  if (m->gb.step == GB_AREA) return m->gb.flow != GB_FLOW_LEVEL && !(m->gb.area_mask >> GB_ORDER[k] & 1);
  return 0;
}

static void gb_back(menu_state *m) {
  snd_menu(SND_CANCEL);
  switch (m->gb.step) {
  case GB_CHALLENGE: case GB_LEVEL: gb_go(m, GB_SEARCH, 0); break;
  case GB_HISTORY: gb_go(m, GB_SEARCH, 1); break;
  case GB_REMATCH: gb_go(m, GB_SEARCH, 2); break;
  case GB_NAMESUB: gb_go(m, GB_SEARCH, 3); break;
  case GB_NAMES: gb_go(m, GB_NAMESUB, 0); break;
  case GB_SEARCHED: gb_go(m, GB_NAMESUB, 1); break;
  case GB_TOP: gb_go(m, GB_LEVEL, GHOST_LEVELS); break;
  case GB_RIVAL: gb_area_open(m, gb_place(m->gb.area)); break;
  case GB_AREA:
    if (m->gb.flow == GB_FLOW_LEVEL) gb_go(m, GB_LEVEL, m->gb.level);
    else if (m->gb.flow == GB_FLOW_HISTORY) gb_go(m, GB_HISTORY, m->gb.list_sel);
    else if (m->gb.names_n == 1) gb_go(m, GB_NAMESUB, 0);
    else gb_go(m, m->gb.names_n ? GB_NAMES : GB_SEARCHED, m->gb.list_sel);
    break;
  case GB_DECIDE:
    if (m->gb.flow == GB_FLOW_CHALLENGE) gb_go(m, GB_SEARCH, 0);
    else if (m->gb.back_to == GB_AREA) gb_area_open(m, gb_place(m->gb.area));
    else gb_go(m, m->gb.back_to, m->gb.list_sel);
    break;
  default: /* out of the mode */
    car_select_enter(m, MENU_GAME);
    break;
  }
}

/* a choice's frames are over (menu_update) */
static void gb_decided(menu_state *m) {
  int k = m->sel;
  switch (m->gb.step) {
  case GB_TUTORIAL:
    m->gb.q.level = m->gb.card_level;
    m->gb.q.area = 0;
    gb_ask(m, GHOST_Q_LEVEL, GB_TUTORIAL);
    break;
  case GB_CHALLENGE:
    if (k) {
      gb_go(m, GB_SEARCH, 0);
      break;
    }
    m->gb.flow = GB_FLOW_CHALLENGE;
    ghost g = m->gb.who;
    gb_rival(m, &g, 1);
    break;
  case GB_SEARCH:
    m->gb.flow = k;
    if (k == 0) gb_go(m, GB_LEVEL, m->gb.card_level);
    else if (k == 1) gb_ask(m, GHOST_Q_HISTORY, GB_HISTORY);
    else if (k == 2) gb_ask(m, GHOST_Q_REMATCH, GB_REMATCH);
    else gb_go(m, GB_NAMESUB, 0);
    break;
  case GB_LEVEL:
    m->gb.level = k;
    if (k >= GHOST_LEVELS) gb_ask(m, GHOST_Q_TOP, GB_TOP);
    else gb_area_open(m, gb_place(m->gb.area));
    break;
  case GB_AREA:
    m->gb.area = GB_ORDER[k];
    if (m->gb.flow != GB_FLOW_LEVEL) {
      gb_rival(m, &m->gb.areas[m->gb.area], 0);
      break;
    }
    m->gb.q.level = m->gb.level;
    m->gb.q.area = m->gb.area;
    gb_ask(m, GHOST_Q_LEVEL, GB_RIVAL);
    break;
  case GB_NAMESUB:
    if (k) {
      gb_ask(m, GHOST_Q_SEARCHED, GB_SEARCHED);
      break;
    }
    menu_own_store(m);
    name_enter(m); /* (the card's own name comes back from its record after: gb_name_restore) */
    m->name_car = 3;
    break;
  case GB_HISTORY: case GB_NAMES: case GB_SEARCHED:
    m->gb.list_sel = k;
    if (m->gb.step == GB_SEARCHED) m->gb.names_n = 0;
    memcpy(m->gb.q.id, m->gb.list[k].id, sizeof m->gb.q.id);
    m->gb.q.level = m->gb.step != GB_HISTORY; /* (remembered among the players found by name) */
    gb_ask(m, GHOST_Q_PLAYER, GB_AREA);
    break;
  case GB_RIVAL: case GB_TOP: gb_rival(m, &m->gb.list[k], 0); break;
  case GB_REMATCH: gb_rival(m, &m->gb.list[k], 1); break;
  case GB_DECIDE: /* the time of day and the music, as the time attack's */
    go(m, MENU_BGM);
    m->slide = m->card_t = 0;
    m->bars = 1;
    break;
  }
}

/* the search's name is typed (END), or left with back */
static void gb_name_restore(menu_state *m) {
  m->name_car = 0;
  if (m->own_sel >= 0 && m->own_sel < m->n_own) memcpy(m->name, m->own[m->own_sel].name, sizeof m->name);
}
static void gb_named(menu_state *m) {
  memcpy(m->gb.q.name, m->name, sizeof m->gb.q.name);
  gb_name_restore(m);
  gb_go(m, GB_NAMESUB, 0);
  gb_ask(m, GHOST_Q_NAME, GB_NAMES);
}

/* the tutorial's pages: the picture, and the search's disc it talks about (-1: over the plain orange) */
static const struct { int pic; signed char disc; } GB_TUT[] = {
  { PIC_menu_p_tutorial_bunsin0a, -1 }, { PIC_menu_p_tutorial_bunsin01, 0 }, { PIC_menu_p_tutorial_bunsin02, 0 }, { PIC_menu_p_tutorial_bunsin03, 1 },
  { PIC_menu_p_tutorial_bunsin13, 2 }, { PIC_menu_p_tutorial_bunsin04, 3 }, { PIC_menu_p_tutorial_bunsin12, -1 },
};
#define GB_TUT_N (int)(sizeof GB_TUT / sizeof GB_TUT[0])
#define GB_TUT_LEN 210

static void gb_taken_step(menu_state *m, const menu_in *in);
static void gb_step(menu_state *m, const menu_in *in0) {
  menu_in in = *in0;
  m->card_t++;
  if (m->gb.note_t) m->gb.note_t--;
  if (m->gb.fail) { /* The Online server for Ghost VS Battle cannot be reached: RETRY, RACE OFFLINE GHOSTS, EXIT */
    int pick = -1;
    if (m->gb.fail > 1) pick = m->gb.fail - 2, m->gb.fail_sel = pick; /* (a press on one) */
    if (in.dx) {
      const int s = m->gb.fail_sel + in.dx;
      if (s >= 0 && s <= 2) m->gb.fail_sel = s, snd_menu(SND_CURSOR);
    }
    if (in.ok) pick = m->gb.fail_sel;
    if (in.back) pick = 2;
    if (pick < 0) return;
    m->gb.fail = 0;
    if (pick == 2) {
      snd_menu(SND_CANCEL);
      car_select_enter(m, MENU_GAME);
      return;
    }
    snd_menu(SND_SELECT);
    if (pick == 1) {
      ghost_online(NULL, NULL);
      m->gb.online = 0;
      fprintf(stderr, "ghost battle: this machine's ghosts (the server could not be reached)\n");
    }
    gb_ask(m, m->gb.q.kind, m->gb.fail_next);
    return;
  }
  if (m->gb.taken) {
    gb_taken_step(m, &in);
    return;
  }
  if (m->gb.wait) {
    int r = ghost_poll(&m->gb.q), next = m->gb.wait - 1;
    if (r == GHOST_WAIT) {
      m->gb.waited++;
      if (in.back) m->gb.wait = 0, m->gb.step = GB_LOAD, gb_back(m); /* (a store that does not answer: out) */
      return;
    }
    m->gb.wait = 0;
    if (r != GHOST_OK && m->gb.online) { /* (the server: the player says what now) */
      m->gb.fail = 1, m->gb.fail_sel = 0, m->gb.fail_next = next;
      snd_menu(SND_CANCEL);
      return;
    }
    if (r != GHOST_OK) {
      gb_note(m, GB_NOTE_FAILED);
      if (m->gb.step <= GB_TUTORIAL) gb_go(m, GB_SEARCH, 0);
      else if (m->gb.step == GB_AREA) gb_area_open(m, gb_place(m->gb.area));
      else gb_go(m, m->gb.step, 0);
      return;
    }
    gb_answer(m, next);
    return;
  }
  if (m->gb.step == GB_DECIDE) m->spin -= 0.3f;
  if (m->gb.step == GB_TUTORIAL) {
    if (in.back) {
      gb_back(m);
      return;
    }
    if (((in.ok || in.any) && m->t >= 10) || m->t >= GB_TUT_LEN) {
      m->t = 0;
      if (m->sel + 1 < GB_TUT_N) {
        m->sel++;
        snd_menu(SND_CURSOR);
      } else {
        snd_menu(SND_SELECT);
        m->deciding = FADE;
      }
    }
    return;
  }
  if (m->gb.step == GB_CHALLENGE && m->card_t < GB_MAIL_LEN) {
    if (m->card_t == 8) snd_menu(SND_CUTIN2);
    if (in.ok && m->card_t > 30) m->card_t = GB_MAIL_LEN;
    m->t = 0;
    return;
  }
  if (m->from >= 0) {
    if (m->t >= MOVE_MODE) m->from = -1, m->t = 0;
    return;
  }
  if (in.back) {
    gb_back(m);
    return;
  }
  int n = gb_count(m), to = m->sel;
  if (in.select >= 0 && in.select < n) {
    if (in.select == m->sel) in.ok = 1;
    else to = in.select, in.ok = 0;
  } else if (in.dx) to = m->sel + (in.dx > 0 ? 1 : -1);
  if (in.ok) {
    if (m->card_t < 10) return;
    if (gb_locked(m, m->sel)) {
      snd_menu(SND_CANCEL);
      return;
    }
    snd_menu(SND_SELECT);
    m->deciding = m->gb.step == GB_DECIDE ? FADE : gb_is_strip(m) ? GB_DECIDE_STRIP : DECIDE_MODE + FADE;
    m->t = 0;
    return;
  }
  if (to == m->sel || to < 0 || to >= n) return;
  snd_menu(SND_CURSOR);
  m->from = m->sel;
  if (m->gb.step == GB_AREA) {
    m->gb.scroll_from = m->sel - m->gb.pos;
    m->gb.pos = to <= 3 ? to : to >= GHOST_AREAS - 3 ? to - (GHOST_AREAS - 6) : 3;
  }
  m->sel = to;
  m->t = 0;
}

/* a tap: the disc or the card under it, the strip's two sides and its middle */
static float gb_area_dx(const menu_state *m) {
  float to = (float)(m->sel - m->gb.pos);
  if (m->from >= 0) to = (float)m->gb.scroll_from + (to - (float)m->gb.scroll_from) * (float)m->t / (float)MOVE_MODE;
  return -88.0f * to;
}
static void gb_pointer(const menu_state *m, menu_in *in) {
  static const int DISC[2][4] = { { PIC_menu_p_tg_lv, PIC_menu_p_tg_omakase, PIC_menu_p_tg_revenge, PIC_menu_p_tg_name }, { PIC_menu_p_tg_name_2, PIC_menu_p_tg_rireki, -1, -1 } };
  static const int YN[2] = { PIC_menu_p_revenge_yn_yes, PIC_menu_p_revenge_yn_no };
  float x = m->tap_x, y = m->tap_y, r[4];
  in->any = 0;
  if (m->gb.step == GB_TUTORIAL || m->gb.step == GB_DECIDE || (m->gb.step == GB_CHALLENGE && m->card_t < GB_MAIL_LEN)) {
    in->ok = 1;
    return;
  }
  if (gb_is_discs(m)) {
    int ch = m->gb.step == GB_CHALLENGE, two = m->gb.step == GB_NAMESUB, anim = ch ? GB.yn : two ? GB.search2 : GB.search;
    for (int k = 0; k < gb_count(m); ++k)
      if (anm_sprite_rect(anim, m->sel * 100, anm_sprite(ch ? YN[k] : DISC[two][k]), r) &&
          hypotf(x - (r[0] + r[2]) * 0.5f, y - (r[1] + r[3]) * 0.5f) < (r[2] - r[0]) * 0.5f + 6.0f)
        in->select = k;
    return;
  }
  if (m->gb.step == GB_AREA) {
    if (y < 80.0f || y > 400.0f) return;
    for (int k = 0; k < GHOST_AREAS; ++k)
      if (anm_sprite_rect(GB.course, m->sel * 100, anm_sprite(GB_CROWN_R[GB_ORDER[k]]), r) &&
          fabsf(x - gb_area_dx(m) - (r[0] + r[2]) * 0.5f) < (k == m->sel ? 82.0f : 44.0f))
        in->select = k;
    return;
  }
  if (y < 60.0f || y > 395.0f) return;
  if (x < 231.0f) in->dx = -1;
  else if (x > 407.0f) in->dx = 1;
  else in->ok = 1;
}

/* ---- drawing ---- */
/* a string in the arcade's font f (1, 2, 5) about (cx, cy), scaled: what its clSpriteFont hangs on a template */
static void gb_text(int f, const char *s, float cx, float cy, float k, float a) {
  float adv = (float)EXF_ADV[f] * k, x = cx - 0.5f * adv * (float)strlen(s);
  for (; *s; ++s, x += adv) {
    int sp = *s > ' ' && *s <= '~' ? anm_sprite(EXF_BASE + 100 * f + (*s - ' ')) : -1;
    if (sp < 0) continue;
    const float xf[6] = { x, cy - 0.5f * k * anm_sprite_height(sp), k, 0, 0, k };
    anm_draw_sprite_xf(sp, xf, a);
  }
}
/* an area's name, as the build's language has it: about x (side 0), from it on (1) or up to it (-1) */
static void gb_area(int f, int area, float x, float cy, float k, float a, int side) {
  const char *s = GB_AREA_NAME[area & 7];
  const int jf = f == 5 ? 5 : 1;
  const float jw = jp_text(jf, GB_AREA_JP[area & 7], 0, 0, k, 0), w = jw > 0.0f ? jw : (float)EXF_ADV[f] * k * (float)strlen(s);
  const float x0 = side > 0 ? x : side < 0 ? x - w : x - 0.5f * w;
  if (jw > 0.0f) jp_text(jf, GB_AREA_JP[area & 7], x0, cy, k, a);
  else gb_text(f, s, x0 + 0.5f * w, cy, k, a);
}
static int gb_name_len(const short *name) {
  int n = 0;
  while (n < 5 && name[n] >= 0) n++;
  return n;
}
/* a card's name about (cx, cy), 28 px a character at scale 1 */
static void gb_name(const short *name, float cx, float cy, float k, float a) {
  int n = gb_name_len(name);
  float x = cx - 14.0f * k * (float)n;
  for (int i = 0; i < n; ++i, x += 28.0f * k) {
    int sp = anm_sprite(NAME_GLYPH5 + name[i]);
    if (sp < 0) continue;
    const float xf[6] = { x - 0.5f * k * (anm_sprite_width(sp) - 28.0f), cy - 0.5f * k * anm_sprite_height(sp), k, 0, 0, k };
    anm_draw_sprite_xf(sp, xf, a);
  }
}
static void gb_tune_text(const ghost *g, char *s, size_t n) {
  static const char *const GRADE[5] = { "DG", "D", "B", "G", "HG" };
  const cardb_car *c = gb_car(g);
  if (is_r35(c)) {
    snprintf(s, n, "P:%2d/H:%2d", g->power, g->handling);
    return;
  }
  int q = car_tune_grade(g->power, g->handling);
  snprintf(s, n, "%3dHP/%s", car_tune_hp(c->hp, g->power), GRADE[q < 0 || q > 4 ? 2 : q]);
}

/* the strip's frame of the item d places from the one on (clMenuSpinBox's ranges: at rest, one step on or back, chosen); -1 out of sight */
static int gb_frame(const menu_state *m, int d) {
  static const short LO[7] = { 0, 24, 44, 64, 134, 154, 174 }, HI[7] = { 19, 39, 59, 129, 149, 169, 179 };
  if (m->from >= 0) {
    int was = d + (m->sel - m->from), dir = was > d ? -1 : 1; /* its place before, and which way it goes */
    if (d < -3 || d > 3) return -1;
    if (was - d > 1 || d - was > 1) was = d - dir; /* (a tap further off: the last step alone) */
    if (was < -3 || was > 3) return -1;
    return dir < 0 ? LO[was + 3] - 1 - m->t : HI[was + 3] + 1 + m->t;
  }
  if (d < -2 || d > 2) return -1;
  if (m->deciding) {
    static const short FROM[5] = { 230, 256, 180, 276, 296 }, LEN[5] = { 26, 20, 50, 20, 25 };
    int t = GB_DECIDE_STRIP - m->deciding;
    return FROM[d + 2] + (t < LEN[d + 2] ? t : LEN[d + 2] - 1);
  }
  return d ? LO[d + 3] : LO[3] + m->t % (HI[3] - LO[3] + 1);
}

/* a template's middle, scale and opacity in a frame; 0 if it is not in it */
static int gb_tmpl(int anim, int f, int pic, float *cx, float *cy, float *k, float *a) {
  float r[4];
  int sp = pic < 0 ? -1 : anm_sprite(pic);
  if (sp < 0 || !anm_sprite_rect_at(anim, f, sp, 0, r, a)) return 0;
  float h = anm_sprite_height(sp);
  *cx = 0.5f * (r[0] + r[2]), *cy = 0.5f * (r[1] + r[3]);
  *k = h > 0 ? fabsf(r[3] - r[1]) / h : 1.0f;
  return 1;
}

/* a ghost of one of this save's cars (a crown in the save's hands) */
static int gb_saves(const menu_state *m, const ghost *g) {
  for (int k = 0; k < m->n_own; ++k) {
    unsigned id[2];
    menu_own_id(&m->own[k], id);
    if (id[0] == g->id[0] && id[1] == g->id[1]) return 1;
  }
  return 0;
}

/* (gold: a crown's holder in the save's hands, its disc gold; anyone else's crown keeps the plain disc) */
static void gb_draw_ghost_item(const gb_strip *st, const ghost *g, int f, int mine, int gold) {
  static const int DATE[12] = { PIC_menu_p_car_date_0_template, PIC_menu_p_car_date_1_template, PIC_menu_p_car_date_2_template, PIC_menu_p_car_date_3_template,
                                PIC_menu_p_car_date_4_template, PIC_menu_p_car_date_5_template, PIC_menu_p_car_date_6_template, PIC_menu_p_car_date_7_template,
                                PIC_menu_p_car_date_8_template, PIC_menu_p_car_date_9_template, PIC_menu_p_car_date_10_template, PIC_menu_p_car_date_11_template };
  static const int DIGIT[10] = { PIC_menu_p_car_date_0, PIC_menu_p_car_date_1, PIC_menu_p_car_date_2, PIC_menu_p_car_date_3, PIC_menu_p_car_date_4,
                                 PIC_menu_p_car_date_5, PIC_menu_p_car_date_6, PIC_menu_p_car_date_7, PIC_menu_p_car_date_8, PIC_menu_p_car_date_9 };
  anm_swap sw[24];
  int n = 0, d[12] = { 0 };
  time_t w = (time_t)g->when;
  const struct tm *tm = g->when > 0 ? localtime(&w) : NULL;
  if (tm) {
    int y = tm->tm_year + 1900, mo = tm->tm_mon + 1;
    const int v[12] = { y / 1000 % 10, y / 100 % 10, y / 10 % 10, y % 10, mo / 10, mo % 10, tm->tm_mday / 10, tm->tm_mday % 10,
                        tm->tm_hour / 10, tm->tm_hour % 10, tm->tm_min / 10, tm->tm_min % 10 };
    memcpy(d, v, sizeof d);
  }
  for (int i = 0; i < 12; ++i) sw[n++] = (anm_swap){ anm_sprite(DATE[i]), tm ? anm_sprite(DIGIT[d[i]]) : -1 };
  if (!tm) sw[n++] = (anm_swap){ anm_sprite(PIC_menu_p_car_date_period), -1 }, sw[n++] = (anm_swap){ anm_sprite(PIC_menu_p_car_date_colon), -1 };
  sw[n++] = (anm_swap){ anm_sprite(PIC_38RS_name_001_template), anm_sprite(cardb_plate(gb_car(g), g->color)) };
  sw[n++] = (anm_swap){ anm_sprite(PIC_menu_p_yn_coin_0_template), -1 };
  sw[n++] = (anm_swap){ anm_sprite(PIC_menu_f_28_font), -1 };
  if (st->power >= 0) sw[n++] = (anm_swap){ anm_sprite(st->power), -1 };
  if (st->area >= 0) sw[n++] = (anm_swap){ anm_sprite(st->area), -1 };
  if (g->crown && gold) sw[n++] = (anm_swap){ anm_sprite(PIC_menu_p_yn_waku), anm_sprite(PIC_menu_p_yn_waku_tg_gold) }; /* (a crown this save holds: the gold disc, menu_layout_tg_vs_sel_saikyo's) */
  anm_draw_ex(st->anim, f, 1, 0, 0, sw, n);
  float x, y, k, a;
  char s[24];
  if (gb_tmpl(st->anim, f, PIC_menu_f_28_font, &x, &y, &k, &a)) {
    gb_name(g->name, x, y, k, a);
    const int yg = anm_sprite(PIC_menu_p_pre_decide_your_ghost);
    if (mine && yg >= 0) { /* (this card's own ghost: Your ghost, by its name) */
      const float s = k * 0.8f, xf[6] = { x + 40.0f * k, y - 62.0f * k - 0.5f * s * anm_sprite_height(yg), s, 0, 0, s };
      anm_draw_sprite_xf(yg, xf, a);
    }
  }
  if (gb_tmpl(st->anim, f, PIC_menu_p_yn_coin_0_template, &x, &y, &k, &a)) {
    grid_class_name(g->cls, s, sizeof s);
    gb_text(2, s, x, y, k, a);
  }
  if (gb_tmpl(st->anim, f, st->area, &x, &y, &k, &a)) gb_area(2, g->area, x, y, k, a, 0);
  if (g->crown && st->car && GB.crown >= 0) {
    anm_swap c = { anm_sprite(PIC_menu_p_R_crown_c1), anm_sprite(GB_CROWN_R[g->area & 7]) };
    anm_draw_ex(GB.crown, f, 1, 0, 0, &c, 1);
  }
}

/* the horsepower and grade, over the car's model (the one in the middle stands in front of its own) */
static void gb_draw_ghost_tune(const gb_strip *st, const ghost *g, int f) {
  float x, y, k, a;
  char s[24];
  if (gb_tmpl(st->anim, f, st->power, &x, &y, &k, &a)) gb_tune_text(g, s, sizeof s), gb_text(2, s, x, y, k, a);
}

static void gb_draw_level_item(int k, int f) {
  static const int LV[10] = { PIC_menu_p_tg_lv01, PIC_menu_p_tg_lv02, PIC_menu_p_tg_lv03, PIC_menu_p_tg_lv04, PIC_menu_p_tg_lv05, PIC_menu_p_tg_lv06, PIC_menu_p_tg_lv07,
                              PIC_menu_p_tg_lv08, PIC_menu_p_tg_lv09, PIC_menu_p_tg_lv_great };
  static const int HP[10] = { PIC_menu_p_tg_bariki_300, PIC_menu_p_tg_bariki_400, PIC_menu_p_tg_bariki_500, PIC_menu_p_tg_bariki_600, PIC_menu_p_tg_bariki_700,
                              PIC_menu_p_tg_bariki_800, PIC_menu_p_tg_bariki_810, PIC_menu_p_tg_bariki_815, PIC_menu_p_tg_bariki_820, -1 };
  anm_swap sw[2] = { { anm_sprite(PIC_menu_p_tg_lv_template), anm_sprite(LV[k]) }, { anm_sprite(PIC_menu_p_tg_bariki_template), HP[k] >= 0 ? anm_sprite(HP[k]) : -1 } };
  anm_draw_ex(GB.lv, f, 1, 0, 0, sw, 2);
}

static void gb_draw_strip(const menu_state *m, void (*draw3d)(void *), void *ctx) {
  const gb_strip *st = gb_strip_of(m);
  int n = gb_count(m);
  for (int pass = 0; pass < 2; ++pass) /* (the one on over the others) */
    for (int k = 0; k < n; ++k) {
      int f = gb_frame(m, k - m->sel);
      if (f < 0 || (k == m->sel) != pass) continue;
      if (st) gb_draw_ghost_item(st, &m->gb.list[k], f, m->gb.list[k].id[0] == m->gb.me.id[0] && m->gb.list[k].id[1] == m->gb.me.id[1], gb_saves(m, &m->gb.list[k]));
      else gb_draw_level_item(k, f);
    }
  if (!st && GB.lv_your >= 0 && !m->deciding) { /* YOUR LEVEL goes with the card's */
    static const short AT[5] = { 24, 44, 69, 84, 104 };
    int d = m->gb.card_level - m->sel, was = m->from >= 0 ? m->gb.card_level - m->from : d;
    if (d >= -2 && d <= 2)
      anm_draw_ex(GB.lv_your, AT[d + 2] + (d ? 0 : m->t % 10), 1, m->from >= 0 ? 128.0f * (float)(was - d) * (1.0f - (float)m->t / (float)MOVE_MODE) : 0.0f, 0, NULL, 0);
  }
  if (st && st->car && draw3d) draw3d(ctx);
  for (int k = 0; st && k < n; ++k) {
    int f = gb_frame(m, k - m->sel);
    if (f >= 0) gb_draw_ghost_tune(st, &m->gb.list[k], f);
  }
  if (m->from < 0 && !m->deciding) {
    if (m->t < 60 && GB.ring >= 0) anm_draw_ex(GB.ring, m->t, 1, 0, st && st->car ? 0.0f : 25.0f, NULL, 0);
    int left = m->sel > 0, right = m->sel + 1 < n, f = m->clock % 60;
    if (left || right) anm_draw(st ? GB.arrows : GB.lv_arrow, left && right ? f : (st ? left : right) ? 60 + f : 120 + f, 1);
  }
}

/* a ghost's plate (clNamePlate) on an animation's templates from (x, y): the car, the class, the title, the name, the horsepower */
static void gb_plate(int anim, int f, const ghost *g, const ghost *other, float x, float y, float sy, float a, const anm_swap *more, int nmore) {
  const cardb_car *c = gb_car(g);
  int ph = is_r35(c) || (other && is_r35(gb_car(other)));
  anm_swap sw[16] = { { anm_sprite(T_PLATE_CAR), anm_sprite(cardb_plate(c, g->color)) }, { anm_sprite(T_PLATE_POWER), -1 }, { anm_sprite(T_PLATE_HANDLING), -1 },
                      { anm_sprite(T_PLATE_CLASS), -1 }, { anm_sprite(T_PLATE_TITLE), -1 }, { anm_sprite(T_PLATE_NAME), -1 } };
  int n = 6;
  for (int i = 0; i < nmore && n < 16; ++i) sw[n++] = more[i];
  anm_draw_xy(anim, f, a, x, y, 1, sy, sw, n);
  if (sy < 0.95f) return;
  float r[4], al = a * anm_sprite_alpha(anim, f, anm_sprite(T_PLATE_NAME));
  char s[16];
  if (anm_sprite_rect(anim, f, anm_sprite(T_PLATE_NAME), r)) gb_name(g->name, x + 0.5f * (r[0] + r[2]), y + 0.5f * (r[1] + r[3]), 1, al);
  if (anm_sprite_rect(anim, f, anm_sprite(T_PLATE_POWER), r)) {
    snprintf(s, sizeof s, "%d", ph ? g->power : car_tune_hp(c->hp, g->power));
    card_glyphs(CARD_GLYPH2, "-,", 8.0f, s, x + r[0], y + r[1], al);
  }
  if (ph && anm_sprite_rect(anim, f, anm_sprite(T_PLATE_HANDLING), r)) {
    snprintf(s, sizeof s, "%d", g->handling);
    card_glyphs(CARD_GLYPH2, "-,", 8.0f, s, x + r[0], y + r[1], al);
  }
  /* clNamePlate2::init: font 0 from the class's template, "class/title", a title's second line under its first (the title's own template is left empty) */
  if (anm_sprite_rect(anim, f, anm_sprite(T_PLATE_CLASS), r)) {
    const unsigned short *t;
    int nt = title_glyphs(g->title > 0 ? g->title : TITLE_FIRST, &t);
    float x0 = x + r[0] + 3.0f, cy = y + 0.5f * (r[1] + r[3]), k = 0.8f, adv[2] = { 11.0f, 7.0f };
    grid_class_name(g->cls, s, sizeof s - 1);
    strcat(s, "/");
    for (const char *c2 = s; *c2; ++c2, x0 += adv[1]) gb_text(1, (char[2]){ *c2, 0 }, x0 + 0.5f * adv[1], cy, k, al);
    for (int i = 0, row = 0; i < nt; ++row) {
      int e = i;
      float w = 0, tx = x0;
      while (e < nt && !title_glyph_slash(t[e])) w += adv[title_glyph_half(t[e++]) != 0];
      float room = 150.0f - (x0 - x - r[0]), q = w > room ? room / w : 1.0f; /* (one longer than the plate) */
      for (; i < e; ++i) {
        int sp = anm_sprite(TITLE_GLYPH1 + t[i]);
        const float xf[6] = { tx, cy + 15.0f * (float)row - 0.5f * k * anm_sprite_height(sp), k * q, 0, 0, k };
        if (sp >= 0) anm_draw_sprite_xf(sp, xf, al);
        tx += adv[title_glyph_half(t[i]) != 0] * q;
      }
      i = e + 1;
    }
  }
}

static void gb_draw_areas(const menu_state *m) {
  static const int HIDE[] = { PIC_menu_f_16_1_font, PIC_menu_f_16_2_font, PIC_menu_f_16_3_font, PIC_menu_f_16_4_font, PIC_menu_f_16_5_font, PIC_menu_f_16_6_font,
                              PIC_menu_f_16_7_font, PIC_menu_f_16_8_font, PIC_menu_f_16_11_font, PIC_menu_f_16_12_font, PIC_menu_f_16_13_font, PIC_menu_f_16_14_font,
                              PIC_menu_f_16_15_font, PIC_menu_f_16_16_font, PIC_menu_f_16_17_font, PIC_menu_f_16_18_font, PIC_menu_f_16_19_font, PIC_menu_f_16_hankaku,
                              PIC_menu_f_16_hankaku_2, PIC_menu_f_16_hankaku_3, PIC_menu_f_16_hankaku_4, PIC_menu_f_16_hankaku_5, PIC_menu_f_16_hankaku_6, PIC_menu_f_16_hankaku_8 };
  anm_swap sw[56];
  int n = 0, level = m->gb.flow == GB_FLOW_LEVEL;
  ghost_stats st;
  ghost_card_stats(m->gb.me.id, &st);
  for (size_t i = 0; i < sizeof HIDE / sizeof HIDE[0]; ++i) sw[n++] = (anm_swap){ anm_sprite(HIDE[i]), -1 };
  for (int a = 0; a < GHOST_AREAS; ++a) { /* the crowns: the card's own, or those of the player looked at */
    int there = level || (m->gb.area_mask >> a & 1);
    int crown = level ? (int)(st.crowns >> a & 1) : there && m->gb.areas[a].crown;
    if (!crown) sw[n++] = (anm_swap){ anm_sprite(GB_CROWN_R[a]), -1 };
    if (there) sw[n++] = (anm_swap){ anm_sprite(GB_CANT[a]), -1 };
  }
  static const int PHOTO[6][2] = { { PIC_menu_p_course_image_01, PIC_menu_p_course_image_03B }, { PIC_menu_p_course_image_03, PIC_menu_p_course_image_04A },
                                   { PIC_menu_p_course_image_05, PIC_menu_p_course_image_06A }, { PIC_menu_p_course_image_07, PIC_menu_p_course_image_11A },
                                   { PIC_menu_p_course_image_09, PIC_menu_p_course_image_12 }, { PIC_menu_p_course_image_10, PIC_menu_p_course_image_13A } };
  for (int i = 0; i < 6; ++i) sw[n++] = (anm_swap){ anm_sprite(PHOTO[i][0]), anm_sprite(PHOTO[i][1]) }; /* (clseqTgCourseSelectThread::run's) */
  anm_draw_ex(GB.course, st_frame(m), 1, gb_area_dx(m), 0, sw, n);
  if (!level && GB.course2 >= 0) {
    const ghost *g = &m->gb.areas[GB_ORDER[gb_first_area(m)]];
    anm_swap c[3] = { { anm_sprite(PIC_menu_f_28_1_font), -1 }, { anm_sprite(PIC_cons_p_rival_car_xxx_template), anm_sprite(cardb_plate(gb_car(g), g->color)) },
                      { anm_sprite(PIC_menu_p_course_tg_kensaku), m->gb.flow == GB_FLOW_NAME ? anm_sprite(PIC_menu_p_course_tg_kensaku) : -1 } };
    float x, y, k, a;
    anm_draw_ex(GB.course2, 0, 1, 0, 0, c, 3);
    if (gb_tmpl(GB.course2, 0, PIC_menu_f_28_1_font, &x, &y, &k, &a)) gb_name(g->name, x - 12.0f + 12.0f * (float)gb_name_len(g->name), y, 0.85f, a);
  }
}

static void gb_note_draw(const menu_state *m, float screen_w, float screen_h) {
  static const char *const NOTE[4] = { "", "No ghosts here yet.", "No card with that name.", "The ghosts could not be loaded." };
  if (!m->gb.note_t || m->deciding) return;
  const char *s = NOTE[m->gb.note & 3];
  float a = m->gb.note_t < 20 ? (float)m->gb.note_t / 20.0f : 1.0f, w = hud_ui_text_width(s, 3.0f);
  hud_ui_begin(screen_w, screen_h);
  hud_ui_rrect(512.0f - 0.5f * w - 24.0f, 575.0f, w + 48.0f, 44.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.75f * a);
  hud_ui_text(s, 512.0f - 0.5f * w, 587.0f, 3.0f, 1, 1, 1, a);
  hud_ui_end();
}

static void gb_draw_challenge(const menu_state *m, void (*draw3d)(void *), void *ctx) {
  const ghost *g = &m->gb.who;
  anm_swap sw[2] = { { anm_sprite(PIC_menu_f_16_1_font), -1 }, { anm_sprite(PIC_menu_f_16_2_font), -1 } };
  float x, y, k, a;
  char s[24];
  anm_draw_ex(GB.yn_area, 0, 1, 0, 0, sw, 2);
  if (draw3d) draw3d(ctx);
  if (g->crown && GB.yn_crown >= 0) {
    anm_swap c = { anm_sprite(PIC_menu_p_R_crown_c1), anm_sprite(GB_CROWN_R[g->area & 7]) };
    anm_draw_ex(GB.yn_crown, m->clock % anm_frames(GB.yn_crown), 1, 0, 0, &c, 1);
  }
  anm_draw(GB.yn, st_frame(m), 1);
  if (gb_tmpl(GB.yn_area, 0, PIC_menu_f_16_2_font, &x, &y, &k, &a)) gb_area(2, g->area, 628.0f, y, 1, 1, -1);
  if (gb_tmpl(GB.yn_area, 0, PIC_menu_f_16_1_font, &x, &y, &k, &a)) {
    gb_name(g->name, 20.0f + 10.0f * (float)gb_name_len(g->name), y, 0.7f, 1);
    gb_tune_text(g, s, sizeof s);
    gb_text(2, s, 190.0f, y, 1, 1);
  }
}

/* the failure question's buttons (1024 x 768) */
static void gb_fail_rect(int i, float r[4]) { r[0] = 52.0f + 320.0f * (float)i, r[1] = 420.0f, r[2] = 280.0f, r[3] = 64.0f; }
static int gb_fail_hit(float x, float y) {
  for (int i = 0; i < 3; ++i) {
    float r[4];
    gb_fail_rect(i, r);
    if (x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]) return i;
  }
  return -1;
}
/* ---- the crown taken while this race ran (online: two challengers of one crown, the first win in takes it): who has it now, and a race for it ---- */
static void gb_taken_rect(int i, float r[4]) { r[0] = 172.0f + 360.0f * (float)i, r[1] = 440.0f, r[2] = 320.0f, r[3] = 64.0f; }
static int gb_taken_hit(float x, float y) {
  for (int i = 0; i < 2; ++i) {
    float r[4];
    gb_taken_rect(i, r);
    if (x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]) return i;
  }
  return -1;
}
/* the last of the screens after the race (back_from_race): 1 opened */
static int gb_taken_open(menu_state *m) {
  if (!m->gb.reward.taken || m->gb.taken) return 0;
  m->gb.reward.taken = 0; /* (once) */
  gb_go(m, GB_SEARCH, 0);
  m->gb.taken = 1, m->gb.taken_sel = 0;
  m->tap = m->key = m->key_held = m->back = m->leaving = 0;
  return 1;
}
static void gb_taken_step(menu_state *m, const menu_in *in) {
  int pick = -1;
  if (m->gb.taken > 1) pick = m->gb.taken - 2, m->gb.taken_sel = pick; /* (a press on one) */
  if (in->dx) {
    const int s = m->gb.taken_sel + in->dx;
    if (s >= 0 && s <= 1) m->gb.taken_sel = s, snd_menu(SND_CURSOR);
  }
  if (in->ok) pick = m->gb.taken_sel;
  if (in->back) pick = 1;
  if (pick < 0) return;
  m->gb.taken = 0;
  if (pick == 1) { /* NOT NOW: the rest of the screens after the race, as ever */
    snd_menu(SND_CANCEL);
    back_from_race(m, 0);
    return;
  }
  snd_menu(SND_SELECT); /* RACE FOR THE CROWN: its holder now, as a crown's rival (back from it: the search) */
  m->gb.finish = 0;
  m->gb.flow = GB_FLOW_LEVEL;
  ghost h = m->gb.reward.holder;
  m->sel = 0;
  gb_rival(m, &h, 0);
}
/* test (MT3DX_GHOST_TAKEN): the screen, this card as both the old holder and the new */
void menu_ghost_taken_test(menu_state *m) {
  gb_init();
  menu_ghost_me(m, &m->gb.me);
  m->gb.who = m->gb.me, m->gb.who.area = 2;
  menu_name_glyphs(m->gb.who.name, "OLDKG");
  memset(&m->gb.reward, 0, sizeof m->gb.reward);
  m->gb.reward.holder = m->gb.who, m->gb.reward.holder.crown = 1;
  m->gb.reward.holder.when = (long long)time(NULL) - 133;
  menu_name_glyphs(m->gb.reward.holder.name, "FASTR");
  m->gb.reward.taken = 1, m->gb.finish = 1, m->gb.taken = 0;
  gb_taken_open(m);
}
static void gb_taken_draw(const menu_state *m, float screen_w, float screen_h) {
  char h[24], o[24], area[24], l[4][128];
  menu_glyphs_ascii(m->gb.reward.holder.name, h, sizeof h);
  menu_glyphs_ascii(m->gb.who.name, o, sizeof o);
  snprintf(area, sizeof area, "%s", GB_AREA_NAME[m->gb.reward.holder.area & 7]);
  for (char *p = area; *p; ++p) *p = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
  snprintf(l[0], sizeof l[0], "%s TOOK THE %s CROWN FROM %s.", h, area, o);
  long long ago = m->gb.reward.holder.when ? (long long)time(NULL) - m->gb.reward.holder.when : 0; /* (the server's clock against this one's) */
  if (ago < 0) ago = 0;
  if (ago >= 3600) snprintf(l[1], sizeof l[1], "(%lldh %02lldm ago)", ago / 3600, ago / 60 % 60);
  else snprintf(l[1], sizeof l[1], "(%02lldm %02llds ago)", ago / 60, ago % 60);
  snprintf(l[2], sizeof l[2], "YOUR WIN AGAINST %s STILL COUNTS.", o);
  snprintf(l[3], sizeof l[3], "RACE %s FOR THE CROWN NOW?", h);
  anm_fill(0, 0, 0, 1);
  hud_ui_begin(screen_w, screen_h);
  const char *title = "YOUR CROWN WAS STOLEN!";
  hud_ui_text(title, 0.5f * (1024.0f - hud_ui_text_width(title, 4.2f)), 180.0f, 4.2f, 1.0f, 0.85f, 0.3f, 1);
  static const float Y[4] = { 260.0f, 296.0f, 340.0f, 376.0f };
  for (int i = 0; i < 4; ++i) {
    const float px = fminf(i == 1 ? 2.4f : 2.8f, 960.0f / hud_ui_text_width(l[i], 1.0f));
    const float c = i == 1 ? 0.75f : 1.0f;
    hud_ui_text(l[i], 0.5f * (1024.0f - hud_ui_text_width(l[i], px)), Y[i], px, c, c, c, 1);
  }
  static const char *const B[2] = { "RACE FOR THE CROWN", "NOT NOW" };
  for (int i = 0; i < 2; ++i) {
    float r[4];
    gb_taken_rect(i, r);
    hud_ui_button(r[0], r[1], r[2], r[3], m->gb.taken_sel == i);
    const float px = fminf(3.2f, (r[2] - 24.0f) / hud_ui_text_width(B[i], 1.0f));
    hud_ui_text(B[i], r[0] + 0.5f * (r[2] - hud_ui_text_width(B[i], px)), r[1] + 0.5f * (r[3] - 7.0f * px), px, 1, 1, 1, 0.95f);
  }
  hud_ui_end();
}

static void gb_draw(const menu_state *m, int clock, int bars, float screen_w, float screen_h, void (*draw3d)(void *), void *ctx) {
  float fade = m->deciding ? (m->deciding < FADE ? (float)m->deciding / FADE : 1.0f) : m->card_t < FADE ? (float)(m->card_t + 1) / FADE : 1.0f;
  int mes = -1;
  if (m->gb.fail) { /* (the server could not be reached) */
    anm_fill(0, 0, 0, 1);
    hud_ui_begin(screen_w, screen_h);
    static const char *const L[2] = { "The Online server for Ghost VS Battle cannot be reached.", "What would you like to do?" };
    for (int i = 0; i < 2; ++i) hud_ui_text(L[i], 0.5f * (1024.0f - hud_ui_text_width(L[i], 2.8f)), 280.0f + 36.0f * (float)i, 2.8f, 1, 1, 1, 1);
    static const char *const B[3] = { "RETRY", "RACE OFFLINE GHOSTS", "EXIT" };
    for (int i = 0; i < 3; ++i) {
      float r[4];
      gb_fail_rect(i, r);
      hud_ui_button(r[0], r[1], r[2], r[3], m->gb.fail_sel == i);
      const float px = fminf(3.2f, (r[2] - 24.0f) / hud_ui_text_width(B[i], 1.0f));
      hud_ui_text(B[i], r[0] + 0.5f * (r[2] - hud_ui_text_width(B[i], px)), r[1] + 0.5f * (r[3] - 7.0f * px), px, 1, 1, 1, 0.95f);
    }
    hud_ui_end();
    return;
  }
  if (m->gb.taken) {
    gb_taken_draw(m, screen_w, screen_h);
    return;
  }
  if (m->gb.wait || m->gb.step == GB_LOAD) { /* (the answer is on its way: the screen stays black, and says so if it takes a while) */
    anm_fill(0, 0, 0, 1);
    int f = m->gb.waited - 20;
    if (f >= 0 && ID.loading >= 0) anm_draw_xf(ID.loading, f < LOADING_POP ? f : LOADING_POP, 1, LOADING_DX, LOADING_DY, 1, NULL, 0);
    if (m->gb.online && m->gb.wait && m->gb.waited >= 20) { /* (the server's: CONNECTING) */
      hud_ui_begin(screen_w, screen_h);
      const char *s = (m->gb.waited / 20) % 4 == 0 ? "CONNECTING" : (m->gb.waited / 20) % 4 == 1 ? "CONNECTING." : (m->gb.waited / 20) % 4 == 2 ? "CONNECTING.." : "CONNECTING...";
      hud_ui_text(s, 0.5f * (1024.0f - hud_ui_text_width("CONNECTING...", 3.0f)), 560.0f, 3.0f, 1, 1, 1, 0.9f);
      hud_ui_end();
    }
    return;
  }
  if (m->gb.step == GB_TUTORIAL) {
    int t = m->t, disc = GB_TUT[m->sel].disc;
    if (disc >= 0) {
      draw_back(ID.bg, clock % 600, 1);
      anm_draw(ID.line, 0, 1);
      if (GB.tutorial >= 0) anm_draw(GB.tutorial, disc * 100 + clock % 60, 1);
      draw_topbar(bars, 1, &(anm_swap){ anm_sprite(T_TOPBAR_MES), anm_sprite(PIC_menu_p_topbar_mes_tg_search) });
      draw_bottom(bars, 1);
      /* (the pedal beside "Step on gas pedal to skip", which only the first two pictures have: clSeqTgSearchTypeSelectThread draws the other discs'
       * with menu_p_tutorial_bunsin01_07a, the same without it) */
      anm_swap p[2] = { { anm_sprite(PIC_menu_p_tutorial_bunsin02), anm_sprite(GB_TUT[m->sel].pic) }, { anm_sprite(PIC_menu_p_tutorial_gas), -1 } };
      int f = t < 25 ? t : GB_TUT_LEN - t < 25 ? 59 - (GB_TUT_LEN - t) : 30;
      if (GB.bubble >= 0) anm_draw_ex(GB.bubble, f < 0 ? 0 : f > 59 ? 59 : f, 1, 0, 0, p, disc > 0 ? 2 : 1);
    } else {
      /* seqTgTutorialStart's two lines; seqTgTutorialEnd's one, with the same movement (menu_p_tutorial_bunsin00a's: 20 frames later, 7 lines lower) */
      anm_swap p[2] = { { anm_sprite(PIC_menu_p_tutorial_bunsin0a), anm_sprite(PIC_menu_p_tutorial_bunsin12) }, { anm_sprite(PIC_menu_p_tutorial_bunsin0b), -1 } };
      int end = m->sel > 0, f = end ? (t < 20 ? 0 : t - 20) : t;
      anm_fill(0, 0, 0, 1);
      if (GB.banner >= 0) anm_draw_ex(GB.banner, f < 179 ? f : 179, 1, 0, 0, p, end ? 2 : 0);
    }
    anm_fill(0, 0, 0, 1.0f - fade);
    return;
  }
  if (m->gb.step == GB_CHALLENGE && m->card_t < GB_MAIL_LEN && !m->deciding) {
    anm_fill(0, 0, 0, 1);
    if (GB.ch_bg >= 0) anm_draw(GB.ch_bg, m->card_t % anm_frames(GB.ch_bg), 1);
    if (GB.ch_mail >= 0) anm_draw(GB.ch_mail, m->card_t < anm_frames(GB.ch_mail) ? m->card_t : anm_frames(GB.ch_mail) - 1, 1);
    anm_fill(0, 0, 0, 1.0f - fade);
    return;
  }
  draw_back(ID.bg, clock % 600, 1);
  anm_draw(ID.line, 0, 1);
  switch (m->gb.step) {
  case GB_CHALLENGE:
    gb_draw_challenge(m, draw3d, ctx);
    mes = PIC_menu_p_topbar_mes_tg_revenge_yn;
    break;
  case GB_SEARCH: {
    int f = st_frame(m);
    draw_bg_logo(chosen_car(m, m->car), shown_color(m, m->car), clock % 240, 1);
    if ((!m->gb.has_history || !m->gb.has_rematch) && GB.grayout >= 0) {
      anm_swap sw[2] = { { anm_sprite(PIC_menu_p_tg_lv_lock_2_template), m->gb.has_history ? -1 : anm_sprite(PIC_menu_p_tg_lv_lock) },
                         { anm_sprite(PIC_menu_p_tg_lv_lock_1_template), m->gb.has_rematch ? -1 : anm_sprite(PIC_menu_p_tg_lv_lock) } };
      anm_draw_ex(GB.grayout, f, 1, 0, 0, sw, 2);
    } else anm_draw(GB.search, f, 1);
    if (m->from < 0 && !m->deciding && m->t < 60) anm_draw_ex(ID.game_ring, m->sel * 100 + m->t, 1, 0, 40.0f, NULL, 0);
    mes = PIC_menu_p_topbar_mes_tg_search;
    break;
  }
  case GB_NAMESUB:
    draw_bg_logo(chosen_car(m, m->car), shown_color(m, m->car), clock % 240, 1);
    anm_draw(GB.search2, st_frame(m), 1);
    mes = PIC_menu_p_topbar_mes_name_tg;
    break;
  case GB_AREA:
    gb_draw_areas(m);
    mes = m->gb.flow == GB_FLOW_LEVEL ? PIC_menu_p_topbar_mes_tg_area : PIC_menu_p_topbar_mes_tg_area_2;
    break;
  case GB_DECIDE: {
    int last = anm_frames(GB.decide) - 1, ramp = m->gb.who.ramp < GB_RAMPS ? m->gb.who.ramp : 0;
    anm_swap sw[3] = { { anm_sprite(PIC_menu_p_pre_decide_area_2), anm_sprite(GB_AREA_PIC[m->gb.who.area & 7]) },
                       { anm_sprite(PIC_menu_p_pre_decide_ramp_01ab), anm_sprite(GB_RAMP_PIC[ramp][2]) },
                       { anm_sprite(PIC_cons_p_rival_car_xxx_template), anm_sprite(cardb_plate(gb_car(&m->gb.who), m->gb.who.color)) } };
    draw_bg_logo(gb_car(&m->gb.who), m->gb.who.color, clock % 240, 1);
    if (draw3d) draw3d(ctx);
    gb_plate(GB.decide, m->card_t < last ? m->card_t : last, &m->gb.who, NULL, 0, 0, 1, 1, sw, 3);
    if (m->gb.who.crown && GB.decide_crown >= 0) {
      anm_swap c = { anm_sprite(PIC_menu_p_R_crown_c1), anm_sprite(GB_CROWN_R[m->gb.who.area & 7]) };
      anm_draw_ex(GB.decide_crown, clock % anm_frames(GB.decide_crown), 1, 0, 0, &c, 1);
    }
    mes = PIC_menu_p_topbar_mes_tg_decide;
    break;
  }
  default:
    gb_draw_strip(m, draw3d, ctx);
    if ((m->gb.step == GB_RIVAL || (m->gb.step == GB_TOP && m->gb.n)) && GB.head_area >= 0) { /* (the top players': the area of the one on) */
      anm_swap h = { anm_sprite(PIC_menu_f_28_font), -1 };
      anm_draw_ex(GB.head_area, 0, 1, 0, 0, &h, 1);
      gb_area(5, m->gb.step == GB_TOP ? m->gb.list[m->sel < m->gb.n ? m->sel : 0].area : m->gb.area, 24.0f, 133.0f, 0.8f, 1, 1);
    }
    if (m->gb.step == GB_NAMES && GB.head_name >= 0) {
      anm_swap h = { anm_sprite(PIC_menu_f_28_font), -1 };
      anm_draw_ex(GB.head_name, 0, 1, 0, 0, &h, 1);
      gb_name(m->gb.q.name, 24.0f + 11.2f * (float)gb_name_len(m->gb.q.name), 134.0f, 0.8f, 1);
    }
    mes = m->gb.step == GB_LEVEL ? PIC_menu_p_topbar_mes_tg_lv : m->gb.step == GB_TOP ? PIC_menu_p_topbar_mes_tg_great
          : m->gb.step == GB_RIVAL || m->gb.step == GB_NAMES || m->gb.step == GB_HISTORY ? PIC_menu_p_topbar_mes_tg_rival
          : m->gb.step == GB_REMATCH ? PIC_menu_p_topbar_mes_tg_revenge : PIC_menu_p_topbar_mes_tg_rireki;
    break;
  }
  draw_topbar(bars, 1, &(anm_swap){ anm_sprite(T_TOPBAR_MES), anm_sprite(mes) });
  if (m->gb.online && m->gb.step != GB_REMATCH && m->gb.step != GB_CHALLENGE) { /* (the server raced on; not on the re-match screens, where it
                                                                                      * sat over the top bar's lines) */
    hud_ui_begin(screen_w, screen_h);
    draw_connected(m);
    hud_ui_end();
  }
  draw_bottom(bars, 1);
  if (!m->deciding) hud_draw_menu_keys(screen_w, screen_h, m->key_held, gb_count(m) > 1, 1);
  gb_note_draw(m, screen_w, screen_h);
  anm_fill(0, 0, 0, 1.0f - fade);
}

/* ---- the cars on these screens ---- */
static void gb_wear(const ghost *g, menu_car *c) {
  const cardb_color *col = gb_color(g);
  c->pack = col->pack, c->paint = col->paint;
  c->aero = g->aero, c->mirror = g->mirror, c->wing = g->wing, c->bonnet = g->bonnet, c->wheel = g->wheel, c->neon = g->neon, c->vinyl = g->vinyl;
  c->tuned = 1, c->tune_set = 1, c->tune_pw = g->power, c->tune_hd = g->handling;
}
/* a car as the lists place theirs: a 3/4 view at (x, y) of the screen */
static void gb_scene_car(menu_scene *s, const ghost *g, float x, float y, float z) {
  const float pos[3] = { 0, 0, 0 };
  mat4 mm = tg_rotation(pos, 10.0f, -30.0f, -4.0f);
  menu_car *c = &s->cars[s->n++];
  gb_wear(g, c);
  c->cp = 1, c->cp_x = x, c->cp_y = y;
  for (int e = 0; e < 3; ++e) mm.m[e] *= z, mm.m[4 + e] *= z, mm.m[8 + e] *= z;
  for (int e = 0; e < 16; ++e) c->model[e] = mm.m[e];
}
static int gb_scene3d(const menu_state *m, menu_scene *s) {
  const gb_strip *st = gb_strip_of(m);
  if (m->gb.wait) return 0;
  s->env = m->gb.step == GB_DECIDE ? 12 : 1; /* clSeqTgRivalDataDisp's, the rival selects' */
  s->fov_x = 73.0f * DEG;
  s->eye[0] = 0, s->eye[1] = 10.0f, s->eye[2] = 50.0f;
  s->at[0] = 0, s->at[1] = 3.0f, s->at[2] = 0;
  if (m->gb.step == GB_DECIDE) {
    const float pos[3] = { 12.0f, -1.9f, -6.0f }; /* (well right of the plate, clear of it as it turns) */
    mat4 mm = mat4_body(pos, m->spin * DEG, 2.2f * DEG, 0);
    gb_wear(&m->gb.who, &s->cars[0]);
    for (int e = 0; e < 16; ++e) s->cars[0].model[e] = mm.m[e];
    s->n = 1;
    return 1;
  }
  if (m->gb.step == GB_CHALLENGE) {
    if (m->card_t >= GB_MAIL_LEN || m->deciding) gb_scene_car(s, &m->gb.who, 487.0f, 270.0f, 11.0f);
    return s->n > 0;
  }
  if (!st || !st->car) return 0;
  int dot = anm_sprite(PIC_menu_f_font_dot01);
  float w = anm_sprite_width(dot);
  for (int pass = 0; pass < 2; ++pass)
    for (int k = 0; k < m->gb.n && s->n < MENU_MAX_CARS; ++k) {
      int f = gb_frame(m, k - m->sel);
      float r[4], a;
      if (f < 0 || (k == m->sel) != pass) continue;
      /* (the one on, at rest: its frames 64..129 loop, and the dot that places its car is not in all of them; it stays where frame 64 has it) */
      if ((!anm_sprite_rect_at(GB.dot, f, dot, 0, r, &a) || a < 0.05f) && !(k == m->sel && m->from < 0 && !m->deciding && anm_sprite_rect_at(GB.dot, 64, dot, 0, r, &a)))
        continue;
      gb_scene_car(s, &m->gb.list[k], 0.5f * (r[0] + r[2]), 0.5f * (r[1] + r[3]), 4.5f * (w > 0 ? fabsf(r[2] - r[0]) / w : 1.0f));
    }
  return s->n > 0;
}

/* ---- the race's title page (clSeqTgLoad): the photo, the course, the time of day, the start ---- */
static int draw_pre_ghost(const menu_state *m, float fade) {
  if (m->game != MENU_GAME_GHOST || !gb_ok()) return 0;
  const int *p = GB_RAMP_PIC[m->gb.who.ramp < GB_RAMPS ? m->gb.who.ramp : 0];
  anm_swap bg = { anm_sprite(T_PRE_BG), anm_sprite(p[3 + (m->zone != 0)]) };
  draw_photo_bg(&bg, fade);
  anm_swap sw[3] = { { anm_sprite(PIC_menu_p_pre_course_stemplate), anm_sprite(p[0]) },
                     { anm_sprite(PIC_menu_p_pre_day_template), anm_sprite(m->zone ? PIC_menu_p_pre_day_night : PIC_menu_p_pre_day_morning) },
                     { anm_sprite(PIC_menu_p_pre_ramp_template), anm_sprite(p[1]) } };
  anm_draw_ex(GB.pre, 0, fade, 0, 0, sw, 3);
  return 1;
}

/* ---- the two cars coming in (clRaceThread::TgMatchingInformationMove): the versus' scene (match_scene3d) with data/menu3d/demo/Target_anm.igb's
 * moves from its first frame, its floor grid with them; the plates from 80 on, VS from 120 (at the top, menu_p_pre_tg_rival_vs_2; for a re-match lower,
 * _vs, or at the bottom under a crown, _vs_3), the crown raced for from 160, Re-Match from 200 after a crown, else from 160; over at 250, 260 with a
 * crown, 50 later for a re-match. A re-match has the fire behind the cars (TgMatchingInformationYield: bg_fire_01 to _90, one a frame, round), whether
 * or not a crown is raced for; any other battle the white room. The crown's layout (menu_p_pre_tg_rival_crown) has The battle for No.1! in it ---- */
static int gb_match(const menu_state *m) { return m->game == MENU_GAME_GHOST && m->vs.state != MENU_VS_LOADING; }
static int gb_match_end(const menu_state *m) { return (m->gb.who.crown ? 260 : 250) + (m->gb.rematch ? 50 : 0); }
static void gb_match_open(menu_state *m) {
  menu_ghost_me(m, &m->gb.me);
  if (getenv("MT3DX_GHOST_MATCH")) { /* test: "<crown area or -1> <re-match 0/1>" */
    int area = -1, re = 0;
    sscanf(getenv("MT3DX_GHOST_MATCH"), "%d %d", &area, &re);
    m->gb.who.crown = area >= 0, m->gb.who.area = area >= 0 ? area : m->gb.who.area, m->gb.rematch = re;
  }
  go(m, MENU_VS_MATCH);
  m->vs.match_t = m->vs.match_played = 0;
  m->vs.match_n = 2, m->vs.match_me = 0;
  for (int i = 0; i < 2; ++i) {
    const ghost *g = i ? &m->gb.who : &m->gb.me;
    typeof(m->vs.match[0]) *q = &m->vs.match[i];
    memset(q, 0, sizeof *q);
    q->maker = g->maker, q->car = g->car, q->color = g->color, q->ccolor = g->ccolor, q->power = g->power, q->handling = g->handling, q->title = g->title;
    q->aero = g->aero, q->mirror = g->mirror, q->wing = g->wing, q->bonnet = g->bonnet, q->wheel = g->wheel, q->neon = g->neon, q->vinyl = g->vinyl;
    if (!i) q->cage = m->cage[m->maker][menu_slot(m)]; /* (the player's own roll cage colour; a ghost does not carry one) */
    memcpy(q->glyph, g->name, sizeof q->glyph);
  }
}
static void gb_match_step(menu_state *m) {
  int f = ++m->vs.match_t;
  /* clRaceThread::TgMatchingInformationMove: result_pass (SE 0x36) as the first plate comes in, cutin2 (0x22) the second (a re-match's
   * result_pass), the crown's line silent, rybal_intro (0x49) a re-match's line */
  if (f == 80) snd_menu(SND_RESULT_PASS);
  if (f == 120) snd_menu(m->gb.rematch ? SND_RESULT_PASS : SND_CUTIN2);
  if (m->gb.rematch && f == (m->gb.who.crown ? 200 : 160)) snd_effect("rybal_intro", 1.0f);
  match_engine(m, f + MATCH_CARS);
}
static void gb_match_draw(const menu_state *m, void (*draw3d)(void *), void *ctx) {
  int f = m->vs.match_t, end = gb_match_end(m);
  float fade = f < MATCH_FADE ? (float)(f + 1) / MATCH_FADE : f > end ? 1.0f - (float)(f - end) / MATCH_FADE : 1.0f;
  anm_fill(0, 0, 0, 1);
  if (ID.shogo_bg >= 0) anm_draw(ID.shogo_bg, 0, 1);
  if (m->gb.rematch && !m->gb.tutorial && PIC_bg_fire_90 - PIC_bg_fire_01 == 89) { /* (a re-match only, crown or not: clTgArg +8 is isTargetRevenge, cleared for the first
                                                                                  * tutorial; a first crown battle has the plain white room) */ /* (the 256-pixel pictures over the whole screen: 2.5 across, 1.875 down; a wide one's sides too) */
    const float e = anm_edge() / 1.6f, xf[6] = { -e, 0, (640 + 2 * e) / 256.0f, 0, 0, 1.875f };
    anm_draw_sprite_xf(anm_sprite(PIC_bg_fire_01 + (f + 1) % 90), xf, 1);
  }
  if (draw3d) draw3d(ctx);
  if (f >= 80 && GB.cars >= 0 && ID.plate >= 0) {
    int pf = match_overlay_frame(f - 80);
    for (int i = 0; i < 2; ++i) {
      const ghost *g = i ? &m->gb.who : &m->gb.me, *o = i ? &m->gb.me : &m->gb.who;
      int dot = anm_sprite(i ? PIC_menu_f_font_dot02 : PIC_menu_f_font_dot01), ph = is_r35(gb_car(g)) || is_r35(gb_car(o));
      float r[4], h = anm_sprite_height(dot);
      if (!anm_sprite_rect(GB.cars, pf, dot, r)) continue;
      gb_plate(ph && ID.plate_ph >= 0 ? ID.plate_ph : ID.plate, 0, g, o, r[0], r[1], h > 0 ? (r[3] - r[1]) / h : 1, anm_sprite_alpha(GB.cars, pf, dot), NULL, 0);
    }
  }
  const int vs = !m->gb.rematch ? GB.vs2 : m->gb.who.crown ? GB.vs3 : GB.vs;
  if (f >= 120 && vs >= 0) anm_draw(vs, match_overlay_frame(f - 120), 1);
  if (f >= 160 && m->gb.who.crown && GB.pre_crown >= 0) {
    int s = f - 160;
    anm_swap c = { anm_sprite(PIC_menu_p_crown_L_C1), anm_sprite(GB_CROWN_L[m->gb.who.area & 7]) };
    anm_draw_ex(GB.pre_crown, s < 39 ? 1 + s : 41 + (s - 39) % 238, 1, 0, 0, &c, 1);
  }
  const int rf = m->gb.who.crown ? 200 : 160;
  if (f >= rf && m->gb.rematch && GB.pre_revenge >= 0) anm_draw(GB.pre_revenge, match_overlay_frame(f - rf), 1);
  anm_fill(0, 0, 0, 1.0f - (fade < 0 ? 0 : fade));
}

/* ---- after the race: RE-MATCH SUCCESSFUL!!, the crown, the Maxi Coins (the parts' own screens between the first two: gb_due) ---- */
void menu_finish_ghost(menu_state *m, int won, float gap, float total) {
  gb_init();
  menu_finish_story(m, won, 0, gap, 0, total);
  m->finish_streak = 0;
  memset(&m->gb.reward, 0, sizeof m->gb.reward);
  m->gb.due = 0;
  m->gb.taken = 0;
  m->gb.finish = 1;
}
void menu_finish_ghost_reward(menu_state *m, const ghost_reward *w) {
  m->gb.reward = *w;
  m->st_show = GB.bar >= 0 && GB.moji >= 0 && !tg_no_bodyparts(m) && !tg_locked(m) && (w->points > 0 || m->dress_lv[m->maker][menu_slot(m)] < 63);
  m->st_prev = w->gauge0, m->st_gain = w->points;
  m->gb.due = (w->rematch_done && GB.rematch_title < 0 ? GB_DUE_REMATCH : 0) | GB_DUE_PARTS | /* (RE-MATCH SUCCESSFUL!! is the result's title) */ (w->crown ? GB_DUE_CROWN : 0) | (w->coins ? GB_DUE_COINS : 0);
}
static void gb_hold(int anim, int f, const anm_swap *sw, int n) {
  if (anim >= 0 && f >= 0) anm_draw_ex(anim, f < anm_frames(anim) ? f : anm_frames(anim) - 1, 1, 0, 0, sw, n);
}
/* ---- the Maxi Coins (seqTgMaxiCoinGet 0x88903b0, clSeqTgMaxiCoinGetThread): menu_g_mx_coin_bg, the coins held (drawHaveCoin: ten thousands, thousands,
 * hundreds, ones, 20 a row) behind the card's car, which turns as on the versus' star screen; the coins won drop in front of it (clMenuCoin: data/coin.wpk
 * falling from 25 over the ground, three bounces, its spin easing to face the screen over 45 frames, 30 more of sparks, then the flash it goes in). In the
 * flash its picture takes its place (menu_p_mx_coin_L_*), which at frame 220 flies to its slot among those held in 30 frames and bursts there
 * (menu_g_mx_coin_finish_*, 160). Every hundredth coin carries: the new big one comes with the ones left. A press goes to the end of it, or leaves. */
#define COIN_SPARKS 12
static const float COIN_XSTEP[4] = { 30, 68, 68, 102 }, COIN_YSTEP[4] = { 32, 60, 60, 104 }, COIN_X0[4] = { 21, 14, 14, 13 }, COIN_Y0[4] = { 72, 82, 82, 68 };
static const float COIN_SMALL[4] = { 0.23f, 0.5f, 0.42f, 0.52f }; /* the big picture's scale in its slot */
static const int COIN_PIC[4] = { PIC_menu_p_mx_coin_1, PIC_menu_p_mx_coin_100, PIC_menu_p_mx_coin_1000, PIC_menu_p_mx_coin_10000 };
static const int COIN_PIC_L[4] = { PIC_menu_p_mx_coin_L_1, PIC_menu_p_mx_coin_L_100, PIC_menu_p_mx_coin_L_1000, PIC_menu_p_mx_coin_L_10000 };
/* where n coins start (clMenuCoinManager::init; a battle gives 1, 2, 3 or 10) and how many frames after the one before */
static const float COIN_AT[4][MENU_COINS][2] = { { { 0, 30 } }, { { -4, 30 }, { 4, 30 } }, { { 0, 30 }, { -8, 30 }, { 8, 30 } },
  { { 0, 30 }, { -5, 29 }, { 5, 29 }, { -10, 28 }, { 10, 28 }, { 0, 28 }, { -3, 28 }, { 3, 28 }, { -7, 27 }, { 7, 27 } } };
static const unsigned char COIN_WAIT[4][MENU_COINS] = { { 0 }, { 0, 4 }, { 0, 4, 4 }, { 0, 2, 4, 4, 2, 3, 2, 3, 2, 3 } };
typedef struct {
  int wait, done, bounce, ease, left, frames, flip, flash, hidden; /* done: 0 falling, 1 at rest, 2 gone in its flash */
  float x, y, z, vy, rot, turn, floor, scale, sx, sy, sk, flash_rot, flash_turn;
  struct { int life; float x, y, vy, rot, turn; } spark[COIN_SPARKS];
} gb_coin;
static struct {
  int n, t, st, carry, before, total, held, hide[4], burst, n_big, kind[MENU_COINS];
  float spin, f;
  gb_coin c[MENU_COINS];
  float slot[MENU_COINS][2];
} GC;

static int gb_coins(const menu_state *m) { return m->gb.get == GB_DUE_COINS; }
/* clRaceResultConsole: a re-match won has RE-MATCH SUCCESSFUL!! over the race in YOU WIN!'s place (no screen of its own after) */
static int gb_revenge_title(const menu_state *m) { return m->gb.finish && m->gb.rematch && !m->gb.tutorial ? GB.rematch_title : -1; }
static int gb_crowning(const menu_state *m) { return m->gb.get == GB_DUE_CROWN && m->gb.reward.crown > 0; }
static float gb_coin_spin(void) { return GC.spin; }
static void gb_coin_scene(menu_scene *s) {
  s->coin = 1;
  for (int i = 0; i < GC.n; ++i) {
    const gb_coin *c = &GC.c[i];
    if (c->wait > 0 || c->hidden) continue;
    const float pos[3] = { c->x, c->y, c->z };
    mat4 mm = mat4_body(pos, c->rot * DEG, 0, 0);
    for (int e = 0; e < 12; ++e) mm.m[e] *= c->scale;
    memcpy(s->coin_model[s->n_coin++], mm.m, sizeof mm.m);
  }
}
static int coin_digit(int n, int kind) { return kind == 0 ? n % 100 : n / (kind == 1 ? 100 : kind == 2 ? 1000 : 10000) % 10; }
/* the middle of the coins held (GC.held of them), drawn (all but the last hide[kind] of each) or, into slot, only those */
static void coin_slots(float (*slot)[2]) {
  float y = 0;
  for (int kind = 3, k = 0; kind >= 0; --kind) {
    int n = coin_digit(GC.held, kind), sp = anm_sprite(COIN_PIC[kind]);
    float x = COIN_X0[kind], w = 0.5f * anm_sprite_width(sp);
    if (!n) continue;
    if (y == 0) y = COIN_Y0[kind];
    for (int i = 0; i < n; ++i, x += COIN_XSTEP[kind]) {
      if (i && i % 20 == 0) y += COIN_YSTEP[kind], x = COIN_X0[kind];
      const float cx = x + 0.5f * COIN_XSTEP[kind], cy = y + 0.5f * COIN_YSTEP[kind];
      if (i < n - GC.hide[kind]) {
        if (!slot) anm_draw_sprite(sp, cx - w, cy - w, 1);
      } else if (slot && k < MENU_COINS) slot[k][0] = cx, slot[k++][1] = cy;
    }
    y += COIN_YSTEP[kind];
  }
}
static void coin_open(menu_state *m) {
  memset(&GC, 0, sizeof GC);
  GC.n = m->gb.reward.coins < MENU_COINS ? m->gb.reward.coins : MENU_COINS;
  GC.total = m->gb.reward.coins_total < 69999 ? m->gb.reward.coins_total : 69999, /* (what the screen has room for) */ GC.before = GC.total > GC.n ? GC.total - GC.n : 0;
  if (GC.before % 100 + GC.n > 99) GC.carry = GC.total % 1000 >= 100 ? 1 : GC.total % 10000 >= 1000 ? 2 : 3;
  GC.held = GC.before;
  const int row = GC.n < 4 ? GC.n - 1 : 3;
  for (int i = 0; i < GC.n; ++i) {
    gb_coin *c = &GC.c[i];
    c->wait = COIN_WAIT[row][i] > 0 ? COIN_WAIT[row][i] : 1;
    c->x = COIN_AT[row][i][0], c->y = 25.0f, c->z = COIN_AT[row][i][1];
    c->vy = -0.05f, c->ease = 45, c->left = 30, c->flip = rand() & 1, c->turn = c->flip ? 30.0f : -30.0f;
    c->scale = 0.75f;
    if (GC.n == MENU_COINS) c->scale = i < 5 ? 0.75f : 0.45f, c->floor = i < 5 ? -0.5f : 2.0f;
  }
}
/* clMenuCoin::update */
static void coin_fall(gb_coin *c) {
  static const float KEEP[3] = { 0.85f, 0.85f, 0.75f }, TURN[2][3] = { { -30, 30, -10 }, { 30, -30, 10 } };
  if (c->wait > 0) {
    if (!--c->wait) snd_effect("coin", 1);
    return;
  }
  c->frames++;
  if (c->done == 0) {
    if (c->bounce <= 2) c->turn += (TURN[c->flip][c->bounce] - c->turn) * 0.2f, c->rot += c->turn;
    else if (c->ease >= 0) {
      c->rot = c->turn * (1.0f - sinf((float)(45 - c->ease) * 2.0f * DEG));
      if (--c->ease < 0) c->done = 1;
    }
    if (c->bounce <= 3) {
      c->vy -= 0.05f;
      if (c->vy < -0.98f) c->vy = -0.98f;
      c->y += c->vy;
    }
    if (c->y < 8.0f + c->floor) {
      c->y = (8.0f + c->floor) * 1.001f;
      if (c->bounce <= 2) c->vy *= -KEEP[c->bounce];
      else c->vy = 0;
      if (++c->bounce == 3) c->turn = c->rot;
      snd_effect("win", 1);
    }
  } else if (c->done == 1 && c->left >= 0 && --c->left < 0) {
    c->flash = 45, c->flash_turn = (float)(rand() % 201 - 100) * 0.0001f;
    snd_effect("coin_flash", 1);
  }
  /* its place on the screen: the scene's camera, (0, 11, 50) at (0, 4, 0), 73 degrees across */
  const float dy = c->y - 11.0f, dz = c->z - 50.0f, l = 50.48762f, depth = (-7.0f * dy - 50.0f * dz) / l;
  c->sk = 320.0f / tanf(36.5f * DEG) / depth;
  c->sx = 320.0f + c->x * c->sk, c->sy = 240.0f - (50.0f * dy - 7.0f * dz) / l * c->sk;
  if (c->left > 0 && !(c->frames & 3))
    for (int i = 0; i < COIN_SPARKS; ++i) {
      if (c->spark[i].life > 0) continue;
      const float a = (float)(rand() % 629) * 0.01f, b = (float)(rand() % 629) * 0.01f;
      c->spark[i].life = 50, c->spark[i].x = c->sx + 40.0f * cosf(a), c->spark[i].y = c->sy + 40.0f * sinf(b);
      c->spark[i].vy = -2.0f, c->spark[i].rot = 0, c->spark[i].turn = (float)(rand() % 201 - 100) * 0.001f;
      break;
    }
  for (int i = 0; i < COIN_SPARKS; ++i) {
    if (c->spark[i].life <= 0) continue;
    c->spark[i].life--, c->spark[i].vy *= 0.99f, c->spark[i].y += c->spark[i].vy, c->spark[i].rot += c->spark[i].turn;
  }
  if (c->flash > 0) {
    c->flash_rot += c->flash_turn;
    if (--c->flash == 22) c->hidden = 1;
    if (!c->flash) c->done = 2;
  }
}
/* clSeqTgMaxiCoinGetThread::run; 1: over */
static int coin_step(int press) {
  GC.spin -= 0.3f;
  for (int i = 0; i < GC.n; ++i) coin_fall(&GC.c[i]);
  if (GC.t < 0) return 0;
  if (press && GC.t > 10) {
    if (GC.st >= 5) return 1;
    GC.held = GC.total, GC.st = 5, GC.n_big = GC.n = 0; /* (the arcade waits for it all: here a press goes to the end) */
    memset(GC.hide, 0, sizeof GC.hide);
  }
  if (++GC.t > 600) return 1;
  switch (GC.st) {
  case 0:
    GC.st = GC.c[0].hidden;
    break;
  case 1:
    if (GC.t <= 130) break;
    GC.held = GC.total;
    GC.hide[0] = GC.carry ? GC.total % 100 : GC.n;
    if (GC.carry) GC.hide[GC.carry] = 1, snd_effect("win_bigstar", 1);
    GC.n_big = GC.hide[0] + (GC.carry > 0);
    if (GC.n_big > MENU_COINS) GC.n_big = MENU_COINS;
    GC.kind[0] = GC.carry;
    coin_slots(GC.slot);
    GC.st = 2;
    break;
  case 2:
    if (GC.t > 220) GC.st = 3, GC.f = 0;
    break;
  case 3:
    if ((GC.f += 1.0f / 30.0f) <= 1.0f) break;
    memset(GC.hide, 0, sizeof GC.hide);
    GC.st = 4, GC.burst = 0;
    break;
  case 4:
    if (++GC.burst >= 160) GC.st = 5;
    break;
  }
  return 0;
}
static void coin_pic(int pic, float cx, float cy, float k, float rot, float a, int add) {
  int sp = anm_sprite(pic);
  float w = 0.5f * anm_sprite_width(sp), h = 0.5f * anm_sprite_height(sp), c = k * cosf(rot), s = k * sinf(rot);
  const float xf[6] = { cx - c * w + s * h, cy - s * w - c * h, c, s, -s, c };
  if (a > 1.0f) a = 1.0f;
  if (add) anm_draw_sprite_add(sp, xf, a);
  else anm_draw_sprite_xf(sp, xf, a);
}
static void coin_draw(const menu_state *m, int t, void (*draw3d)(void *), void *ctx) {
  /* n of the big pictures: one row of five at most, the second row full under the first */
  const ghost *me = &m->gb.me;
  anm_swap hide[4] = { { anm_sprite(PIC_menu_f_24_1_font), -1 }, { anm_sprite(PIC_menu_f_20_font), -1 }, { anm_sprite(PIC_menu_f_20_font2), -1 }, { anm_sprite(PIC_menu_f_20_font3), -1 } };
  anm_swap logo = { anm_sprite(PIC_menu_p_carsel_logo_38RS), anm_sprite(chosen_car(m, m->car)->logo) };
  menu_scene *s = ctx;
  anm_draw(GB.mx_bg, t % anm_frames(GB.mx_bg), 1);
  for (int i = 0; i < GC.n_big && GC.st == 4; ++i) anm_draw_ex(GB.mx_finish[GC.kind[i]], GC.burst, 1, GC.slot[i][0], GC.slot[i][1], NULL, 0);
  coin_slots(NULL);
  if (draw3d) s->part = 1, draw3d(ctx);
  for (int i = 0; i < GC.n; ++i) { /* (clCoinBackFlash: two of them 16 across, 2 behind the coin, turning against each other) */
    const gb_coin *c = &GC.c[i];
    if (c->wait > 0 || c->hidden) continue;
    const float px = 16.0f * (c->scale < 0.5f ? 0.6f : 1.0f) / (1.0f / c->sk + 2.0f / (320.0f / tanf(36.5f * DEG))), w = anm_sprite_width(anm_sprite(PIC_coinflare02));
    const float a = (float)c->frames * 2.0f * DEG;
    if (w > 0) coin_pic(PIC_coinflare02, c->sx, c->sy, px / w, a, 1, 1), coin_pic(PIC_coinflare02, c->sx, c->sy, px / w, -a, 1, 1);
  }
  if (draw3d) s->part = 2, draw3d(ctx), s->part = 0;
  for (int i = GC.n_big - 1; i >= 0 && GC.st >= 2 && GC.st <= 3; --i) {
    const int n = GC.n_big, first = n > 5 ? n - 5 : 0, row = i < first;
    const float x0 = n > 5 ? 80.0f + 120.0f * (float)(row ? i : i - first)
                           : n == 4 ? 120.0f + 120.0f * (float)i : 320.0f + (n == 2 ? 180.0f : n == 3 ? 160.0f : 120.0f) * ((float)i - 0.5f * (float)(n - 1));
    const float y0 = n > 5 ? row ? 160.0f : 280.0f : 240.0f, f = GC.st == 3 ? GC.f : 0;
    coin_pic(COIN_PIC_L[GC.kind[i]], x0 + (GC.slot[i][0] - x0) * f, y0 + (GC.slot[i][1] - y0) * f + 80.0f * sinf(f * 180.0f * DEG),
             1.0f + (COIN_SMALL[GC.kind[i]] - 1.0f) * f, 0, 1, 0);
  }
  for (int i = 0; i < GC.n; ++i) {
    const gb_coin *c = &GC.c[i];
    for (int k = 0; k < COIN_SPARKS; ++k)
      if (c->spark[k].life > 0) coin_pic(PIC_kirakira01, c->spark[k].x, c->spark[k].y, 0.5f, c->spark[k].rot, 0.018f * (float)c->spark[k].life, 1);
    if (c->flash > 0) coin_pic(PIC_coinflare, c->sx, c->sy, 25.0f - 0.555556f * (float)c->flash, c->flash_rot, 1.5f * sinf(4.0f * DEG * (float)c->flash), 1);
  }
  gb_hold(GB.mx_car, 0, &logo, 1);
  gb_hold(GB.mx_title, 0, hide, 4);
  title_row(GB.mx_title, me->name, me->cls, me->title, gb_car(me), me->power, me->handling);
}

static int gb_due(menu_state *m);
void menu_ghost_coins_open(menu_state *m, int won, int total) {
  gb_init();
  menu_ghost_me(m, &m->gb.me);
  m->gb.reward.coins = won, m->gb.reward.coins_total = total;
  m->gb.due = GB_DUE_COINS;
  gb_due(m);
}

/* test (MT3DX_GHOST_CROWN=<area>): the crown's screen for that area, then the coins */
void menu_ghost_crown_test(menu_state *m, int area) {
  gb_init();
  menu_ghost_me(m, &m->gb.me);
  memset(&m->gb.reward, 0, sizeof m->gb.reward);
  m->gb.reward.crown = 1 + (area & 7), m->gb.reward.crowns = 1 << (area & 7), m->gb.reward.coins = 3, m->gb.reward.coins_total = 10;
  m->gb.due = GB_DUE_CROWN | GB_DUE_COINS;
  gb_due(m);
}
/* the next of them opened; 0 none left */
static int gb_due(menu_state *m) {
  for (int b = GB_DUE_REMATCH; b <= GB_DUE_COINS; b <<= 1) {
    if (!(m->gb.due & b)) continue;
    if (b == GB_DUE_PARTS) {
      if (tg_due(m)) return 1; /* (tg_leave comes back here) */
      m->gb.due &= ~b;
      continue;
    }
    m->gb.due &= ~b;
    if ((b == GB_DUE_REMATCH && GB.rematch_title < 0) || (b == GB_DUE_CROWN && (GB.cg_bg < 0 || GB.cg_a < 0)) || (b == GB_DUE_COINS && GB.mx_bg < 0)) continue;
    go(m, MENU_GHOST_GET);
    m->gb.get = b;
    m->gb.get_t = m->gb.get_out = 0;
    if (b == GB_DUE_COINS) coin_open(m);
    m->bars = 0;
    m->tap = m->key = m->key_held = m->back = m->leaving = 0;
    return 1;
  }
  return 0;
}
static int gb_get_len(const menu_state *m) {
  return m->gb.get == GB_DUE_REMATCH ? 200 : m->gb.get == GB_DUE_CROWN ? (m->gb.reward.crowns == 0xff ? 620 : 420) : 620;
}
static void gb_get_step(menu_state *m, const menu_in *in) {
  int t = ++m->gb.get_t;
  if (m->gb.get_out) {
    if (m->gb.get == GB_DUE_COINS) GC.spin -= 0.3f;
    if (++m->gb.get_out > FADE) back_from_race(m, 0);
    return;
  }
  if (m->gb.get == GB_DUE_COINS) {
    GC.t = t <= 10 ? -1 : GC.t < 0 ? 0 : GC.t; /* (its clock starts once it has faded in; the coins fall already) */
    if (coin_step(in->ok || in->any)) m->gb.get_out = 1;
    return;
  }
  /* clSeqTgCrownGetThread::run: finish1 (SE 0x24) with the title, parts_get (0x42) at 47, result_pass (0x36) as the crown goes to its place in
   * the arc, approach6 (0x33) for the eighth */
  if (m->gb.get == GB_DUE_REMATCH && t == 10) snd_menu(SND_FINISH2);
  if (m->gb.get == GB_DUE_CROWN) {
    if (t == 10) snd_menu(SND_FINISH);
    if (t == 57) snd_effect("parts_get", 1.0f);
    if (t == 170) snd_menu(SND_RESULT_PASS);
    if (t == 400 && m->gb.reward.crowns == 0xff) snd_effect("approach6", 1.0f);
  }
  if (t >= gb_get_len(m) || ((in->ok || in->any) && t > 90)) m->gb.get_out = 1;
}
static void gb_get_draw(const menu_state *m, void (*draw3d)(void *), void *ctx) {
  int t = m->gb.get_t, a = m->gb.reward.crown - 1, all = m->gb.reward.crowns == 0xff;
  float fade = m->gb.get_out ? 1.0f - (float)m->gb.get_out / FADE : t < 10 ? (float)(t + 1) / 10.0f : 1.0f;
  anm_fill(0, 0, 0, 1);
  if (m->gb.get == GB_DUE_REMATCH) {
    if (GB.ch_bg >= 0) anm_draw(GB.ch_bg, t % anm_frames(GB.ch_bg), 1);
    gb_hold(GB.rematch_title, t, NULL, 0);
  } else if (m->gb.get == GB_DUE_CROWN && a >= 0) {
    anm_swap big = { anm_sprite(PIC_menu_p_crown_L_C1), anm_sprite(GB_CROWN_L[a]) };
    gb_hold(GB.cg_bg, 0, NULL, 0);
    gb_hold(GB.cg_waku, 0, NULL, 0);
    for (int k = 0; k < GHOST_AREAS; ++k) { /* the arc of eight: those held, the new one set in its place */
      if (!(m->gb.reward.crowns >> k & 1) || (k == a && t < 170)) continue;
      gb_hold(GB.cg_b, 60 * gb_place(k) + (k == a && t < 229 ? t - 170 : 59), NULL, 0);
    }
    gb_hold(GB.cg_title, t, NULL, 0);
    if (t < 400 || !all) {
      gb_hold(GB.cg_a, t, &big, 1);
      if (draw3d) draw3d(ctx); /* (the card's car turning in front of the crown, as the arcade's) */
      anm_swap mes = { anm_sprite(PIC_menu_p_crown_mes_sk), anm_sprite(GB_CROWN_MES[a]) };
      gb_hold(GB.cg_one, t - 230, &mes, 1);
    } else {
      if (draw3d) draw3d(ctx);
      gb_hold(GB.cg_all, t - 400, NULL, 0);
    }
  } else if (m->gb.get == GB_DUE_COINS) coin_draw(m, t, draw3d, ctx);
  anm_fill(0, 0, 0, 1.0f - (fade < 0 ? 0 : fade));
}
