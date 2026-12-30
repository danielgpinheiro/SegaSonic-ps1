/*
 *    state_compact.h: one number for the game's state, by its members' values, the same on a 64-bit host and on the PS1
 *
 *    license:BSD-3-Clause
 */
#ifndef PS1_STATE_COMPACT_H
#define PS1_STATE_COMPACT_H

#include <stdint.h>

/* The numbers count by their values. A pointer to one of the objects counts as that object's number; any other pointer
   and a function count only as being there. Raw structures with pointers inside are left out: the full hashes of the
   host (ports/headless/state) have those. */
enum { COMPACT_OBJECTS, COMPACT_PLAYERS, COMPACT_REST, COMPACT_PARTS };

uint32_t state_compact_hash(uint32_t parts[COMPACT_PARTS]);

#endif
