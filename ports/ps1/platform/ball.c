/*
 *    ball.c: ball.h
 *
 *    license:BSD-3-Clause
 */
#include "ball.h"

/* A DualShock's reaches 109 to one side when it is new, and a worn one less (psx-spx, "Analog Joypad Range") */
enum { STICK_FULL = 100 };
enum { MOUSE_MOST = 100 };    /* counts a frame: far over any top speed, and the game's squares stay within 32 bits */

uint32_t ball_root(uint32_t of)
{
	uint32_t made = 0;

	for (uint32_t bit = 1u << 30; bit; bit >>= 2)
	{
		if (of >= made + bit)
		{
			of -= made + bit;
			made = (made >> 1) + bit;
		}
		else
			made >>= 1;
	}
	return made;
}

static int divided(int of, int by)
{
	return (of + (of < 0 ? -by / 2 : by / 2)) / by;
}

/* A tap is a slow step and a held cross runs: with one speed only, the slowest walk would be the fastest run. Turning keeps the
   speed; a diagonal is as fast as the rest. */
void ball_cross(struct ball *ball, int x, int y, int most, int roll[2])
{
	const int first = most < BALL_START ? most : BALL_START;
	int counts;

	if (!x && !y)
	{
		ball->held = 0;
		return;
	}
	counts = first + divided((most - first) * ball->held, BALL_RISE);
	if (ball->held < BALL_RISE)
		ball->held++;
	if (x && y)
		counts = divided(counts * 181, 256);
	roll[0] += x * counts;
	roll[1] += y * counts;
}

/* none within the dead zone, then the player's speed in proportion: the game takes the counts' square, so they go by the root. (In
   proportion themselves, a stick pushed half way was a quarter of the speed) */
void ball_stick(int x, int y, int most, int dead_percent, int roll[2])
{
	const int lean = (int)ball_root((uint32_t)(x * x + y * y)), dead = 127 * dead_percent / 100;
	const int full = dead < STICK_FULL ? STICK_FULL : dead + 1;

	if (lean > dead)
	{
		const uint32_t whole = (uint32_t)(most * most) << 16, part = (uint32_t)((lean < full ? lean : full) - dead);
		const int counts = (int)ball_root(whole / (uint32_t)(full - dead) * part);    /* in 1/256 */

		roll[0] += divided(x * counts, 256 * lean);
		roll[1] += divided(y * counts, 256 * lean);
	}
}

/* The PC's ball (ports/sdl/main.c, roll_ball) in whole numbers: it turns with the hand, and rolls on and slows down when the hand stops */
void ball_mouse(struct ball *ball, const struct ball_feel *feel, int x, int y, int roll[2])
{
	if (x || y || !feel->rolls_on)
	{
		const int32_t across = x * feel->counts, down = y * feel->counts;
		const int32_t longer = (across < 0 ? -across : across) > (down < 0 ? -down : down) ? across : down;
		const int32_t over = (longer < 0 ? -longer : longer) / (MOUSE_MOST * 256) + 1;    /* (whole: a flick's direction is kept) */

		ball->speed[0] = across / over;
		ball->speed[1] = down / over;
	}
	else
	{
		const int32_t across = ball->speed[0] / 16, down = ball->speed[1] / 16;
		const int32_t speed = (int32_t)ball_root((uint32_t)(across * across + down * down)) * 16;
		const int32_t slower = (speed >> 4) * feel->drag / 256 - feel->friction;
		const int32_t keep = slower > 0 ? (slower << 12) / speed : 0;

		ball->speed[0] = ball->speed[0] * keep / 4096;
		ball->speed[1] = ball->speed[1] * keep / 4096;
	}
	for (int axis = 0; axis < 2; axis++)
	{
		const int32_t all = ball->rest[axis] + ball->speed[axis];

		roll[axis] += all / 256;
		ball->rest[axis] = all % 256;
	}
}
