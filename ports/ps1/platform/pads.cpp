/*
 *    pads.cpp: pads.hh
 *
 *    license:BSD-3-Clause
 *    The same uses as the PC's game controllers (ports/sdl/actions.c, main.c): the cross rolls key_roll counts a frame, the left stick
 *    up to stick_roll; X and square jump, X picks, circle goes back.
 */
#include "pads.hh"

#include <psyqo/advancedpad.hh>

extern "C" {
#include "console.h"
#include "game/port.h"
}

using Pad = psyqo::AdvancedPad::Pad;
using Button = psyqo::AdvancedPad::Button;

static psyqo::AdvancedPad s_pads;

void ps1::padsPrepare() { s_pads.initialize(psyqo::AdvancedPad::PollingMode::Fast); }

static uint32_t root(uint32_t of) {
    uint32_t made = 0;
    for (uint32_t bit = 1u << 14; bit; bit >>= 2) {
        if (of >= made + bit) {
            of -= made + bit;
            made = (made >> 1) + bit;
        } else {
            made >>= 1;
        }
    }
    return made;
}

/* the stick's counts a frame: none within the dead zone, then in proportion */
static void stick(Pad pad, int roll[2], uint32_t *actions) {
    const auto type = s_pads.getPadType(pad);
    if (type != psyqo::AdvancedPad::PadType::AnalogPad && type != psyqo::AdvancedPad::PadType::AnalogStick) return;
    const int x = s_pads.getAdc(pad, 2) - 128, y = s_pads.getAdc(pad, 3) - 128;
    const int lean = static_cast<int>(root(static_cast<uint32_t>(x * x + y * y))), dead = 127 * console_window_settings.stick_dead_zone / 100;
    if (lean > dead) {
        const int most = lean < 127 ? lean : 127;
        const int counts = (most - dead) * console_window_settings.stick_roll;
        const auto part = [&](int of) {
            const int product = of * counts, by = (127 - dead) * lean;
            return (product + (product < 0 ? -by / 2 : by / 2)) / by;
        };
        roll[0] -= part(x);
        roll[1] += part(y);
    }
    if (y < -62) *actions |= ACTION_BIT(ACTION_UP);
    if (y > 62) *actions |= ACTION_BIT(ACTION_DOWN);
    if (x < -62) *actions |= ACTION_BIT(ACTION_LEFT);
    if (x > 62) *actions |= ACTION_BIT(ACTION_RIGHT);
}

void ps1::padsFrame() {
    static uint32_t before;
    const bool tap = s_pads.isPadConnected(Pad::Pad1b) || s_pads.isPadConnected(Pad::Pad1c);
    const Pad pads[3] = {Pad::Pad1a, tap ? Pad::Pad1b : Pad::Pad2a, tap ? Pad::Pad1c : Pad::Pad2b};
    uint32_t held = 0, pressed, jumps = 0, starts = 0;

    for (int player = 0; player < 3; player++) {
        const Pad pad = pads[player];
        if (!s_pads.isPadConnected(pad)) continue;
        const auto down = [pad](Button button) { return s_pads.isButtonPressed(pad, button); };
        const int counts = console_window_settings.key_roll;
        uint32_t actions = 0;
        int roll[2] = {(down(Button::Left) - down(Button::Right)) * counts, (down(Button::Down) - down(Button::Up)) * counts};
        if (down(Button::Up)) actions |= ACTION_BIT(ACTION_UP);
        if (down(Button::Down)) actions |= ACTION_BIT(ACTION_DOWN);
        if (down(Button::Left)) actions |= ACTION_BIT(ACTION_LEFT);
        if (down(Button::Right)) actions |= ACTION_BIT(ACTION_RIGHT);
        stick(pad, roll, &actions);
        if (down(Button::Cross)) actions |= ACTION_BIT(ACTION_ACCEPT) | ACTION_BIT(ACTION_JUMP);
        if (down(Button::Square)) actions |= ACTION_BIT(ACTION_JUMP);
        if (down(Button::Circle)) actions |= ACTION_BIT(ACTION_BACK);
        if (down(Button::Start)) actions |= ACTION_BIT(ACTION_START);
        if (actions & ACTION_BIT(ACTION_JUMP)) jumps |= 1u << player;
        if ((actions & ACTION_BIT(ACTION_START)) && (!console_in_game() || console_start_prompted(player))) starts |= 1u << player;
        game_controls.trackball_x[player] = static_cast<uint16_t>(game_controls.trackball_x[player] + roll[0]);
        game_controls.trackball_y[player] = static_cast<uint16_t>(game_controls.trackball_y[player] + roll[1]);
        held |= actions;
    }
    pressed = held & ~before;
    before = held;
    game_controls.port_a = static_cast<uint8_t>(~((jumps & 1u) | (jumps & 4u)));
    game_controls.port_b = static_cast<uint8_t>(~(jumps >> 1 & 1u));
    game_controls.port_e = static_cast<uint8_t>(~((starts & 3u) << 4 | (starts & 4u) << 5));
    if (!console_in_game() && (pressed & ACTION_BIT(ACTION_BACK))) console_back();
    console_actions(pressed, held);
}
