/*
 *    card.hh: what the game keeps, on a memory card
 *
 *    license:BSD-3-Clause
 *    One block: the game's settings, rankings and bookkeeping, TIME ATTACK's best times, OPTIONS and the players' buttons (on the PC the
 *    files segasonic.eeprom, .times and .ini). It is written twice, by turns, each with a CRC, so a card pulled out while it is written
 *    still has the one before. No card is ever formatted, and no file is made or written over unless the player says so.
 */
#pragma once

namespace ps1 {

void cardLoad();     /* what a card has, into the game: at the power on, after game_power_on and before game_run */
void cardFrame();    /* a frame of the game's: what changed is written outside the stages, a sector at a time, or the player is asked */

}  // namespace ps1
