/*
 *    art.cpp: art.hh
 *
 *    license:BSD-3-Clause
 *    Drawn by the CPU while it waits for the disc: no picture's list runs then.
 */
#include "art.hh"

extern "C" {
#include "../render/render.h"
}

namespace {
#include "art.inc"
constexpr int kRight = 16, kBottom = 12;    /* from the picture's edges: a television hides some of them */
}  // namespace

#ifdef ART_LOADING

static void changed(uint8_t *to, const uint8_t *from) {
    for (;;) {
        const uint32_t stay = *from++, count = *from++;
        if (!stay && !count) return;
        to += stay;
        for (uint32_t i = 0; i < count; i++) *to++ = *from++;
    }
}

void ps1::loadingDraw(uint32_t lines, bool first) {
    constexpr uint32_t kRows = 4, kLeft = RENDER_WIDTH - kRight - kLoadingWidth, kTop = RENDER_HEIGHT - kBottom - kLoadingHeight;
    static uint8_t pens[kLoadingWidth / 2 * kLoadingHeight];    /* the frame that is seen: two pixels a byte */
    alignas(4) static uint16_t rows[kLoadingWidth * kRows];
    static uint32_t frame, due;

    if (first) {
        __builtin_memset(pens, 0, sizeof pens);
        changed(pens, s_loading);
        frame = due = 0;
    } else if (lines < due) {
        return;
    } else {
        frame++;
        changed(pens, s_loading + s_loadingStarts[frame]);
        if (frame == kLoadingFrames) frame = 0;    /* (the last change makes the first frame again) */
    }
    due += s_loadingFields[frame] * 263u;
    const uint8_t *at = pens;
    for (uint32_t y = 0; y < kLoadingHeight; y += kRows) {
        for (uint32_t x = 0; x < kLoadingWidth * kRows; at++) {
            rows[x++] = s_loadingColours[*at & 15];
            rows[x++] = s_loadingColours[*at >> 4];
        }
        render_upload_now(rows, kLeft, kTop + y, kLoadingWidth, kRows);
        render_upload_now(rows, kLeft, RENDER_PICTURE_Y + kTop + y, kLoadingWidth, kRows);
    }
}

#else

void ps1::loadingDraw(uint32_t lines, bool first) {
    static const uint8_t places[8][2] = {{6, 0}, {10, 2}, {12, 6}, {10, 10}, {6, 12}, {2, 10}, {0, 6}, {2, 2}};
    static uint32_t before;
    const uint32_t step = lines / 1573;
    if (!first && step == before) return;
    before = step;
    for (uint32_t dot = 0; dot < 8; dot++) {
        const uint32_t age = (step - dot) & 7, bright = age < 6 ? 28 - 4 * age : 4, two = (bright << 10 | bright << 5 | bright) * 0x10001u;
        const uint32_t four[2] = {two, two};
        for (uint32_t y = 0; y < 512; y += RENDER_PICTURE_Y)
            render_upload_now(four, RENDER_WIDTH - kRight - 14 + places[dot][0], y + RENDER_HEIGHT - kBottom - 14 + places[dot][1], 2, 2);
    }
}

#endif

#ifdef ART_ICON
bool ps1::iconColours(uint8_t *to) {
    __builtin_memcpy(to, s_iconColours, sizeof s_iconColours);
    return true;
}
bool ps1::iconPixels(uint8_t *to) {
    static_assert(sizeof s_iconColours <= 32 && sizeof s_icon == 128);
    __builtin_memcpy(to, s_icon, sizeof s_icon);
    return true;
}
#else
bool ps1::iconColours(uint8_t *) { return false; }
bool ps1::iconPixels(uint8_t *) { return false; }
#endif
