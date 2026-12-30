/*
 *    stack.cpp: stack.hh
 *
 *    license:BSD-3-Clause
 */
#include "stack.hh"

static constexpr uint32_t kPaint = 0x57ACC0DEu;
alignas(8) static uint32_t s_stack[ps1::kStackBytes / 4];

void ps1::runOnStack(void (*entry)()) {
    for (auto &w : s_stack) w = kPaint;
    __asm__ volatile("move $sp, %0\n\tjr %1\n\tnop" : : "r"(s_stack + sizeof(s_stack) / 4 - 4), "r"(entry));
    __builtin_unreachable();
}

uint32_t ps1::stackFree() {
    uint32_t n = 0;
    while (n < sizeof(s_stack) / 4 && s_stack[n] == kPaint) ++n;
    return n * 4;
}
