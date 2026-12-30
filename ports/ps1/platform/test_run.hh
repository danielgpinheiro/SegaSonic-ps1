/*
 *    test_run.hh: a script of the tests played on the console (the test build, with TEST.SSI on the disc)
 *
 *    license:BSD-3-Clause
 *    The state's hash every PS1_TEST_EVERY frames and each frame's time, in ps1_test, which the emulator's RAM is read for. The frames
 *    follow one another without waiting: the logic does not know.
 */
#pragma once
#include <stdint.h>

#ifdef PS1_TEST

#define PS1_TEST_EVERY 32u

extern "C" struct ps1_test_run {
    uint32_t magic;                                /* "SSTR" */
    uint32_t done;                                 /* 1: all its frames ran */
    uint32_t frames, wanted;
    uint32_t stack_free, fiber_free, heap_used;    /* bytes */
    uint32_t cd_lines, cd_sectors, cd_skipped, cd_retried;
    uint32_t hashes[1024];                         /* after frames 0, 32, 64... */
    uint16_t lines[16384];                         /* each frame's horizontal blanks, the disc's apart */
} ps1_test;

namespace ps1 {
bool testOpen();                       /* false: no script on the disc */
void testControls();
void testFrame();                      /* the game finished a frame */
bool testFrames(void (*frame)());      /* false: no test runs */
}  // namespace ps1

#else

namespace ps1 {
inline bool testOpen() { return false; }
inline void testControls() {}
inline void testFrame() {}
inline bool testFrames(void (*)()) { return false; }
}  // namespace ps1

#endif
