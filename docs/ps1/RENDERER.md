# The renderer (phase 4) and Gate 4

2026-12-30. **Gate 4: passed for the drawing, with one thing left to phase 5.** What the PS1 draws is the game's picture but for the
differences in `RENDER_DIFFS.md`, and drawing stays within its budget. On the 2 MB console some sprites are still missing: seven
sets' sprite files are larger than the memory left, and what does not fit is not read yet. Phase 5 is about that.

| Where | What was compared | Result |
|---|---|---|
| Host, a model of the GPU (`make test-render`) | 45 scripts, 394,045 frames, the PS1's picture against the game's | within what was accepted, 45 of 45; no sprite or tile missing, no table full |
| DuckStation, SCPH-101's BIOS, 2 MB (`run.py --on duckstation --pictures`) | the console's picture against the host's, each 32nd frame | `menus` 125 of 125; `ice_1p` 202 of 241, `stage_0C` 274 of 285, `stage_05` 275 of 285, `stage_11` 234 of 285 |
| The same runs, the game's state | hashes each 32nd frame | the same in every script played |

The pictures that are apart on the console were looked at one by one only in five scripts. There it was sprites not in memory, or a
scaled sprite that lies elsewhere in VRAM (`RENDER_DIFFS.md`). Not tried on a console.

## Cost

Lines of the 263 of a field, DuckStation, the test build (it also takes the state's hash and the picture's).

| | A list: median | 95 % | Logic and list: median | 95 % |
|---|---|---|---|---|
| Usual stages (05, 06, 0C, 11) | 44 to 60 | 112 to 167 | 66 to 88 | 150 to 204 |
| Icy Isle, stage 10 | 93 to 97 | 166 | 141 to 156 | 204 |
| Menus | 138 | 168 | 179 | 211 |

The plan's 25 % of a field is 66 lines: the usual stages keep it at the median, Icy Isle does not (37 %). Logic takes far less than its
40 %, and both together leave 23 % of a field at the 95 % point. That is what the sound and the sprite streaming have to fit in. Frames
over a field: 11 to 33 a script of 9,101, one to three at a time, most where a scene starts.

The GPU, by the model's estimate: 18 to 46 % of a field at the median, 71 % at most.

## How it works

The same C runs on the host and on the PS1 (`ports/ps1/render`), so the host can compare every frame. The innermost loop and the
unpacking are assembly on the PS1 (`cells.S` and `lz4_block.S`, with `cells.c` and `lz4_block.c` for the host).

- **Order.** The mixer's priorities give the layers' order. Each layer has two strands of packets, itself and the sprites right over
  it, joined from the bottom up. There is no ordering table.
- **When.** The list made in the game's frame N goes to the GPU at the start of the next field, for the picture not shown. A sprite
  list the game sends shows two frames later, so its sprites can be got a frame early.
- **Planes.** 16x16 rectangles, and quads for cells that are mirrored, cut or zoomed. A cell under a whole cell of an upper plane is
  left out. A plane cut by a window whose side moves is drawn in whole cells, and line by line only at the side.
- **Colours.** Sets of 16, uploaded when they or the fade change: 32 lines of VRAM under each picture.
- **Blending.** What lies under a mixed layer is drawn with the mask bit; the layer is drawn twice, first where it covers and then mixed.
- **Sprites that erase others** are drawn last to first with a stencil in the mask bit.
- **Scaled sprites and planes** are quads. The arcade cuts the source's place to a whole texel and the GPU adds a half: the quad begins
  a few pixels early and the drawing area cuts it.

VRAM: the two pictures at x 0 to 319, everything else to the right. Tiles have up to 9 pages, the characters 64x128, the bitmap its place
only while it is drawn, and sprites the rest, the ones not used for longest given up first.

RAM: a stage's arena holds its sprite file, 44 KB to unpack in and two buffers of packets.

## Checks

- `make test-render`: about a minute. It fails on a missing sprite or tile, a full table, a command the GPU takes wrong, or a script
  further from the game's picture than was accepted (median 0.5 % of the pixels, 95 % point 3 %).
- `python3 tools/ps1/exe/run.py --on duckstation --pictures SCRIPT...`: the program's own pictures. `--show SCRIPT FRAME` makes the host's, the
  console's and where they differ, side by side. `render.py --show` does the same for the game's and the host's.
- `python3 tools/ps1/render/speed.py --profile --frames 2500 SCRIPT...`: where the CPU's time goes, in our simulator.
