# Feasibility (Phase 0) and Gate 0

2026-12-29. **Gate 0: passed on memory. CPU time is not measured yet; it is the open risk.**

| Resource | Answer |
|---|---|
| Sprites in RAM | Fits with streaming. Packed with LZ4, the most one script uses in a stage is 603 KB (Volcanic Vault) against the 700 KB budget |
| Sprites in VRAM | Fits. At most 116 KB on screen in a stage, against a 340 KB cache |
| Tiles | Fit by area. Desert Dodge uses 269 KB in all, over the 200 KB budget, but at most 829 tiles (104 KB) in any second |
| Sound memory | **4 stages are over (03, 08, 09, 0A)** if all their samples stay loaded: 547 KB at worst against about 508 KB. Needs lower rates or loading by section |
| Voices | Fit: 20 at once at most, of 24 |
| Code | Tight: see below |
| CPU | **Not measured.** Needs the logic on the PS1 (3.6) |

By stage: every stage **fits with streaming** for one player. For two and three players the figures are in the same range, but some
stages have little data (Landslide Limbo and Desert Dodge under 2,000 frames for two players). None needs a cut so far.

## How it was measured

| Step | Tool | Input |
|---|---|---|
| 0.1 baseline | `python3 tools/check_scenarios.py` | 98 scripts, 1,511,437 frames: 98 of 98 identical in state, picture and sound (277 s) |
| 0.4, 0.5 census | `tools/ps1/census/census.py run`, `report` | 88 scripts; the 10 that set the state by hand are left out |
| 0.6 codecs | `tools/ps1/census/codecs_ps1.py` | 4,511 frames, each on its own, trimmed |
| 0.5 cache | `tools/ps1/census/cache.py 200 340` | the recorded traces |
| 0.7 sound | `tools/ps1/census/sound.py run`, `report` | the same 88 scripts |

The scripts do not cover every place, character and number of players: the figures are the most seen, not the most possible.
Trackball walks are not how a person plays.

**The state hashes on macOS.** At first 16 scripts did not match, with picture and sound the same. It was the test tool: macOS puts
small blocks just above 0x100000000, so two numbers side by side read as a pointer, and one table's end was the next one's start.
The game's values were right. The tables, the state and the scripts' made-up records now have large blocks of their own
(`docs/ps1/UPSTREAM_CHANGES.md`); the reference is untouched.

## Risks found

1. **Unpacking is dearer than uploading.** LZ4 costs 21.4 cycles a byte on this CPU (measured, workspace
   `docs/hardware/61-data-compression-on-the-ps1.md`). 5 KB is about a fifth of a frame; the largest single miss in play is 40 KB, about
   1.5 frames. With a 340 KB cache under 0.7 % of the frames of the six main stages miss more than 5 KB, and a perfect
   prediction 8 frames ahead leaves at most 0.06 %. So 5.3 (prediction) is needed, and a part of the 700 KB should hold frames unpacked.
2. **Overdraw.** Sprites cover 177,000 pixels in the 95 % frame and 537,000 at most (stage clear), 7.5 screens, up to 377,000 in
   play, before the planes. These are boxes, transparent pixels included. The GPU time must be measured in phase 4.
3. **Stage 06 and the ending (11)** bring in the most at once (40 and 81 KB in a frame): load ahead in their scripts.
4. **CPU time of the logic**: unknown.
5. **Zoom.** 90 % of the frames have at least one zoomed sprite: textured quads are the normal case, not the exception.

## Good news

- Indirect colour tables, shadows, sprites from RAM and clip-outside rectangles are never used: no need to build them.
- Samples have no loops.
- At most 61 of 1,024 palettes are on screen at once.
- Planes 0 and 1 zoom only in stage 00. Line scroll is rare in play; the title uses 96 strips.
- The bitmap is on in most stages, but its pixels change in under 5 % of the frames. When they do it can be the whole screen.
- Blending is on in 30 % of the frames with factors 2, 3 and 4 (of 8): 3/8, 4/8 and 5/8 of the lower layer. Only one half has an exact PS1 mode.

## Budgets, revised

| Item | Plan | Now |
|---|---|---|
| Resident code | 300 KB | unchanged, tight |
| Video state | 180 KB | 164 KB |
| Sprites in RAM | 700 KB | unchanged |
| Sprite cache in VRAM | 340 KB | unchanged |
| Stage tiles in VRAM | 200 KB | unchanged; Desert Dodge by area |
| Palettes in VRAM | 64 KB | 32 KB (1,024 x 16), the rest kept for copies with colour offsets |
| Unpacking, CPU | none in the plan | 5 KB a frame, about 20 %: with uploads it needs more than the plan's 10 % |

## Codecs (0.6)

| Codec | KB | Share |
|---|---|---|
| Trimmed, not packed | 7,077 | 100 % |
| Row spans | 5,111 | 72 % |
| PackBits | 3,660 | 52 % |
| **LZ4 HC** (chosen) | 2,644 | 37 % |
| Deflate (bound) | 1,943 | 28 % |

## Sound (0.7), KB of PS1 ADPCM, all scripts together

| Stage | Samples | KB | Patches | KB | Together |
|---|---|---|---|---|---|
| 00 | 31 | 245 | 10 | 78 | 323 |
| 01 | 4 | 16 | 4 | 37 | 53 |
| 02 | 4 | 16 | 4 | 37 | 53 |
| 03 | 66 | 447 | 11 | 84 | 531 **over** |
| 04 | 66 | 385 | 10 | 79 | 464 |
| 05 | 47 | 294 | 10 | 78 | 372 |
| 06 | 32 | 227 | 10 | 78 | 305 |
| 07 | 53 | 269 | 10 | 79 | 348 |
| 08 | 64 | 463 | 11 | 84 | 547 **over** |
| 09 | 73 | 441 | 10 | 79 | 520 **over** |
| 0A | 69 | 439 | 10 | 74 | 513 **over** |
| 0B | 35 | 281 | 8 | 63 | 344 |
| 0C | 53 | 338 | 10 | 79 | 417 |
| 0D | 33 | 210 | 8 | 63 | 273 |
| 0E | 38 | 250 | 6 | 48 | 298 |
| 0F | 29 | 187 | 6 | 48 | 235 |
| 10 | 71 | 444 | 8 | 63 | 507 |
| 11 | 28 | 236 | 9 | 64 | 300 |

## Census (0.4)

Sprites, trimmed 4-bit (8-bit as they are), KB; frames counted

| Stage | Pl | Frames | On screen 95 % / max | 1 s 95 % / max | 5 s 95 % / max | New in a frame 99 % / max | Whole stage | Sprites 95 % / max |
|---|---|---|---|---|---|---|---|---|
| 00 | 1 | 25674 | 24 / 69 | 100 / 188 | 137 / 205 | 3 / 23 | 739 | 10 / 23 |
| 00 | 3 | 4256 | 26 / 32 | 106 / 126 | 147 / 152 | 3 / 23 | 739 | 17 / 29 |
| 01 | 1 | 100 | 49 / 51 | 180 / 180 | 180 / 180 | 0 / 9 | 180 | 8 / 8 |
| 02 | 1 | 100 | 49 / 51 | 180 / 180 | 180 / 180 | 0 / 9 | 180 | 8 / 8 |
| 03 Trap Tower | 1 | 68033 | 54 / 75 | 172 / 220 | 213 / 286 | 6 / 33 | 2033 | 28 / 47 |
| 03 Trap Tower | 2 | 45364 | 56 / 73 | 172 / 267 | 227 / 338 | 10 / 25 | 2033 | 39 / 56 |
| 03 Trap Tower | 3 | 2872 | 61 / 64 | 247 / 247 | 346 / 449 | 8 / 21 | 2033 | 28 / 35 |
| 04 Landslide Limbo | 1 | 79415 | 62 / 114 | 152 / 265 | 238 / 390 | 9 / 29 | 1729 | 58 / 110 |
| 04 Landslide Limbo | 2 | 1738 | 53 / 116 | 123 / 265 | 158 / 335 | 9 / 28 | 1729 | 85 / 113 |
| 04 Landslide Limbo | 3 | 1487 | 97 / 98 | 192 / 224 | 266 / 285 | 6 / 16 | 1729 | 60 / 67 |
| 05 | 1 | 78134 | 51 / 69 | 64 / 210 | 145 / 243 | 1 / 26 | 1140 | 26 / 51 |
| 05 | 2 | 3354 | 39 / 47 | 116 / 121 | 171 / 181 | 2 / 26 | 1140 | 30 / 32 |
| 05 | 3 | 10684 | 56 / 57 | 85 / 123 | 150 / 177 | 1 / 26 | 1140 | 36 / 44 |
| 06 | 1 | 35319 | 51 / 53 | 200 / 293 | 298 / 372 | 15 / 42 | 976 | 10 / 51 |
| 06 | 2 | 5063 | 54 / 64 | 235 / 295 | 374 / 375 | 18 / 42 | 976 | 21 / 21 |
| 06 | 3 | 4538 | 58 / 59 | 295 / 370 | 450 / 451 | 23 / 42 | 976 | 20 / 20 |
| 07 | 1 | 117777 | 36 / 84 | 94 / 182 | 264 / 271 | 3 / 21 | 1123 | 15 / 125 |
| 07 | 2 | 12141 | 37 / 42 | 97 / 137 | 274 / 277 | 3 / 21 | 1123 | 18 / 41 |
| 07 | 3 | 14879 | 37 / 42 | 94 / 157 | 268 / 281 | 3 / 21 | 1123 | 20 / 41 |
| 08 Volcanic Vault | 1 | 167480 | 54 / 86 | 164 / 347 | 276 / 421 | 14 / 32 | 2207 | 34 / 81 |
| 08 Volcanic Vault | 2 | 20436 | 43 / 72 | 226 / 318 | 356 / 371 | 12 / 19 | 2207 | 29 / 51 |
| 08 Volcanic Vault | 3 | 64289 | 57 / 80 | 185 / 332 | 291 / 466 | 12 / 32 | 2207 | 43 / 101 |
| 09 Icy Isle | 1 | 13196 | 23 / 75 | 115 / 180 | 181 / 184 | 3 / 14 | 1695 | 41 / 74 |
| 09 Icy Isle | 2 | 10653 | 29 / 69 | 98 / 130 | 207 / 214 | 3 / 21 | 1695 | 44 / 82 |
| 09 Icy Isle | 3 | 74495 | 24 / 63 | 80 / 248 | 247 / 286 | 4 / 18 | 1695 | 67 / 99 |
| 0A Desert Dodge | 1 | 84955 | 62 / 86 | 177 / 276 | 229 / 346 | 7 / 19 | 1571 | 62 / 99 |
| 0A Desert Dodge | 2 | 1623 | 45 / 72 | 163 / 179 | 230 / 234 | 5 / 18 | 1571 | 27 / 29 |
| 0A Desert Dodge | 3 | 11539 | 73 / 86 | 189 / 256 | 309 / 359 | 9 / 16 | 1571 | 27 / 42 |
| 0B | 1 | 21298 | 28 / 51 | 68 / 180 | 178 / 278 | 2 / 17 | 607 | 23 / 51 |
| 0C | 1 | 25550 | 40 / 79 | 103 / 221 | 201 / 263 | 4 / 29 | 1112 | 55 / 94 |
| 0C | 2 | 13176 | 51 / 54 | 117 / 218 | 181 / 327 | 9 / 15 | 1112 | 33 / 78 |
| 0C | 3 | 53055 | 52 / 59 | 126 / 310 | 232 / 388 | 5 / 28 | 1112 | 47 / 100 |
| 0D | 1 | 10036 | 17 / 51 | 41 / 180 | 95 / 224 | 4 / 9 | 617 | 28 / 52 |
| 0D | 2 | 256 | 15 / 18 | 51 / 52 | 99 / 103 | 1 / 5 | 617 | 26 / 27 |
| 0D | 3 | 10116 | 15 / 23 | 54 / 64 | 111 / 116 | 4 / 6 | 617 | 33 / 38 |
| 0E | 1 | 20765 | 63 / 75 | 121 / 181 | 190 / 251 | 5 / 28 | 786 | 53 / 93 |
| 0E | 3 | 3401 | 41 / 47 | 80 / 86 | 149 / 170 | 2 / 24 | 786 | 19 / 23 |
| 0F | 1 | 7558 | 20 / 51 | 47 / 180 | 171 / 236 | 4 / 12 | 417 | 27 / 52 |
| 0F | 2 | 16 | 19 / 19 | 69 / 69 | 103 / 103 | 1 / 1 | 417 | 26 / 26 |
| 0F | 3 | 414 | 19 / 22 | 65 / 68 | 102 / 103 | 4 / 8 | 417 | 36 / 38 |
| 10 Wild Water Way | 1 | 55786 | 83 / 103 | 212 / 242 | 266 / 367 | 5 / 37 | 1702 | 60 / 82 |
| 10 Wild Water Way | 2 | 39751 | 77 / 92 | 195 / 235 | 263 / 303 | 5 / 37 | 1702 | 57 / 73 |
| 10 Wild Water Way | 3 | 8029 | 79 / 92 | 181 / 234 | 274 / 308 | 4 / 37 | 1702 | 48 / 61 |
| 11 | 1 | 15445 | 39 / 114 | 213 / 730 | 710 / 880 | 4 / 72 | 1223 | 12 / 19 |
| mode 0 | 1 | 52888 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 | 0 | 0 / 0 |
| mode 1 | 2 | 50 | 3 / 3 | 3 / 3 | 114 / 115 | 1 / 1 | 3 | 41 / 41 |
| mode 2 | 1 | 76992 | 6 / 39 | 21 / 140 | 31 / 183 | 1 / 1 | 427 | 136 / 137 |
| mode 2 | 2 | 8870 | 6 / 27 | 41 / 129 | 177 / 206 | 1 / 1 | 427 | 136 / 137 |
| mode 2 | 3 | 390 | 5 / 32 | 82 / 91 | 177 / 182 | 1 / 3 | 427 | 89 / 101 |
| mode 3 | 1 | 52881 | 84 / 84 | 171 / 175 | 243 / 244 | 7 / 70 | 306 | 25 / 36 |
| mode 3 | 2 | 15553 | 84 / 84 | 157 / 175 | 243 / 244 | 5 / 70 | 306 | 34 / 36 |

Tiles, planes and effects (tiles 128 bytes each; shares are of the frames)

| Stage | Tiles on screen max | 1 s max | Whole stage (KB) | Colour rows max | Colours changed 95 % / max | Zoomed plane | Line scroll strips 95 % / max | Row select | Line window | Bitmap | Bitmap words changed 95 % / max |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 00 | 266 | 454 | 710 (89) | 19 | 0 / 1970 | 25 % | 1 / 96 | 0 % | 0 % | 0 % | 0 / 17920 |
| 01 | 266 | 266 | 0 (0) | 19 | 0 / 0 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 02 | 266 | 266 | 0 (0) | 19 | 0 / 0 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 03 Trap Tower | 281 | 528 | 1223 (153) | 22 | 0 / 1538 | 0 % | 1 / 1 | 0 % | 0 % | 91 % | 0 / 35840 |
| 04 Landslide Limbo | 266 | 402 | 634 (79) | 19 | 32 / 1079 | 0 % | 1 / 1 | 0 % | 0 % | 96 % | 0 / 35840 |
| 05 | 266 | 524 | 1095 (137) | 19 | 0 / 4556 | 0 % | 1 / 96 | 0 % | 0 % | 0 % | 0 / 0 |
| 06 | 281 | 528 | 994 (124) | 19 | 0 / 1971 | 0 % | 1 / 1 | 0 % | 0 % | 1 % | 0 / 17920 |
| 07 | 266 | 438 | 423 (53) | 19 | 0 / 5139 | 0 % | 1 / 96 | 0 % | 0 % | 0 % | 0 / 35840 |
| 08 Volcanic Vault | 281 | 422 | 1109 (139) | 29 | 0 / 4556 | 0 % | 1 / 96 | 0 % | 0 % | 0 % | 0 / 17920 |
| 09 Icy Isle | 332 | 501 | 1460 (182) | 45 | 32 / 2450 | 0 % | 1 / 96 | 0 % | 0 % | 92 % | 0 / 35840 |
| 0A Desert Dodge | 595 | 829 | 2154 (269) | 61 | 99 / 1213 | 0 % | 1 / 1 | 0 % | 0 % | 97 % | 0 / 35840 |
| 0B | 266 | 342 | 793 (99) | 25 | 0 / 4967 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 0C | 266 | 497 | 549 (69) | 30 | 5 / 4967 | 0 % | 1 / 1 | 0 % | 0 % | 99 % | 0 / 35840 |
| 0D | 266 | 339 | 247 (31) | 19 | 10 / 4967 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 0E | 266 | 481 | 611 (76) | 31 | 10 / 4967 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 0F | 266 | 347 | 273 (34) | 19 | 18 / 4967 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| 10 Wild Water Way | 266 | 410 | 902 (113) | 19 | 96 / 5668 | 0 % | 1 / 1 | 0 % | 0 % | 99 % | 0 / 35840 |
| 11 | 338 | 501 | 984 (123) | 27 | 0 / 3942 | 0 % | 1 / 1 | 7 % | 7 % | 1 % | 0 / 0 |
| mode 0 | 1 | 1 | 1 (0) | 1 | 0 / 12186 | 0 % | 1 / 1 | 0 % | 0 % | 0 % | 0 / 0 |
| mode 1 | 12 | 12 | 0 (0) | 1 | 0 / 0 | 0 % | 0 / 0 | 0 % | 0 % | 0 % | 0 / 0 |
| mode 2 | 436 | 479 | 241 (30) | 41 | 0 / 3942 | 0 % | 0 / 1 | 1 % | 1 % | 0 % | 0 / 0 |
| mode 3 | 87 | 89 | 95 (12) | 18 | 50 / 3940 | 0 % | 96 / 96 | 0 % | 0 % | 54 % | 0 / 35840 |

All 1451870 frames, share with at least one / most in a frame:

- zoomed: 90.05 % / 53
- flip_x: 42.29 % / 29
- flip_y: 6.31 % / 13
- bits8: 2.20 % / 4
- indirect: 0.00 % / 0
- shadow: 0.00 % / 0
- opaque: 81.80 % / 11
- outside: 0.00 % / 0
- from_ram: 0.00 % / 0
- blend: 23.06 % / 28
- blend_factor: 29.87 % / 5
- offsets: 6.77 % / 127
- windowed: 0.81 % / 4
- wide: 3.79 % / 1
- text_cells: 96.30 % / 271
- list_top: 95 % 187, max 187 of 8192 entries; sprite_pixels: 95 % 176978, max 536979 (screen 71,680)
- blend_factor values: {0: 1018257, 3: 102248, 4: 182403, 5: 148962}; blend layers: {0: 1117120, 2: 101819, 12: 1, 18: 66407, 20: 1, 24: 79352, 26: 34193, 28: 52977}

## Cache (0.5)

A frame's misses in KB of unpacked pixels; "spread": what is still late when they may be unpacked 8 frames early.

| Stage | Packed KB, most in a script | Packed KB, all scripts | 200 KB: missed KB 99 % / max, frames over 5 KB, the same spread | 340 KB: missed KB 99 % / max, frames over 5 KB, the same spread |
|---|---|---|---|---|
| 00 | 102 | 183 | 2.7 / 23, 0.63 %, 0.09 % | 2.7 / 23, 0.63 %, 0.09 % |
| 01 | 55 | 55 | 0.1 / 9, 1.00 %, 0.00 % | 0.1 / 9, 1.00 %, 0.00 % |
| 02 | 55 | 55 | 0.1 / 9, 1.00 %, 0.00 % | 0.1 / 9, 1.00 %, 0.00 % |
| 03 | 372 | 801 | 5.1 / 24, 1.04 %, 0.04 % | 0.9 / 24, 0.18 %, 0.00 % |
| 04 | 419 | 649 | 2.0 / 29, 0.53 %, 0.01 % | 1.1 / 29, 0.48 %, 0.01 % |
| 05 | 219 | 446 | 1.2 / 26, 0.19 %, 0.00 % | 1.1 / 26, 0.18 %, 0.00 % |
| 06 | 170 | 305 | 17.3 / 42, 6.75 %, 0.47 % | 17.3 / 40, 2.53 %, 0.15 % |
| 07 | 191 | 388 | 3.0 / 21, 0.56 %, 0.07 % | 3.0 / 21, 0.55 %, 0.07 % |
| 08 | 603 | 907 | 6.2 / 42, 1.12 %, 0.11 % | 2.1 / 32, 0.69 %, 0.06 % |
| 09 | 538 | 705 | 2.1 / 18, 0.60 %, 0.05 % | 1.3 / 18, 0.22 %, 0.02 % |
| 0A | 386 | 671 | 1.7 / 27, 0.73 %, 0.04 % | 1.2 / 18, 0.47 %, 0.04 % |
| 0B | 198 | 282 | 1.1 / 15, 0.07 %, 0.00 % | 1.1 / 15, 0.06 %, 0.00 % |
| 0C | 463 | 536 | 1.4 / 28, 0.35 %, 0.03 % | 0.9 / 28, 0.07 %, 0.01 % |
| 0D | 229 | 326 | 0.9 / 9, 0.00 %, 0.00 % | 0.7 / 9, 0.00 %, 0.00 % |
| 0E | 231 | 383 | 1.0 / 28, 0.25 %, 0.02 % | 0.7 / 25, 0.20 %, 0.01 % |
| 0F | 105 | 192 | 0.9 / 9, 0.05 %, 0.00 % | 0.7 / 9, 0.05 %, 0.00 % |
| 10 | 526 | 698 | 5.0 / 37, 1.04 %, 0.02 % | 2.3 / 37, 0.22 %, 0.01 % |
| 11 | 306 | 325 | 10.2 / 81, 1.75 %, 0.21 % | 8.4 / 81, 1.19 %, 0.13 % |
| 100 | 0 | 0 | 0.0 / 0, 0.00 %, 0.00 % | 0.0 / 0, 0.00 %, 0.00 % |
| 101 | 2 | 2 | 0.6 / 1, 0.00 %, 0.00 % | 0.6 / 1, 0.00 %, 0.00 % |
| 102 | 41 | 159 | 0.9 / 1, 0.00 %, 0.00 % | 0.9 / 1, 0.00 %, 0.00 % |
| 103 | 103 | 103 | 7.0 / 70, 1.58 %, 0.16 % | 7.0 / 70, 1.57 %, 0.15 % |

## Code (0.3), GCC 16.2, bytes

| Part | -Os text | -Os rodata | -O2 text |
|---|---|---|---|
| All of `src/` | 410,436 | 69,643 | 477,932 |
| of which stage and shared objects | 150,952 | 824 | 164,556 |
| of which player | 85,428 | 1,592 | 98,604 |
| of which arcade test mode and coins | 22,020 | 144 | 26,756 |
| `console/` | 36,368 | 2,653 | 50,804 |

`src/` is about 480 KB with its constants at `-Os`, against the plan's 506 KB (another compiler).

The plan's budget is 300 KB resident code + 40 KB overlay. Leaving out the test mode, the objects and the scenes,
the game's own C is still about 197 KB of text plus 70 KB of constants at `-Os`, before `console/`, the sound layer,
the PS1 platform and the renderer. The 300 KB figure is therefore tight.

## Memory

| Object | Bytes now | Finding |
|---|---|---|
| `state` | 199,468 | as the plan says |
| `video_state` | 688,438 | 128 pages x 512 cells x 8 bytes = 512 KB; a cell is one 16-bit word unpacked, so 128 KB packed, without loss |
| its sprite list | 131,072 | can shrink: the list ends at entry 187 of 8,192 in every frame counted. The marks kept further on (`src/video/bitmap.c:147`) belong to `draw_packed_picture`, which the source notes as unused |
| `video` (software renderer) | 1,139,300 | goes away |
| `console/` buffers | 355,504 | wide screen (`own_words`, `own_marks`) and nine caption work areas of 17,036 bytes |
| `made_lists` | 65,536 | **not in the plan**: tables the PC loader makes at start-up (`runtime/src/tables.c`); belongs to 2.1 |
| `tested_ram` | 131,072 | goes away with the test mode |
| `pack_layout.c` | 390,061 | build-time only |

Packed cells (128 KB), colours (32 KB) and a list of 256 entries (4 KB) are 164 KB: the plan's 180 KB fits.

## Floating point, stack, alignment

- No soft-float call in `src/` or in the runtime. `console/console.c` has some, all in `cell_ever_shown` and its two
  helpers (lines 2301 to 2341), which serve the wide picture this port leaves out.
- Largest frames in `src/`: 472 bytes (`reset_objects_from_list`) and 448 (`cactus_update`). The large ones are in code that
  goes away (`draw_rows` 23,120; `fill_sides` 4,760). Call depth is not measured.
- Alignment: 12 varied scripts under `-fsanitize=alignment`, no misaligned access. Address and undefined-behaviour checkers: none reported in two scripts.

## Reuse (0.2)

SDK: psyqo, as every port of the workspace. Base: `ports/SonicRush-ps1/ps1` (60 Hz, 2D, tested on SCPH-101).

| Need | Module | Note |
|---|---|---|
| Main loop that never returns | `fiber.cpp`, `fiber_switch.S` | fits `game_run` + `frame_done` |
| CD | `platform/cdread.cpp`, `platform/vfs.cpp`, `irq_guard.cpp` | re-seek and bounded waits |
| Pads, multitap | `platform/pad.cpp` | copied from psyqo's AdvancedPad with its multitap handling |
| **Mouse** | none in our ports | psyqo's AdvancedPad has the type; must be written and tested |
| Memory card | `save/card_ovl.cpp` | one block, two verified copies |
| GPU lists | `gpu_chain.cpp`, `gpu_detect.cpp` | includes flipped-sprite handling per GPU type |
| VRAM cache | `platform/vcache.cpp` | 77 lines; phase 5 needs more; compare with TMC's and WL4's |
| SPU | `audio/spu.cpp` | the mixer above it is Sonic Rush's own |
| Overlays | `overlay.ld`, S3KDC's `tools/ps1/overlays.py` | |
| Debug and errors | `debug_overlay.cpp`, `platform/perf.cpp`, `platform/stack.cpp`, `render/disc_error.cpp`, `render/loading.cpp` | |
