/*
 *    pause.hh: the pause of the home version: Start or back in a stage stops the game until CONTINUE, or EXIT to the main menu
 *
 *    license:BSD-3-Clause
 */
#pragma once

namespace ps1 {

/* in the game's fiber, between two of its frames. True: EXIT was picked */
bool pauseRun();

}  // namespace ps1
