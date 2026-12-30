/*
 *    pads.hh: the players' controllers as the game's controls
 *
 *    license:BSD-3-Clause
 *    Player 1 is port 1. With a multitap there, players 2 and 3 are its B and C; else they are port 2, and its B with one there.
 */
#pragma once
#include <stdint.h>

namespace ps1 {

void padsPrepare();    /* in prepare() */
uint32_t padsPause(uint32_t *held);    /* while the game is paused: the actions pressed since the last time, and held; the game's own controls stay */
bool padsWantPause();                  /* Start or back was pressed in a stage (once) */
uint8_t padsKind(uint32_t port);      /* what the pad right in a port says it is; 0xFF: none, or a multitap */
uint32_t padsHeld();   /* pad 1's buttons as they are, a bit each as in buttons.h */
void padsFrame();      /* a clock frame's controls onto game_controls and to the console */

}  // namespace ps1
