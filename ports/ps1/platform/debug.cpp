/*
 *    debug.cpp: debug.hh
 *
 *    license:BSD-3-Clause
 */
#include "debug.hh"

#ifdef PS1_DEBUG

#include "cd.hh"
#include "pads.hh"
#include "platform.hh"
#include "sound.hh"
#include "text.hh"

extern "C" {
#include "../render/sprites.h"
#include "../render/store.h"
extern uint8_t __room_end[];
}

namespace ps1 {
struct {
    uint32_t shown, ram, vram, spu;    /* the last second's; KB */
} g_debug;
}

namespace {

constexpr uint32_t kTogether = 3u << 8;    /* L2, R2 (psyqo::AdvancedPad's bits) */
constexpr int kLines = 5, kColumns = 15, kPitch = 8, kMargin = 2;
constexpr int kWidth = kColumns * ps1::kLetterWidth - 1 + 2 * kMargin, kHeight = kLines * kPitch - 1 + 2 * kMargin;
constexpr int kLeft = 304 - kWidth, kTop = 16;
constexpr uint32_t kSpuFirst = 0x1000;     /* the capture buffers are below */

bool s_hidden, s_held;
uint32_t s_pictures, s_since, s_waited, s_blocks, s_roomLeft;
char s_text[kLines][kColumns + 1];

/* 'name', then the number at the right end of what is left of 'width', then the most */
void line(char *to, const char *name, uint32_t number, uint32_t width, const char *of) {
    while (*name) *to++ = *name++;
    for (uint32_t i = width; i-- > 0; number /= 10) to[i] = number || i == width - 1 ? static_cast<char>('0' + number % 10) : ' ';
    to += width;
    while (*of) *to++ = *of++;
    *to = 0;
}

void count(uint32_t fields) {
    auto &now = ps1::g_debug;
    now.shown = (s_pictures * 60 + fields / 2) / fields;
    /* all but the blocks that are empty yet and what a stage leaves of the room */
    const uint32_t taken = store_taken() * STORE_BLOCK, left = s_blocks > taken ? s_blocks - taken : 0;
    now.ram = (2048u * 1024 - left - s_roomLeft + 512) / 1024;
    now.vram = (2 * RENDER_WIDTH * 256 * 2 + sprites_cells_taken() * 128 + 512) / 1024;
    now.spu = (ps1::g_soundEnd - kSpuFirst + 512) / 1024;
    line(s_text[0], "FPS ", now.shown, 2, "/60");
    line(s_text[1], "RAM ", now.ram, 4, "/2048K");
    line(s_text[2], "VRAM ", now.vram, 4, "/1024K");
    line(s_text[3], "SPU ", now.spu, 3, "/508K");
    /* what the disc did wrong since the start: sectors skipped, the drive's errors and silences, sums that were wrong */
    const auto two = [](uint32_t of) { return of < 99 ? of : 99u; };
    line(s_text[4], "CD S", two(ps1::g_cd.skipped), 2, " E");
    line(s_text[4] + 8, "", two(ps1::g_cd.retried > ps1::g_cd.bad ? ps1::g_cd.retried - ps1::g_cd.bad : 0), 2, " C");
    line(s_text[4] + 12, "", two(ps1::g_cd.bad), 2, "");
}

}  // namespace

void ps1::debugArena(uint32_t blocks) { s_blocks = blocks; }

void ps1::debugRoom(const uint8_t *end, bool title) { s_roomLeft = title ? 0 : static_cast<uint32_t>(__room_end - end); }

void ps1::debugShown() { s_pictures++; }

void ps1::debugFrame() {
    const bool both = (padsHeld() & kTogether) == kTogether;
    if (both && !s_held) s_hidden = !s_hidden;
    s_held = both;
    const uint32_t now = g_gpu->getFrameCount(), waited = g_cd.lines;
    if (waited - s_waited > 263) {    /* a load: the second starts again */
        s_waited = waited;
        s_since = now;
        s_pictures = 0;
    } else if (now - s_since >= 60) {
        count(now - s_since);
        s_waited = waited;
        s_since = now;
        s_pictures = 0;
    }
}

void ps1::debugAdd(uint32_t picture) {
    if (s_hidden || !s_text[0][0] || !packet_room(12)) return;
    strand added;
    overStart(added, picture);
    uint32_t *const box = packet_add(&added, 3);
    box[0] = 0x60000000u;
    box[1] = XY(kLeft, kTop);
    box[2] = XY(kWidth, kHeight);
    for (int i = 0; i < kLines; i++) textAdd(added, s_text[i], kLeft + kMargin, kTop + kMargin + i * kPitch, i == 0 && g_debug.shown < 59 ? 0x00F0F0 : 0xF0F0F0);
    overEnd(added);
}

#endif
