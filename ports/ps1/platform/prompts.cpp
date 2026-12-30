/*
 *    prompts.cpp: prompts.hh
 *
 *    license:BSD-3-Clause
 *    Over the game's own picture, as the PC's port draws them (ports/sdl/prompts.c): rows of one colour, so they take no VRAM.
 */
#include "prompts.hh"

#include "buttons.h"
#include "text.hh"

#include "prompts.inc"

static constexpr uint32_t kEach = 5;    /* rectangles in a packet of 15 words */
static constexpr int kSize = 16, kGap = 4;

static void draw(strand &to, uint32_t what, int left, int top) {
    uint32_t *words = nullptr, room = 0;
    const uint32_t end = s_starts[what + 1];
    for (uint32_t at = s_starts[what]; at < end; at++) {
        if (!room) {
            room = end - at < kEach ? end - at : kEach;
            if (!packet_room(room * 3 + 1)) return;
            words = packet_add(&to, room * 3);
        }
        const uint32_t row = s_rows[at];
        *words++ = 0x60000000u | s_colours[row >> 12];
        *words++ = XY(left + (row & 15), top + (row >> 4 & 15));
        *words++ = XY((row >> 8 & 15) + 1, 1);
        room--;
    }
}

void ps1::promptsAdd(uint32_t picture) {
    if (console_controls_row(0) < 0 || !packet_room(8)) return;
    const uint8_t(*const mine)[BUTTONS_EACH] = buttons_of[console_controls_player()];
    strand added;
    overStart(added, picture);
    for (int action = 0; action < ACTIONS; action++) {
        int x = CONSOLE_CONTROLS_BUTTON_X;
        const int top = console_controls_row(action) * 8 - 4;
        for (const uint8_t button : mine[action]) {
            if (button >= BUTTON_COUNT) continue;
            draw(added, button, x, top);
            x += kSize + kGap;
        }
        if (action <= ACTION_RIGHT) draw(added, BUTTON_COUNT + action, x, top);
    }
    overEnd(added);
}
