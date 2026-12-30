/*
 *    art.hh: the loading picture and the memory card's icon, from the pictures in art/ when the program is made (tools/ps1/pack/art.py)
 *
 *    license:BSD-3-Clause
 */
#pragma once
#include <stdint.h>

namespace ps1 {

/* The loading picture at both pictures' bottom right, 'lines' (horizontal blanks) after it was first seen: drawn when its next frame is due.
   Without art/loading.* eight dots turn. Everything around is black */
constexpr uint32_t kLoadingAfter = 15734 / 4;    /* a shorter wait shows none */
void loadingDraw(uint32_t lines, bool first);

/* false: there is no art/card_icon.* */
bool iconColours(uint8_t *to);    /* 32 bytes */
bool iconPixels(uint8_t *to);     /* 128 bytes */

}  // namespace ps1
