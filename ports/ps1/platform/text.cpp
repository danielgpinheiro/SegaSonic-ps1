/*
 *    text.cpp: text.hh
 *
 *    license:BSD-3-Clause
 *    Rectangles of one colour, as the prompts are: they take no VRAM.
 */
#include "text.hh"

#include "test_run.hh"

extern "C" {
#include "console.h"
}

#include "font.inc"
#include "version.inc"

static constexpr uint32_t kEach = 5;    /* rectangles in a packet of 15 words */

void ps1::overStart(strand &added, uint32_t picture) {
    const uint32_t y = picture ? RENDER_PICTURE_Y : 0;
    strand_start(&added);
    uint32_t *const to = packet_add(&added, 4);
    to[0] = GP0_AREA_START | y << 10;
    to[1] = GP0_AREA_END | (RENDER_WIDTH - 1u) | (y + RENDER_HEIGHT - 1u) << 10;
    to[2] = GP0_OFFSET | y << 11;
    to[3] = GP0_MASK;
}

void ps1::overEnd(strand &added) {
    *uploads_strand.last &= ~0xFFFFFFu;    /* (it was the list's end) */
    strand_join(&uploads_strand, &added);
    *uploads_strand.last |= 0xFFFFFFu;
}

void ps1::textAdd(strand &to, const char *text, int left, int top, uint32_t colour) {
    uint32_t *head = nullptr, count = kEach;
    for (; *text; text++, left += kLetterWidth) {
        const uint32_t place = static_cast<uint8_t>(*text) - 32u, glyph = place < 64 ? s_glyphOf[place] : 255;
        if (glyph == 255) continue;
        for (uint32_t at = s_starts[glyph]; at < s_starts[glyph + 1]; at++) {
            if (count == kEach) {
                if (!packet_room(3 * kEach + 1)) return;
                packet_add(&to, 0);
                head = packet_at - 1;
                count = 0;
            }
            const uint32_t one = s_glyphs[at];
            *packet_at++ = 0x60000000u | colour;
            *packet_at++ = XY(left + (one & 7), top + (one >> 3 & 7));
            *packet_at++ = XY((one >> 6 & 7) + 1, (one >> 9) + 1);
            *head += 3u << 24;
            count++;
        }
    }
}

void ps1::stampAdd(uint32_t picture) {
    if (testPlays() || !console_title_shown() || !packet_room(8)) return;
    constexpr int left = 16, top = RENDER_HEIGHT - 8 - kLetterHeight;
    strand added;
    overStart(added, picture);
    textAdd(added, kVersion, left + 1, top + 1, 0x000000);
    textAdd(added, kVersion, left, top, 0xF0F0F0);
    overEnd(added);
}
