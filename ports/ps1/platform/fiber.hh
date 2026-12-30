/*
 *    fiber.hh: the game's own stack, a coroutine of psyqo's frame loop
 *
 *    license:BSD-3-Clause
 *    The game never comes back (game_run) and waits for its frames deep inside; psyqo wants its frame() to return. frame() resumes the
 *    fiber, which runs until it yields. Both sides switch from a call, so the callee-saved registers are enough (fiber_switch.S).
 */
#pragma once
#include <stdint.h>

namespace ps1 {

constexpr uint32_t kFiberStackBytes = 8 * 1024;

void fiberStart(void (*entry)());    /* the first resume calls it; it must not return */
void fiberResume();                  /* from the frame loop: runs the fiber to its next yield */
void fiberYield();                   /* from the fiber */
bool inFiber();
uint32_t fiberStackFree();           /* bytes of its stack never written */

}  // namespace ps1
