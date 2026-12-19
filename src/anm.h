/* Player for the arcade's 2D sprite animations (.anm), packed by tools/menupack.py
 * into data/menu.bin. Frames are laid out on the arcade's 640x480 screen and drawn
 * scaled to the 1024x768 display (the same 4:3, x1.6). */
#ifndef ANM_H
#define ANM_H

/* A screen wider than 4:3 (an iPhone's 3:2): the 1024x768 layout in its middle, edge more
 * on each side (0 on the iPad); anm_fill covers all of it. */
void anm_view(float edge);
/* Every draw after this goes through p -> s * p + (tx, ty) in the 1024x768 layout px (anm_xf(1, 0, 0) is as it was): the HUD's movable consoles (hud.c) */
void anm_xf(float s, float tx, float ty);
float anm_edge(void); /* that edge, in layout (1024-wide) px */
/* 1 if this frame drew a menu bar or a full-width fill out to such a screen's sides (anm.c
 * lays those out 16:9 itself): app.c then leaves the sides as they are */
int anm_wide_drawn(void);
/* Opens data_dir/menu.bin (needs a GL context); sprites are uploaded as they are drawn. */
int anm_load(const char *data_dir);
/* Once a frame: drops the textures of sprites not drawn for three seconds. */
void anm_trim(void);
/* Upload every sprite of an animation now (or keep them from anm_trim): one drawn mid-race
 * would read and upload its sprites in that frame. */
void anm_preload(int anim);
/* Get one packed sprite ready: with upload set, read and upload it and draw it once over a
 * pixel at no opacity (the driver finishes an upload on the texture's first draw); returns 1
 * if that was done now. One up already is kept from anm_trim. */
int anm_warm_sprite(int sprite, int upload);
/* The packed sprites an animation's frames use (each once, at most max); returns how many. */
int anm_sprites(int anim, int *out, int max);
/* The arcade's id of a packed sprite (-1 if none). */
int anm_sprite_id(int sprite);
/* Index of a packed animation by name (as in menupack.py ANIMS), or -1. */
int anm_find(const char *name);
int anm_frames(int anim);
/* Packed index of the arcade's sprite id (or a pre-rendered text, menupack.py TEXT_BASE + k), or -1. */
int anm_sprite(int arcade_id);
/* Draw one frame; alpha fades the whole layer (1 = as authored). */
void anm_draw(int anim, int frame, float alpha);
/* clSpriteAnime::setImageReplace: draw packed sprite `to` (-1 = nothing) wherever the frame
 * has `from`, sized as `to`. The frame is moved by (dx, dy) on the 640x480 screen. */
typedef struct { int from, to; } anm_swap;
void anm_draw_ex(int anim, int frame, float alpha, float dx, float dy, const anm_swap *swap, int nswap);
/* draw only records from..to-1 of each frame from now on ((0, -1): all again) */
void anm_window(int from, int to);
/* the places in a frame of the records showing `sprite` (up to max), and how many records the frame has */
int anm_frame_marks(int anim, int frame, int sprite, int *at, int max);
int anm_frame_records(int anim, int frame);
/* The same, scaled: each point p of the frame goes to (dx, dy) + zoom * p. */
void anm_draw_xf(int anim, int frame, float alpha, float dx, float dy, float zoom, const anm_swap *swap, int nswap);
/* And scaled by sx across, sy down (clSpriteAnime's setScale and setPos). */
void anm_draw_xy(int anim, int frame, float alpha, float dx, float dy, float sx, float sy, const anm_swap *swap,
                 int nswap);
/* One packed sprite, top-left at (x, y) on the 640x480 screen, at its own size. */
void anm_draw_sprite(int sprite, float x, float y, float alpha);
/* A whole packed sprite through a record's transform: a point p of it goes to (x + a px + c py, y + b px + d py) on the 640x480 screen (xf = x, y, a, b, c, d). */
void anm_draw_sprite_xf(int sprite, const float xf[6], float alpha);
void anm_draw_sprite_add(int sprite, const float xf[6], float alpha); /* the same, added to what is behind it */
/* The part src (x0, y0, x1, y1 in the sprite's pixels) of a packed sprite, stretched over dst
 * (x0, y0, x1, y1 on the 640x480 screen). */
void anm_draw_part(int sprite, const float src[4], const float dst[4], float alpha);
/* The same in a colour: c * mul + add (an anim record's, anm_sprite_xf) */
void anm_draw_part_col(int sprite, const float src[4], const float dst[4], const float mul[4], const float add[4]);
/* Where a frame draws packed sprite `sprite`: r = x0, y0, x1, y1 on the 640x480 screen.
 * Returns 0 if the frame has no such sprite. */
int anm_sprite_rect(int anim, int frame, int sprite, float r[4]);
/* the same for the frame's k-th record of that sprite (0 the first; a template may be drawn
 * more than once), with its opacity in *alpha; 0 if there are not k + 1 of them */
int anm_sprite_rect_at(int anim, int frame, int sprite, int k, float r[4], float *alpha);
/* Its opacity there (0 if the frame has no such sprite): a clSpriteFont hung on a template
 * (setImageReplace with a clSpriteAnimeReplace) shows with it. */
float anm_sprite_alpha(int anim, int frame, int sprite);
/* Its record there: xf = x, y, a, b, c, d (a point p of the sprite goes to (x + a px + c py,
 * y + b px + d py)) and its colour, c * mul + add; 0 if the frame has no such sprite. A font hung
 * on a template is drawn with these. */
int anm_sprite_xf(int anim, int frame, int sprite, float xf[6], float mul[4], float add[4]);
/* Width of a packed sprite in 640x480 pixels (0 if there is none). */
float anm_sprite_width(int sprite);
float anm_sprite_height(int sprite);
/* A packed sprite's picture as a GL texture (0 if there is none), for what is drawn in the world */
unsigned anm_sprite_texture(int sprite);
/* Every frame drawn from now on in a colour of its own: each record's c * mul + add, then times `mul` and plus `add` (grey, all three
 * channels alike); anm_tint(1, 0) sets it back. (The pause menu's grey EXIT disc, made from the arcade's blue one.) */
void anm_tint(float mul, float add);
/* Cover the screen with one colour (a = opacity); the white flash when the game starts. */
void anm_fill(float r, float g, float b, float a);

#endif
