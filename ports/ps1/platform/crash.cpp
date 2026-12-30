/*
 *    crash.cpp: what a player or a test sees when the program cannot go on
 *
 *    license:BSD-3-Clause
 *    A CPU exception that is neither an interrupt nor a system call, a frame that does not end in 45 s, or a disc that cannot be read:
 *    a box of numbers over both pictures and the same on the TTY. It draws with polled rectangles alone.
 */
#include <common/kernel/events.h>
#include <common/syscalls/syscalls.h>
#include <psyqo/kernel.hh>

#include "cd.hh"
#include "platform.hh"

namespace ps1 {
volatile uint32_t g_frames;
}

extern "C" {
uint32_t ps1_bios_exception;       /* the BIOS's handler */
uint32_t ps1_crash_registers[8];
uint32_t ps1_crash_stack[256];
void ps1_exception();
[[noreturn]] void ps1_crashed();
}

/* 3 x 5 pixels a digit, a bit each from the top left */
static const uint16_t kDigits[16] = {0x7b6f, 0x2c97, 0x73e7, 0x73cf, 0x5bc9, 0x79cf, 0x79ef, 0x7249,
                                     0x7bef, 0x7bcf, 0x7bed, 0x6bae, 0x7927, 0x6b6e, 0x79e7, 0x79e4};

void ps1::showNumbers(uint32_t colour, const uint32_t *numbers, int count) {
    volatile uint32_t &gp0 = *reinterpret_cast<volatile uint32_t *>(0xbf801810u);
    volatile uint32_t &gp1 = *reinterpret_cast<volatile uint32_t *>(0xbf801814u);
    const auto put = [&](uint32_t word) {
        for (int i = 0; i < 100000 && !(gp1 & (1u << 28)); i++) {
        }
        gp0 = word;
    };
    const auto box = [&](uint32_t of, int x, int y, int width, int height) {
        put(0x60000000u | of);
        put(static_cast<uint32_t>(y) << 16 | x);
        put(static_cast<uint32_t>(height) << 16 | width);
    };
    *reinterpret_cast<volatile uint32_t *>(0xbf8010a8u) = 0;    /* the GPU's DMA stops */
    gp1 = 0x01000000u;
    gp1 = 0x04000000u;
    put(0xe3000000u);
    put(0xe4000000u | 511u << 10 | 1023u);
    put(0xe5000000u);
    for (int picture = 0; picture < 512; picture += 256) {
        box(colour, 16, picture + 16, 84, 8 + count * 14);
        for (int line = 0; line < count; line++)
            for (int digit = 0; digit < 8; digit++)
                for (int bit = 0; bit < 15; bit++)
                    if (kDigits[numbers[line] >> (28 - digit * 4) & 15] >> (14 - bit) & 1)
                        box(0xffffffu, 22 + digit * 9 + bit % 3 * 2, picture + 21 + line * 14 + bit / 3 * 2, 2, 2);
    }
    gp1 = 0x03000000u;
}

void ps1::stop(uint32_t why, uint32_t what) {
    const uint32_t shown[] = {why, what, g_frames};
    ramsyscall_printf("SEGA STOP %08x %08x frame %u\n", why, what, static_cast<unsigned>(g_frames));
    psyqo::Kernel::fastEnterCriticalSection();
    showNumbers(0x700070u, shown, 3);
    for (;;) {
    }
}

void ps1::discError() {
    const uint32_t shown[] = {0xD15C0000u | (g_cd.retried & 0xFFFFu), cdSector(), g_cd.skipped << 16 | (g_cd.bad & 0xFFFFu), g_cd.errors << 16 | (g_cd.error & 0xFFFFu), g_cd.reads, g_frames};
    ramsyscall_printf("SEGA DISC sector %u: %u reads, tried again %u, skipped %u, bad %u, errors %u, the last %04x, frame %u\n", shown[1], shown[4], static_cast<unsigned>(g_cd.retried),
                      static_cast<unsigned>(g_cd.skipped), static_cast<unsigned>(g_cd.bad), static_cast<unsigned>(g_cd.errors), static_cast<unsigned>(g_cd.error), shown[5]);
    psyqo::Kernel::fastEnterCriticalSection();
    showNumbers(0x700070u, shown, 6);
    for (;;) {
    }
}

/* every vertical blank */
static void watch() {
    static uint32_t frames, since;
    if (ps1::g_frames != frames) {
        frames = ps1::g_frames;
        since = 0;
    }
    if (++since != 45u * 60u) return;
    const uint32_t *thread = reinterpret_cast<const uint32_t *>(**reinterpret_cast<uint32_t *volatile *>(0x80000108u) + 8);
    const uint32_t shown[] = {0xffffffffu, thread[32], 0, thread[31], thread[29], thread[2], frames};
    ramsyscall_printf("SEGA HANG pc %08x ra %08x sp %08x frame %u\n", thread[32], thread[31], thread[29], static_cast<unsigned>(frames));
    ps1::showNumbers(0xa00000u, shown, 7);
}

void ps1_crashed() {
    uint32_t at, address, cause;
    __asm__ volatile("mfc0 %0, $14; nop" : "=r"(at));
    __asm__ volatile("mfc0 %0, $8; nop" : "=r"(address));
    __asm__ volatile("mfc0 %0, $13; nop" : "=r"(cause));
    const uint32_t *r = ps1_crash_registers;
    ramsyscall_printf("SEGA CRASH cause %08x pc %08x address %08x ra %08x sp %08x\n", cause, at, address, r[0], r[1]);
    ramsyscall_printf("SEGA CRASH a0 %08x a1 %08x v0 %08x v1 %08x s0 %08x s1 %08x\n", r[2], r[3], r[4], r[5], r[6], r[7]);
    const uint32_t shown[] = {cause, at, address, r[0], r[1], r[4], ps1::g_frames};
    ps1::showNumbers(0xa00000u, shown, 7);
    for (;;) {
    }
}

__asm__(R"(
    .section .text.ps1_exception, "ax", @progbits
    .set push
    .set noreorder
    .set noat
    .global ps1_exception
ps1_exception:
    mfc0  $k0, $13
    nop
    andi  $k0, $k0, 0x3c
    beqz  $k0, 1f
    addiu $k1, $k0, -0x20
    beqz  $k1, 1f
    nop
    lui   $k0, %hi(ps1_crash_registers)
    addiu $k0, $k0, %lo(ps1_crash_registers)
    sw    $ra, 0($k0)
    sw    $sp, 4($k0)
    sw    $a0, 8($k0)
    sw    $a1, 12($k0)
    sw    $v0, 16($k0)
    sw    $v1, 20($k0)
    sw    $s0, 24($k0)
    sw    $s1, 28($k0)
    lui   $sp, %hi(ps1_crash_stack + 1000)
    addiu $sp, $sp, %lo(ps1_crash_stack + 1000)
    lui   $k0, %hi(ps1_crashed)
    addiu $k0, $k0, %lo(ps1_crashed)
    jr    $k0
    nop
1:
    lui   $k0, %hi(ps1_bios_exception)
    addiu $k0, $k0, %lo(ps1_bios_exception)
    lw    $k0, 0($k0)
    nop
    jr    $k0
    nop
    .set pop
)");

void ps1::crashInstall() {
    /* the BIOS's vector: lui k0, high; addiu or ori k0, k0, low; jr k0; nop */
    volatile uint32_t *vector = reinterpret_cast<volatile uint32_t *>(0x80000080u);
    const uint32_t first = vector[0], second = vector[1];
    if (first >> 16 == 0x3c1au && (second >> 16 == 0x275au || second >> 16 == 0x375au) && vector[2] == 0x03400008u) {
        ps1_bios_exception = second >> 16 == 0x275au ? (first << 16) + static_cast<int16_t>(second) : (first << 16 | (second & 0xffffu));
        const uint32_t to = reinterpret_cast<uintptr_t>(ps1_exception);
        vector[0] = 0x3c1a0000u | to >> 16;
        vector[1] = 0x375a0000u | (to & 0xffffu);
        syscall_flushCache();
    } else {
        ramsyscall_printf("SEGA: no crash screen, the vector is not the BIOS's\n");
    }
    syscall_enableEvent(psyqo::Kernel::openEvent(0xf2000003, 2, EVENT_MODE_CALLBACK, []() { watch(); }));
}
