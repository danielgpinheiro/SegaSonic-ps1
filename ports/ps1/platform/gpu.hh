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
bool gpuBusy();                          /* tests: it still draws */
void gpuWait();                          /* until everything sent is drawn */
uint32_t gpuHidden();                    /* the picture that is not shown now */
void gpuDrawNow(uint32_t picture);       /* the game's state as it is, drawn to its end */
void gpuRead(uint16_t *to, uint32_t x, uint32_t y, uint32_t w, uint32_t h);    /* of VRAM; w * h even */
void gpuCopy(uint32_t from, uint32_t to);                                      /* the picture at line 'from' to line 'to' */
uint32_t gpuPictureHash(uint32_t picture, uint32_t *keep);    /* of what is in VRAM, for the tests; and the picture itself */
extern uint32_t g_drawLines, g_drawFrame;     /* what the last list took to make, and the game's frame it shows */

}  // namespace ps1
