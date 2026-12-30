/*
 *    ball_test.c: checks ports/ps1/platform/ball.c on the host (make test-pads)
 *
 *    license:BSD-3-Clause
 */
#include "../platform/ball.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failed;
#define CHECK(what) do { if (!(what)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #what); failed++; } } while (0)

static void cross(void)
{
	struct ball ball = { 0 };
	int before = 0;

	for (int frame = 0; frame < 40; frame++)
	{
		int roll[2] = { 0, 0 };

		ball_cross(&ball, 1, 0, 36, roll);
		CHECK(roll[0] >= before && roll[1] == 0);
		if (frame == 0)
			CHECK(roll[0] == BALL_START);
		if (frame >= BALL_RISE)
			CHECK(roll[0] == 36);
		before = roll[0];
	}
	{
		int turned[2] = { 0, 0 }, slanted[2] = { 0, 0 }, none[2] = { 0, 0 }, again[2] = { 0, 0 };

		ball_cross(&ball, 0, -1, 36, turned);
		CHECK(turned[0] == 0 && turned[1] == -36);
		ball_cross(&ball, -1, 1, 36, slanted);
		CHECK(slanted[0] == -slanted[1] && abs((int)lround(hypot(slanted[0], slanted[1])) - 36) <= 1);
		ball_cross(&ball, 0, 0, 36, none);
		CHECK(!none[0] && !none[1]);
		ball_cross(&ball, -1, 0, 36, again);
		CHECK(again[0] == -BALL_START);
	}
	for (int most = 0; most < BALL_START; most++)    /* (OPTIONS goes down to 0) */
	{
		struct ball fresh = { 0 };
		int roll[2] = { 0, 0 };

		ball_cross(&fresh, 1, 0, most, roll);
		CHECK(roll[0] == most);
	}
}

static void stick(void)
{
	/* where the sticks of psx-spx's DualShocks rest, at their worst: the SCPH-1200's and the SCPH-110's */
	static const int rests[][2] = { { 0x6C - 128, 0x75 - 128 }, { 0x8A - 128, 0x79 - 128 }, { 0x9F - 128, 0x96 - 128 }, { 0x9F - 128, 0x70 - 128 } };

	for (int i = 0; i < 4; i++)
	{
		int roll[2] = { 0, 0 };

		ball_stick(rests[i][0], rests[i][1], 36, 30, roll);
		CHECK(!roll[0] && !roll[1]);
	}
	for (int most = 0; most <= 99; most += 9)
		for (int dead = 0; dead <= 99; dead += 9)
			for (int x = -128; x <= 127; x++)
				for (int y = -128; y <= 127; y++)
				{
					const double lean = floor(hypot(x, y)), none = 127 * dead / 100, full = none < 100 ? 100 : none + 1;
					const double counts = lean > none ? sqrt((fmin(lean, full) - none) / (full - none)) * most : 0;
					int roll[2] = { 0, 0 };

					ball_stick(x, y, most, dead, roll);
					if (most == 36 && dead == 27 && lean >= 109)    /* (an SCPH-1200 to its right) */
						CHECK(lround(hypot(roll[0], roll[1])) >= 35);
					if (lean <= none)
						CHECK(!roll[0] && !roll[1]);
					else
						CHECK(fabs(roll[0] - x / lean * counts) <= 0.51 && fabs(roll[1] - y / lean * counts) <= 0.51);
					if (failed > 5)
						return;
				}
}

/* against the PC's ball in floating point */
static void mouse(void)
{
	const double counts = 1.4, drag = 0.98, friction = 0.3;
	const struct ball_feel feel = { (int32_t)lround(counts * 256), (int32_t)lround(drag * 4096), (int32_t)lround(friction * 256), true };

	for (int hand = 1; hand <= 71; hand += 7)
	{
		struct ball ball = { 0 };
		double x = 0, y = 0, far_x = 0, far_y = 0;
		int went[2] = { 0, 0 }, still = 0;

		for (int frame = 0; frame < 400; frame++)
		{
			const int dx = frame < 10 ? hand : 0, dy = frame < 10 ? -hand / 2 : 0;
			int roll[2] = { 0, 0 };

			ball_mouse(&ball, &feel, dx, dy, roll);
			if (dx || dy)
				x = dx * counts, y = dy * counts;
			else
			{
				const double speed = hypot(x, y), slower = speed * drag - friction, keep = slower > 0 ? slower / speed : 0;

				x *= keep, y *= keep;
			}
			far_x += x, far_y += y;
			went[0] += roll[0], went[1] += roll[1];
			still = !roll[0] && !roll[1];
		}
		CHECK(still);
		CHECK(fabs(went[0] - far_x) <= 3 + 0.03 * fabs(far_x) && fabs(went[1] - far_y) <= 3 + 0.03 * fabs(far_y));
	}
	{
		struct ball_feel stops = feel;
		struct ball ball = { 0 };
		int roll[2] = { 0, 0 };

		stops.rolls_on = false;
		ball_mouse(&ball, &stops, 50, 0, roll);
		CHECK(roll[0] == 69 || roll[0] == 70);
		roll[0] = 0;
		ball_mouse(&ball, &stops, 0, 0, roll);
		CHECK(!roll[0]);
	}
	{
		const struct ball_feel fastest = { 16 * 256, 4096, 0, true };    /* (no number passes 32 bits: -fsanitize) */
		struct ball ball = { 0 };

		for (int frame = 0; frame < 50; frame++)
		{
			int roll[2] = { 0, 0 };

			ball_mouse(&ball, &fastest, frame ? 0 : -128, frame ? 0 : 127, roll);
			CHECK(roll[0] <= 0 && roll[0] >= -101 && roll[1] >= 0 && roll[1] <= 101);
		}
	}
}

int main(void)
{
	cross();
	stick();
	mouse();
	puts(failed ? "ball: failed" : "ball: passed");
	return failed != 0;
}
