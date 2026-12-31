/*
 *    test_run.hh: a script of the tests played on the console (the test build, with TEST.SSI on the disc)
 *
 *    license:BSD-3-Clause
 *    The state's hash every 32 frames (more in a script of over 32,768: ps1_test.every) and each frame's time, in ps1_test, which the emulator's RAM is read for. The frames
 *    follow one another without waiting: the logic does not know.
 */
#pragma once
#include <stdint.h>

#ifdef PS1_TEST


extern "C" struct ps1_test_run {
    uint32_t magic;                                /* "SSTR" */
    uint32_t done;                                 /* 1: all its frames ran */
    uint32_t frames, wanted;
    uint32_t stack_free, fiber_free, heap_used;    /* bytes */
    uint32_t cd_lines, cd_sectors, cd_skipped, cd_retried, cd_errors, cd_bad, cd_hits;    /* hits: faults that run.py --cd asked for */
    uint32_t most, over;                           /* lines of the longest frame; frames over a field */
    uint32_t draw_most, late, missing, full;       /* lines of the longest list; of render_counts */
    uint32_t late_at, every;                       /* the frame the last late one was in */
    uint32_t hashes[1024];                         /* after frames 0, every, 2 * every... */
    uint32_t pictures[1024];                       /* their pictures, 0: none */
    uint8_t lines[16384];                          /* each frame's horizontal blanks, from its pads to its list made, the disc's apart, 255 at most; the most of 2, 4... frames in a script of over 16,384, 32,768... */
    uint8_t draw[16384];                           /* what of them its list took */
    uint32_t sound_events;                         /* what the sound program asked for, in the game's own time */
    uint32_t sound_missing, sound_spent, sound_longest;    /* notes without a sound; of the CPU's clock / 8, the timer's interrupts */
    uint32_t sound_hashes[1024];                   /* after 128 events, 256... */
    uint32_t sound_tails;                          /* notes of effects of the set before, which the new one lacks */
    uint32_t sound_lost;                           /* times the sound program's timer was not heard of (soundWatch) */
    uint32_t seen, unfinished;                     /* played as it is: frames whose picture came a field late or was turned to while the screen was drawn; the ones
                                                      the GPU was still drawing then. (Nothing shown, or the disc waited for: not counted) */
    uint32_t slow_count;
    struct slow_frame {
        uint32_t frame;
        uint16_t lines, draw, disc, turn;          /* disc: apart from 'lines'; turn: the lines from the vertical blank to the turn of the pictures */
        uint8_t fields, busy, shown, set;          /* the fields the picture before stayed; the GPU still drew; 0: nothing was on the screen */
    } slow[40];                                    /* the first of the frames of the two counts */
} ps1_test;

namespace ps1 {
bool testOpen();                       /* once: false, no script on the disc */
bool testPlays();                      /* there was one */
bool testCompares();                   /* the game's own time, and not the console's: nothing is as it is played */
void testControls();
void testFrame();                      /* the game finished a frame */
bool testFrames(void (*frame)());      /* false: no test runs */
bool testPauses();                     /* run.py --pause: a pause in the middle of the script, */
bool testWantsPause();                 /* after this frame, */
uint32_t testPause(uint32_t *held);    /* its presses, */
void testPauseShown();                 /* and its picture kept, with --show */
}  // namespace ps1

#else

namespace ps1 {
inline bool testOpen() { return false; }
inline bool testPlays() { return false; }
inline bool testCompares() { return false; }
inline void testControls() {}
inline void testFrame() {}
inline bool testFrames(void (*)()) { return false; }
inline bool testPauses() { return false; }
inline bool testWantsPause() { return false; }
inline uint32_t testPause(uint32_t *) { return 0; }
inline void testPauseShown() {}
}  // namespace ps1

#endif
