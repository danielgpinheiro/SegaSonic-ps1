/*
 *    gpu_model.h: what the PS1's GPU makes of a list of packets, for the host's tests
 *
 *    license:BSD-3-Clause
 *    The commands ports/ps1/render sends, upright shapes only. Texels and times as DuckStation has them (its software rasterizer and
 *    its AddDraw...Ticks): a model, not a measurement of a console.
 */
#ifndef GPU_MODEL_H
#define GPU_MODEL_H

#include <stdint.h>

extern uint16_t gpu_vram[512][1024];

struct gpu_cost
{
	uint32_t ticks;       /* of the GPU: 2 a cycle of the CPU, 1,128,960 a field */
	uint32_t pixels, packets, words, longest;    /* longest: the most words in a packet */
	uint32_t rects, quads, blended;
	uint32_t wrong;       /* commands not known, a shape too large, a packet not filled */
};

void gpu_upload(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* 'base': what the packets' links count from, 'first': the first one */
void gpu_run(const uint32_t *base, const uint32_t *first, struct gpu_cost *cost);

#endif
