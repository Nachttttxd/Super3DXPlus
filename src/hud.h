/* On-screen virtual controls and gauges. Coordinates are in points on a
 * 1024x768 landscape screen, origin top-left. */
#ifndef HUD_H
#define HUD_H

#include "car.h"

enum { TOUCH_BEGAN, TOUCH_MOVED, TOUCH_ENDED };

typedef struct {
  void *left_touch, *right_touch; /* steering buttons */
  void *throttle_touch, *brake_touch;
  int shift_up, shift_down; /* pending presses, consumed by hud_input */
  int gear_set;             /* an H shifter's last position pressed (1..6), consumed by hud_input */
  int camera_pressed, trans_pressed;
  int pause_pressed; /* the pause button (only it: a tap in the middle paused by mistake) */
  float screen_w, screen_h;
  /* the gyro steering (the OPTION screen's): the iPad turned like a wheel steers, the steer
   * buttons go, the brake takes their place and the shift buttons the brake's. tilt: the
   * turn (radians, + to the right, app_tilt); full: the turn that is full lock */
  int gyro;
  float tilt, full;
  float key_alpha; /* the touch controls' opacity (0.1 .. 1) */
  /* the steering (the OPTION screen's): HUD_STEER_KEYS the two keys, _GYRO the
   * tilt (gyro set too), _WHEEL a wheel on screen turned with a finger (WHEEL_LOCK of its turn
   * full lock, back to straight when let go), _STICK a stick that comes up where the thumb
   * goes down in the left zone (the sideways reach full lock past a small dead zone).
   * steer_touch the finger on them, steer_v the steer it gives, the wheel's turn so far and
   * the finger's last angle, the stick's base and knob (layout px of the left keys) */
  int steer_mode;
  void *steer_touch;
  float steer_v, wheel_turn, wheel_last, stick_x0, stick_y0, stick_x, stick_y;
  /* the OPTION screen's slider pedals: a pedal's travel is the finger's height on its key
   * (the key's foot 0, its top and above 1); the pedals' last travels */
  int slide;
  int center_tach; /* the touch controls' CENTER TACH: the first person view's dials, across the bottom middle, in every view (issue 63) */
  float throttle_v, brake_v;
  /* held keys of a keyboard or pad (HUD_KB_*), the same as the touch keys, set by app_key */
  unsigned kb;
  /* the pad's axes through the bindings (bind.h BA_*): the steering -1..1, the gas and the brake 0..1; the raw axes for the readout */
  float ax_steer, ax_gas, ax_brake, ax_raw[56]; /* (bind.h AXIS_COUNT) */
  int fps_on; /* the fps counter in the arcade HUD (the touch HUD always has it) */
  int readout; /* the input readout: steering, gas and brake bars (and the raw axes) while driving */
  int phys;    /* the physics panel: slip, grip in use, g-g plot (hud.c draw_phys; F4) */
  /* the steering filter's tuning panel (F5): open, and its settings (0 direct, 1 filtered; smoothing 0..10), filt_dirty once a click changed them */
  int tune_open, filt_on, filt_smooth, filt_counter, filt_dirty; /* (the two in half steps, 0..20) */
} hud_state;

enum { HUD_KB_LEFT = 1, HUD_KB_RIGHT = 2, HUD_KB_ACCEL = 4, HUD_KB_BRAKE = 8 };

enum { HUD_STEER_KEYS, HUD_STEER_GYRO, HUD_STEER_WHEEL, HUD_STEER_STICK, HUD_STEER_MODES };
void hud_init(hud_state *h, float screen_w, float screen_h);
/* A screen wider than 4:3 (an iPhone's 3:2): edge layout px more on each side of the
 * 1024x768 layout (0 on the iPad); the consoles move out to the sides, the race's touch keys
 * too, key_k times their size. */
void hud_wide(float edge, float key_k);
/* The picture with black bars beside it (ASPECT RATIO on a phone, issue 111): the race's touch keys go out into the bars, edge layout px each side of the
 * 1024x768 layout (0: the picture's own sides). Before hud_wide. hud_keys_overlay draws the keys drawn this frame again over the whole screen (the
 * viewport), for a player that has put the picture on it and allows only the bars (the scissor); dim: their opacity, as under the pause. VAO 0 bound. */
void hud_key_edge(float edge);
void hud_keys_overlay(float dim);
/* The race's look: HUD_STYLE_TOUCH (the default) is the iPad's, smaller consoles around the on-screen touch keys; HUD_STYLE_ARCADE is the
 * cabinet's, each console at its own place at the arcade's size and no keys. Before hud_wide (app_wide); the touch style is kept for
 * the phones. */
enum { HUD_STYLE_TOUCH, HUD_STYLE_ARCADE };
void hud_set_style(int style);
int hud_style(void);
/* A phone's 16:9 (after hud_wide), clear of the touch keys: the meters and the plate under
 * them dy layout px up, the shift gate and the map over it left px up; the top keys either
 * side of the back mirror (hud_wide's row is for the iPhone, without it). */
void hud_lift(float dy, float left);
/* By part (an iPhone's bigger keys): the meters, the name plate and the challenger
 * pill up (layout px), the map with its name and seconds left up, and the shift gate up. */
void hud_lift_parts(float cluster, float plate, float pill, float map, float gate);
/* The driver's class on the plate under the meters: 0 N .. 46 SSS (GetClass's). */
#define HUD_CLASSES 47
void hud_set_class(int cls);
/* And the card's title (src/title.h's id, 0 for 湾岸の新人) and name (namedb.h characters, -1
 * past its end; NULL or none: GUEST), drawn in the menus' glyphs (menu.bin). */
void hud_set_card(int title, const short *name);
/* `id` identifies a finger (the UITouch pointer on iOS). */
void hud_touch(hud_state *h, void *id, int phase, float x, float y);
/* Fill the car input from the controls; edge-triggered buttons are consumed. */
void hud_input(hud_state *h, car_input *in);

int hud_gl_init(void);
/* Loads the arcade gauge sprites from data_dir/hud.bin (after hud_gl_init). */
int hud_load(const char *data_dir);
/* The car's own meters and gear pattern: its CARDB_PACKS index (src/meterdb.h), and the
 * night meters or the morning ones. Loads their sprites from meters.bin. */
void hud_set_car(int pack, int night);
/* The card's meter (clV386CardData::getMeter, the card check's cardcheck_7): 0 the car's own
 * (Normal), 1 For Racing, 2 SPECIAL; from the next hud_set_car. */
void hud_set_meter(int style);
void hud_set_game_dir(const char *dir); /* the program's folder (ending in a slash): its mods/ comes before the one beside the data */
void hud_set_refusing(int on); /* the "Refusing challengers" pill shown or not (DISPLAY's REFUSING CHALLENGERS) */
/* First-draws up to n of the HUD's sprites not drawn yet (the car's meters included), for
 * the race's title page; returns how many are left. */
int hud_warm(float screen_w, float screen_h, int n);
/* The car's tune on its plate: horsepower (car_tune_hp) and handling grade (car_tune_grade). */
void hud_set_tune(int hp, int grade);
/* An R35's plate shows its tune's steps in their place (clMeterConsole's cons_g_speed_ph); power -1: the horsepower and the grade. */
void hud_set_steps(int power, int handling);
/* The race's course (car_start's), for the time attack console: its name on the route map,
 * and the map starts afresh. */
void hud_set_course(int course);
/* The minimap of a city (CAR_TOKYO..): navi.bin Tokyo's, navi_<city>.bin the others' */
void hud_set_city(int city);
/* A checkpoint gave time: TIME EXTEND shows from the race's total `total` (car_race). */
void hud_time_extend(float total);
/* the speed camera's flash (a Time Attack's Orbis passed at its speed or over: stagefx_orvis_fired) */
void hud_orvis_flash(void);
/* The route signs over the car (car_race.sign 1..HUD_SIGNS): the red ones and the caution
 * blink, and their sound repeats while they show. */
#define HUD_SIGNS 14
int hud_sign_blinks(int sign);
/* The course's RECORD TIME and the player's own (YOUR RECORD), in s; 0 shows dashes. */
void hud_set_records(float record, float yours);
/* A story race: the time attack's records and course name are left out. */
void hud_set_story(int story);
/* A ghost battle (EGameMode 8): clStandardConsole's TOTAL TIME (cons_g_totaltime_tg) and the "Refusing challengers" pill, as the arcade's */
void hud_set_tg(int on);
/* the car's turbo kit (a power tune of 1 or more): the boost dial of a car with no turbo from the factory (issue 129) */
void hud_set_turbo(int on);
/* A story race's rivals by their place (RIVALDB's slot): ECharacter and whether they get a box
 * (src/storyinfo.h's STORYINFO_SHOWN), n of them; sel the story select (the marks over the
 * cars: nsMenuCheck::checkSrotyIrregularRival) */
void hud_set_story_rivals(const int *chara, const unsigned char *shown, int n, int sel);
/* A 10-in-a-row race at the level (0..9, 10 the 32-man extend), -1 for none: clTenConsole's
 * LV, rival count and split times stand in for the time attack's column. */
void hud_set_ten(int level);
/* A versus race (clJoinConsole): the link's other machines' boxes (clRivalInfoConsole1), n of
 * them (0: not a versus), in PCB order as car_set_versus has them: the name's characters
 * (namedb.h's, -1 past the end), the title (src/title.h, 0 the first), the car's name plate
 * (cardb.h's plate), its horsepower and handling grade (car_tune_hp, car_tune_grade), its tune,
 * and whether the box shows the tune's steps (an R35 in the race: changeToStepDisp). With them
 * the place, the cars in the race and the distance left stand in for the time attack's column
 * (car_race vs_rank, vs_gap, remain). seat: the machine's PCB id (0..3), its mark's colour. */
typedef struct {
  short name[5];
  int title, plate, hp, grade, power, handling, steps, seat;
  int crown; /* a ghost battle's rival holds this area's crown: 1 + the area (src/ghost.h), over its mark */
} hud_vs_box;
void hud_set_vs(const hud_vs_box *box, int n);
/* FREE DRIVE (a versus of this machine alone): the route choice shown without the boxes */
void hud_set_free_drive(int on);
/* the rivals' ping under their advantage (NETWORK OPTIONS' PING ON THE HUD): on by default */
void hud_set_ping(int on);
/* The 10-in-a-row rivals' lines (Cut::clCutIn): `frames` arcade frames of them, from the
 * race's cut-in info (car_race cut_*); hud_draw draws them. */
void hud_ten_cutin(const car_race *r, int frames);
/* the route console's destination row for a junction's two areas (hud.c JCT_DEST): the boards' types, left [2] (0 turn, 1 up) and right [4] (2 turn, 3 up) */
const short *hud_jct_dest(int from, int to);
/* A story realtime movie's show (src/storydemo.h's table, -1 none): started with the movie
 * (its pictures put up in GL), one arcade frame of it (1 while it holds the movie still), drawn
 * over the movie, ended with it */
void hud_demo_start(int table);
int hud_demo_step(void);
void hud_demo_draw(const hud_state *h);
void hud_demo_end(void);
int hud_demo_held_last(void);
/* The story's in-race lines (Cut::clCutIn: car_cutin_start's file, NULL none; its speak and end
 * calls; one step a race frame) */
void hud_story_cut_file(const char *name);
/* GAMEPLAY > STORY DIALOGUE (menu.h MENU_STORY_LINES_*): which of the story's lines are shown, the movies' and the races' */
void hud_story_lines(int mode);
void hud_story_cut_speak(int pos, int row, int anim, int flash_anim, int flash, int x);
void hud_story_cut_end(int pos);
void hud_story_cut_step(void);
/* clGraphicFrame's negaposi (+0x174, neg.cg) as a 10-in-a-row rival is beaten: the 3D scene
 * drawn so far, colours inverted. */
void hud_negate(const hud_state *h);
/* a story race's goal, the 1.5 s before the result: the screen negated and the rival's line (the win's or the loss's) with its face drawn over the road, as the arcade has it */
void hud_story_goal(const hud_state *h);
/* a story line is up or going (the cut-in has a face or text on the screen) */
int hud_story_cut_busy(void);
/* clGraphics' clFader (draw 0x852b118) in white over the whole screen, alpha 0..1 */
void hud_white(const hud_state *h, float alpha);
/* the same in grey (0 black, 1 white) */
void hud_fade(const hud_state *h, float grey, float alpha);
/* The race camera's view and projection (column-major), for the rival's mark over its car */
void hud_rival_view(const float view[16], const float proj[16]);
void hud_draw(const hud_state *h, const car_state *car, const car_input *in, float fps);

/* The player's own touch key layout (the OPTION screen's KEY LAYOUT, menu.c MENU_LAYOUT): the
 * race's keys in three groups, the top row (pause, reset, view, AT/MT), the left side (steer, or
 * the gyro's brake) and the right side (pedals, shift), each scaled about its screen corner by k
 * (HUD_KEY_K_MIN..HUD_KEY_K_MAX, 1 the default) and moved by (dx, dy) layout px */
/* (the right side's shift up and down keys are groups of their own, scaled and moved apart from the pedals, and from each other: they hang from the right corner too) */
enum { HUD_KEYS_TOP, HUD_KEYS_LEFT, HUD_KEYS_RIGHT, HUD_KEYS_SHIFT_UP, HUD_KEYS_SHIFT_DOWN, HUD_KEY_GROUPS };
#define HUD_KEY_K_MIN 0.6f
#define HUD_KEY_K_MAX 1.6f
void hud_layout_set(int group, float k, float dx, float dy);
/* the group whose keys are at (x, y) (with the gyro's keys or the steer buttons'), -1 none */
int hud_layout_hit(int gyro, float x, float y);
/* (dx, dy) brought back so the group, k times its size, stays on the screen */
void hud_layout_clamp(int group, int gyro, float k, float *dx, float *dy);
/* the editor's view: the race's keys as hud_layout_set has them, group sel (-1 none) outlined */
void hud_draw_layout(float screen_w, float screen_h, int gyro, int sel);

/* The race's own consoles the player can move and size on the touch screen (the KEY LAYOUT, with the keys): the dials (speedometer and tachometer), the plate under them (the speed in
 * digits, the car's name), the gear shifter, the rank and the distance left (the times beside them), the time left, the course map, and the rivals' boxes of a versus. Each is scaled
 * about its own middle by k (HUD_EL_K_MIN..HUD_EL_K_MAX) and moved by (dx, dy) layout px; a console left at 1, 0, 0 is exactly the default. The arcade style has none of this. */
enum { HUD_EL_DIALS, HUD_EL_PLATE, HUD_EL_GEAR, HUD_EL_RANK, HUD_EL_TIME, HUD_EL_MAP, HUD_EL_RIVAL, HUD_ELEMENTS };
#define HUD_EL_K_MIN 0.5f
#define HUD_EL_K_MAX 2.0f
void hud_el_set(int el, float k, float dx, float dy);
const char *hud_el_name(int el);
/* the console at (x, y) in layout px (the last one drawn first), -1 none */
int hud_el_hit(float x, float y);
/* (dx, dy) brought back so the console, k times its size, stays on the screen */
void hud_el_clamp(int el, float k, float *dx, float *dy);

/* The menus' left/right keys and back button, in the same style: which one is at (x, y)
 * (-1, +1, HUD_MENU_BACK, or 0), and drawing them (held = the one being pressed, or 0;
 * keys and back say which are on the screen). */
#define HUD_MENU_BACK 2
#define HUD_MENU_OPTION 3 /* the OPTION button (the brand select's, left of back) */
#define HUD_MENU_HIDDEN 4 /* the maker select's hidden cars key, in the bottom bar's middle */
int hud_menu_key(float x, float y);
void hud_draw_menu_keys(float screen_w, float screen_h, int held, int keys, int back);
/* the OPTION button, a gear, in the same style (held: being pressed) */
void hud_draw_menu_option(float screen_w, float screen_h, int held);
/* the car setting's wheel key, in the OPTION button's place (HUD_MENU_OPTION): the
 * dress-up menu */
void hud_draw_menu_dress(float screen_w, float screen_h, int held);
/* the hidden cars key (HUD_MENU_HIDDEN): the button; its caption is the menus' sprite */
void hud_draw_menu_hidden(float screen_w, float screen_h, int held);
/* the save's car view's delete key there, a bin (armed: red, the next press deletes) */
void hud_draw_menu_erase(float screen_w, float screen_h, int held, int armed);

/* The online versus's screen (a port screen, no arcade sprites): panels, buttons and text in
 * a 5x7 font (capitals, digits and . : - / < > ( ) ! ? + #), in the menus' points (1024 x 768,
 * x past EDGE). */
void hud_ui_begin(float screen_w, float screen_h);
void hud_ui_rect(float x, float y, float w, float h, float r, float g, float b, float a);
void hud_ui_tri(float x0, float y0, float x1, float y1, float x2, float y2, float r, float g, float b, float a); /* a solid triangle (its corners) */
void hud_ui_button(float x, float y, float w, float h, int held);
/* a rounded outline (corner radius, line width) */
void hud_ui_srrect(float x, float y, float w, float h, float radius, float width, float r, float g, float b, float a);
/* a filled rounded rectangle (corner radius r) */
void hud_ui_rrect(float x, float y, float w, float h, float radius, float r, float g, float b, float a);
/* text with its top left at (x, y), each font pixel px points; returns the x after it */
float hud_ui_text(const char *s, float x, float y, float px, float r, float g, float b, float a);
float hud_ui_text_width(const char *s, float px);
void hud_ui_end(void);

#endif
