/*
 *    pause.hh: the pause of the home version: Start or back in a stage stops the game until CONTINUE, or EXIT to the main menu
 *
 *    license:BSD-3-Clause
 */
#pragma once

namespace ps1 {

/* in the game's fiber, between two of its frames. True: EXIT was picked */
bool pauseRun();

/* outside the stages: up to three lines of text in the pause's manner, and one of two answers, 0 or 1 */
int pauseAsk(const char *const *lines, int count, const char *const answers[2]);

}  // namespace ps1
