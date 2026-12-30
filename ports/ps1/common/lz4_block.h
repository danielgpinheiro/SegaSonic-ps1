/*
 *    lz4_block.h: unpacks one LZ4 block (the frame of a sprite, a texture), whose unpacked size is known
 *
 *    license:BSD-3-Clause
 */
#ifndef LZ4_BLOCK_H
#define LZ4_BLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 'size' packed bytes at 'from' to 'to'; the bytes made. The block is this port's own: it is not checked */
uint32_t lz4_block_unpack(const uint8_t *from, uint32_t size, uint8_t *to);

#ifdef __cplusplus
}
#endif

#endif
