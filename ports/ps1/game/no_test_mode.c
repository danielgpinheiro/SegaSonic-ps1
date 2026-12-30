/*
 *    no_test_mode.c: in place of src/arcade/test_mode.c and board_memory_tests.c, which nothing opens on the PS1
 *
 *    license:BSD-3-Clause
 *    The cabinet's test switch opens the test mode, and there is none here: PLATFORM_PORT_E's bit for it is never pressed.
 */
#include "game.h"

void start_test_mode(void) {}
void CONSOLE_ORIGINAL(run_test_mode)(void) {}
void erase_test_cursor(const struct text_cell_position *cursor_positions) { (void)cursor_positions; }

/* The one part of test_mode.c the game runs without it: at power-on, the moving seat's DIP switch against the one kept (off
   here, but the first power-on writes that) */
void check_moving_seat_dip(void)
{
	const uint8_t seat_dip_on = (platform_buttons(PLATFORM_PORT_F) & 1u) ^ 1u;

	if ((platform_saved_moving_seat() & 1u) == seat_dip_on)
		return;
	game->setting_moving_seat = seat_dip_on;
	platform_saved_moving_seat_set(seat_dip_on);
	if (seat_dip_on != 0u)
	{
		game->setting_cabinet_type = 0u;
		game->setting_cabinet_config = game->setting_coin_chute_type << 1;
	}
	eeprom_save();
}
