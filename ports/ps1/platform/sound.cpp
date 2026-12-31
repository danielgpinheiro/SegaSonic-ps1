/*
 *    sound.cpp: sound.hh
 *
 *    license:BSD-3-Clause
 *    Root counter 2 counts the CPU's clock / 8 and goes round freely: its interrupt's target is put where the next batch of the sound
 *    program is due, or a note before it, so what one is late by the next is not. The BIOS calls us first of all at an interrupt; its
 *    stack is small, the program has one of its own.
 */
#include "sound.hh"

#include <psyqo/hardware/cpu.hh>
#include <psyqo/kernel.hh>

/* (hwregs.h's names are macros: after psyqo's, which has some of them too) */
#include <common/hardware/counters.h>
#include <common/hardware/dma.h>
#include <common/hardware/spu.h>
#include <common/psxlibc/handlers.h>
#include <common/syscalls/syscalls.h>

#include "cd.hh"
#include "platform.hh"
#include "test_run.hh"

extern "C" {
#include "../sound/layer.h"
extern uint32_t spu_louder;    /* sound/spu.h */
#include "game/port.h"
#include "sound_ps1.h"

void ps1_call_on_stack(void (*function)(), void *top);    /* render/call_on_stack.S */
}

namespace ps1 {
volatile SoundTime g_soundTime;
uint32_t g_soundEnd = 0x1010;
}

namespace {

constexpr uint32_t kStackBytes = 1536;
constexpr uint32_t kHeadBytes = 16;
constexpr uint16_t kVolume = 0x3FFF;
constexpr uint32_t kTimer = static_cast<uint32_t>(psyqo::Hardware::CPU::IRQ::Timer2);

alignas(8) uint8_t s_stack[kStackBytes];
alignas(4) uint8_t s_places[2048 - kHeadBytes];    /* the set's */
uint32_t s_commonEnd;                               /* in the chip's memory; 0: there is no sound */
bool s_timed;
uint16_t s_pitches[24];                             /* the voices' own, while the game is paused */
uint16_t s_batch, s_strike;                         /* when the next ones are due */
bool s_paused;
uint16_t s_looked;                                  /* the line, when soundWatch last looked or the timer began */
uint16_t s_volume = kVolume;                        /* the chip's, but in the pause */

uint32_t sectors(uint32_t bytes) { return (bytes + 2047) / 2048; }

/* ---- the chip's memory ---- */

void transfer(uint16_t mode) {
    SPU_CTRL = static_cast<uint16_t>((SPU_CTRL & ~0x30u) | mode);
    for (uint32_t i = 0; (SPU_STATUS & 0x30u) != mode && i < 65536; i++) {
    }
}

/* 'bytes' is of 16 */
void chipWrite(uint32_t to, const uint8_t *from, uint32_t bytes) {
    for (uint32_t words = bytes / 4; words;) {
        const uint32_t block = words >= 16 ? 16 : 4, blocks = words / block;
        transfer(0);
        SPU_RAM_DTA = static_cast<uint16_t>(to / 8);
        transfer(0x20);
        SBUS_DEV4_CTRL = SBUS_DEV4_CTRL & ~(0xfu << 24);
        DPCR = DPCR | 0x80000u;
        DMA_CTRL[DMA_SPU].MADR = reinterpret_cast<uintptr_t>(from) & 0xffffffu;
        DMA_CTRL[DMA_SPU].BCR = blocks << 16 | block;
        psyqo::Kernel::dmaReleaseBarrier();
        DMA_CTRL[DMA_SPU].CHCR = 0x01000201;
        for (uint32_t i = 0; (DMA_CTRL[DMA_SPU].CHCR & 0x01000000u) && i < 0x400000; i++) {
        }
        for (uint32_t i = 0; (SPU_STATUS & 0x400u) && i < 65536; i++) {
        }
        words -= blocks * block;
        from += blocks * block * 4;
        to += blocks * block * 4;
    }
    transfer(0);
}

void chipStart() {
    alignas(4) static const uint8_t silence[16] = {0, 5};    /* (a block that goes round) */
    SPU_CTRL = 0;
    SPU_VOL_MAIN_LEFT = 0;
    SPU_VOL_MAIN_RIGHT = 0;
    SPU_REVERB_LEFT = 0;
    SPU_REVERB_RIGHT = 0;
    SPU_PITCH_MOD_LOW = 0;
    SPU_PITCH_MOD_HIGH = 0;
    SPU_NOISE_EN_LOW = 0;
    SPU_NOISE_EN_HIGH = 0;
    SPU_REVERB_EN_LOW = 0;
    SPU_REVERB_EN_HIGH = 0;
    SPU_VOL_CD_LEFT = 0;
    SPU_VOL_CD_RIGHT = 0;
    SPU_VOL_EXT_LEFT = 0;
    SPU_VOL_EXT_RIGHT = 0;
    SPU_RAM_DTC = 4;
    SPU_CTRL = 0xC000;
    chipWrite(0x1000, silence, sizeof silence);
    /* the voices' own envelopes at their top at once, and staying there: how loud one is, is its volume (layer.c) */
    for (uint32_t voice = 0; voice < 24; voice++) {
        SPU_VOICES[voice].volumeLeft = 0;
        SPU_VOICES[voice].volumeRight = 0;
        SPU_VOICES[voice].sampleRate = 0;
        SPU_VOICES[voice].sampleStartAddr = 0x1000 / 8;
        SPU_VOICES[voice].adsrLo = 0x000F;
        SPU_VOICES[voice].adsrHi = 0;
    }
    SPU_KEY_ON_LOW = 0xFFFF;
    SPU_KEY_ON_HIGH = 0x00FF;
    SPU_VOL_MAIN_LEFT = s_volume;
    SPU_VOL_MAIN_RIGHT = s_volume;
}

/* ---- the program's time ---- */

uint16_t now() {
    uint16_t a, b = COUNTERS[2].value;
    do {
        a = b;
        b = COUNTERS[2].value;
    } while (static_cast<uint16_t>(b - a) > 2);
    return b;
}

/* (never the count's last or its first: PCSX-Redux gives no interrupt at 0xFFFF, and there is no need to know what a console does) */
void target(uint16_t when) { COUNTERS[2].target = static_cast<uint16_t>(when + 1) < 2 ? 1 : when; }

/* A time just after the count went round is not seen: whoever looks at the timer late finds it past the target already, and the count smaller than it was before
   (PCSX-Redux and DuckStation, up to 2; a console was not asked). 15 us later there is no doubt */
constexpr uint16_t kRound = 64;
uint16_t pastTheRound(uint16_t when) { return static_cast<uint16_t>(when + 1) <= kRound ? kRound : when; }

bool due(uint16_t when, uint16_t at) { return static_cast<int16_t>(when - at) <= 0; }

void work() {
    const uint16_t from = now(), late = static_cast<uint16_t>(from - s_batch);
    if (late < 0x8000 && late > ps1::g_soundTime.latest) ps1::g_soundTime.latest = late;
    for (;;) {
        const uint16_t at = now();
        if (due(s_batch, at)) {
            sound_batch();
            s_strike = static_cast<uint16_t>(s_batch + SOUND_STRIKE_COUNTS);
            s_batch = static_cast<uint16_t>(s_batch + SOUND_BATCH_COUNTS);
        } else if (sound_strike_waits() && due(s_strike, at)) {
            sound_strike();
            s_strike = static_cast<uint16_t>(s_strike + SOUND_STRIKE_COUNTS);
        } else {
            const uint16_t next = sound_strike_waits() && static_cast<int16_t>(s_strike - s_batch) < 0 ? s_strike : s_batch;
            target(pastTheRound(next));
            if (static_cast<int16_t>(next - now()) > 8) break;    /* (or it may be past before it is looked at) */
            while (!due(next, now())) {
            }
        }
    }
    const uint32_t took = static_cast<uint16_t>(now() - from);
    ps1::g_soundTime.spent = ps1::g_soundTime.spent + took;
    if (took > ps1::g_soundTime.longest) ps1::g_soundTime.longest = took;
}

int interrupt() {
    using psyqo::Hardware::CPU::IMask;
    using psyqo::Hardware::CPU::IReg;
    if (!(IReg.access() & IMask.access() & kTimer)) return 0;
    IReg.access() = ~kTimer;
    ps1_call_on_stack(work, s_stack + sizeof s_stack);
    return 0;
}
HandlerInfo s_handler = {nullptr, nullptr, interrupt, 0};

void hold() {
    if (s_timed) psyqo::Hardware::CPU::IMask.access() = psyqo::Hardware::CPU::IMask.access() & ~kTimer;
}

/* (goes on from now: what was held is not made up for) */
void goOn() {
    if (!s_timed) return;
    s_batch = static_cast<uint16_t>(now() + SOUND_BATCH_COUNTS);
    s_looked = COUNTERS[1].value;
    target(pastTheRound(s_batch));
    psyqo::Hardware::CPU::IReg.access() = ~kTimer;
    psyqo::Hardware::CPU::IMask.access() = psyqo::Hardware::CPU::IMask.access() | kTimer;
}

/* (all of a test's notes at once: only what is asked for is compared) */
void timePasses(uint64_t until) {
    sound_until(until);
    while (sound_strike_waits()) sound_strike();
}

}  // namespace

void ps1::soundStart(uint8_t *room, bool timed) {
    const uint32_t bytes = cdFileSize(DISC_SOUND_COMMON);
    chipStart();
    sound_set_leaves(0);
    if (!bytes) return;
    cdRead(DISC_SOUND_COMMON, 0, sectors(bytes), room);
    chipWrite(SOUND_PS1_START, room, bytes);
    g_soundEnd = s_commonEnd = SOUND_PS1_START + bytes;
    sound_places(nullptr);
    sound_songs(nullptr);
    if (!timed) {
        game_hooks.time_passes = timePasses;
        return;
    }
    psyqo::Kernel::fastEnterCriticalSection();
    syscall_sysEnqIntRP(0, &s_handler);
    /* the BIOS's own handler comes later in the same interrupt, and would acknowledge a timer that ended after ours had looked: nobody would hear of it */
    syscall_setTimerAutoAck(2, 0);
    psyqo::Kernel::fastLeaveCriticalSection();
    COUNTERS[2].mode = 0x250;    /* the clock / 8, an interrupt each time at the target, round at 65536 */
    s_timed = true;
    goOn();
}

/* (at pitch 0 a voice stays where it is: psx-spx, "SPU ADPCM Pitch") */
void ps1::soundPause() {
    if (!s_commonEnd) return;
    hold();
    s_paused = true;
    SPU_VOL_MAIN_LEFT = 0;
    SPU_VOL_MAIN_RIGHT = 0;
    for (uint32_t voice = 0; voice < 24; voice++) {
        s_pitches[voice] = SPU_VOICES[voice].sampleRate;
        SPU_VOICES[voice].sampleRate = 0;
    }
}

void ps1::soundGoOn(bool fresh) {
    if (!s_commonEnd) return;
    for (uint32_t voice = 0; voice < 24; voice++) SPU_VOICES[voice].sampleRate = fresh ? 0 : s_pitches[voice];
    SPU_VOL_MAIN_LEFT = s_volume;
    SPU_VOL_MAIN_RIGHT = s_volume;
    s_paused = false;
    goOn();
}

void ps1::soundVolume(int volume) {
    static int before = 5;
    if (volume == before) return;
    before = volume;
    s_volume = static_cast<uint16_t>(volume < 5 ? kVolume * volume / 5 : kVolume);
    spu_louder = volume > 5 ? static_cast<uint32_t>(volume) * 256 / 5 : 0;
    if (s_paused) return;
    SPU_VOL_MAIN_LEFT = s_volume;
    SPU_VOL_MAIN_RIGHT = s_volume;
}

/* (100 lines have one batch at least, 67 lines each: none, and an interrupt was lost. After a frame longer than a field the next one starts
   at once, so two looks can be nearer; and one may come just after a set changed) */
void ps1::soundWatch() {
    static uint32_t before;
    const uint16_t line = COUNTERS[1].value;
    if (static_cast<uint16_t>(line - s_looked) < 100) return;
    s_looked = line;
    if (s_timed && !s_paused && sound_counts.batches == before) {
        g_soundTime.lost = g_soundTime.lost + 1;
        goOn();
    }
    before = sound_counts.batches;
}

bool ps1::soundLacks() { return s_commonEnd && sound_song_lacks(); }

uint32_t ps1::soundSet(uint32_t file, uint8_t *room, uint8_t *end) {
    const uint32_t bytes = cdFileSize(file);
    if (!s_commonEnd || !bytes) return 0;
    /* (the music goes on while it is read; but the song before one that the set lacks is over, and that one cannot end its notes yet) */
    if (file == DISC_SOUND_ALL) {
        hold();
        sound_music_ends();
        goOn();
    }
    cdRead(file, 0, sectors(bytes), room);
    const uint32_t *const head = reinterpret_cast<const uint32_t *>(room);
    const uint32_t own = head[1], songs = head[2], taken = (songs + 15) & ~15u;
    psyqo::Kernel::assert(head[0] == 0x324E5353u && s_commonEnd + own <= 512 * 1024, "the set's sounds");
    hold();
    sound_set_leaves(s_commonEnd);
    __builtin_memcpy(s_places, room + kHeadBytes, sizeof s_places);
    __builtin_memcpy(end - taken, room + 2048, songs);
    chipWrite(s_commonEnd, room + 2048 + sectors(songs) * 2048, own);
    g_soundEnd = s_commonEnd + own;
    sound_places(reinterpret_cast<const uint16_t *>(s_places));
    sound_songs(songs ? reinterpret_cast<const uint32_t *>(end - taken) : nullptr);
    if (file == DISC_SOUND_ALL) sound_songs_start();
    goOn();
    return taken;
}
