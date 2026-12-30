/* vitality.h: license:BSD-3-Clause */
#pragma once
#include <stdbool.h>

/* what each player lost since the last look, each frame of the game's; false: no stage is played */
bool vitality_lost(int lost[3]);
