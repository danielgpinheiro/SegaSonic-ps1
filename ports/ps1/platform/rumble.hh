/*
 *    rumble.hh: the DualShock's motors (OPTIONS > VIBRATION), and its stick turned on
 *
 *    license:BSD-3-Clause
 *    The board has none: it is this port's own, and only looks at the game's state. A pad in each of the two ports; not the ones in a multitap.
 */
#pragma once
#include <stdint.h>

namespace ps1 {

void rumbleGame();     /* a frame of the game's: who lost vitality */
void rumbleField();    /* a field: the motors' packets, after the pads were read */
void rumbleStop();     /* the pause */

struct Rumble {
    uint32_t pads;       /* a byte for each port: 0 none, 1 one motor by the first pads' way, 2 a DualShock's two */
    uint32_t packets;    /* sent with a motor on */
    uint32_t hits;
};
extern volatile Rumble g_rumble;

}  // namespace ps1
