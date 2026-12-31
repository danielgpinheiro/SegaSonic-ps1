/*
 *    test_run.cpp: test_run.hh
 *
 *    license:BSD-3-Clause
 */
#include "test_run.hh"

#ifdef PS1_TEST

#include <common/syscalls/syscalls.h>
#include <psyqo/alloc.h>
#include <psyqo/gpu.hh>

#include "cd.hh"
#include "fiber.hh"
#include "gpu.hh"
#include "platform.hh"
#include "sound.hh"
#include "stack.hh"

extern "C" {
#include "../test/input_script.h"
#include "../test/state_compact.h"
#include "../render/render.h"
#include "../sound/layer.h"
#include "video/native.h"
#include "console.h"

ps1_test_run ps1_test;
}

extern "C" {
extern uint32_t __arena_start[];
/* run.py --show writes a frame in the image: its picture is left at __arena_start and the run ends */
volatile uint32_t ps1_test_show = 0xFFFFFFFFu;
/* and run.py --paced 1 here: a frame a field, as the game is played, and the disc is not waited for */
volatile uint32_t ps1_test_paced = 0x50414345u;
/* run.py --pause: the frame after which the game is paused: EXIT chosen, CONTINUE again, and picked. With --show the run ends in the
   pause's step ps1_test_show, its picture at __arena_start */
volatile uint32_t ps1_test_pause = 0xFFFFFFFEu;
extern uint32_t ps1_test_cd_hits;    /* cd.cpp */
}

namespace ps1 {
extern uint32_t g_missing, g_missingFirst;    /* gpu.cpp */
}
static bool s_playing;
static uint16_t s_from;
static bool s_apart = true;    /* the hash or the disc took fields: until a frame waits for a blank again, the turns say nothing of the game */
static uint32_t s_disc;    /* the lines the disc had taken before the frame */
static constexpr uint32_t kRoom = 4;    /* sectors */
alignas(4) static uint8_t s_script[kRoom * 2048];
static uint32_t s_sectors, s_read, s_shift;    /* of the script, and the ones that were read; ps1_test.lines[frame >> s_shift] */

bool ps1::testOpen() {
    const uint32_t size = cdFileSize(DISC_TEST_SCRIPT);
    if (size == 0) return false;
    s_sectors = (size + 2047) / 2048;
    cdRead(DISC_TEST_SCRIPT, 0, s_sectors < kRoom ? s_sectors : kRoom, s_script);
    s_read = kRoom;
    if (!input_script_open(s_script, size)) stop(0x7E570002u, size);
    ps1_test.wanted = input_script_frames();
    while ((ps1_test.wanted - 1) >> s_shift >= sizeof ps1_test.lines) s_shift++;
    ps1_test.every = 32;
    while (ps1_test.wanted > ps1_test.every * 1024) ps1_test.every *= 2;
    ps1_test.magic = 0x52545353u;
    s_playing = true;
    if (ps1_test_paced != 1) gpuWaitForSprites();
    return true;
}

bool ps1::testPlays() { return s_playing; }

bool ps1::testCompares() { return s_playing && ps1_test_paced != 1; }

extern "C" void sound_log_event(const char *name, const unsigned *values, size_t count) {
    static uint32_t hash = 0x811C9DC5u;
    while (*name) hash = (hash ^ static_cast<uint8_t>(*name++)) * 0x01000193u;
    for (size_t i = 1; i < count; i++) hash = (hash ^ values[i]) * 0x01000193u;
    if (++ps1_test.sound_events % 128u == 0 && ps1_test.sound_events / 128u <= 1024) ps1_test.sound_hashes[ps1_test.sound_events / 128u - 1] = hash;
}

void ps1::testControls() {
    /* (a long script's next part: its time is the disc's) */
    constexpr uint32_t gone = (kRoom - 1) * 2048;
    if (s_read < s_sectors && input_script_next() >= s_script + gone) {
        const uint32_t more = s_sectors - s_read < kRoom - 1 ? s_sectors - s_read : kRoom - 1;
        __builtin_memcpy(s_script, s_script + gone, 2048);
        cdRead(DISC_TEST_SCRIPT, s_read, more, s_script + 2048);
        input_script_moved(-static_cast<int32_t>(gone));
        s_read += more;
    }
    input_script_frame();
}

void ps1::testFrame() {
    if (!s_playing) return;
    const uint32_t frame = ps1_test.frames;
    if (frame % ps1_test.every == 0) {
        const uint16_t from = lines();
        uint32_t parts[COMPACT_PARTS];
        ps1_test.hashes[frame / ps1_test.every] = state_compact_hash(parts);
        s_from = static_cast<uint16_t>(s_from + lines() - from);    /* (not the frame's) */
        s_apart = true;
    }
    ps1_test.frames = frame + 1;
}

/* 224 of a field's 263 lines are on the screen (gpuStart): the blank comes after the last, and a turn within the others is not seen */
static constexpr uint16_t kHidden = 263 - 224 - 1;
static bool s_timed;
static ps1_test_run::slow_frame s_last;

/* the pictures have turned: how the last frame's came to the screen */
static void turned() {
    using namespace ps1;
    static uint32_t before;
    static uint16_t blank;    /* the line the last vertical blank came at: known when a frame waited for it, and each is 263 after the one before */
    const uint32_t field = g_gpu->getFrameCount(), fields = field - before;
    const uint16_t now = lines(), turn = static_cast<uint16_t>(now - blank - fields * 263);
    before = field;
    blank = static_cast<uint16_t>(blank + fields * 263);
    const bool waited = turn < 3 || turn > 263, apart = s_apart || s_last.disc || !s_last.shown;
    if (waited || !s_timed) blank = now;
    s_apart = apart && !waited;
    if (!s_timed) return;
    s_timed = false;
    s_last.turn = turn > 263 ? 0 : turn;
    s_last.fields = static_cast<uint8_t>(fields < 255 ? fields : 255);
    s_last.busy = gpuBusy();
    const bool counts = !apart, seen = counts && (fields > 1 || s_last.turn > kHidden);
    ps1_test.seen += seen;
    ps1_test.unfinished += counts && s_last.busy;
    if (!seen && !(counts && s_last.busy)) return;
    if (ps1_test.slow_count < sizeof ps1_test.slow / sizeof *ps1_test.slow) ps1_test.slow[ps1_test.slow_count] = s_last;
    ps1_test.slow_count++;
}

/* the game waits again: how long the frame took whose list was made */
static void timed() {
    using namespace ps1;
    const uint32_t frame = ps1_test.frames, disc = g_cd.lines - s_disc;
    const uint32_t took = static_cast<uint16_t>(static_cast<uint16_t>(lines() - s_from) - disc);
    if (frame >= ps1_test.wanted) return;
    const auto most = [frame](uint8_t *of, uint32_t value) {
        if (value > 255) value = 255;
        if (value > of[frame >> s_shift]) of[frame >> s_shift] = static_cast<uint8_t>(value);
    };
    most(ps1_test.lines, took);
    most(ps1_test.draw, g_drawLines);
    ps1_test.most = took > ps1_test.most ? took : ps1_test.most;
    ps1_test.over += took > 263;
    s_last = {frame, static_cast<uint16_t>(took), static_cast<uint16_t>(g_drawLines), static_cast<uint16_t>(disc), 0, 0, 0, video_state.settings.display_on, static_cast<uint8_t>(render_set())};
    s_timed = true;
    ps1_test.draw_most = g_drawLines > ps1_test.draw_most ? g_drawLines : ps1_test.draw_most;
    if (static uint32_t late; late != render_counts.sprites_late) {
        late = render_counts.sprites_late;
        ps1_test.late_at = frame;
    }
}

static void over() {
    using namespace ps1;
    ps1_test.stack_free = stackFree();
    ps1_test.fiber_free = fiberStackFree();
    ps1_test.heap_used = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(psyqo_heap_end()) - reinterpret_cast<uintptr_t>(psyqo_heap_start()));
    ps1_test.cd_lines = g_cd.lines;
    ps1_test.cd_sectors = g_cd.sectors;
    ps1_test.cd_skipped = g_cd.skipped;
    ps1_test.cd_retried = g_cd.retried;
    ps1_test.cd_errors = g_cd.errors;
    ps1_test.cd_bad = g_cd.bad;
    ps1_test.cd_hits = ps1_test_cd_hits;
    ps1_test.late = render_counts.sprites_late;
    ps1_test.missing = render_counts.sprites_missing + render_counts.tiles_missing;
    ps1_test.full = render_counts.packets_full + render_counts.uploads_full + render_counts.list_full + render_counts.cache_full;
    ps1_test.sound_missing = sound_counts.missing;
    ps1_test.sound_tails = sound_counts.tails;
    ps1_test.sound_lost = g_soundTime.lost;
    ps1_test.sound_spent = g_soundTime.spent;
    ps1_test.sound_longest = g_soundTime.longest;
    ps1_test.done = 1;
    ramsyscall_printf("SEGA TEST done, %u frames\n", static_cast<unsigned>(ps1_test.frames));
    if (ps1::g_missing)
        ramsyscall_printf("SEGA TEST the last %s missing: %07x, the first in frame %u\n", ps1::g_missing >> 31 ? "sprite" : "tile",
                          static_cast<unsigned>(ps1::g_missing & 0x7FFFFFFFu), static_cast<unsigned>(ps1::g_missingFirst));
    if (sound_counts.missing)
        ramsyscall_printf("SEGA TEST the last note missing: %05x, %u batches after the set changed\n", static_cast<unsigned>(sound_counts.missing_what),
                          static_cast<unsigned>(sound_counts.missing_after));
}

static uint32_t s_step;

bool ps1::testPauses() { return s_playing; }

bool ps1::testWantsPause() { return s_playing && ps1_test.frames == ps1_test_pause; }

uint32_t ps1::testPause(uint32_t *held) {
    const uint32_t step = s_step++;
    *held = step >= 12 && step < 16 ? ACTION_BIT(ACTION_ACCEPT) : 0;
    return step == 4 ? ACTION_BIT(ACTION_DOWN) : step == 8 ? ACTION_BIT(ACTION_UP) : step == 12 ? ACTION_BIT(ACTION_ACCEPT) : 0;
}

void ps1::testPauseShown() {
    if (!s_playing || s_step != ps1_test_show) return;
    gpuPictureHash(gpuHidden() ^ 1u, __arena_start);
    ps1_test.done = 1;
    for (;;) {
    }
}

bool ps1::testFrames(void (*frame)()) {
    if (!s_playing) return false;
    if (ps1_test_paced == 1) {
        if (ps1_test.done) return true;
        turned();
        gpuSend(g_gpu->getParity() ^ 1u);
        s_disc = g_cd.lines;
        s_from = lines();
        g_drawLines = 0;
        frame();
        timed();
        if (ps1_test.frames >= ps1_test.wanted) over();
        return true;
    }
    for (const uint16_t from = lines(); static_cast<uint16_t>(lines() - from) < 240 && !ps1_test.done;) {
        static uint32_t picture;
        const uint32_t at = g_drawFrame;
        /* the last frame's list, drawn to its end; now and then its picture's hash */
        if (gpuSend(picture ^ 1u) && at % ps1_test.every == 0 && at / ps1_test.every < 1024) ps1_test.pictures[at / ps1_test.every] = gpuPictureHash(picture, nullptr);
        if (at == ps1_test_show && ps1_test_pause == 0xFFFFFFFEu) {
            gpuPictureHash(picture, __arena_start);
            ps1_test.done = 1;
            for (;;) {
            }
        }
        gpuWait();
        picture ^= 1u;
        s_disc = g_cd.lines;
        s_from = lines();
        g_drawLines = 0;
        frame();
        timed();
        if (ps1_test.frames >= ps1_test.wanted) over();
    }
    return true;
}

#endif
