/*
 *    gpu.hh: the renderer on the machine: the sets of pictures from the disc, the lists to the GPU
 *
 *    license:BSD-3-Clause
 */
#pragma once
#include <stdint.h>

namespace ps1 {

void gpuStart();                         /* once the disc is open; without the pictures' files nothing is drawn */
bool gpuSend(uint32_t next);             /* the list made in the last frame starts; the one made from now on is for picture 'next' */
void gpuWaitForSprites();                /* tests: from now on a sprite's block is waited for */
void gpuWait();                          /* until everything sent is drawn */
uint32_t gpuPictureHash(uint32_t picture, uint32_t *keep);    /* of what is in VRAM, for the tests; and the picture itself */
extern uint32_t g_drawLines, g_drawFrame;     /* what the last list took to make, and the game's frame it shows */

}  // namespace ps1
