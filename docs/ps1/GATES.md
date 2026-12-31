# Gate reports, phases 6 to 10

2026-12-30. Everything here was measured in emulators. **Nothing was tried on a console, and nobody but the program has played it**: what a person or
a console must say is marked "you".

| Gate | Answer |
|---|---|
| 6: played at 60 fps with pad, stick and mouse, the controls approved | ready; **the controls are for you to approve** |
| 7: event logs match, songs play and loop, 60 fps holds | the logs and songs pass; **the listening is yours**; the speed as in Gate 8 |
| 8: every stage finished with every character, scripts match, a table of the worst frames and memory | passed in the emulators: all plays match the PC's; the frames over a field are in the table, and some sprites come late (decision 3, accepted) |
| 9: the full game alone and by three; saves survive a power cycle | passed in the emulators, by scripted players |
| 10: release candidate on real hardware; only source and tools published | a candidate is there; **hardware is yours**; the source and tools are public since 2026-12-30 |

**The disc**: `build/ps1/release/segasonic.cue`, made by `tools/ps1/make_disc.sh` (`BUILD.md`). It has the game's data in it: it is never to be shared.

## Decisions for you

| # | What | What I did meanwhile, and recommend |
|---|---|---|
| 1 | **Memory budgets.** Code and state are 251 KB over the plan's first numbers and no reserve is kept free (the table below) | **Accepted by the user, 2026-12-30.** The total is under 2 MB in every stage, the tests measure it, and sprites give way by themselves. To have a reserve back, sprites would get less and three players more late ones |
| 2 | **The mixing by halves**: water, glass and lights a little lighter or darker than on the board (`RENDER_DIFFS.md`) | **Accepted by the user, 2026-12-30.** Nearer costs the GPU a third of a field more in the ice stages |
| 3 | **Late sprites with two and three players**: a character's last picture stays for some frames | **Accepted by the user, 2026-12-30.** If it is taken up again, the next step is stronger packing of the characters, not a limit of players |
| 4 | **How the ball feels**, with cross, stick and mouse | Try OPTIONS > TRACKBALL |
| 5 | **Writing to upstream's author** (`PROPOSAL.md`) | Nothing was sent. It waits for you. The source is public since 2026-12-30, as you asked: `danielgpinheiro/SegaSonic-ps1`, branch `ps1`, no game data and no disc |

## Memory, against the plan

| | Plan, KB | Used, KB |
|---|---|---|
| Kernel | 64 | 64 |
| Resident code and constants | 300 | 422 |
| Resident data | with the stage's | 209 |
| State: the game's and the video's, and the program's own | 380 | 509 |
| A stage's code and data | 220 | 138 |
| Stacks | 12 | 14; at least 5.4 and 7.0 were never touched |
| Sprites, lists, unpacking, a stage's songs | 812 | 688, about 570 of it packed sprites |
| Reserve | 260 | **none kept free**: sprites take all the rest, and what does not fit comes from the disc in time |

The code and the state are over the plan's first budgets, and the reserve is used: decision 1 above. No feature was cut for it.

| | Plan | Used |
|---|---|---|
| VRAM | 1,024 KB | all: two pictures, colours, tiles up to 9 pages, the rest sprites, the longest unused leaving first |
| SPU RAM | 512 KB | up to 508 KB; 8 samples at a lower rate for it (`SOUND.md`) |

## Asked for on 2026-12-30

- **Debug overlay**: `make debug`, disc `build/ps1/debug/segasonic.cue`. Frames a second, RAM, VRAM and SPU RAM, top right; L2 and R2 together hide or show it.
  Not in the release.
- **Version stamp** on the title, bottom left; `VERSION.TXT` on the disc has it too.
- **Loading picture and memory card icon** from the pictures you gave. They stay in `art/`, which git does not take: they show the game's characters. A clone
  without `art/` gets turning dots and a ring instead. A game saved before keeps the icon it was saved with until it is saved again.

## Your console test of 2026-12-30

| You found | It was | Now |
|---|---|---|
| Eggman's lettering unreadable | the build made the English lines twice, and the second time their black outline became white | made once; the build stops if the outline is not there |
| the last note goes on in a load | a song that the next set lacks was cut, its notes never let go | they are let go; checked over 184 loads |
| lines on sprites in cutscenes | a scaled sprite could show the column or row beside it in VRAM | it cannot; counted on every frame of the 105 scripts: 0 |
| the buttons a little late | the pads were read right after the logic had run, a field too soon; and the cross took 0.2 s to its top speed | a field less from press to picture; 0.07 s |
| (found on the way) the stick needed the ANALOG button, and could go off again after a long load | the program never turned it on; a DualShock that is not read for some seconds goes back to digital | the program turns it on, and on again |
| TRACKBALL's numbers for a DualShock | they were the PC's | dead zone 30 %, all the speed a little before the edge, speed in proportion to the lean (`CONTROLS.md`) |

**For you**: does it feel right now, with the cross and with the stick? The ANALOG light goes on by itself; pressing the button turns the stick off, and that stays.

## A disc that reads badly (2026-12-30)

Asked for: what Sonic R and Guitar Hero 3 learned from real drives. Added to what was there (each sector's address, bounded waits, single speed):

- each sector's own sum is checked in the RAM, a wrong one is read again;
- a Nop and a Pause after an error of the drive, and 20 s of patience while it is not ready (a lid that was open);
- the disc's counters on the debug box (`CD S E C`), on the stop screen, and in each test run, which fails when one is not 0;
- `make test-cd`: seven faults made up, each noticed and the game the PC's; with a check off the run goes wrong (PCSX-Redux and DuckStation).

Found on the way: when the drive refused the last Pause of a read, one sector too many was read, behind the buffer. No longer.
The checks take 13 lines a sector, most of them while the program waits: over whole scripts 0 to 6 frames more are over a field (DuckStation, seven
scripts of 4,000 to 14,000 frames), and none has a late sprite that had none before. All 105 scripts were played again at the
console's pace: the state the PC's in each, no sprite missing, the disc's counters 0. The whole game with one player had the same late sprites as before (48 with the release's
memory, 82 in the test's build), and 92 frames over a field instead of 77. Since then: none late (REG-042), and see REG-059 below.
The checks' 3.6 KB come from psyqo's heap, 2 KB now instead of 6 (56 bytes are used).

**For you**: only a console shows whether it is right: `HARDWARE.md`, 9 and 11.

## Gate 6: a real game from the disc

- By a scripted pad on the release: title, menu, player select, stages to the end, the count of CONTINUE?, a continue, game over, the ranking, and a new
  game after it. Looked at in pictures.
- Digital pad, DualShock's stick and mouse each play; the mouse finishes the first stage. A controller pulled out and put in again: `CONTROLS.md`.
- The prompts show the PlayStation's buttons.

**For you**: does the ball feel right with the cross, the stick, a mouse? OPTIONS > TRACKBALL has the numbers; tell me which you settle on and they
become the first ones.

## Gate 7: sound

- Every script asks for the same notes, pitches, levels and ends as on the PC. Each of the 10 lines of SOUND TEST was played alone for five minutes: the same
  as the PC's; 7 come round, 3 end where theirs do.
- Pause goes on from where it was. In loads no batch was more than 0.1 ms late.
- 5.8 to 7.1 % of the CPU.
- An interrupt of the timer was lost once in some 3,000 to 9,000 fields, and the music waited 16 ms then. Cured since (REG-046, SOUND.md).

**For you**: listen. The PS1's ADPCM and its interpolation are not the arcade's chips.

## Gate 8: all stages

61 plays of the test's program in DuckStation with the console's BIOS (every stage by each character alone, most by two and three, the two whole games, the
attract mode): **the state is the PC's on every frame of all 61**. Lines are the CPU's, 263 a field. No sprite or tile was missing, no list full.

| Stage | Plays | Frames played | Median | 95 % | 99 % | Worst within a field | Over a field while played | RAM KB | VRAM tiles KB | SPU KB |
|---|---|---|---|---|---|---|---|---|---|---|
| 06 | 6 | 4320 | 60 | 81 | 229 | 252 | 22 | 116 | 143 | 394 |
| 05 | 6 | 15618 | 69 | 156 | 215 | 243 | 16 | 121 | 162 | 454 |
| 08 | 12 | 46137 | 91 | 145 | 175 | 254 | 22 | 94 | 142 | 507 |
| 09 | 17 | 41512 | 137 | 190 | 216 | 252 | 27 | 166 | 200 | 477 |
| 0A | 12 | 36430 | 116 | 173 | 213 | 254 | 61 | 158 | 288 | 505 |
| 03 | 12 | 29507 | 94 | 125 | 150 | 253 | 30 | 141 | 162 | 502 |
| 04 | 11 | 47403 | 131 | 186 | 215 | 254 | 30 | 133 | 88 | 455 |
| 10 | 12 | 40621 | 141 | 203 | 236 | 254 | 29 | 118 | 114 | 497 |
| 0C | 12 | 13613 | 114 | 165 | 185 | 251 | 7 | 146 | 72 | 442 |
| 0D | 9 | 6484 | 93 | 111 | 121 | 145 | 0 | 147 | 32 | 395 |
| 0E | 11 | 13297 | 109 | 158 | 169 | 235 | 0 | 145 | 86 | 392 |
| 0F | 6 | 4377 | 95 | 111 | 124 | 143 | 0 | 147 | 37 | 388 |
| 0B | 5 | 12851 | 80 | 104 | 120 | 160 | 0 | 152 | 116 | 488 |

- The how to play (07) and the ending (11) are scenes: they are in the whole games.
- "Over a field while played" adds up all of a stage's plays, 6 to 17 of them. The picture before stays for one field more then; the logic loses nothing.
  Many are where a scene or a section begins. The rest are real play: singly, or some of them near one another, mostly at one place of the desert (0A) and in
  the busiest parts of 10 and 09. **60 fps is not held on every frame there.** The two whole games keep the worst of each four frames, so their
  part makes the median and the percentages a little worse than they are, and counts such a four once.
- **Since then (REG-059)** two slow places are gone: a new level's pages, and the bitmap's place among the sprites. The whole game with one player has 63 frames
  over a field, loads with them. In 12 of its 55,840 a picture was shown meanwhile: the new one comes in part of the way down, once. None stays a field more; 8 did.
  The table is from before.
- RAM is a stage's code and data and what the lists took at most; what is left holds packed sprites, so the RAM is always full (above).

## Gate 9: players, scenes, extras

- One player and three play the whole game from START GAME to the ending, 55,840 and 55,432 frames, the state the PC's all the way. The single one is Sonic;
  Ray and Mighty finish each stage by itself.
- Opening, map, results, rankings and ending are in those plays, and their pictures are compared like the stages'.
- Two and three players: the state is right, but **a character's picture can come late from the disc** (`STREAMING.md`). One player's
  hardly: none in the plays of single stages, 48 sprites in all in the 55,840 frames of the whole game with the release's memory (1,829 with three players).
- Memory card: 13 cases (none, empty, full, damaged, pulled out, swapped, first copy or second lost), and what was saved is there after a restart.
- English captions are made at build time. Vibration for a DualShock, which can be switched off.

**For you**: a multitap with three real pads; a real card; whether the vibration is the right strength.

## Gate 10: release candidate

- **10.1** Consoles: not tried. The list is in `HARDWARE.md`.
- **10.2** Complete plays: the whole game with one and three players (above). Two hours of attract: 433,003 frames of the release alone, over two hours of the console's time, looked at 7,737 times: the PC's state each time, no sprite late or missing (DuckStation, `idle.py`). Repeated loads: the same run has one every
  half minute or so. A slow disc: at single speed eight scripts, one to three players and the attract mode, stay the PC's; with one player no sprite was late or missing, and in the two compared as many frames are long as at double speed (PCSX-Redux). A controller pulled out: goes on.
- **10.3** One command on a fresh clone gives a disc, from the ROM's zip in an empty folder. With the same `art/` it is the same bytes as here: SHA-256 `1f3e5373…` of
  commit `60c0e46` in both. The disc without `art/` was played too (attract mode, both emulators). Without `art/`, or from another commit (the version stamp), the bytes differ. **The candidate here is that one.**
- **10.4** The whole history since upstream's commit was searched for the game's data: 575 files of the history against every file of the game, none has any of it (`tools/ps1/check_history.py`).
- **10.5** `BUILD.md`, `DIFFERENCES.md`, `CREDITS.md`; the lessons are in the workspace's `docs/ports/segasonic/83-segasonic-ps1-port-lessons.md`.
- **10.6** `PROPOSAL.md`, a draft. Nobody was contacted.
