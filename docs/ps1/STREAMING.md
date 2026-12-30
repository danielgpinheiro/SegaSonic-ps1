# Sprite streaming (phase 5, Gate 5)

The characters and the busy stages have more sprites than a 2 MB console can keep (stage 08: 1.5 MB packed). They are read from the
disc while the game goes on.

## How it works

- **In VRAM** (`ports/ps1/render/sprites.c`): the unpacked frames, in rectangles of 16 x 16 pixel cells. When there is no room the ones
  drawn the longest ago go; never one drawn in this frame. A sprite list is known a frame before it shows, so a new frame is
  unpacked then, up to 12 KB of them (`SOON_BYTES`); up to 20 KB more (`PUT_OFF_BYTES`) wait for the picture that shows them, and what is over that is
  unpacked early after all. The ending's set puts nothing off. Several large ones at once are so
  in two fields, neither longer than a field.
- **Unpacking** is assembly (`ports/ps1/common/lz4_block.S`): 7.2 cycles a byte, 12.3 in C. `tools/ps1/sim/check_unpack.py` compares the two on
  every packed frame.
- **In RAM** (`ports/ps1/render/store.c`): the packed frames, in blocks of 5 sectors. About 57 blocks fit beside a stage. The set's index
  says of each block where on the stage's route it is wanted (by 2,048 steps of `scroll_position`) and whose it is.
- **What is read, in this order**: what was asked for and is not there; the stage's own frames for this stretch of the route, the
  next one and the one after; the frames of who plays, their common animations first; then, while there is room, what no test met
  and who does not play. The least wanted and longest unused go.
- **While nothing is shown** (between two stages) the game waits for the disc until what the place wants is there.
- **A character is never gone**: while a frame of theirs is read, the one before stays. It is counted as late all the same.
- **The demos** always play the same, so each has a file of exactly its frames (200 and 158 KB), all in memory.
- **What no test met**: a stage's file also has what one character does there for the other two, and all of the stage's own sheets.
  What is in no set at all is read from `SPR_ALL.BIN`, every frame of the game, in two reads.
- **The disc** (`ports/ps1/platform/cd.cpp`): a read goes to several places at once, and is looked at once a frame. Its errors are
  tried again as for any other read.

`tools/ps1/pack/layout.py` makes the files from where the 98 arcade and the home scripts showed each frame (`uses.txt`: numbers only;
`render.py --also` renews it).

## Measured

The host can make a disc's delays up (`render.py --stream BLOCKS FIELDS`: room, and fields a read takes before its sectors come). Late:
sprites not there in a frame that shows them, over the 45 scripts there were in phase 5 (394,045 frames; whole stages are in `TESTING.md`).

| a read's wait | one player and the demos | two and three players |
|---|---|---|
| 12 fields (0.2 s) | **0** | 713 |
| 30 fields (0.5 s) | **0** | 1,540 |
| 60 fields (1 s) | in 11 scripts, 13 to 145 each | 3,680 |

On the console's program, 2 MB, at the pace it is played (`make test-disc`, PCSX-Redux with the disc in real time): the state the same in
45 of 45 scripts, no sprite missing in any, **none late with one player and in the demos**. With two and three:

| script | late | of frames |
|---|---|---|
| volcano_3p (stage 08) | 386 | 7,701 |
| opening_3p (05, 08) | 245 | 7,701 |
| trap_3p (03) | 57 | 7,701 |
| desert_2p, desert_3p (0A) | 35, 32 | 7,701 |
| death (05, 08), opening_2p, volcano_2p, ice_2p | 25, 24, 15, 13 | 14,001; 7,701 |
| ice_3p, trap_2p | 0 | 7,701 |

The fast tests (`make test-ps1`, `make test-duck`) run frames quicker than a disc turns, so there each sprite is waited for.

Three characters want up to 760 KB at one place in stage 08, 740 in stage 03 and 680 in stage 0A, of about 570 there is room for. They never use
more than 320 KB in five seconds; what comes late is a rare animation's first use, for 10 to 20 frames, while the character holds
their last frame.

## Memory

Of the 766 KB the release leaves: 41 kept for a stage's songs (phase 7), 32 to 128 for the lists, 44 to 96 to unpack in, up to 21 for
the set's index, the rest blocks of sprites.

## Upload limit

No limit had to be set. In play a frame sends at most 36 KB to VRAM, 1 % of the frames more than 13 KB (`render.py --by-stage`); up to 72 KB
go when a scene starts, 64 when stage 06 does.

## Left for later

- Nothing was tried on a console: seeks there are the open question (phase 10). The drive's patience has the margin above.
- Tiles no test met have no such way out yet (phase 8).
- If three players must be better: stronger compression of the characters is the next step. Loads between sections and a limit of
  players were not needed.
