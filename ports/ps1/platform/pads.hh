/*
 *    pads.hh: the players' controllers as the game's controls
 *
 *    license:BSD-3-Clause
 *    Player 1 is port 1. With a multitap there, players 2 and 3 are its B and C; else they are port 2, and its B with one there.
 */
#pragma once

namespace ps1 {

void padsPrepare();    /* in prepare() */
void padsFrame();      /* a clock frame's controls onto game_controls and to the console */

}  // namespace ps1
