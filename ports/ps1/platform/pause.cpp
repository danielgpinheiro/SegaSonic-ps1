/*
 *    pause.cpp: pause.hh
 *
 *    license:BSD-3-Clause
 *    As the PC's port does (ports/sdl/main.c, run_pause): the frame as it stands in grey, with the words in the game's font on it in
 *    colour, and the sound held. The frame is drawn twice more, without the words and with them: the pixels that changed are theirs. Not
 *    against the shown picture: what is drawn now has already moved on from it. The grey is made by the CPU, a line at a time from the
 *    shown picture to the hidden one, in about a tenth of a second.
 */
#include "pause.hh"

#include "fiber.hh"
#include "gpu.hh"
#include "pads.hh"
#include "rumble.hh"
#include "sound.hh"
#include "test_run.hh"

extern "C" {
#include "../render/render.h"
#include "console.h"
#include "game/port.h"
#include "video/layer.h"
#include "video/native.h"
}

namespace {

constexpr uint32_t kColumn = 15, kColumns = 10;    /* the text's columns the words are in */
constexpr uint32_t kLeft = kColumn * 8, kWide = kColumns * 8;
constexpr uint32_t kMenu = CONSOLE_PAUSE_MENU_ROW * 8, kItems = CONSOLE_PAUSE_ITEMS;

/* what is asked instead of the pause's words */
struct {
    const char *const *lines;    /* null: the pause */
    const char *const *answers;
    int count, choice;
} s_asks;
constexpr uint32_t kFirst = 4, kAsked = 4;    /* the lines' rows, every other one, the last CONTINUE's row - 2 at the most */

uint32_t top(uint32_t picture) { return picture ? RENDER_PICTURE_Y : 0; }

/* the PC's: 77, 150 and 29 of 256, and three quarters of that */
uint16_t grey(uint32_t pixel) {
    const uint32_t g = ((pixel & 31) * 77 + (pixel >> 5 & 31) * 150 + (pixel >> 10 & 31) * 29) * 3 >> 10;
    return static_cast<uint16_t>(g << 10 | g << 5 | g);
}

/* a line of the words: what they changed as it is now, the rest what lies under them in grey */
void mix(uint16_t *to, const uint16_t *plain, const uint16_t *words, const uint16_t *under, uint32_t wide) {
    for (uint32_t x = 0; x < wide; x++) to[x] = (plain[x] ^ words[x]) & 0x7FFF ? words[x] & 0x7FFF : grey(under[x]);
}

void write(uint32_t row, const char *text, uint16_t attribute) {
    uint32_t column = 20 - (__builtin_strlen(text) + 1) / 2;
    while (*text) video_text_word(video_text_cell(column++, row), static_cast<uint16_t>(attribute << 8 | static_cast<uint8_t>(*text++)));
}

/* the rows a question is on. The game's own text there is kept, and gone while it is asked */
uint32_t rowOf(uint32_t at) { return at < static_cast<uint32_t>(s_asks.count) ? kFirst + 2 * at : CONSOLE_PAUSE_MENU_ROW + 2 * (at - s_asks.count); }

void clear(bool gone) {
    static uint16_t kept[kAsked + kItems][40];
    for (uint32_t at = 0; at < s_asks.count + kItems; at++)
        for (uint32_t column = 0; column < 40; column++) {
            const uint32_t row = rowOf(at);
            if (gone) kept[at][column] = video_tile_memory_word(VIDEO_TEXT_FIRST_WORD + row * 64 + column);
            video_text_word(video_text_cell(column, row), gone ? ' ' : kept[at][column]);
        }
}

void question(bool shown) {
    for (uint32_t at = 0; at < s_asks.count + kItems; at++) {
        const int item = static_cast<int>(at) - s_asks.count;
        if (!shown) {
            for (uint32_t column = 0; column < 40; column++) video_text_word(video_text_cell(column, rowOf(at)), ' ');
        } else if (item < 0) {
            write(rowOf(at), s_asks.lines[at], 0x00);
        } else {
            write(rowOf(at), s_asks.answers[item], item == s_asks.choice ? 0x0A : 0x00);    /* yellow, white: console.c's MENU_CHOSEN, MENU_TEXT */
        }
    }
}

void words(bool shown) { s_asks.lines ? question(shown) : console_pause_text(shown); }

/* a row of the text that has a question's words: anywhere in it */
bool askedIn(uint32_t row) {
    if (!s_asks.lines) return false;
    if (row == CONSOLE_PAUSE_MENU_ROW || row == CONSOLE_PAUSE_MENU_ROW + 2) return true;
    return row >= kFirst && row < kFirst + 2 * s_asks.count && !(row & 1);
}

void drawWords(uint32_t picture) {
    words(true);
    ps1::gpuDrawNow(picture);
    words(false);
}

/* the hidden picture from the shown one, in grey; a question's words stay (the shown picture is what is drawn now: pauseAsk) */
void greyPicture(uint32_t hidden) {
    alignas(4) uint16_t line[RENDER_WIDTH], written[RENDER_WIDTH];
    const uint32_t from = top(hidden ^ 1), to = top(hidden);
    for (uint32_t y = 0; y < RENDER_HEIGHT; y++) {
        ps1::gpuRead(line, 0, from + y, RENDER_WIDTH, 1);
        if (askedIn(y / 8)) {
            ps1::gpuRead(written, 0, to + y, RENDER_WIDTH, 1);
            mix(line, line, written, line, RENDER_WIDTH);
        } else {
            for (auto &pixel : line) pixel = grey(pixel);
        }
        render_upload_now(line, 0, to + y, RENDER_WIDTH, 1);
    }
}

/* the hidden picture from the frame that is shown */
void first(uint32_t hidden) {
    if (s_asks.lines) {
        drawWords(hidden);
        greyPicture(hidden);
        return;
    }
    constexpr uint32_t kTops[] = {2 * 8, kMenu, kMenu + 16};    /* PAUSE and the items */
    alignas(4) uint16_t plain[3][8][kWide], written[kWide], shown[kWide];
    const uint32_t from = top(hidden ^ 1), to = top(hidden);
    ps1::gpuDrawNow(hidden);
    for (uint32_t at = 0; at < 3; at++) ps1::gpuRead(plain[at][0], kLeft, to + kTops[at], kWide, 8);
    drawWords(hidden);
    for (uint32_t at = 0; at < 3; at++)
        for (uint32_t y = 0; y < 8; y++) {
            ps1::gpuRead(written, kLeft, to + kTops[at] + y, kWide, 1);
            ps1::gpuRead(shown, kLeft, from + kTops[at] + y, kWide, 1);
            mix(plain[at][y], plain[at][y], written, shown, kWide);
        }
    greyPicture(hidden);
    for (uint32_t at = 0; at < 3; at++) render_upload_now(plain[at][0], kLeft, to + kTops[at], kWide, 8);
}

/* and from the pause's own with the other choice: what lies under its words is drawn again */
void other(uint32_t hidden) {
    alignas(4) uint16_t plain[kItems][8][kWide], written[8][kWide];
    const uint32_t to = top(hidden);
    ps1::gpuDrawNow(hidden);
    for (uint32_t item = 0; item < kItems; item++) ps1::gpuRead(plain[item][0], kLeft, to + kMenu + 16 * item, kWide, 8);
    drawWords(hidden);
    for (uint32_t item = 0; item < kItems; item++) {
        ps1::gpuRead(written[0], kLeft, to + kMenu + 16 * item, kWide, 8);
        for (uint32_t y = 0; y < 8; y++) mix(plain[item][y], plain[item][y], written[y], plain[item][y], kWide);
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
    rumbleStop();
    console_pause_choice(choice);
    fiberYield();    /* (the frame's list went as this field began: now it is shown) */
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

int ps1::pauseAsk(const char *const *lines, int count, const char *const answers[2]) {
    constexpr uint32_t accept = ACTION_BIT(ACTION_ACCEPT) | ACTION_BIT(ACTION_START), up = ACTION_BIT(ACTION_UP), down = ACTION_BIT(ACTION_DOWN);
    int picked = -1;

    s_asks = {lines, answers, count, 0};
    soundPause();
    fiberYield();
    gpuWait();
    clear(true);
    gpuDrawNow(gpuHidden());
    gpuCopy(top(gpuHidden()), top(gpuHidden() ^ 1));
    first(gpuHidden());
    show();
    for (uint32_t held = accept; picked < 0 || (held & accept);) {
        fiberYield();
        const uint32_t pressed = padsPause(&held);
        if (picked >= 0) continue;    /* (held on it would pick in the menu below) */
        if (const int now = pressed & up ? 0 : pressed & down ? 1 : s_asks.choice; now != s_asks.choice) {
            s_asks.choice = now;
            other(gpuHidden());
            show();
        }
        if (pressed & accept) picked = s_asks.choice;
    }
    clear(false);
    s_asks.lines = nullptr;
    soundGoOn(false);
    return picked;
}
