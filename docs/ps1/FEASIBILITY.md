# Feasibility (Phase 0): partial, Gate 0 not reached

2026-12-29. Everything here was measured without the ROM set. The censuses (0.4 to 0.7) and the 98 scenarios
need it, so there is no answer yet on what fits.

## Done

| Step | Result |
|---|---|
| 0.1 baseline | The pinned source (`b11d694`) builds on the Mac. Scenarios **not run**: no ROM set |
| 0.2 earlier work | Table below |
| 0.3 code audit | `python3 tools/ps1/audit/audit.py [--flags=-O2]`; compiles for MIPS I, never links or runs |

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
| its sprite list | 131,072 | **cannot simply be shortened**: `src/video/bitmap.c:147` and `:188` also keep marks in it and read them back |
| `video` (software renderer) | 1,139,300 | goes away |
| `console/` buffers | 355,504 | wide screen (`own_words`, `own_marks`) and nine caption work areas of 17,036 bytes |
| `made_lists` | 65,536 | **not in the plan**: tables the PC loader makes at start-up (`runtime/src/tables.c`); belongs to 2.1 |
| `tested_ram` | 131,072 | goes away with the test mode |
| `pack_layout.c` | 390,061 | build-time only |

Packed cells (128 KB) plus colours (32 KB) are 160 KB. The plan's 180 KB for the video state leaves about 20 KB for
the sprite list and settings, and the list is 128 KB today. Needs the list's highest use and the marks' extent (0.4).

## Floating point, stack, alignment

- No soft-float call in `src/` or in the runtime. `console/console.c` has some, all in `cell_ever_shown` and its two
  helpers (lines 2301 to 2341), which serve the wide picture this port leaves out.
- Largest frames in `src/`: 472 bytes (`reset_objects_from_list`) and 448 (`cactus_update`). The large ones are in code that
  goes away (`draw_rows` 23,120; `fill_sides` 4,760). Call depth is not measured.
- Alignment: not checked; it needs the game running.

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

## Blocked on the ROM set

0.1 (scenarios), 0.4, 0.5, 0.6, 0.7, the final budgets and Gate 0.
