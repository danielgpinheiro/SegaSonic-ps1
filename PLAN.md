# SegaSonic The Hedgehog (arcade) to PlayStation 1: port plan

A plan for Claude Code, based on https://github.com/cheviman/segasonic-port.

**How to use it:** save it in the new repo as `PLAN.md`, fill in section 1, and say: *"Read PLAN.md and do Phase 0 only."* Every phase ends at a gate: stop, report, and wait for my approval.

---

## The verdict first

**This looks realistic on a stock PS1 at 60 fps**, for one player first and probably for two or three.

| In favour | Against |
|---|---|
| The game is already clean, portable C, with no emulation | 10.4 MB of sprite graphics against 2 MB of RAM |
| All of `src/` is only about 506 KB of MIPS code | Three characters with about 850 KB of frames each |
| The game code has no apparent floating point | The current loader and renderer assume a modern PC |
| Drawing goes through a layer that can hand draw lists to other hardware | Some blending and window effects do not map directly |
| Sound needs 20 voices, and the PS1 has 24 | 2.4 MB of samples against 512 KB of sound RAM |
| 98 scripted test scenarios already exist | It was designed for a trackball |

The main job is **memory and sprite streaming**, not game logic.

## 1. Inputs

| What | Where |
|---|---|
| Port source, pinned at `b11d694`, with submodules | https://github.com/cheviman/segasonic-port |
| Related decompilation | https://github.com/cheviman/segasonic-decomp |
| My own ROM set: MAME `sonic`, Japan rev. C, `sonic.zip` | in `rom/` with its 18 files beside it (ignored by git), all verified; never committed |
| My previous PS1 ports (platform layer) | `ports/SonicRush-ps1/ps1` first, then the others in `ports/` of the PS1 workspace |
| My PS1 docs | the workspace root (`AGENTS.md`, `docs/`) |
| PS1 port repo | `ports/SegaSonic-ps1` |

## 2. Target

- **Hardware:** stock PS1, 2 MB RAM, 1 MB VRAM, 512 KB SPU RAM. An 8 MB build is for debugging only and never passes a gate.
- **Picture:** the game's 320x224 image in a 320x240 NTSC display.
- **Speed:** logic and picture at 60 Hz. Logic never skips a frame.
- **Controls:** DualShock stick, digital pad and the PlayStation Mouse, which suits a trackball game well. Multitap for three players.
- **Version:** the home version from `console/` (menu, continues, stage select), without LAN, wide screen or PC video options. The arcade logic underneath stays unchanged.
- **Testing:** DuckStation with accurate settings is the strict reference, PCSX-Redux is for debugging, and real hardware decides.
- **SDK:** the one my earlier ports use, otherwise PSn00bSDK, on macOS.

## 3. What the source contains

From reading the repo and cross-compiling it with GCC 12 for MIPS I at `-Os`. I had no ROM, so nothing was run. **Verify in Phase 0.**

### 3.1 Code

| Part | Code size |
|---|---|
| All of `src/` | about 506 KB |
| Stage and shared objects | 160 KB; the largest stage file is 23 KB |
| Player | 93 KB |
| Stage, camera, events | 47 KB |
| Scenes: title, map, ranking, ending | 42 KB |
| Engine and video helpers | 54 KB |
| Arcade test mode and coins | 24 KB, mostly removable |
| Sound program | 9 KB |
| `console/` | 41 KB, plus 356 KB of buffers |

### 3.2 Memory that must change

| Item | Now | On PS1 |
|---|---|---|
| `struct game`, including 128 objects | about 199 KB | Keep, then look for savings |
| `video_state` | about 688 KB | About 180 KB by packing map cells in 2 bytes and shrinking the sprite list |
| Software renderer `video` | about 1,140 KB | Removed; the GPU draws |
| `console/` buffers | about 356 KB | Mostly removed: wide screen and English caption work areas |
| Memory-test buffer | 128 KB | Removed |
| `pack_layout.c` | about 390 KB | Build-time only |

### 3.3 Assets

| Data | Size |
|---|---|
| Sprites, 6,138 frames | about 10.4 MB |
| Tiles, 16x16 at 4 bits | 2 MB |
| Sound data and PCM samples | about 2.4 MB |
| Synthesizer patches as samples | about 208 KB |
| Program data | about 448 KB |

Sprites by group, uncompressed:

| Group | KB | Group | KB |
|---|---|---|---|
| Ending | 1,253 | Desert Dodge (`0a`) | 570 |
| Wild Water Way (`10`) | 921 | Trap Tower (`03`) | 394 |
| Sonic / Ray / Mighty | 896 / 892 / 824 | Icy Isle (`09`) | 267 |
| Volcanic Vault (`08`) | 863 | Eggman's Tower (`0b` to `0f`) | 238 |
| Landslide Limbo (`04`) | 848 | Effects, HUD, shared | about 830 |

### 3.4 Helpful interfaces

| Interface | Use |
|---|---|
| `runtime/include/game/port.h` | The hooks a port provides: frame, controls, time, saves |
| `runtime/include/game/platform.h` | What the game asks of the machine |
| `runtime/include/video/frame.h` | **Per-frame lists of planes, sprites and priorities, without pixels.** The GPU back-end starts here |
| `runtime/include/sound/layer.h` | Notes, pitch, level and pan per voice: 8 sampled and 12 synthesizer voices |
| `ports/headless/` | Runs without screen or sound and prints state, picture and sound hashes |
| `tests/controls/`, `tests/reference.txt` | 98 scripts and their expected results |

Other good signs: data is read by value, the code has also been checked on a big-endian CPU, there is an alignment-check build option, and the saved data is only 384 bytes.

## 4. Rules

1. **Do not change gameplay.** State must match the PC build. PS1 code goes in `ports/ps1/`; mark changes to shared files and list them in `docs/UPSTREAM_CHANGES.md`.
2. **No game data in git.** The build creates everything from my ROM set. No assets, disc images, screenshots of game art or dumps. Tests store hashes.
3. **Keep the BSD-3-Clause licence and credits.** The licence covers the project's code, not Sega's game data. Never distribute a disc image.
4. **Everything is prepared at build time:** no ROM reading, ZIP handling, link resolving or synthesis on the console.
5. **Reuse my earlier PS1 code** for CD, pads, memory card, VRAM, HUD and disc building.
6. **Measure before deciding,** and record how each number was obtained.
7. **Never hide a failure** or save new reference hashes to make a test pass.
8. **Small commits,** a branch per phase, no pushes unless I ask.

## 5. Budgets

First targets; Phase 0 revises them.

**Main RAM (2,048 KB)**

| Use | KB |
|---|---|
| BIOS/kernel | 64 |
| Resident code | 300 |
| Stage or scene overlay | 40 |
| Game state | 200 |
| Video state | 180 |
| Program data for the current stage | 180 |
| Sprite graphics in RAM | 700 |
| GPU packets, two frames | 64 |
| CD and unpacking | 48 |
| Stack | 12 |
| **Reserve** | **260** |

**VRAM (1,024 KB)**

| Use | KB |
|---|---|
| Two framebuffers | 300 |
| Palettes | 64 |
| Stage tiles | 200 |
| Sprite cache | 340 |
| Bitmap plane | 80 |
| **Reserve** | **40** |

**CPU:** about 564,000 cycles per frame. Logic 40%, sprite and plane lists 25%, uploads 10%, sound 5%, free 20%.

**SPU RAM:** 512 KB, with a common bank and one bank per stage.

---

# The phases

Keep `docs/STATUS.md` current so any new session can continue from it.

## Phase 0: Verify and measure

*Goal: facts and a feasibility report. No port code.*

**0.1 Baseline.** Build on the Mac, extract my ROM set, run the game and all 98 scenarios.
**0.2 Previous work.** List which modules from my earlier PS1 ports can be reused.
**0.3 Code audit.** Build `src/` with the PS1 toolchain. Confirm sizes, large buffers, stack use, alignment and the absence of floating point.
**0.4 Graphics census.** Extend the headless build to log, per frame and stage: unique sprite frames, new frames needed, bytes, sprite count, zoom, tiles, palettes, blends, windows and line effects. Do it for one, two and three players.
**0.5 Working sets.** From 0.4, calculate for each stage the graphics visible at once, needed within one second, and needed in total. **This decides the streaming design.**
**0.6 Compression test.** Try three or four simple codecs on sprite frames. Record size and estimated PS1 decode time.
**0.7 Sound census.** Samples and patches used by each stage, song and effect, and the most voices used at once.
**0.8 Report.** `docs/FEASIBILITY.md` with corrected budgets and risks.

**Gate 0:** a measured answer for each stage with one and three players: fits, fits with streaming, or needs a cut.

## Phase 1: Test harness

*Goal: know at once when the PS1 build differs.*

**1.1** Create the `ps1` configuration on the host: home version, no LAN, no wide mode, PS1-sized buffers.
**1.2** Prove that the arcade scenarios still match. Make separate references for the home version.
**1.3** Add a compact state hash, by member values, that runs on both host and PS1.
**1.4** Convert test scripts to a small binary input format the console can play.
**1.5** Write an image comparer that reports the first different pixel, its layer and its sprite.
**1.6** One command: `make test-host`.

**Gate 1:** all scenarios pass, and a deliberate one-unit speed change is caught.

## Phase 2: Asset pipeline

*Goal: one command turns my ROM set into PS1 data.*

**2.1 Program data.** The PC loader builds structures and links at start-up. Do this on the Mac instead, and write ready-made binary blocks for the PS1's structure layout. Pointers are relocated once at load, and function references are stored by number.

**2.2 Split data** into common, per stage and per scene. Use the names already in the asset manifest.

**2.3 Sprites.**
- Swap pixel order to the PS1's 4-bit format.
- Trim empty borders and keep the original offsets.
- Turn the arcade's end-of-row codes into plain transparency, checked frame by frame.
- Handle 8-bit frames separately.
- Compress each frame on its own, so any frame can be loaded alone.

**2.4 Tiles.** Keep only the tiles each stage uses, renumber them, and pack them into texture pages by area.

**2.5 Sound.** Encode PCM and synthesizer samples to PS1 ADPCM. Watch loop points, since a PS1 loop must fall on a 28-sample block.

**2.6 Disc layout.** Order the files by stage and place, with a size report that fails when over budget.

**Gate 2:** every asset converts, a host decoder reproduces the original pixels exactly, and each stage has a size table.

## Phase 3: Boot and game logic on PS1

*Goal: the game runs correctly with no picture.*

**3.1** Boot, frame timing, pads, CD, crash screen and a debug HUD that uses no texture memory.
**3.2** Implement `port.h` and `platform.h`. The game's main loop never returns, so arrange the frame hook to match.
**3.3** Remove PC-only parts: extraction, ZIP, threads, file access and the software renderer.
**3.4** Shrink the video state. Keep the same reads and writes, because the game reads some values back.
**3.5** Put stage objects and scenes in overlays. Function tables must never point to an overlay that isn't loaded.
**3.6** Load a stage and play a test script in the 8 MB build, then in 2 MB.

**Gate 3:** at least ten scripts, covering several stages, give the host's state hashes on a **2 MB** console, with logic time measured.

## Phase 4: Renderer

*Goal: the first stage looks right.*

**4.1 Start from the frame lists.** Translate each layer and sprite into GPU primitives, following the mixer's order.

**4.2 Palettes.** The game has 16,384 colours in the same 15-bit order the PS1 uses, which fits a 1024x16 strip of VRAM. Upload changed rows only. Handle colour value 0, which the PS1 treats as transparent. Prepare extra copies for colour offsets such as fades.

**4.3 Tile planes.** Four planes of 16x16 tiles. Keep a ready list of visible cells per plane, and move it with the drawing offset. Two planes can zoom and two can scroll line by line, so measure how often each effect is used and draw those cases in strips.

**4.4 Sprites.** Flips, zoom, clipping inside and outside rectangles, shadows and per-sprite colour tables. A flipped sprite needs a textured polygon with careful edge coordinates.

**4.5 Priority.** Sprites belong to groups placed between planes. Convert the mixer's order into ordering-table levels, and test cases where a later sprite covers an earlier one.

**4.6 Blending.** The PS1 has four fixed blend modes. List every blend the game uses, map it to the closest mode, and show me the visible differences.

**4.7 Bitmap plane.** Used for lines, polygons and fills. Draw shapes as GPU primitives where possible. Otherwise upload only what changed.

**4.8 Text, backdrop and windows.**

**4.9 Compare** a fixed set of frames from every stage with the PC picture. Log accepted differences in `docs/RENDER_DIFFS.md`.

**Gate 4:** Icy Isle, the stage with the fewest graphics, matches except for approved differences, and drawing stays within budget.

## Phase 5: Sprite streaming

*Goal: all three characters and the heaviest stages fit.*

**5.1 VRAM cache.** Store frames in slots of a few fixed sizes, evict the least recently used, and never overwrite a frame still being drawn.
**5.2 RAM cache.** Compressed frames in memory, decoded straight into an upload buffer.
**5.3 Prediction.** Load the next animation frames early, since most sequences are known. Use the stage's spawn lists to prepare nearby objects.
**5.4 Upload limit.** Set a maximum per frame from measurement, and spread larger loads over earlier frames.
**5.5 Character sets.** Split each character into play, stage-specific and scene frames. Load only what the stage needs.
**5.6 CD use.** Music comes from the SPU, so the drive is free during play. Read ahead by route position, but the game must survive a slow read.
**5.7 Fallback order,** if something still does not fit: stronger compression, fewer duplicate frames, a brief load between sections, then a player limit in that stage. Ask me before the last two.
**5.8 Worst cases.** Test Wild Water Way, Volcanic Vault and Landslide Limbo with three characters.

**Gate 5:** no missing or late sprites in any test script with one player, and a measured result for two and three.

## Phase 6: Vertical slice

*Goal: a real game from disc.*

**6.1** Title, menu, player select, Icy Isle from start to end, results, game over and restart.
**6.2 Controls.** The game reads movement as trackball counts.
- Digital pad: acceleration and a top speed, tuned to feel controllable.
- Analog stick: proportional speed with a dead zone.
- Mouse: direct counts with adjustable sensitivity.

**6.3** HUD, rings, vitality and prompts using PlayStation buttons.
**6.4** Measure average, 95th percentile and worst frame.

**Gate 6:** I play it on stock settings at 60 fps with pad, stick and mouse, and approve the controls.

## Phase 7: Sound

**7.1** Run the original sound program on the console. It is small, but its tick is about 3,290 times a second, so measure running several ticks together from a timer.
**7.2** Map the 8 sampled and 12 synthesizer voices to 20 SPU voices, leaving 4 spare.
**7.3** Convert pitch, level, pan and envelopes to SPU registers. Apply vibrato and tremolo from the CPU.
**7.4** Load a common bank and a bank per stage. Reduce sample rates only where needed, and list what was reduced.
**7.5** Compare note events with the host log, then listen to every song and effect.
**7.6** Check pause, fades, and sound during loading.

**Gate 7:** event logs match, all songs play and loop correctly, and 60 fps still holds.

## Phase 8: All stages

Use the same steps for each: load, state hashes, picture, special effects, sound, speed, memory, then a short playtest list for me.

| Order | Stage | Watch for |
|---|---|---|
| 1 | Icy Isle | Finish anything left from the slice |
| 2 | Trap Tower | Moving machinery, long end sequence |
| 3 | Desert Dodge | Tornado, quicksand, many particles |
| 4 | Volcanic Vault | Large boulders and lava, second-heaviest graphics |
| 5 | Landslide Limbo | The crumbling floor alone is about 449 KB of sprites |
| 6 | Wild Water Way | Heaviest stage graphics, water effects |
| 7 | Opening and Eggman's Tower | Scripted scenes, final escape |

**Gate 8:** every stage can be finished with every character, all its scripts match the host, and a table reports the worst frame and peak memory.

## Phase 9: Multiplayer, scenes and extras

**9.1 Two and three players.** Multitap, joining during play, HUD, and performance in the worst scenes.
**9.2 Scenes.** Opening, map, rankings, ring tally and ending. The ending's explosion sheet alone is about 564 KB, so stream it or load it in parts.
**9.3 Home features.** Continues, difficulty, vitality, stage select, time attack, sound test and pause.
**9.4 English captions.** The home version builds them in large work buffers at start-up. Make them at build time instead.
**9.5 Memory card.** Settings, rankings and best times in one block, with clear handling of full, missing or damaged cards.
**9.6 Rumble** on DualShock, optional and separate from game logic.
**9.7 Not included:** LAN, wide screen and PC filters. A link-cable mode would be a separate project.

**Gate 9:** the full game can be completed alone and by three players, and saves survive a power cycle.

## Phase 10: Hardware and release

**10.1** Test early and late consoles, CD-R and an optical drive emulator, multitap, mouse and both pad types.
**10.2** Complete playthroughs, two hours of attract mode, repeated stage loads, slow disc reads and unplugged controllers.
**10.3** A clean build from a fresh clone and my ROM set with one documented command.
**10.4** Scan the whole git history for game data.
**10.5** Write the build guide, known differences, credits and lessons for `ps1-workspace-docs`.
**10.6** Prepare a short proposal for the original author, in case a `ports/ps1` contribution is welcome. Do not contact anyone without my approval.

**Gate 10:** release candidate on real hardware. Only source and tools are published.

---

## 6. Main risks

| Risk | First sign | Response |
|---|---|---|
| Three characters do not fit together | 0.5, 5.8 | Per-stage sets, better compression, streaming |
| Large animated objects exceed the upload limit | 0.4 | Load ahead, split frames, reuse repeated parts |
| Line scroll or zoomed planes are slow | 4.3 | Draw in strips, only where the effect is active |
| Blends look different | 4.6 | Closest mode, adjusted palettes, approved list |
| Samples do not fit in SPU RAM | 0.7 | Stage banks, lower rates, shared samples |
| Pad control feels poor | 6.2 | Tune with recorded trackball data, keep mouse support |
| Overlay and pointer mistakes | 3.5 | Build-time check of every function reference |
| Upstream changes quickly | New commits | Stay pinned, merge only between phases |

## 7. Gate report

One page: pass or fail with evidence, RAM, VRAM, SPU RAM and frame times against budget, differences from the arcade game, problems, decisions for me with a recommendation, and the disc image path with a short test list.

Stop and ask before changing a budget, removing a feature, limiting players or altering gameplay.

## 8. First session

Do **Phase 0 only**. Check the paths, build and run the original port, run the scenarios, verify section 3, and produce the graphics and sound censuses. Finish with the Gate 0 report and stop.
