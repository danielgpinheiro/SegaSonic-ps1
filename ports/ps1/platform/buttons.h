/*
 *    buttons.h: which of the pad's buttons an action has, for each player, and the changes OPTIONS > CONTROLS makes
 *
 *    license:BSD-3-Clause
 */
#ifndef PS1_BUTTONS_H
#define PS1_BUTTONS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "console.h"

#define BUTTONS_PLAYERS 3
#define BUTTONS_EACH    2
#define BUTTON_NONE     0xFFu

/* a button is its bit in the pad's answer: Select 0, L3, R3, Start, up, right, down, left, L2, R2, L1, R1, triangle, circle, X, square */
enum
{
	BUTTON_SELECT, BUTTON_L3, BUTTON_R3, BUTTON_START, BUTTON_UP, BUTTON_RIGHT, BUTTON_DOWN, BUTTON_LEFT,
	BUTTON_L2, BUTTON_R2, BUTTON_L1, BUTTON_R1, BUTTON_TRIANGLE, BUTTON_CIRCLE, BUTTON_CROSS, BUTTON_SQUARE, BUTTON_COUNT
};

extern uint8_t buttons_of[BUTTONS_PLAYERS][ACTIONS][BUTTONS_EACH];

void buttons_defaults(int player);
/* 'button' becomes the action's only one. Another action that had it gets the button this one had, as on the PC (ports/sdl/actions.c);
   the menus' ACCEPT is never left without one: then nothing changes */
void buttons_bind(int player, int action, uint8_t button);
/* the actions of the buttons held, a bit each */
uint32_t buttons_actions(int player, uint32_t held);

#ifdef __cplusplus
}
#endif

#endif
