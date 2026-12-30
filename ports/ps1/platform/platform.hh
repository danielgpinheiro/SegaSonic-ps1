/*
 *    platform.hh: what the parts of the PS1's program know of each other
 *
 *    license:BSD-3-Clause
 */
#pragma once
#include <stdint.h>

#include <psyqo/cdrom-device.hh>
#include <psyqo/gpu.hh>

namespace ps1 {

extern psyqo::GPU *g_gpu;
extern psyqo::CDRomDevice *g_cdrom;

/* crash.cpp */
void crashInstall();                                          /* a CPU exception or a hang shows its numbers on the picture */
void showNumbers(uint32_t colour, const uint32_t *numbers, int count);    /* a box with a hexadecimal number a line; no texture, no DMA */
[[noreturn]] void discError();                                /* the disc cannot be read */
[[noreturn]] void stop(uint32_t why, uint32_t what);          /* what cannot go on (a number of the caller's) */
extern volatile uint32_t g_frames;                            /* frames of the program: a hang is when it stands still */

/* game.cpp */
void gameStart();         /* once the disc is open */
void gameFrame();         /* the game's frame, from the frame loop */

/* card.cpp */
extern volatile uint32_t g_cardSaves;

}  // namespace ps1
