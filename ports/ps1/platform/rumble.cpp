/*
 *    rumble.cpp: rumble.hh
 *
 *    license:BSD-3-Clause
 *    psyqo's AdvancedPad reads the pads at each vertical blank, and sends the motors' two bytes as 0. While a motor has to turn a second read
 *    goes after it, with the motors' values: they are off for half a millisecond of a field, which a motor does not notice. So the reading
 *    of pads, mice and multitaps stays as it is, and nothing is sent while nothing shakes.
 *    psx-spx, "Controllers - Vibration/Rumble Control": 43h opens the settings, 4Dh says which byte is whose, 43h closes them. A pad whose Analog
 *    button is pressed forgets it, and its kind changes: it is told again.
 */
#include "rumble.hh"

#include "pads.hh"
#include "test_run.hh"

#include <psyqo/advancedpad.hh>
#include <psyqo/hardware/cpu.hh>
#include <psyqo/hardware/sio.hh>
#include <psyqo/sio0-bus.hh>

extern "C" {
#include "../game/vitality.h"
#include "console.h"
}

namespace ps1 {
volatile Rumble g_rumble;
}

namespace {

using namespace psyqo::Hardware;
using Type = psyqo::AdvancedPad::PadType;

constexpr uint32_t kAck = static_cast<uint32_t>(CPU::IRQ::Controller), kVBlank = static_cast<uint32_t>(CPU::IRQ::VBlank);
constexpr uint8_t kSettings = 0xF3;    /* the kind a pad says while its settings are open */

struct {
    uint8_t type, step;            /* as it was told; 3: it was */
    uint8_t large, left, small;    /* how strong the large one is, and the fields each has left */
} s_ports[2];

void pause(uint32_t loops) {
    while (loops--) asm volatile("");
}

/* up to 9 bytes to a port's pad, until it has no more; the kind it says. (I_STAT is written with the one bit at 0 only: to read it, change it and write
   it back would lose another interrupt) */
uint8_t packet(uint32_t port, const uint8_t (&bytes)[9]) {
    uint8_t type = 0xFF;
    const uint32_t mask = CPU::IMask.access();
    CPU::IMask.access() = mask & ~(kVBlank | kAck);    /* (the pads' own reading waits) */
    CPU::flushWriteQueue();
    SIO::Ctrl = static_cast<uint16_t>(port * SIO::Control::CTRL_PORTSEL | SIO::Control::CTRL_DTR);
    SIO::Baud = 0x88;
    while (SIO::Stat & SIO::Status::STAT_RXRDY) SIO::Data.throwAway();
    SIO::Ctrl |= SIO::Control::CTRL_TXEN | SIO::Control::CTRL_ACKIRQEN;
    pause(100);
    for (uint32_t i = 0; i < sizeof bytes; i++) {
        SIO::Ctrl |= SIO::Control::CTRL_ERRRES;
        CPU::IReg.access() = ~kAck;
        SIO::Data = bytes[i];
        for (uint32_t wait = 0; !(SIO::Stat & SIO::Status::STAT_RXRDY) && wait < 2000; wait++) {
        }
        const uint8_t said = SIO::Data;
        if (i == 1) type = said;
        uint32_t wait = 0;
        while (!(CPU::IReg.access() & kAck) && ++wait < 0x137) {
        }
        if (wait >= 0x137) break;    /* (the last byte has no answer) */
        for (wait = 0; (SIO::Stat & SIO::Status::STAT_ACK) && wait < 2000; wait++) {
        }
    }
    SIO::Ctrl = 0;
    CPU::IReg.access() = ~kAck;
    CPU::IMask.access() = mask;
    return type;
}

bool hasMotors(uint8_t type) { return type == Type::DigitalPad || type == Type::AnalogPad || type == Type::AnalogStick; }

void kind(uint32_t port, uint32_t value) {
    ps1::g_rumble.pads = (ps1::g_rumble.pads & ~(0xFFu << 8 * port)) | value << 8 * port;
}

/* one packet a field */
void settings(uint32_t port) {
    static const uint8_t packets[3][9] = {{0x01, 0x43, 0x00, 0x01}, {0x01, 0x4D, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF}, {0x01, 0x43}};
    auto &of = s_ports[port];
    const uint8_t said = packet(port, packets[of.step]);
    if (of.step == 1 && said != kSettings) {    /* (it has none: a pad before the DualShock) */
        kind(port, 1);
        of.step = 3;
        return;
    }
    if (++of.step == 3) kind(port, 2);
}

}  // namespace

void ps1::rumbleGame() {
    int lost[3];
    vitality_lost(lost);
    if (!console_window_settings.vibration) return;
    for (uint32_t port = 0; port < 2; port++) {
        if (lost[port] <= 0) continue;
        const uint32_t longer = lost[port] < 8 ? lost[port] : 8;
        auto &of = s_ports[port];
        of.large = static_cast<uint8_t>(0xA0 + 8 * longer);
        of.left = static_cast<uint8_t>(10 + 2 * longer);
        of.small = 8;
        g_rumble.hits = g_rumble.hits + 1;
    }
}

void ps1::rumbleStop() {
    for (auto &of : s_ports) of.left = of.small = 0;
}

void ps1::rumbleField() {
    if (!psyqo::SIO0Bus::canPoll()) return;    /* (a memory card has the wires) */
    for (uint32_t port = 0; port < 2; port++) {
        auto &of = s_ports[port];
        const uint8_t type = padsKind(port);
        if (type == kSettings) {
            if (of.step == 1 || of.step == 2) settings(port);
            continue;
        }
        if (!hasMotors(type)) {
            of = {};
            kind(port, 0);
            continue;
        }
        if (type != of.type) {
            of = {.type = type};
            kind(port, 0);
        }
        if (of.step < 3) {
            settings(port);
            continue;
        }
        if (!of.left && !of.small) continue;
        const uint8_t small = of.small ? 1 : 0, large = of.left ? of.large : 0;
        const bool two = (g_rumble.pads >> 8 * port & 0xFF) == 2;
        const uint8_t bytes[9] = {0x01, 0x42, 0x00, two ? small : static_cast<uint8_t>(0x40), two ? large : static_cast<uint8_t>(1)};
        packet(port, bytes);
        g_rumble.packets = g_rumble.packets + 1;
        if (of.small) of.small--;
        if (of.left) of.left--;
    }
}
