/*
 *    stack.hh: the main stack, an array of .bss
 *
 *    license:BSD-3-Clause
 *    On the BIOS's stack at the top of the RAM, psyqo's heap could grow into it unseen.
 */
#pragma once
#include <stdint.h>

namespace ps1 {

constexpr uint32_t kStackBytes = 6 * 1024;

[[noreturn]] void runOnStack(void (*entry)());
uint32_t stackFree();    /* bytes never written */

/* root counter 1: horizontal blanks, 263 a field, which psyqo runs freely. One read can be wrong: until two agree */
static inline uint16_t lines() {
    volatile uint16_t *const counter = reinterpret_cast<volatile uint16_t *>(0xbf801110u);
    uint16_t a, b;
    do {
        a = *counter;
        b = *counter;
    } while (a != b);
    return a;
}

}  // namespace ps1
