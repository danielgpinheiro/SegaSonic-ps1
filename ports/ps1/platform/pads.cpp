/*
 *    pads.cpp: pads.hh
 *
 *    license:BSD-3-Clause
 *    The same uses as the PC's game controllers (ports/sdl/actions.c, main.c): the cross and the left stick roll the ball (ball.c),
 *    X and square jump, X picks, circle goes back. A mouse is the ball itself.
 */
#include "pads.hh"

#include "ball.h"

#include <psyqo/advancedpad.hh>

extern "C" {
#include "console.h"
#include "game/port.h"
}

using Pad = psyqo::AdvancedPad::Pad;
using Button = psyqo::AdvancedPad::Button;

static psyqo::AdvancedPad s_pads;

void ps1::padsPrepare() { s_pads.initialize(psyqo::AdvancedPad::PollingMode::Fast); }

static struct ball s_ball[3];

/* OPTIONS' numbers as the whole numbers of ball.c, made again only when they change. A PlayStation mouse gives about 200 counts an
   inch and a PC's about 800 or more: four times as much for the same number in OPTIONS. */
static const struct ball_feel &feel() {
    static struct ball_feel made;
    static double speed = -1, drag = -1, friction = -1;
    const console_window &now = console_window_settings;
    if (__builtin_memcmp(&speed, &now.mouse_speed, sizeof speed) || __builtin_memcmp(&drag, &now.ball_drag, sizeof drag) ||
        __builtin_memcmp(&friction, &now.ball_friction, sizeof friction)) {
        speed = now.mouse_speed;
        drag = now.ball_drag;
        friction = now.ball_friction;
        made.counts = static_cast<int32_t>(speed * (4 * 256) + 0.5);
        made.drag = static_cast<int32_t>(drag * 4096 + 0.5);
        made.friction = static_cast<int32_t>(friction * 256 + 0.5);
    }
    made.rolls_on = now.ball_rolls_on;
    return made;
}

/* The mouse's ball; its menus are moved through by pushing it. The left button is the button and picks, the right one is Start. */
static uint32_t mouse(int player, Pad pad, int roll[2]) {
    static uint32_t polled[3];
    static int pushed[3][2];
    int moved[2] = {0, 0};
    uint32_t actions = 0;
    if (polled[player] != s_pads.pollCount()) {    // (the counts since the last poll: once each)
        polled[player] = s_pads.pollCount();
        moved[0] = static_cast<int8_t>(s_pads.getAdc(pad, 0));
        moved[1] = static_cast<int8_t>(s_pads.getAdc(pad, 1));
    }
    ball_mouse(&s_ball[player], &feel(), moved[0], moved[1], roll);
    for (int axis = 0; axis < 2; axis++) {
        static const uint32_t ways[2][2] = {{ACTION_BIT(ACTION_LEFT), ACTION_BIT(ACTION_RIGHT)}, {ACTION_BIT(ACTION_UP), ACTION_BIT(ACTION_DOWN)}};
        int &so_far = pushed[player][axis];
        if (!moved[axis]) {
            so_far -= so_far / 8 + (so_far > 0) - (so_far < 0);
        } else {
            so_far += moved[axis];
        }
        if (so_far > 40 || so_far < -40) {
            actions |= ways[axis][so_far > 0];
            so_far = 0;
            pushed[player][!axis] = 0;
        }
    }
    if (s_pads.isButtonPressed(pad, Button::R1)) actions |= ACTION_BIT(ACTION_ACCEPT) | ACTION_BIT(ACTION_JUMP);    // left
    if (s_pads.isButtonPressed(pad, Button::L1)) actions |= ACTION_BIT(ACTION_START);                               // right
    return actions;
}

static uint32_t pad(int player, Pad pad, int roll[2]) {
    const auto down = [pad](Button button) -> int { return s_pads.isButtonPressed(pad, button); };
    const auto type = s_pads.getPadType(pad);
    uint32_t actions = 0;
    int across = down(Button::Right) - down(Button::Left), along = down(Button::Down) - down(Button::Up);

    // a jump's top speed takes a little more than the ground's: 30 in OPTIONS is 36 here
    ball_cross(&s_ball[player], across, along, console_window_settings.key_roll * 6 / 5, roll);
    if (type == psyqo::AdvancedPad::PadType::AnalogPad || type == psyqo::AdvancedPad::PadType::AnalogStick) {
        const int x = s_pads.getAdc(pad, 2) - 128, y = s_pads.getAdc(pad, 3) - 128;
        if (!across && !along) ball_stick(x, y, console_window_settings.stick_roll * 6 / 5, console_window_settings.stick_dead_zone, roll);
        if (!across && (x < -62 || x > 62)) across = x;
        if (!along && (y < -62 || y > 62)) along = y;
    }
    if (across) actions |= across < 0 ? ACTION_BIT(ACTION_LEFT) : ACTION_BIT(ACTION_RIGHT);
    if (along) actions |= along < 0 ? ACTION_BIT(ACTION_UP) : ACTION_BIT(ACTION_DOWN);
    if (down(Button::Cross)) actions |= ACTION_BIT(ACTION_ACCEPT) | ACTION_BIT(ACTION_JUMP);
    if (down(Button::Square)) actions |= ACTION_BIT(ACTION_JUMP);
    if (down(Button::Circle)) actions |= ACTION_BIT(ACTION_BACK);
    if (down(Button::Start)) actions |= ACTION_BIT(ACTION_START);
    return actions;
}

void ps1::padsFrame() {
    static uint32_t before;
    const bool tap = s_pads.isPadConnected(Pad::Pad1b) || s_pads.isPadConnected(Pad::Pad1c);
    const Pad pads[3] = {Pad::Pad1a, tap ? Pad::Pad1b : Pad::Pad2a, tap ? Pad::Pad1c : Pad::Pad2b};
    uint32_t held = 0, pressed, jumps = 0, starts = 0;

    for (int player = 0; player < 3; player++) {
        const Pad of = pads[player];
        if (!s_pads.isPadConnected(of)) {
            s_ball[player] = {};
            continue;
        }
        int roll[2] = {0, 0};
        const uint32_t actions = s_pads.getPadType(of) == psyqo::AdvancedPad::PadType::Mouse ? mouse(player, of, roll) : pad(player, of, roll);
        if (actions & ACTION_BIT(ACTION_JUMP)) jumps |= 1u << player;
        if ((actions & ACTION_BIT(ACTION_START)) && (!console_in_game() || console_start_prompted(player))) starts |= 1u << player;
        /* the board's X counts the other way */
        game_controls.trackball_x[player] = static_cast<uint16_t>(game_controls.trackball_x[player] - roll[0]);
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
