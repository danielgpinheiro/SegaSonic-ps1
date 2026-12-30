/*
 *    debug.hh: the debug overlay of the kind "debug" (make debug): the workspace's other ports' one
 *
 *    license:BSD-3-Clause
 *    A black box at the top right, counted again each second: pictures shown a second of 60 (yellow when some are missing), and what is taken
 *    of the RAM, the VRAM and the SPU's RAM, in KB; then what went wrong with the disc since the start: S sectors skipped, E reads that
 *    failed, C sectors whose sum was wrong (99 at most; 0 on a drive that reads well). L2 and R2 together hide it and show it again. The other kinds have none of it.
 */
#pragma once
#include <stdint.h>

namespace ps1 {

#ifdef PS1_DEBUG
constexpr uint32_t kDebugWords = 1024;    /* more room for the packets of a picture */
void debugFrame();                        /* a field */
void debugShown();                        /* a picture is sent */
void debugAdd(uint32_t picture);          /* onto the list that was just made */
void debugArena(uint32_t blocks);         /* a set was opened, with these bytes for the sprites' blocks */
void debugRoom(const uint8_t *end, bool title);    /* a stage's code and data came, up to there; the title's go at the room's end */
#else
constexpr uint32_t kDebugWords = 0;
inline void debugFrame() {}
inline void debugShown() {}
inline void debugAdd(uint32_t) {}
inline void debugArena(uint32_t) {}
inline void debugRoom(const uint8_t *, bool) {}
#endif

}  // namespace ps1
