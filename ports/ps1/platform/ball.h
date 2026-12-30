/*
 *    ball.h: a trackball from what a PlayStation has: a cross, a stick or a mouse
 *
 *    license:BSD-3-Clause
 *    Counts a frame, x to the right and y down. Speed in the game is the square of the counts: the ground's top speed is reached at
 *    about 29, a jump's at about 36, a climb's at about 28 (docs/ps1/CONTROLS.md).
 */
#ifndef PS1_BALL_H
#define PS1_BALL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { BALL_START = 24, BALL_RISE = 4 };    /* the cross: the first frame's counts, and the frames to the top speed. (12 and 12 felt late in the hand) */

struct ball
{
	int held;              /* frames the cross has been held */
	int32_t speed[2];      /* the mouse's ball, 1/256 of a count a frame */
	int32_t rest[2];       /* what is not a whole count yet */
};

struct ball_feel          /* the mouse's, from OPTIONS */
{
	int32_t counts;        /* for a count of the mouse, in 1/256 */
	int32_t drag;          /* what is kept each frame, in 1/4096 */
	int32_t friction;      /* what is lost each frame, in 1/256 of a count */
	bool rolls_on;
};

uint32_t ball_root(uint32_t of);
void ball_cross(struct ball *ball, int x, int y, int most, int roll[2]);              /* x and y: -1, 0 or 1 */
void ball_stick(int x, int y, int most, int dead_percent, int roll[2]);               /* x and y: -128 to 127 */
void ball_mouse(struct ball *ball, const struct ball_feel *feel, int x, int y, int roll[2]);

#ifdef __cplusplus
}
#endif
#endif
