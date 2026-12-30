/*
 *    gpu.cpp: gpu.hh
 *
 *    license:BSD-3-Clause
 *    The renderer (ports/ps1/render) makes a frame's list while the game's frame runs; the next field sends it, for the picture that
 *    is not shown then, while the game makes the following one. The list does not go through psyqo: DMA channel 2 reads it at once.
 *    Everything here waits for the GPU and that channel before it uses them.
 */
#include "gpu.hh"

#include <common/hardware/dma.h>
#include <psyqo/hardware/cpu.hh>
#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>

#include "cd.hh"
#include "platform.hh"
#include "prompts.hh"
#include "sound.hh"
#include "stack.hh"
#include "test_run.hh"

extern "C" {
#include "../render/render.h"
#include "../render/store.h"
#include "console.h"
#include "game/port.h"
#include "video/native.h"

extern uint8_t __arena_start[], __arena_end[];
}

namespace {

constexpr uint32_t kIndexSectors = 12;       /* the most a set's index takes */
constexpr uint32_t kReadBlocks = 4;          /* in one read while the game goes on */

bool s_loaded;               /* some set is */
bool s_allSongs;             /* the scenes' set has every song */
uint32_t s_picture;          /* the one the next list is for: the one that is shown now */
bool s_pending;              /* a list is made and not sent */
uint32_t s_sprites;          /* the file of the set's sprites */
enum class Reading : uint8_t { NOTHING, BLOCKS, INDEX, LOST };
Reading s_reading;           /* some of its blocks, or a frame of the file with all of them, in two steps (store_lost) */
alignas(4) uint8_t s_allHead[2048], s_allIndex[2048];
uint32_t s_lostKey, s_lostPlace;
uint8_t *s_lostSlot;

bool busy() { return (DMA_CTRL[DMA_GPU].CHCR & 0x01000000u) || !(psyqo::Hardware::GPU::Ctrl & (1u << 26)); }

void command(uint32_t word) {
    while (!(psyqo::Hardware::GPU::Ctrl & (1u << 28))) {
    }
    psyqo::Hardware::GPU::Data = word;
}

void upload(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const uint32_t words = (w * h + 1) / 2;    /* (the GPU waits for whole words) */
    const uint32_t *at = static_cast<const uint32_t *>(from);
    ps1::gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    command(0xA0000000u);
    command(y << 16 | x);
    command(h << 16 | w);
    /* blocks of 16 words by DMA, what is left by the CPU */
    if (const uint32_t blocks = words / 16) {
        psyqo::Hardware::GPU::Ctrl = 0x04000002;
        DMA_CTRL[DMA_GPU].MADR = reinterpret_cast<uintptr_t>(at) & 0xffffffu;
        DMA_CTRL[DMA_GPU].BCR = blocks << 16 | 16;
        psyqo::Kernel::dmaReleaseBarrier();
        DMA_CTRL[DMA_GPU].CHCR = 0x01000201;
        while (DMA_CTRL[DMA_GPU].CHCR & 0x01000000u) {
        }
        at += blocks * 16;
        psyqo::Hardware::GPU::Ctrl = 0x04000000;
    }
    for (uint32_t i = words & ~15u; i < words; i++) command(*at++);
}

void readStart(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    ps1::gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    command(0xC0000000u);
    command(y << 16 | x);
    command(h << 16 | w);
    psyqo::Hardware::GPU::Ctrl = 0x04000003;
}

void blackPictures() {
    ps1::gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    for (uint32_t y = 0; y < 512; y += 256) {
        command(0x02000000u);
        command(y << 16);
        command(RENDER_HEIGHT << 16 | RENDER_WIDTH);
    }
}

/* a set is read, or what a stage begins with, the pictures black: after half a second eight dots turn at the bottom right, a step each tenth */
uint16_t s_signLine;
uint32_t s_signLines;

void sign() {
    static const uint8_t places[8][2] = {{6, 0}, {10, 2}, {12, 6}, {10, 10}, {6, 12}, {2, 10}, {0, 6}, {2, 2}};
    const uint16_t now = ps1::lines();
    const uint32_t before = s_signLines;
    s_signLines += static_cast<uint16_t>(now - s_signLine);
    s_signLine = now;
    const uint32_t step = s_signLines / 1573;
    if (step < 5 || step == before / 1573) return;
    ps1::gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    for (uint32_t dot = 0; dot < 8; dot++) {
        const uint32_t age = (step - dot) & 7, bright = age < 6 ? 28 - 4 * age : 4, two = (bright << 10 | bright << 5 | bright) * 0x10001u;
        for (uint32_t y = 0; y < 512; y += 256) {
            command(0xA0000000u);
            command((y + 196 + places[dot][1]) << 16 | (292 + places[dot][0]));
            command(2u << 16 | 2u);
            command(two);
            command(two);
        }
    }
}

void signOn() {
    if (!s_signLines) s_signLine = ps1::lines();
    ps1::cdWaitHook(sign);
}

void signOff() {
    ps1::cdWaitHook(nullptr);
    if (s_signLines / 1573 >= 5) blackPictures();
    if (video_state.settings.display_on) s_signLines = 0;
}

uint32_t sectors(uint32_t bytes) { return (bytes + 2047) / 2048; }

void lostStart(uint32_t key) {
    s_lostKey = key;
    ps1::cdStart(DISC_SPR_ALL, store_all_sector(s_allHead, key), 1, s_allIndex);
    s_reading = Reading::INDEX;
}

void blocksFinish() {
    if (s_reading == Reading::NOTHING) return;
    ps1::cdFinish();
    const Reading done = s_reading;
    s_reading = Reading::NOTHING;
    if (done == Reading::BLOCKS) {
        store_arrived();
    } else if (done == Reading::INDEX) {
        s_lostPlace = store_all_place(s_allIndex, s_lostKey);
        if (s_lostPlace) return;
        /* (a frame the same with its transparent pens and without is kept once) */
        if (s_lostKey & 2) return lostStart(s_lostKey & ~2u);
        store_lost_arrived(0, false);
    } else {
        const auto *const frame = reinterpret_cast<const struct store_frame *>(s_lostSlot + s_lostPlace % 2048);
        const uint32_t bytes = static_cast<uint32_t>(store_pixels(frame) - s_lostSlot) + (frame->size & 0x7FFFu);
        store_lost_arrived(s_lostPlace % 2048, bytes <= STORE_BLOCK);
        s_lostPlace = 0;
    }
}

/* the next step to a frame the set has not; false: there is none to do */
bool lostNext() {
    if (s_lostPlace) {
        if (!(s_lostSlot = store_lost_slot())) return false;
        const uint32_t from = s_lostPlace / 2048, left = sectors(ps1::cdFileSize(DISC_SPR_ALL)) - from;
        ps1::cdStart(DISC_SPR_ALL, from, left < STORE_SECTORS ? left : STORE_SECTORS, s_lostSlot);
        s_reading = Reading::LOST;
        return true;
    }
    if (!store_lost_key()) return false;
    lostStart(store_lost_key());
    return true;
}

/* (the scenes' own sounds are few, to be read soon between two stages; OPTIONS > SOUND TEST may ask for any song, and the title then
   plays it: the scenes are loaded again with all of them, the picture standing meanwhile) */
void setLoad() {
    const bool changes = render_set_changes(!s_loaded);
    if (changes) {
        s_allSongs = false;
    } else if (render_set() == RENDER_SCENES && !s_allSongs && ps1::soundLacks()) {
        s_allSongs = true;
    } else {
        return;
    }
    const uint32_t wanted = render_set();
    s_loaded = true;
    s_pending = false;
    blocksFinish();
    blocksFinish();    /* (the first may have started another) */
    s_lostPlace = 0;
    if (changes) {
        blackPictures();
        signOn();
    }

    const uint32_t tiles = sectors(ps1::cdFileSize(DISC_TILES(wanted)));
    ps1::cdRead(DISC_TILES(wanted), 0, tiles, __arena_start);
    render_tiles_set(__arena_start, __arena_start + tiles * 2048);

    /* the songs, the lists and the room to unpack in; the packed sprites get the rest, whole or as blocks (store.h) */
    uint32_t words, unpack;
    render_memory_needs(wanted, &words, &unpack);
    uint8_t *const end = __arena_end - ps1::soundSet(s_allSongs ? DISC_SOUND_ALL : DISC_SOUND(wanted), __arena_start, __arena_end);
    uint8_t *const lists = end - words * 8;
    render_memory(reinterpret_cast<uint32_t *>(lists), words, lists - unpack, unpack);
    const uint32_t room = static_cast<uint32_t>(lists - unpack - __arena_start);

    s_sprites = DISC_SPR(render_sprite_set());
    const uint32_t all = sectors(ps1::cdFileSize(s_sprites)), first = all < kIndexSectors ? all : kIndexSectors;
    ps1::cdRead(s_sprites, 0, first, __arena_start);
    const uint32_t index = store_index_bytes(__arena_start);
    psyqo::Kernel::assert(index <= kIndexSectors * 2048, "the sprites' index");
    if (all * 2048 <= room) {
        if (all > first) ps1::cdRead(s_sprites, first, all - first, __arena_start + first * 2048);
        store_open(__arena_start, __arena_start + index, (room - index) / STORE_BLOCK, true);
    } else {
        store_open(__arena_start, __arena_start + index, (room - index) / STORE_BLOCK, false);
    }
}

void blocksStart(const store_read &read) {
    const uint32_t left = sectors(ps1::cdFileSize(s_sprites)) - read.sector, count = read.blocks * STORE_SECTORS;
    ps1::cdStartParts(s_sprites, read.sector, count < left ? count : left, read.to, STORE_SECTORS);
    s_reading = Reading::BLOCKS;
}

/* a frame's look at the disc: what was read is there, the next is asked for */
void blocksFrame() {
    store_read read;
    if (s_reading != Reading::NOTHING) {
        psyqo::Kernel::Internal::pumpCallbacks();
        if (ps1::cdDone()) blocksFinish();
    }
    if (!video_state.settings.display_on) {
        /* nothing is shown: what this place of the stage wants may be waited for */
        signOn();
        blocksFinish();
        store_frame(static_cast<uint32_t>(game_frames()), render_route(), render_characters());
        while (store_next(&read, STORE_READ, true)) {
            blocksStart(read);
            blocksFinish();
        }
    } else if (s_reading == Reading::NOTHING && !lostNext() && store_next(&read, kReadBlocks, false)) {
        blocksStart(read);
    }
}

void shown() {
    setLoad();
    blocksFrame();
    signOff();
    const uint16_t from = ps1::lines();
    render_picture(static_cast<int>(s_picture), console_bitmap_hidden());
    ps1::promptsAdd(s_picture);
    ps1::g_drawLines = static_cast<uint16_t>(ps1::lines() - from);
    ps1::g_drawFrame = static_cast<uint32_t>(game_frames());
    s_pending = true;
}

/* (a test without pictures) */
void shownNot() {
    static bool some;
    if (!render_set_changes(!some)) return;
    some = true;
    ps1::soundSet(DISC_SOUND(render_set()), __arena_start, __arena_end);
}

}  // namespace

namespace ps1 {
uint32_t g_drawLines, g_drawFrame;
}

extern "C" void render_upload_now(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { upload(from, x, y, w, h); }

void ps1::gpuWait() {
    while (busy()) {
    }
}

/* psyqo is told of each end of the GPU's DMA: it puts an empty entry in its queue of 32 callbacks, whose oldest is lost when it is full
   (a disc read's end, in a frame with many uploads), and turns the DMA's direction back while the next one may run. No picture goes
   through psyqo, so its interrupts are off (channels 2 and 6) */
static void interruptsOff() {
    psyqo::Kernel::fastEnterCriticalSection();
    psyqo::Hardware::CPU::DICR = psyqo::Hardware::CPU::DICR & ~(0x7F000000u | 1u << 18 | 1u << 22);
    psyqo::Kernel::fastLeaveCriticalSection();
}

void ps1::gpuStart() {
    interruptsOff();
    soundStart(__arena_start, !testCompares());
    if (!cdFileSize(DISC_SPR(RENDER_SCENES))) {
        game_hooks.frame_shown = shownNot;
        return;
    }
    render_power_on();
    cdRead(DISC_SPR_ALL, 0, 1, s_allHead);
    game_hooks.frame_shown = shown;
    game_hooks.sprites_due = render_sprites_due;
    /* 224 of the 240 lines psyqo shows: palettes lie under each picture */
    psyqo::Hardware::GPU::Ctrl = 0x07000000u | 24u | 248u << 10;
}

/* for the tests: every block there in the frame that asks for it */
void ps1::gpuWaitForSprites() {
    store_wait([] {
        store_read read;
        blocksFinish();
        if (s_reading != Reading::NOTHING || lostNext()) {
            blocksFinish();
        } else if (store_next(&read, 1, false)) {
            blocksStart(read);
            blocksFinish();
        }
    });
}

bool ps1::gpuSend(uint32_t next) {
    s_picture = next;
    if (!s_pending) return false;
    s_pending = false;
    const render_made *const made = render_taken();
    for (uint32_t i = 0; i < made->upload_count; i++) {
        const auto &one = made->uploads[i];
        upload(one.from, one.x, one.y, one.w, one.h);
    }
    gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000002;
    DMA_CTRL[DMA_GPU].MADR = reinterpret_cast<uintptr_t>(made->list) & 0xffffffu;
    psyqo::Kernel::dmaReleaseBarrier();
    DMA_CTRL[DMA_GPU].CHCR = 0x01000401;
    return true;
}

/* (a list is made for the picture that is shown meanwhile: it is hidden by the time the list goes) */
uint32_t ps1::gpuHidden() { return s_picture ^ 1u; }

void ps1::gpuDrawNow(uint32_t picture) {
    render_picture(static_cast<int>(picture), console_bitmap_hidden());
    s_pending = true;
    gpuSend(s_picture);
    gpuWait();
}

void ps1::gpuRead(uint16_t *to, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t *at = reinterpret_cast<uint32_t *>(to);
    readStart(x, y, w, h);
    for (uint32_t i = 0; i < w * h / 2; i++) {
        while (!(psyqo::Hardware::GPU::Ctrl & (1u << 27))) {
        }
        *at++ = psyqo::Hardware::GPU::Data;
    }
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
}

void ps1::gpuCopy(uint32_t from, uint32_t to) {
    gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    command(0x80000000u);
    command(from << 16);
    command(to << 16);
    command(RENDER_HEIGHT << 16 | RENDER_WIDTH);
}

uint32_t ps1::gpuPictureHash(uint32_t picture, uint32_t *keep) {
    uint32_t hash = 0x811C9DC5u;
    readStart(0, picture ? RENDER_PICTURE_Y : 0, RENDER_WIDTH, RENDER_HEIGHT);
    for (uint32_t i = 0; i < RENDER_WIDTH * RENDER_HEIGHT / 2; i++) {
        while (!(psyqo::Hardware::GPU::Ctrl & (1u << 27))) {
        }
        const uint32_t word = psyqo::Hardware::GPU::Data;
        if (keep) *keep++ = word;
        hash = (hash ^ (word & 0x7FFF7FFFu)) * 0x01000193u;
    }
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    return hash;
}
#ifdef PS1_TEST
namespace ps1 {
uint32_t g_missing, g_missingFirst;    /* the last one, its highest bit for a sprite; the first one's frame */
}
extern "C" void render_missing(bool sprite, uint32_t which) {
    if (!ps1::g_missing) ps1::g_missingFirst = static_cast<uint32_t>(game_frames());
    ps1::g_missing = which | (sprite ? 0x80000000u : 0);
}
#else
extern "C" void render_missing(bool, uint32_t) {}
#endif
