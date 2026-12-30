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
#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>

#include "cd.hh"
#include "platform.hh"
#include "stack.hh"

extern "C" {
#include "../render/render.h"
#include "console.h"
#include "game/port.h"
#include "video/native.h"

extern uint8_t __arena_start[], __arena_end[];
}

namespace {

constexpr uint32_t kUnpackBytes = 45056;     /* more than the largest sprite's 43,440 */
constexpr uint32_t kPacketsLeast = 4096, kPacketsMost = 16384;    /* words */

bool s_loaded;               /* some set is */
uint32_t s_picture;          /* the one the next list is for */
bool s_pending;              /* a list is made and not sent */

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

void blackPictures() {
    ps1::gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    for (uint32_t y = 0; y < 512; y += 256) {
        command(0x02000000u);
        command(y << 16);
        command(RENDER_HEIGHT << 16 | RENDER_WIDTH);
    }
}

uint32_t sectors(uint32_t bytes) { return (bytes + 2047) / 2048; }

void setLoad() {
    if (!render_set_changes(!s_loaded)) return;
    const uint32_t wanted = render_set();
    s_loaded = true;
    s_pending = false;
    blackPictures();

    const uint32_t room = static_cast<uint32_t>(__arena_end - __arena_start);
    const uint32_t tiles = sectors(ps1::cdFileSize(DISC_TILES(wanted)));
    ps1::cdRead(DISC_TILES(wanted), 0, tiles, __arena_start);
    render_tiles_set(__arena_start, __arena_start + tiles * 2048);

    /* the sprites, as many as there is room for; the lists get what they leave */
    const uint32_t most = (room - kUnpackBytes - 2 * 4 * kPacketsLeast) / 2048;
    uint32_t count = sectors(ps1::cdFileSize(DISC_SPR(wanted)));
    count = count > most ? most : count;
    ps1::cdRead(DISC_SPR(wanted), 0, count, __arena_start);
    uint8_t *const after = __arena_start + count * 2048;
    uint32_t words = (room - count * 2048 - kUnpackBytes) / 8;
    words = words > kPacketsMost ? kPacketsMost : words;
    render_memory(reinterpret_cast<uint32_t *>(after + kUnpackBytes), words, after, kUnpackBytes);
    render_sprites_set(__arena_start, count * 2048);
}

void shown() {
    setLoad();
    const uint16_t from = ps1::lines();
    render_picture(static_cast<int>(s_picture), console_bitmap_hidden());
    ps1::g_drawLines = static_cast<uint16_t>(ps1::lines() - from);
    ps1::g_drawFrame = static_cast<uint32_t>(game_frames());
    s_pending = true;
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

void ps1::gpuStart() {
    if (!cdFileSize(DISC_SPR(RENDER_SCENES))) return;
    render_power_on();
    game_hooks.frame_shown = shown;
    game_hooks.sprites_due = render_sprites_due;
    /* 224 of the 240 lines psyqo shows: palettes lie under each picture */
    psyqo::Hardware::GPU::Ctrl = 0x07000000u | 24u | 248u << 10;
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

uint32_t ps1::gpuPictureHash(uint32_t picture, uint32_t *keep) {
    uint32_t hash = 0x811C9DC5u;
    gpuWait();
    psyqo::Hardware::GPU::Ctrl = 0x04000000;
    command(0xC0000000u);
    command((picture ? RENDER_PICTURE_Y : 0) << 16);
    command(RENDER_HEIGHT << 16 | RENDER_WIDTH);
    psyqo::Hardware::GPU::Ctrl = 0x04000003;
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
extern "C" void render_missing(bool, uint32_t) {}
