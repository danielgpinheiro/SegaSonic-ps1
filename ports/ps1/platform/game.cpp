/*
 *    game.cpp: the game on the machine: its fiber, its hooks, the stages' data from the disc
 *
 *    license:BSD-3-Clause
 */
#include "card.hh"
#include "cd.hh"
#include "debug.hh"
#include "fiber.hh"
#include "gpu.hh"
#include "pads.hh"
#include "pause.hh"
#include "platform.hh"
#include "rumble.hh"
#include "sound.hh"
#include "test_run.hh"

extern "C" {
#include "console.h"
#include "game/platform.h"
#include "game/port.h"

/* by stage, then the title's (made by the link: tools/ps1/exe/link.py) */
extern const struct {
    uint8_t *start, *end;
    uint32_t file;
} ps1_stages[];
}

namespace {

uint32_t s_loaded = ~0u;    /* the file in the stages' room */
bool s_title_over;          /* the title's block is over that one's end */

bool s_leaves;              /* the pause's EXIT was picked: the game starts again at the main menu */

/* The field is waited for here, between a frame's picture and the pads: what is pressed is read as the field starts, the logic has it at
   once and the list it makes goes to the GPU a field later. The game's own end of a frame comes after the pads: waiting there, they
   would lie for a field before the logic looked at them */
void (*s_picture)();

void frameShown() {
    if (s_picture) s_picture();
    ps1::fiberYield();
}

void frameDone() {
    ps1::testFrame();
    if ((ps1::padsWantPause() || ps1::testWantsPause()) && ps1::pauseRun()) {
        s_leaves = true;
        ps1::fiberYield();    /* (it does not come back) */
    }
    ps1::cardFrame();
}

void play() {
    game_power_on();
    ps1::cardLoad();
    game_run();
}

/* (as the PC's restart, ports/sdl/main.c) */
void playAgain() {
    uint8_t saved[GAME_SAVED_BYTES];
    game_saved_get(saved);
    game_restart();
    game_saved_put(saved, sizeof saved);
    console_menu_power_on();
    ps1::soundGoOn(true);
    game_run();
}

}  // namespace

extern "C" {

/* the stage's code, then its data. Its first part is the floors, which the game started on the title still reads: the title's
   block goes at the end of the room */
void platform_stage_start(uint32_t stage) {
    const auto &of = ps1_stages[stage];

    if (stage == PLATFORM_TITLE) {
        if (s_title_over) return;
        s_title_over = true;
    } else {
        if (s_loaded == of.file && !s_title_over) return;
        s_loaded = of.file;
        s_title_over = false;
    }
    ps1::cdRead(of.file, 0, (static_cast<uint32_t>(of.end - of.start) + 2047) / 2048, of.start);
    psyqo::Kernel::flushCache();
    ps1::debugRoom(of.end, stage == PLATFORM_TITLE);
}

/* the data were linked with the program */
void game_tables_attach(void) {}

void function_not_here(void) { ps1::stop(0xF0F0F0F0u, s_loaded); }
}

void ps1::gameStart() {
    game_hooks.controls_update = testOpen() ? testControls : padsFrame;
    game_hooks.frame_done = frameDone;
    console_ps1_lines = !testPlays();
    gpuStart();
    s_picture = game_hooks.frame_shown;
    game_hooks.frame_shown = frameShown;
    fiberStart(play);
}

void ps1::gameFrame() {
    debugFrame();
    soundWatch();
    if (!testPlays()) {
        soundVolume(console_window_settings.volume);
        rumbleField();
    }
    if (s_leaves) {
        s_leaves = false;
        fiberStart(playAgain);
    }
    if (testFrames(fiberResume)) return;
    /* (psyqo has just turned the pictures: with parity 0 it shows the lower one) */
    gpuSend(g_gpu->getParity() ^ 1u);
    fiberResume();
}
