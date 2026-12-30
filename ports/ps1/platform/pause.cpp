/*
 *    pause.cpp: pause.hh
 *
 *    license:BSD-3-Clause
 *    As the PC's port does (ports/sdl/main.c, run_pause): the frame as it stands in grey, with the words in the game's font on it in
 *    colour, and the sound held. The frame is drawn once more with the words; where they are, the pixels that changed are theirs. The
 *    grey is made by the CPU, a line at a time from the shown picture to the hidden one, in about a tenth of a second.
 */
#include "pause.hh"

#include "fiber.hh"
#include "gpu.hh"
#include "pads.hh"
#include "sound.hh"
#include "test_run.hh"

extern "C" {
#include "../render/render.h"
#include "console.h"
}

namespace {

constexpr uint32_t kColumn = 15, kColumns = 10;    /* the text's columns the words are in */
constexpr uint32_t kLeft = kColumn * 8, kWide = kColumns * 8;
constexpr uint32_t kTop = 2 * 8, kMenu = CONSOLE_PAUSE_MENU_ROW * 8, kItems = CONSOLE_PAUSE_ITEMS;

uint32_t top(uint32_t picture) { return picture ? RENDER_PICTURE_Y : 0; }

/* the PC's: 77, 150 and 29 of 256, and three quarters of that */
uint16_t grey(uint32_t pixel) {
    const uint32_t g = ((pixel & 31) * 77 + (pixel >> 5 & 31) * 150 + (pixel >> 10 & 31) * 29) * 3 >> 10;
    return static_cast<uint16_t>(g << 10 | g << 5 | g);
}

/* a line of the words: what they changed as it is now, the rest grey */
void mix(uint16_t *to, const uint16_t *plain, const uint16_t *words) {
    for (uint32_t x = 0; x < kWide; x++) to[x] = (plain[x] ^ words[x]) & 0x7FFF ? words[x] & 0x7FFF : grey(plain[x]);
}

void drawWords(uint32_t picture) {
    console_pause_text(true);
    ps1::gpuDrawNow(picture);
    console_pause_text(false);
}

/* the hidden picture from the frame that is shown */
void first(uint32_t hidden) {
    alignas(4) uint16_t line[RENDER_WIDTH], words[kWide];
    const uint32_t from = top(hidden ^ 1), to = top(hidden);
    drawWords(hidden);
    for (uint32_t y = 0; y < RENDER_HEIGHT; y++) {
        const bool some = y - kTop < 8 || (y - kMenu < 16 * kItems && !(y - kMenu & 8));
        ps1::gpuRead(line, 0, from + y, RENDER_WIDTH, 1);
        if (some) {
            ps1::gpuRead(words, kLeft, to + y, kWide, 1);
            mix(words, line + kLeft, words);
        }
        for (auto &pixel : line) pixel = grey(pixel);
        if (some) __builtin_memcpy(line + kLeft, words, sizeof words);
        render_upload_now(line, 0, to + y, RENDER_WIDTH, 1);
    }
}

/* and from the pause's own with the other choice: what lies under its words is drawn again */
void other(uint32_t hidden) {
    alignas(4) uint16_t plain[kItems][8][kWide], words[8][kWide];
    const uint32_t to = top(hidden);
    ps1::gpuDrawNow(hidden);
    for (uint32_t item = 0; item < kItems; item++) ps1::gpuRead(plain[item][0], kLeft, to + kMenu + 16 * item, kWide, 8);
    drawWords(hidden);
    for (uint32_t item = 0; item < kItems; item++) {
        ps1::gpuRead(words[0], kLeft, to + kMenu + 16 * item, kWide, 8);
        for (uint32_t y = 0; y < 8; y++) mix(plain[item][y], plain[item][y], words[y]);
    }
    ps1::gpuCopy(top(hidden ^ 1), to);
    for (uint32_t item = 0; item < kItems; item++) render_upload_now(plain[item][0], kLeft, to + kMenu + 16 * item, kWide, 8);
}

/* the hidden picture is made: it is shown from the next field on, and the other becomes the same */
void show() {
    ps1::fiberYield();
    const uint32_t hidden = ps1::gpuHidden();
    ps1::gpuCopy(top(hidden ^ 1), top(hidden));
}

}  // namespace

bool ps1::pauseRun() {
    constexpr uint32_t ends = ACTION_BIT(ACTION_START) | ACTION_BIT(ACTION_BACK), accept = ACTION_BIT(ACTION_ACCEPT);
    int choice = CONSOLE_PAUSE_CONTINUE, picked = -1;

    soundPause();
    console_pause_choice(choice);
    fiberYield();    /* (the frame's list goes, then it is shown) */
    fiberYield();
    gpuWait();
    first(gpuHidden());
    show();
    for (;;) {
        fiberYield();
        uint32_t held;
        const uint32_t pressed = testPauses() ? testPause(&held) : padsPause(&held);
        testPauseShown();
        if (pressed & ends) break;
        const uint32_t moved = pressed & (ACTION_BIT(ACTION_UP) | ACTION_BIT(ACTION_DOWN));
        if (const int now = moved & ACTION_BIT(ACTION_UP) ? CONSOLE_PAUSE_CONTINUE : CONSOLE_PAUSE_EXIT; moved && now != choice) {
            console_pause_choice(choice = now);
            other(gpuHidden());
            show();
        }
        if (picked < 0 && (pressed & accept)) picked = choice;
        if (picked == CONSOLE_PAUSE_EXIT) return true;
        /* (held into the stage it would jump) */
        if (picked == CONSOLE_PAUSE_CONTINUE && !(held & accept)) break;
    }
    soundGoOn(false);
    return false;
}
