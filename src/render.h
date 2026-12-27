/* OpenGL ES 2.0 renderer for .wpk scenes (format: tools/pack.py). */
#ifndef RENDER_H
#define RENDER_H

#include <stddef.h>
#include <stdint.h>

#include "mathx.h"

typedef struct {
  uint16_t tex, flags;
  uint32_t count;
  uint32_t pool, ioff; /* its wpk_pool, and where its indices start in the pool's (bytes) */
  uint8_t cutout; /* drawn alpha-tested: its texture (or a paint for it) or vertex colours hold alpha */
  /* a lit scene's (WPK3) material: WPK_LIT_* program, env and specular map textures, env power */
  uint8_t prog;
  uint16_t env, spec;
  float power;
  /* a map's gloss program (pack.py's GLS1 section): its gloss texture and reflection cube
   * (0xFFFF none) */
  uint16_t gloss, cube;
  float lo[3], hi[3]; /* its vertices' box */
} wpk_batch;

/* the lit scenes' programs (the cars): the arcade's fixed-function lighting for the parts
 * without a program of their own, car.cg (paint: sphere-mapped environment, specular),
 * car_blend.cg (glass, lamps, wheels: a specular map mixes the environment in) */
enum { WPK_LIT_FF, WPK_LIT_CAR, WPK_LIT_CAR_BLEND, WPK_LIT_PROGS };

/* Batches one after another in the file share a vertex and an index buffer, up to 65536
 * vertices (their indices made the pool's as they go up): the course's 9440 batches had a
 * buffer pair each, and every first draw on the iPad cost more the more buffers GL held
 * (from 2 ms with the course alone to 16-26 ms once the car select's 47 models were in). */
typedef struct {
  uint32_t vbo, ibo;
  uint32_t vao;            /* its vertex array object in the app's GL context (made on first draw) */
  uint32_t vbytes, ibytes; /* its size */
  uint32_t vfill, ifill;   /* how much of it is up */
  uint8_t warm;            /* drawn with once (wpk_warm_stats) */
  uint32_t nbo, nbytes, nfill; /* the gloss batches' pools: their normals (s16 x 4 a vertex) */
} wpk_pool;

typedef struct {
  float lo[3], hi[3];
  uint32_t first, n;
  uint32_t group; /* WPK_GROUND, WPK_SHORT, WPK_LONG, or WPK_GROUPS + object index */
} wpk_chunk;

/* The arcade's three model lists, each drawn to its own distance */
enum { WPK_GROUND, WPK_SHORT, WPK_LONG, WPK_GROUPS };
/* a car's tyre and wheel at one corner (FL, FR, RL, RR, as car.h's CAR_FL..), placed where
 * they stand still; render_params.wheels turns them */
#define WPK_WHEEL 0x100u
/* a car's lamps (pack_cars.py): unlit, as the menus show the cars, and lit, as a race does
 * (clCarModelData::constructBody by the car's mode); render_params.lamps_on picks */
#define WPK_LAMP_OFF 0x110u
#define WPK_LAMP_ON 0x111u
/* its brake lamp model's RUN (off the brake) and STOP (on it); render_params.braking picks */
#define WPK_BRAKE_RUN 0x112u
#define WPK_BRAKE_STOP 0x113u
/* the rest of it (LIGHT, the headlights' glow), which no switch turns off: the race's only, as
 * RUN and STOP (clMenuCar::init loads no brake lamp model) */
#define WPK_BRAKE_LIGHT 0x114u
/* its STOP_HIGH and STOP_WING2, on the brake too for the wings (render_params.wing 0..4) whose
 * bits the group's low 5 bits set (nsBrakeParts::BrakelampHasHighMount, BrakelampHasWingBrake) */
#define WPK_BRAKE_HIGH 0x140u
#define WPK_BRAKE_WING2 0x160u
/* its dress-up parts, a group per switch child (clCarModelData's table 0x97773c0): MIRROR1..2,
 * WING1..4, BONNET1..4; render_params.mirror, wing and bonnet pick one of each */
#define WPK_MIRROR 0x120u
#define WPK_WING 0x122u
#define WPK_BONNET 0x126u
/* its tyres for a dress-up wheel (CustomTireLocation, TireStatus.scale[2]), by corner like
 * WPK_WHEEL: render_params.wheel_custom shows them instead of the WPK_WHEEL chunks */
#define WPK_CTIRE 0x12au
/* a tuned car's exhaust (MUFFLER1, MUFFLER2: render_params.muffler picks) and roll cage (shown with render_params.rollbar) */
#define WPK_MUFFLER 0x12eu
#define WPK_ROLLBAR 0x130u
/* the Celsior's: EMBLEM1..2 (render_params.emblem picks), GLASS1..3 (.glass), and the rear lamps' two sets, LAMPV + 2 * set + lit (.cleartail: set 2) */
#define WPK_EMBLEM 0x132u
#define WPK_GLASS 0x134u
#define WPK_LAMPV 0x137u
/* its black name plate (car.lua's NumberPlateIGB, the car's name on the bumpers): shown with render_params.plate, as constructBody does for
 * the cars of its mode 2 (the new card's car and colour selects, name entry, mission select, your target, time attack's official car) */
#define WPK_PLATE 0x180u
/* a car's tyre and wheel per corner with the wheel's detailed model (WPK_WHEEL_MID + corner: the menus') and its race model
 * (WPK_WHEEL_LOW + corner: render_params.race_wheels), as clCarModelData::constructTire picks by the construct param's mode; a
 * dress-up wheel's pack has its two models the same way (+ 0 left, + 1 right). A pack from before them has its tyres and wheels in
 * WPK_WHEEL alone (issue 145; tools/stage/pack_cars.py) */
#define WPK_WHEEL_MID 0x184u
/* the gem cars' menu body (cars/<pack>[_aeroA]_gull.wpk, gullanm_body.igb): its gull wing doors, left and right, packed shut; turned about their
 * pivots by render_params.doors (src/gulldb.h) */
#define WPK_DOOR 0x190u
#define WPK_WHEEL_LOW 0x188u
/* a car's shadow volume (pack.py --shadow): drawn by render_shadows alone */
#define WPK_SHADOW 0xffffu
/* a map's flare models (its lua's FlareModel: Tokyo's neon signs and their glows; pack.py --flare): drawn with the long range buildings, and again
 * alone by render_flare, which blurs them and adds the glow over the frame (the arcade's clFlare, its view 5) */
#define WPK_FLARE 0xfffeu

/* batch flags: the low bits are the blend mode (1 alpha, 2 additive), the rest a texture flipbook */
#define WPK_BLEND_MASK 3

/* wpk_draw's passes, in the order a frame draws them: the PowerVR GPU sorts the opaque
 * pixels of a tile itself (hidden surface removal) unless a shader can discard, so the
 * opaque batches draw with a program that cannot, the alpha-tested ones after them, and
 * the blended ones last (render_blend_pass on). */
enum { WPK_OPAQUE, WPK_CUTOUT, WPK_BLEND, WPK_PASSES };
/* a texture's format in a pack: 0 RGB565, 1 RGBA4444, 2 RGBA5551 (with mipmaps made on
 * load), or from WPK_ASTC ASTC LDR (Android's packs: WPK_ASTC + 2 * block (0 4x4, 1 6x6,
 * 2 8x8) + alpha, its mipmaps in the pack) */
#define WPK_RGBA8 16 /* fmt 16: 8 bits a channel, R G B A bytes (soft alphas: 4444's 16 levels banded the light glows; tools/stage/pack.py) */
#define WPK_ASTC 3

/* a car's paint k >= 1: texture `src` ("p<k>:<name>") stands in for texture `dst` ("<name>") */
typedef struct {
  uint16_t k, dst, src;
} wpk_paint_swap;

typedef struct {
  uint32_t n_tex, n_chunk, n_batch;
  uint32_t *textures; /* GL names the batches draw with */
  uint32_t *loaded;   /* GL names as loaded (textures differs while a paint is on) */
  wpk_chunk *chunks;
  wpk_batch *batches;
  wpk_pool *pools;
  uint32_t n_pools;
  wpk_paint_swap *paints;
  uint32_t n_paints;
  unsigned char *tex_alpha; /* by texture: it (or a paint that stands in for it) has alpha */
  unsigned char *tex_wet;   /* by texture: a road's (render_hq's wet road, render_params.wet) */
  int lit;       /* WPK3: normals and materials, drawn with the cars' lighting */
  uint32_t stride; /* vertex bytes: 24, 32 lit */
  int two_sided; /* draw back faces too (the cars: their models mix both windings) */
  int has_flare; /* chunks of the WPK_FLARE group (a map's flare models): render_flare has something to blur */
  int driver_tex; /* a car's: the texture of its DRIVER node alone (body04), -1 none */
  int solid;     /* opaque batches ignore the textures' alpha (the sky box's leave it empty) */
  unsigned char *warm; /* by chunk: drawn before (the driver finishes a texture's upload on first use) */
  int warm_chunk;       /* wpk_prewarm's chunk under way (-1 none) and its next batch */
  uint32_t warm_batch;
  unsigned char *tex_warm; /* by texture: drawn with (wpk_warm_paints, wpk_warm_stats) */
  /* the file, read a piece at a time while wpk_upload still has textures or buffers to hand
   * to GL (wpk_upload_paints opens it again for the paints left out) */
  char *path;
  int fd;
  void *tex_tbl;   /* the file's texture records (all of the scene's life) */
  void *batch_tbl; /* and batch records, till the upload is done */
  uint32_t rec_size;
  void *scratch;
  size_t scratch_size;
  uint32_t next_tex, next_batch;
  unsigned char *is_paint; /* by texture: a paint ("p<k>:<name>") */
  int skip_paints;         /* wpk_upload leaves the paints out, for wpk_upload_paints */
  /* a dress-up aero set's pack borrows the textures it stores empty (size 0) from the
   * stock pack of its car (wpk_share): by texture, the stock pack's index or 0xFFFF */
  const void *share;
  uint16_t *share_idx;
  /* the gloss section: its cubes (GL names, then the file's face records, 6 x 12 bytes a
   * cube, till uploaded) and by batch where its normals are in the file (0 none) */
  uint32_t n_cube, next_cube;
  uint32_t *cubes;
  unsigned char *cube_warm;
  void *cube_tbl;
  uint32_t *gloss_noff;
  /* the car's ambient occlusion (tools/stage/bake_ao.c, <pack>.ao beside it): the file's maps
   * till wpk_upload hands them to GL, then by texture the map that darkens it (0 none) */
  unsigned char *ao_file;
  size_t ao_size;
  uint32_t *ao_tex, n_ao;
} wpk_scene;

typedef struct {
  float fog_color[3];
  float fog_far, fog_near;
  /* the map's colour grade: the scene programs' base * colour times it before the fog (the
   * port's own, by city and time zone: app.c MAP_GRADE); 0 none (1, 1, 1) */
  float grade[3];
  /* render_hq's wet road (a map's asphalt and lines reflect the lights of the last frame):
   * how much, 0 dry */
  float wet;
  float range[WPK_GROUPS]; /* chunk cull distance per group */
  float time; /* seconds, drives the animated signs' texture flipbooks */
  float uv_shift[2]; /* added to every texture coordinate (the miniature course's running gradation) */
  const unsigned char *object_visible; /* by object index; objects are drawn to range[WPK_SHORT] */
  int n_objects;
  int flare_only; /* only the WPK_FLARE chunks (render_flare) */
  int lamps_on; /* the cars' WPK_LAMP_ON chunks instead of their WPK_LAMP_OFF ones: a race's cars */
  int plate;    /* the car's WPK_PLATE chunks (its name plate) */
  int no_gloss; /* the maps' gloss batches without their reflection (plain base * colour) */
  int braking;  /* the car's WPK_BRAKE_STOP chunks instead of its WPK_BRAKE_RUN ones */
  /* the car's dress-up parts, as clCarConstructParam keeps them: the aero mirror (0 stock,
   * 1), the wing (0 stock, 1..3 the ones won, 4 none) and the bonnet (0 stock, 1..3) */
  int mirror, wing, bonnet;
  int emblem, glass, cleartail; /* the gold emblem (EMBLEM2), the glass (0 clear, 1 smoked, 2 smoked with the Mach sticker) and the clear tail lamps */
  int muffler, rollbar; /* the tuned exhaust (MUFFLER2 in place of MUFFLER1) and the roll cage (ROLLBAR) */
  int cage; /* the roll cage's colour (issue 120): 0 the body's paint (the arcade's), 1..RENDER_CAGE_COLORS - 1 one of render.c's own, a solid colour in place of
             * the paint's texture on the cage's batches */
  /* the lit scenes' lights (data/car_light.lua, the menu's lua): two directional lights,
   * each the direction its light travels in world space and its diffuse colour; the scene
   * ambient; the material the fixed-function parts take (car_light.lua material); and the
   * camera's view matrix for the sphere maps */
  float light_dir[2][3], light_diffuse[2][3], ambient[3];
  float material_diffuse[3], material_ambient[3];
  /* the fixed-function parts' share of the menus' last light (along fill_dir): its ambient (all the lights' ambients times the
   * material's) added, and its diffuse (ff_fill times the material's), 0 outside the menus */
  float ff_ambient, ff_fill, fill_dir[3];
  /* how much of the screen (render_screen_env) the windows take of their environment (the paint's is `over`), and a menu car's draw
   * (1; 2 with the driver at the wheel, as the race's cars) */
  float over_glass;
  int menu;
  mat4 view;
  /* the car being drawn, per corner: its tyre's posture relative to the body (rotation, with
   * the hub's height as translation y; x and z are ignored) and the turn about the axle. The
   * WPK_WHEEL chunks turn about their centre by it. NULL: they stand as packed. */
  const float (*wheels)[16];
  const float *wheel_rot;
  /* the gull wing doors (WPK_DOOR, + 1): each one's matrix in the car's frame (column-major, rigid), NULL shut as packed */
  const float (*doors)[16];
  /* the wheels turned where they are packed (the menus' cars): the hub's height its own, not
   * the posture's */
  int wheels_hub;
  /* without wheels: the tyres and wheels stand that much lower than packed (the body over
   * them jacked up: menu.c's wheel worn) */
  float wheel_drop;
  /* the body lowered on its tyres by the suspension kit (clCarModelData::constructBody moves the body node by car_height.lua's height when the construct
   * param's +0x21f is on; src/partdb.h CAR_HEIGHT, model units, negative down): the tyres stay where they are */
  float body_y;
  /* the car wears a dress-up wheel (wpk_draw_wheels): its WPK_CTIRE tyres, not its own
   * WPK_WHEEL tyres and wheels; wheel_side, a wheel pack's WPK_WHEEL + side - 1 alone (0 all) */
  int wheel_custom, wheel_side;
  /* the race's wheel models (WPK_WHEEL_LOW), not the menus' (WPK_WHEEL_MID): the race's cars, clCarConstructParam mode 0 and 3 */
  int race_wheels;
  /* how much of the screen (render_screen_env) the cars' reflections take, 0 none: the
   * car it was drawn for alone */
  float over;
  int draws, triangles, new_chunks; /* stats of the last frame */
} render_params;

/* Textures loaded from now on at half their size (power-of-two ones 64 or more a side):
 * the iPhone 4's memory. */
void wpk_tex_half(int on);
/* Textures loaded from now on filtered to `degree` anisotropy, trilinear between their
 * mipmaps (1: neither, as the iPad has it). Call it after render_init, with a context. */
/* The cars' look, tuned in a text file (the save folder's look.txt, written with its defaults when it is not there; changes apply while the
 * game runs): per setting for the race (the screen as the environment) and the menus. */
typedef struct {
  float env_gain;     /* the paint's reflection: the environment's weight times this */
  float glass_alpha;  /* the windows keep this much of their texture's alpha */
  float glass_reflect; /* and reflect this much of their reflection map */
  float specular;     /* the sun's glint on the paint */
  float env_curve;    /* the environment's brightness raised to this */
} render_look_set;
typedef struct {
  render_look_set race, menu;
  float menu_car_ambient; /* added to the menus' (app.c menu_draw3d) */
} render_look;
void render_look_load(const char *path);
void render_look_poll(void); /* once a frame: reads the file again when it changed */
const render_look *render_look_get(void);

void render_aniso(float degree);
/* The maps' textures `bias` mip levels sharper (negative) or softer (0: as the arcade's own
 * sampling). Call it before render_init. */
void render_lod_bias(float bias);

int render_init(void);
int wpk_load(wpk_scene *s, const char *path);
/* wpk_load in steps: wpk_open reads the tables, then each wpk_upload call hands about
 * `budget` bytes of textures and buffers to GL and returns 1 once all are up. Draw a scene
 * only after that. */
int wpk_open(wpk_scene *s, const char *path);
int wpk_upload(wpk_scene *s, size_t budget);
void wpk_free(wpk_scene *s);
/* wpk_free a step at a time (the course's ten thousand buffers and textures), `budget` GL
 * objects a call; 1 once all are gone and the scene is freed. */
int wpk_free_step(wpk_scene *s, uint32_t budget);
/* Paint a car (tools/stage/pack_cars.py): 0 is the paint it was packed with; a paint not
 * in GL yet shows as 0. */
void wpk_paint(wpk_scene *s, int k);
/* (after wpk_load) the batches with this texture drawn alpha-blended, though their material
 * says opaque */
void wpk_blend_texture(wpk_scene *s, const char *name);
/* A car's other paints, apart (skip_paints set before its upload): only the car under the
 * car select's cursor and the race's need them. wpk_upload_paints hands about `budget`
 * bytes to GL a call and returns 1 once all are up; wpk_has_paint says whether paint k is;
 * wpk_free_paints drops them again; wpk_warm_paints first-draws up to `budget` of the new
 * ones (as wpk_warm), 0 once none is left cold. */
/* The index of s's texture `name` (the file's name without its extension), or -1. */
int wpk_find_texture(const wpk_scene *s, const char *name);
int wpk_texture_own(const wpk_scene *s, int i);
/* The cars' baked ambient occlusion (the OPTION screen's) on or off. */
void wpk_ao(int on);
/* A copy of s's texture i (RGB565, read again from s's file) with a sticker blended over it
 * (pack_vinyl.py, as the arcade's nsTextureReplace::TextureReplace): `over` ow x oh, premultiplied
 * RGBA, or (rgb set) alpha alone in colour rgb; a new GL texture with its mipmaps, or 0. */
uint32_t wpk_texture_over(wpk_scene *s, int i, const uint8_t *over, int ow, int oh, const uint8_t *rgb);
int wpk_upload_paints(wpk_scene *s, size_t budget);
int wpk_has_paint(const wpk_scene *s, int k);
void wpk_free_paints(wpk_scene *s);
/* s (just opened) borrows its empty textures from base, the same car's stock pack, by name;
 * wpk_share_sync, before each draw of s, takes base's textures as they are then (its paint) */
void wpk_share(wpk_scene *s, const wpk_scene *base);
void wpk_share_sync(wpk_scene *s);
int wpk_warm_paints(wpk_scene *s, int budget);

/* Draw one scene with a model matrix; eye is in the scene's local space.
 * pass: WPK_OPAQUE, WPK_CUTOUT or WPK_BLEND (the batches of that kind). */
void wpk_draw(const wpk_scene *s, const mat4 *view_proj, const mat4 *model, const float *eye_local,
              int pass, render_params *p);
/* A dress-up wheel's pack (pack_cars.py --wheels: WHEEL_L in WPK_WHEEL, WHEEL_R in + 1, at
 * the hub) on the four corners of a car drawn with `model` (eye_local in the car's frame):
 * hub[axle] = the left hub's x and z, the scale across and in diameter (src/carwheel.h);
 * the corner's posture and turn from p->wheels and p->wheel_rot as the car's own tyres. */
void wpk_draw_wheels(const wpk_scene *w, const mat4 *view_proj, const mat4 *model, const float *eye_local,
                     int pass, render_params *p, const float hub[2][4]);

/* First-draw up to `budget` batches of the chunks that are within their range plus `margin`
 * and were never drawn, into one pixel, a chunk at a time. iOS finishes a texture's or
 * buffer's upload when it is first drawn with, which took a frame's time (up to 30 ms) as a
 * chunk came into view; this moves that work ahead of the car in small steps. Returns how
 * many batches it drew: 0 once nothing in reach is left cold. */
int wpk_prewarm(wpk_scene *s, const mat4 *view_proj, const float *eye_local, float margin, int budget,
                const render_params *p);

/* wpk_prewarm for the loading (app.c), which may run on a thread of its own with a GL
 * context sharing the app's: every cold chunk, `budget` batches at most, with the program
 * render_warm_begin sets up instead of the scene's (it needs no matrix: what lands in the
 * one pixel does not matter). Draw into a framebuffer of one pixel. wpk_warm_near takes
 * the cold chunks nearest `eye` first, and with p only those in reach (as wpk_prewarm);
 * wpk_cold_near counts those still cold. */
void render_warm_begin(void);
int wpk_warm(wpk_scene *s, int budget);
/* The first draw with a texture of its own (the street lights' sprites), after render_warm_begin */
void render_warm_texture(uint32_t tex);
int wpk_warm_near(wpk_scene *s, const float *eye, float margin, int budget, const render_params *p);
int wpk_cold_near(const wpk_scene *s, const float *eye, float margin, const render_params *p);

/* What the first draws (wpk_prewarm, wpk_warm*) cost since the last call, by what was new
 * to GL in them (a buffer pool, a texture, or neither), as text for perf.log. */
void wpk_warm_stats(char *out, size_t n);

/* clRenderShadow (data/system/alpha_stencil.igb): the n cars' shadow volumes (their scenes'
 * WPK_SHADOW chunks, each with its model-view-projection) darken the ground inside them.
 * Draw it after the opaque and alpha-tested passes; it needs a stencil buffer. */
void render_shadows(const wpk_scene *const *s, const mat4 *mvp, int n, render_params *p);

/* clRadialBlur (data/shader/radial_blur.cg): at speed the arcade draws the frame into a
 * texture, then blurs bands along the left and right edges toward the screen's centre.
 * render_blur_begin (amount > 0, from the camera) points the drawing at a w x h texture
 * and returns 1; render_blur_end then puts it on the framebuffer that was bound, blurred.
 * Draw the HUD after it. */
int render_blur_begin(float amount, int w, int h);
void render_blur_end(void);
/* the fake bloom (the arcade's clFlare): the scene's flare models (WPK_FLARE) drawn alone over the frame's depth, blurred at 256 high and added
 * over the frame (between render_blur_begin and render_blur_end; nothing without them or MT3DX_NO_FLARE=1) */
void render_flare(const wpk_scene *s, const mat4 *view_proj, const float *eye_local, render_params *p);
/* The size the 3D is drawn at between render_blur_begin (that returned 1) and its end
 * (render_hq_level's share of the screen's), for its viewport. */
void render_blur_size(int *w, int *h);
/* A phone of today's (Android): the 3D from then on through a multisampled (samples) half-float
 * target with a bloom (its share bloom) and a highlights' roll-off, by render_blur_begin/end
 * every frame. 0 if the GPU has not what it takes (and nothing changes). */
int render_hq(int samples, float bloom); /* (samples 1: none, the rest of the chain as it is) */
void render_hq_scale(float scale);
/* With render_hq: screen-space ambient occlusion of strength k (0 none, 1 full), from the
 * depth of each frame whose view render_hq_view gave (the race's): near and far planes, the
 * tangents of the half angles across (x) and up (y). */
void render_ssao(float k);
void render_hq_view(float near, float far, float tan_x, float tan_y);
/* Before render_hq: no rendering into textures (EXT_multisampled_render_to_texture), the
 * multisampled buffers and blits as on a GPU without it, to compare. */
void render_hq_blits(void);
/* The frame rate first: render_hq's level 0 (all as asked) to 7, each giving up more (the
 * ambient occlusion; the 3D at 90%, then 84% of the screen's size; 2x multisampling; 75%;
 * no bloom; no reflections of the last frame); the level set. */
int render_hq_level(int level);
/* 1: the 3D's size and samples stay as asked whatever the level (a Mali, or DYNAMIC RESOLUTION off), and the levels 0 to 4 give up
 * passes alone: the occlusion, NEON GLOW, the bloom, the reflections; nothing is made again. Back to level 0; the level set. */
int render_hq_fixed(int on);
int render_hq_top(void);  /* the highest level, as render_hq_fixed has it */
int render_hq_glow(void); /* NEON GLOW at this level (1 without render_hq) */
int render_is_mali(void);
#define RENDER_CAGE_COLORS 10 /* the roll cage's colours: the body's, black, gray, white, red, orange, yellow, green, light teal, light purple (extrapack.py's names) */ /* a Mali GPU (VKGL_MALI=1: as one): 1 */
/* The settings' switches for render_hq (each 1 on, as render_hq starts): the bloom, the
 * ambient occlusion (render_ssao on as well), the paint's reflection of the last frame and
 * the wet road's (render_params.wet its strength). The samples are render_hq's own (a
 * restart). */
void render_hq_options(int bloom, int ao, int paint, int wet);
/* Sharpen the frame (FSR 1's RCAS, 0 off .. 1 most; not the arcade's): render_blur_begin
 * then takes the frame into its texture (RGBA8) whatever the blur, and render_blur_end
 * sharpens the middle as it puts it on. deep: keep that texture RGBA8 while sharp is 0 for a
 * while (the sharpening switched on but sitting out), not make it anew each way. */
void render_sharpen(float sharp, int deep);

/* Time the ways a texture or a buffer can go to GL (glGenerateMipmap, mip_down's levels,
 * none, PVRTC) and their first draw, into one line of text for perf.log (about 0.2 s). */
void render_selftest(char *out, size_t n);

/* The cars' environment map as the arcade has it (car.cg, car_blend.cg: EnvMapTexture is the screen itself, read at its upper part):
 * the frame drawn so far, copied into the environment's unit (with render_hq the last frame's texture is there). Call it after the
 * street and before the cars; 1 when there is one, and render_params.over (0..1) says how much of it the cars' paint and glass take. */
int render_screen_env(int w, int h);

/* The back mirror: render_backmirror_begin binds its w x h target (cleared to clear; -1
 * when there is none) for a scene drawn as any other, render_backmirror_end goes back to
 * the frame's; then render_backmirror_draw puts it at x, y, w, h under proj, flipped left
 * to right. */
int render_backmirror_begin(int w, int h, const float clear[3]);
void render_backmirror_end(void);
void render_backmirror_draw(const mat4 *proj, float x, float y, float w, float h);

void render_begin(const render_params *p);
void render_blend_pass(int on);

/* One vertex of render_sprites (the .wpk vertex layout) */
typedef struct {
  float pos[3], uv[2];
  uint8_t rgba[4];
} render_vertex;

/* Up to RENDER_MAX_SPRITES quads of 4 vertices each, already in view space (proj alone
 * takes them to the screen), added onto the scene with one texture: depth tested but not
 * written, no fog, both sides (the street lights' glows). Call between render_begin and
 * the end of the frame's drawing; p's fog is set back afterwards. */
#define RENDER_MAX_SPRITES 4096
void render_sprites(const mat4 *proj, const render_vertex *v, int n_quads, uint32_t tex, render_params *p);
/* a 1 x 1 white texture (for sprites drawn by their vertex colour alone: the tail lamp trails) */
uint32_t render_white_tex(void);
/* the same added by their own colour (glBlendFunc(GL_SRC_COLOR, GL_ONE): clCarSpotLight's) */
void render_sprites_by_colour(const mat4 *proj, const render_vertex *v, int n_quads, uint32_t tex, render_params *p);
/* the same blended over what is there by their alpha (the tyre marks) */
void render_sprites_over(const mat4 *proj, const render_vertex *v, int n_quads, uint32_t tex, render_params *p);
/* the same, fogged as the scene is (the world's own things drawn this way: the factory smoke) */
void render_sprites_over_fogged(const mat4 *proj, const render_vertex *v, int n_quads, uint32_t tex, render_params *p);
void render_sprites_ontop(const mat4 *proj, const render_vertex *v, int n_quads, uint32_t tex, render_params *p);

#endif
