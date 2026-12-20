/* The tail lamps' light trails (the arcade's CTailLampTrail, one per car's lamp source): each arcade frame a lamp faces the
 * camera, a short red bar at TAIL_L1 and at TAIL_R1 of the car's brake lamp model is kept in the camera's space, up to 20 of
 * them, fading from 0.8 by 0.1 a frame; the bars of a lamp are drawn joined as one ribbon, added onto the scene. Kept in the
 * camera's space, they stay where the lamp was on the screen: a car that moves across the view at speed draws a streak. */
#ifndef TRAIL_MODULE_H
#define TRAIL_MODULE_H

#include "render.h"

#define TRAIL_SLOTS 8 /* the player's (0) and the rivals' (1..) */

/* every trail gone (a race's start, a cutscene's restart) */
void trail_reset(void);
/* one arcade frame of car slot s: its body matrix, its car (pack, body 0..3 aero), the camera's view matrix (world -> camera,
 * GL column-major) of this frame, and whether it makes trail (the arcade's enableToGenerateTailLampTrail and the car shown) */
void trail_step(int s, const float body[16], int pack, int aero, const float view[16], int on);
/* the trails onto the scene (view space: proj alone). alpha: how far the picture is from the step before to the last one (smooth
 * motion; 1 the last), so the trails leave from the lamps where they are drawn; shake: the turn of the camera's frame (3 x 3,
 * row-major) the view is drawn with on top of trail_step's, NULL none */
void trail_draw(const mat4 *proj, float alpha, const float *shake, render_params *rp);

#endif
