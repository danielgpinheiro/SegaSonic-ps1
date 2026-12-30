/*
 *    text.hh: what the program draws over the game's picture: small letters, the version on the title
 *
 *    license:BSD-3-Clause
 */
#pragma once
#include <stdint.h>

extern "C" {
#include "../render/packets.h"
}

namespace ps1 {

/* Around what is added to the end of the list that render_picture made (the caller has looked for room of 8 words) */
void overStart(strand &added, uint32_t picture);
void overEnd(strand &added);

/* capitals, numbers, / and -, each 6 pixels wide and 7 high, of one colour (blue, green, red from the top) */
constexpr int kLetterWidth = 6, kLetterHeight = 7;
void textAdd(strand &to, const char *text, int left, int top, uint32_t colour);

void stampAdd(uint32_t picture);    /* the title: the commit the program was made from, at the bottom left */

}  // namespace ps1
