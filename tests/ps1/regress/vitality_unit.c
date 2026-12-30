/*
 *    vitality_unit.c: when the pads shake (REG-053): for a hit in play, and not for a character left out in the player select
 *
 *    license:BSD-3-Clause
 */
#include "../../../ports/ps1/game/vitality.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct game state;
struct game *game = &state;
static bool plays;
bool console_in_game(void) { return plays; }

static int step(const char *what, bool now, const int health[3], const int wanted[3])
{
	int lost[3];

	plays = now;
	for (int player = 0; player < 3; player++)
		game->objects[127 - player].health = health[player];
	vitality_lost(lost);
	if (memcmp(lost, wanted, sizeof lost) == 0)
		return 0;
	printf("%s: lost %d %d %d, not %d %d %d; ", what, lost[0], lost[1], lost[2], wanted[0], wanted[1], wanted[2]);
	return 1;
}

int main(void)
{
	static const int none[3], full[3] = { 24, 24, 24 }, one[3] = { 24, 0, 0 }, hit[3] = { 20, 0, 0 }, by[3] = { 4, 0, 0 };
	int bad = 0;

	bad += step("the player select, all three shown", false, full, none);
	bad += step("the player select ends with one player", false, one, none);
	bad += step("the stage's first frame", true, one, none);
	bad += step("a hit", true, hit, by);
	bad += step("the frame after it", true, hit, none);
	return bad != 0;
}
