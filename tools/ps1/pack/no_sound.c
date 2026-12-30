/* no_sound.c: the sound program is not in the tools' builds of the game */
#include "game/platform.h"

void platform_sound_start(void) {}
void platform_sound_command(uint8_t group, uint8_t number) { (void)group; (void)number; }
void platform_sound_hold(uint8_t hold) { (void)hold; }
