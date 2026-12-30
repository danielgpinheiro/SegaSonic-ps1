/*
 *    pads.cpp: pads.hh
 *
 *    license:BSD-3-Clause
 *    The same uses as the PC's game controllers (ports/sdl/actions.c, main.c): the cross and the left stick roll the ball (ball.c),
 *    X and square jump, X picks, circle goes back, or as OPTIONS > CONTROLS says (buttons.c). A mouse is the ball itself.
 */
#include "pads.hh"

#include "ball.h"
#include "buttons.h"
#include "rumble.hh"

#include <psyqo/advancedpad.hh>

extern "C" {
#include "console.h"
#include "game/port.h"
}

using Pad = psyqo::AdvancedPad::Pad;
using Button = psyqo::AdvancedPad::Button;

static psyqo::AdvancedPad s_pads;

void ps1::padsPrepare() {
    s_pads.initialize(psyqo::AdvancedPad::PollingMode::Fast);
    for (int player = 0; player < BUTTONS_PLAYERS; player++) buttons_defaults(player);
}

/* the buttons held, a bit each as in buttons.h */
static uint32_t held(Pad pad) { return static_cast<uint16_t>(~s_pads.getHalfword(pad, 1)); }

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
    const auto type = s_pads.getPadType(pad);
    uint32_t actions = buttons_actions(player, held(pad));
    const auto does = [&actions](int action) -> int { return (actions & ACTION_BIT(action)) != 0; };
    int across = does(ACTION_RIGHT) - does(ACTION_LEFT), along = does(ACTION_DOWN) - does(ACTION_UP);

    // a jump's top speed takes a little more than the ground's: 30 in OPTIONS is 36 here
    ball_cross(&s_ball[player], across, along, console_window_settings.key_roll * 6 / 5, roll);
    if (type == psyqo::AdvancedPad::PadType::AnalogPad || type == psyqo::AdvancedPad::PadType::AnalogStick) {
        const int x = s_pads.getAdc(pad, 2) - 128, y = s_pads.getAdc(pad, 3) - 128;
        if (!across && !along) ball_stick(x, y, console_window_settings.stick_roll * 6 / 5, console_window_settings.stick_dead_zone, roll);
        if (!across && (x < -62 || x > 62)) across = x;
        if (!along && (y < -62 || y > 62)) along = y;
    }
    actions &= ~(ACTION_BIT(ACTION_LEFT) | ACTION_BIT(ACTION_RIGHT) | ACTION_BIT(ACTION_UP) | ACTION_BIT(ACTION_DOWN));
    if (across) actions |= across < 0 ? ACTION_BIT(ACTION_LEFT) : ACTION_BIT(ACTION_RIGHT);
    if (along) actions |= along < 0 ? ACTION_BIT(ACTION_UP) : ACTION_BIT(ACTION_DOWN);
    return actions;
}

/* CONTROLS waits for a button: the shown player's next one is the action's. A mouse's buttons stay as they are, and so does the action
   when another player presses and the shown one has no pad */
static bool binding(const Pad pads[3]) {
    static uint32_t before[3] = {~0u, ~0u, ~0u};
    static bool taken;    // its button is still down: not one of the menu's yet
    const int waits = console_controls_waiting(), shown = console_controls_player();
    uint32_t all = 0;

    for (int player = 0; player < 3; player++) {
        const bool there = s_pads.isPadConnected(pads[player]), mouse = there && s_pads.getPadType(pads[player]) == psyqo::AdvancedPad::PadType::Mouse;
        const uint32_t now = there ? held(pads[player]) : 0, pressed = now & ~before[player];
        before[player] = now;
        all |= now;
        if (waits < 0 || !pressed || taken) continue;
        if (player == shown && !mouse) {
            uint8_t button = 0;
            while (!(pressed >> button & 1)) button++;
            buttons_bind(player, waits, button);
        } else if (player != shown && s_pads.isPadConnected(pads[shown])) {
            continue;
        }
        console_controls_bound();
        taken = true;
    }
    if (!all) taken = false;
    return waits >= 0 || taken;
}

struct Players {
    Pad pads[3];
    Players() {
        const bool tap = s_pads.isPadConnected(Pad::Pad1b) || s_pads.isPadConnected(Pad::Pad1c);
        pads[0] = Pad::Pad1a;
        pads[1] = tap ? Pad::Pad1b : Pad::Pad2a;
        pads[2] = tap ? Pad::Pad1c : Pad::Pad2b;
    }
};

static constexpr uint32_t kPauses = ACTION_BIT(ACTION_START) | ACTION_BIT(ACTION_BACK);
static uint32_t s_before, s_beforeOf[3];
static bool s_wantPause;

static uint32_t actionsOf(int player, Pad of, int roll[2]) {
    return s_pads.getPadType(of) == psyqo::AdvancedPad::PadType::Mouse ? mouse(player, of, roll) : pad(player, of, roll);
}

uint32_t ps1::padsHeld() { return s_pads.isPadConnected(Pad::Pad1a) ? held(Pad::Pad1a) : 0; }

uint8_t ps1::padsKind(uint32_t port) {
    const Pad first = port ? Pad::Pad2a : Pad::Pad1a, second = port ? Pad::Pad2b : Pad::Pad1b, third = port ? Pad::Pad2c : Pad::Pad1c;
    if (!s_pads.isPadConnected(first) || s_pads.isPadConnected(second) || s_pads.isPadConnected(third)) return 0xFF;
    return static_cast<uint8_t>(s_pads.getPadType(first));
}

bool ps1::padsWantPause() {
    const bool wanted = s_wantPause;
    s_wantPause = false;
    return wanted;
}

uint32_t ps1::padsPause(uint32_t *held) {
    const Players players;
    ball kept[3];
    int roll[2];
    __builtin_memcpy(kept, s_ball, sizeof kept);
    *held = 0;
    for (int player = 0; player < 3; player++)
        *held |= s_beforeOf[player] = s_pads.isPadConnected(players.pads[player]) ? actionsOf(player, players.pads[player], roll) : 0;
    __builtin_memcpy(s_ball, kept, sizeof kept);
    const uint32_t pressed = *held & ~s_before;
    s_before = *held;
    return pressed;
}

void ps1::padsFrame() {
    const Players players;
    const Pad(&pads)[3] = players.pads;
    uint32_t held = 0, pressed, jumps = 0, starts = 0;
    const bool waits = binding(pads);

    if (console_controls_defaults()) buttons_defaults(console_controls_player());
    for (int player = 0; player < 3; player++) {
        const Pad of = pads[player];
        if (!s_pads.isPadConnected(of)) {
            s_ball[player] = {};
            s_beforeOf[player] = 0;
            continue;
        }
        int roll[2] = {0, 0};
        const uint32_t actions = actionsOf(player, of, roll);
        if (actions & ACTION_BIT(ACTION_JUMP)) jumps |= 1u << player;
        if (!console_in_game() || console_start_prompted(player)) {
            if (actions & ACTION_BIT(ACTION_START)) starts |= 1u << player;
        } else if (actions & ~s_beforeOf[player] & kPauses) {
            s_wantPause = true;
        }
        s_beforeOf[player] = actions;
        /* the board's X counts the other way */
        game_controls.trackball_x[player] = static_cast<uint16_t>(game_controls.trackball_x[player] - roll[0]);
        game_controls.trackball_y[player] = static_cast<uint16_t>(game_controls.trackball_y[player] + roll[1]);
        held |= actions;
    }
    rumbleGame();
    if (waits) held = jumps = starts = 0;
    pressed = held & ~s_before;
    s_before = held;
    game_controls.port_a = static_cast<uint8_t>(~((jumps & 1u) | (jumps & 4u)));
    game_controls.port_b = static_cast<uint8_t>(~(jumps >> 1 & 1u));
    game_controls.port_e = static_cast<uint8_t>(~((starts & 3u) << 4 | (starts & 4u) << 5));
    if (!console_in_game() && (pressed & ACTION_BIT(ACTION_BACK))) console_back();
    console_actions(pressed, held);
}
