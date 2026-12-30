/*
 *    buttons_test.c: the changes of buttons OPTIONS > CONTROLS makes (make test-pads)
 *
 *    license:BSD-3-Clause
 */
#include "../platform/buttons.h"

#include <stdio.h>

static int failed;
#define CHECK(what) do { if (!(what)) { printf("%d: %s\n", __LINE__, #what); failed = 1; } } while (0)
#define HAS(action, first, second) (buttons_of[1][action][0] == (first) && buttons_of[1][action][1] == (second))

int main(void)
{
	for (int player = 0; player < BUTTONS_PLAYERS; player++)
		buttons_defaults(player);
	CHECK(buttons_actions(1, 1u << BUTTON_CROSS) == (ACTION_BIT(ACTION_ACCEPT) | ACTION_BIT(ACTION_JUMP)));
	CHECK(buttons_actions(1, 1u << BUTTON_SQUARE | 1u << BUTTON_LEFT) == (ACTION_BIT(ACTION_JUMP) | ACTION_BIT(ACTION_LEFT)));
	CHECK(buttons_actions(1, 1u << BUTTON_TRIANGLE | 1u << BUTTON_L1) == 0);

	/* a button of nobody's: the action's only one */
	buttons_bind(1, ACTION_JUMP, BUTTON_R1);
	CHECK(HAS(ACTION_JUMP, BUTTON_R1, BUTTON_NONE) && HAS(ACTION_ACCEPT, BUTTON_CROSS, BUTTON_NONE));
	/* ACCEPT's may be the jump's too */
	buttons_bind(1, ACTION_JUMP, BUTTON_CROSS);
	CHECK(HAS(ACTION_JUMP, BUTTON_CROSS, BUTTON_NONE) && HAS(ACTION_ACCEPT, BUTTON_CROSS, BUTTON_NONE));
	/* BACK's for the jump: BACK gets the jump's, which ACCEPT has as well: so none */
	buttons_bind(1, ACTION_JUMP, BUTTON_CIRCLE);
	CHECK(HAS(ACTION_JUMP, BUTTON_CIRCLE, BUTTON_NONE) && HAS(ACTION_BACK, BUTTON_NONE, BUTTON_NONE));
	buttons_defaults(1);
	/* two ways change places */
	buttons_bind(1, ACTION_LEFT, BUTTON_RIGHT);
	CHECK(HAS(ACTION_LEFT, BUTTON_RIGHT, BUTTON_NONE) && HAS(ACTION_RIGHT, BUTTON_LEFT, BUTTON_NONE));
	/* the second button of an action goes, the first stays */
	buttons_bind(1, ACTION_BACK, BUTTON_SQUARE);
	CHECK(HAS(ACTION_BACK, BUTTON_SQUARE, BUTTON_NONE) && HAS(ACTION_JUMP, BUTTON_CROSS, BUTTON_NONE));
	/* BACK takes ACCEPT's: ACCEPT gets BACK's */
	buttons_bind(1, ACTION_BACK, BUTTON_CROSS);
	CHECK(HAS(ACTION_BACK, BUTTON_CROSS, BUTTON_NONE) && HAS(ACTION_ACCEPT, BUTTON_SQUARE, BUTTON_NONE));

	/* whatever is chosen, ACCEPT keeps a button, no button is there twice but where it may be, and the others' stay */
	{
		uint32_t random = 1;

		for (int turn = 0; turn < 200000; turn++)
		{
			random = random * 1103515245u + 12345u;
			buttons_bind(2, (int)(random >> 16 & 7u), (uint8_t)(random >> 20 & 15u));
			CHECK(buttons_of[2][ACTION_ACCEPT][0] != BUTTON_NONE);
			for (int one = 0; one < ACTIONS; one++)
				for (int other = 0; other < one; other++)
					if (one != ACTION_ACCEPT && other != ACTION_ACCEPT && buttons_of[2][one][0] != BUTTON_NONE)
						CHECK(buttons_of[2][one][0] != buttons_of[2][other][0]);
			if (failed)
				break;
		}
		CHECK(buttons_of[0][ACTION_JUMP][0] == BUTTON_CROSS && buttons_of[0][ACTION_JUMP][1] == BUTTON_SQUARE);
	}
	puts(failed ? "buttons: failed" : "buttons: passed");
	return failed;
}
