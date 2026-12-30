/*
 *    fiber.cpp: fiber.hh
 *
 *    license:BSD-3-Clause
 */
#include "fiber.hh"

extern "C" void ps1_fiber_swap(uint32_t *save, const uint32_t *load);

namespace {

constexpr uint32_t kPaint = 0x5AFE57ACu;
alignas(8) uint32_t s_stack[ps1::kFiberStackBytes / 4];
uint32_t s_loop[12], s_fiber[12];
void (*s_entry)();
bool s_inside;

[[noreturn]] void begin() {
    s_entry();
    for (;;) ps1::fiberYield();
}

}  // namespace

void ps1::fiberStart(void (*entry)()) {
    s_entry = entry;
    for (auto &w : s_stack) w = kPaint;
    s_fiber[0] = reinterpret_cast<uintptr_t>(&begin);                                  /* ra */
    s_fiber[1] = reinterpret_cast<uintptr_t>(s_stack + sizeof(s_stack) / 4 - 4);       /* sp: o32's argument space */
    __asm__ volatile("move %0, $gp" : "=r"(s_fiber[11]));
}

void ps1::fiberResume() {
    s_inside = true;
    ps1_fiber_swap(s_loop, s_fiber);
    s_inside = false;
}

void ps1::fiberYield() { ps1_fiber_swap(s_fiber, s_loop); }

bool ps1::inFiber() { return s_inside; }

uint32_t ps1::fiberStackFree() {
    uint32_t n = 0;
    while (n < sizeof(s_stack) / 4 && s_stack[n] == kPaint) ++n;
    return n * 4;
}
