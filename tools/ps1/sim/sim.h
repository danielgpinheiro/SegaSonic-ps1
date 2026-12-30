/*
 *    sim.h: what a program asks of mipsim, and the little C library the tools' programs have (sim_libc.c)
 *
 *    license:BSD-3-Clause
 */
#ifndef SIM_H
#define SIM_H

#include <stdint.h>

uint32_t sim_call(uint32_t a, uint32_t b, uint32_t c, uint32_t number);

enum { SIM_EXIT = 1, SIM_WRITE, SIM_OPEN, SIM_READ, SIM_SEEK, SIM_CLOSE, SIM_CYCLES, SIM_ARGUMENT, SIM_MEMORY_END, SIM_INSTRUCTIONS, SIM_FORBID, SIM_ALLOW, SIM_HASH, SIM_HASH_BYTES, SIM_HASH_CELLS };

#endif
