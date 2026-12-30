/* spu_model.h: spu_model.c */
#ifndef SPU_MODEL_H
#define SPU_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SPU_BYTES 0x80000u
#define SPU_RATE  44100u

extern uint8_t spu_memory[SPU_BYTES];

/* left and right, not cut to 16 bits */
void spu_render(int32_t *samples, size_t count);

#endif
