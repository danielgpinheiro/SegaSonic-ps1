# The PS1's data (phase 2)

`make ps1-data` makes all of it from the assets of the player's ROM set, in `build/ps1pack` (never in git), checks it and
fails when something is wrong or over its room. About 35 seconds; the first time also the tests' censuses (some minutes).

| Data | Made by | Form on the PS1 |
|---|---|---|
| The program's tables | `pack/program.py`, `pack/blocks.py` | linked with the game at build time: a common part, and a block a stage, one in memory at a time, all at one address. Nothing is relocated or linked on the console |
| Sprites | `pack/sprites.py` | each frame alone: end codes made plain transparency, empty edges cut, the PS1's pixel order, LZ4 |
| Tiles | `pack/tiles.py` | a list a stage, pieces of 64 tiles, LZ4 |
| Sounds | `pack/sounds.py` | PS1 ADPCM, a set a stage beside the common one; the sound program's tables and each stage's songs as C |
| The disc's files | `pack/layout.py` | by stage; a stage's sprites in the order they are met |

Each script's head says its files' format.

## Gate 2: passed (2026-12-29)

- **Every asset converts.** 6,138 sprite frames (11,380 kept: a frame that is not the same drawn opaque is kept both ways),
  16,202 tiles in 19 sets, 134 samples and 13 patches: all that any sound the game can ask for plays, by playing each one.
- **Exact pixels.** Decoders of their own, with the console's LZ4: sprites 0 wrong of 18,641,085 pixels, tiles 0 wrong.
- **Sounds** are not exact, as ADPCM is not: 23 dB over the noise as a mean, 14 dB at the worst. Every one starts, ends and loops where
  it should. Swapped sounds, a broken block, an early end and a late loop were each put in by hand and caught.
- **The game's logic on this data** gives the references' hashes in 45 of 45 scripts, and reads nothing of a stage that is not in
  memory (`make test-logic`).

## Sizes by stage (KB)

```
set       block  code songs  = RAM | tiles VRAM | sound SPU | sprites: frames, packed | read at the start
stage 00    106     3     5  = 114 |         89 |       421 |             299,    187 |    306
stage 01     23     0     0  =  23 |          0 |       276 |              31,     57 |     42
stage 02     23     0     0  =  23 |          0 |       276 |              31,     57 |     42
stage 03    115    20    17  = 153 |        162 |       495 |            1691,    832 |    433  streams
stage 04     98    16    19  = 134 |         88 |       452 |            1353,    673 |    364
stage 05    106     0    13  = 119 |        137 |       411 |            1186,    465 |    315
stage 06    103     0    13  = 116 |        143 |       386 |             371,    309 |    289
stage 07    114     0    17  = 132 |        162 |       414 |             908,    403 |    330
stage 08     56    21    19  =  96 |        142 |       507 |            2126,    944 |    406  streams
stage 09    123    15    28  = 166 |        188 |       481 |            1648,    734 |    481  streams
stage 0A    109    17    32  = 158 |        278 |       499 |            1454,    697 |    540  tiles over the plan's 200: takes the reserve
stage 0B    111    14    27  = 152 |        106 |       469 |             693,    294 |    398
stage 0C    111    14    22  = 146 |         70 |       435 |            1263,    558 |    355
stage 0D    112    14    22  = 148 |         31 |       367 |             886,    342 |    271
stage 0E    110    14    22  = 146 |         80 |       376 |             910,    400 |    299
stage 0F    112    14    22  = 148 |         36 |       358 |             458,    200 |    260
stage 10     71    22    28  = 121 |        114 |       488 |            1499,    724 |    400  streams
stage 11     16     0    63  =  78 |        123 |       462 |             334,    331 |    321
scenes       53     0     0  =  53 |         76 |       280 |             390,    267 |    105
rooms: RAM 220, tiles 292, sound 508 KB; the data in every stage: 213 KB; the disc's files: 18.5 MB; sprites shown that are not in the game's table: 1
nothing is over its room
```

"code" is the C of that stage's objects alone, which phase 3's link puts in the block (128 KB in all leaves the resident code).

## What to know

- **RAM.** The plan had no line for data every stage needs: it is 213 KB, and takes most of the plan's 260 KB reserve. With the stages'
  and scenes' code out of the resident part, about 700 KB should stay for sprites; phase 3's link measures it.
- **Sprites stream** in most stages since phase 5 (`STREAMING.md`), which changed their files: the table above is phase 2's; the
  sizes now are in `build/ps1pack/sizes.txt`, the format in `tools/ps1/pack/layout.py`.
- **Tiles.** Desert Dodge (0A) needs 278 KB, over the plan's 200. It fits with the VRAM's reserve and the palettes' 32 KB saved
  in phase 0, leaving 14 KB; phase 4 decides between that and loading by area.
- **Sounds kept at a lower rate** so that stages 03, 08, 09, 0A and 10 fit: 8 samples of 134, chosen by the noise it adds, which stays
  under 1 % of each one's energy. To be listened to by the user.
- **Not in the lists.** The sprites and fixed-layer tiles of a stage come from the tests, so a player may meet one no test met.
  Sprites: done in phase 5 (`STREAMING.md`: more in each set, and `SPR_ALL.BIN` for the rest). Tiles have no
  such way out: one that is in no list is drawn empty and counted. All that a stage's block map writes is in its list whether a test went
  there or not, and the tests now play every stage to its end with every character without missing one, so what is left is small.
- A sound asked for in 6 stages or more is in all of them, for the same reason.
