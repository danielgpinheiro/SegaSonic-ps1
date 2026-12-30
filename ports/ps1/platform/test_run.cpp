/*
 *    test_run.cpp: test_run.hh
 *
 *    license:BSD-3-Clause
 */
#include "test_run.hh"

#ifdef PS1_TEST

#include <common/syscalls/syscalls.h>
#include <psyqo/alloc.h>

#include "cd.hh"
#include "fiber.hh"
#include "platform.hh"
#include "stack.hh"

extern "C" {
#include "../test/input_script.h"
#include "../test/state_compact.h"

ps1_test_run ps1_test;
}

static bool s_playing;
static uint16_t s_from;
static uint32_t s_disc;    /* the lines the disc had taken before the frame */
alignas(4) static uint8_t s_script[10 * 1024];

bool ps1::testOpen() {
    const uint32_t size = cdFileSize(DISC_TEST_SCRIPT);
    if (size == 0) return false;
    if (size > sizeof s_script) stop(0x7E570001u, size);
    cdRead(DISC_TEST_SCRIPT, 0, (size + 2047) / 2048, s_script);
    if (!input_script_open(s_script, size)) stop(0x7E570002u, size);
    ps1_test.wanted = input_script_frames();
    if (ps1_test.wanted > sizeof ps1_test.lines / 2) stop(0x7E570003u, ps1_test.wanted);
    ps1_test.magic = 0x52545353u;
    s_playing = true;
    return true;
}

void ps1::testControls() { input_script_frame(); }

void ps1::testFrame() {
    if (!s_playing) return;
    const uint32_t frame = ps1_test.frames, disc = g_cd.lines - s_disc;
    ps1_test.lines[frame] = static_cast<uint16_t>(static_cast<uint16_t>(lines() - s_from) - disc);
    if (frame % PS1_TEST_EVERY == 0) {
        uint32_t parts[COMPACT_PARTS];
        ps1_test.hashes[frame / PS1_TEST_EVERY] = state_compact_hash(parts);
    }
    ps1_test.frames = frame + 1;
}

bool ps1::testFrames(void (*frame)()) {
    if (!s_playing) return false;
    for (const uint16_t from = lines(); static_cast<uint16_t>(lines() - from) < 240 && !ps1_test.done;) {
        s_disc = g_cd.lines;
        s_from = lines();
        frame();
        if (ps1_test.frames < ps1_test.wanted) continue;
        ps1_test.stack_free = stackFree();
        ps1_test.fiber_free = fiberStackFree();
        ps1_test.heap_used = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(psyqo_heap_end()) - reinterpret_cast<uintptr_t>(psyqo_heap_start()));
        ps1_test.cd_lines = g_cd.lines;
        ps1_test.cd_sectors = g_cd.sectors;
        ps1_test.cd_skipped = g_cd.skipped;
        ps1_test.cd_retried = g_cd.retried;
        ps1_test.done = 1;
        ramsyscall_printf("SEGA TEST done, %u frames\n", static_cast<unsigned>(ps1_test.frames));
    }
    return true;
}

#endif
