# The PS1's program (phase 3) and Gate 3

2026-12-30. **Gate 3: passed.** The game runs from disc with no picture on a 2 MB console, and gives the host's state hashes.

| Where | Scripts the same | Notes |
|---|---|---|
| CPU simulator (`make test-logic`) | 45 of 45 | every frame compared; reads outside the loaded stage stop it |
| PCSX-Redux, OpenBIOS, 2 MB (`make test-ps1`) | 45 of 45 | hashes every 32 frames, about 12 minutes |
| DuckStation, SCPH-101's BIOS, 2 MB (`make test-duck`) | 15 of 15 | about 5 seconds a script or less |

The check can fail: with a jump 1/65536 of a pixel a frame faster, 2 of 2 scripts were apart on DuckStation (frames 2016 and 2336).

Not tried on a console. The 8 MB build was not needed.

## Time (lines of the 263 of a field, logic alone)

| | Median | 95 % | 99 % | Most |
|---|---|---|---|---|
| By script, PCSX-Redux | 19 to 44 | up to 57 | up to 64 | 3,435 (at power-on) |
| By script, DuckStation | 11 to 41 | 27 to 57 | 33 to 60 | 2,238 (at power-on) |

The plan gives logic 40 % of a frame, 105 lines: the usual frame takes less than half of that. 5 to 34 frames a script are over a
field, all where a scene starts. A stage's data takes 1.4 to 6 s of disc time over a whole script.

## Memory (test build, KB)

| Code | Constants | Data | State | Stage's room | Left of 2 MB |
|---|---|---|---|---|---|
| 307 | 28 | 207 | 444 (45 of it the test's own) | 138 | 860 |

What is left has to hold the sprites (700 planned), the GPU's lists, the renderer, the sound and the songs.
Stacks: 6 KB for the machine, 8 KB for the game; under 1 KB of each was used.

## How it works

- **The game never returns.** It runs on a fiber (`fiber.cpp`); its `frame_done` hook gives the CPU back, psyqo's `frame()` resumes it at
  the next field.
- **Stages.** `platform_stage_start` reads `STAGE_NN.BIN` (code and data) into one room. Its first part is the floors, which the title
  still reads after a stage: the title's block goes at the end of the room.
- **Disc** (`cd.cpp`). A real drive skips sectors without an error when it is served late, so each sector's own address is checked and a
  skipped one sought again. Each sector's own sum (the 4 bytes behind its data) is checked in the RAM, while the program waits, and a wrong
  one read again. Every wait has an end; after a failure the read goes on from the last good sector, at single speed. After an error of the
  drive a Nop (which alone makes it forget an opened lid) and a Pause come first, and one that is not ready is asked for 20 s. Then
  the stop screen: `D15C` and the tries, the sector, skipped and bad ones, errors and the last one's status and number, reads, frames.
- **Crash screen** (`crash.cpp`). Numbers in rectangles, no texture memory: exceptions, hangs, a disc that cannot be read, and a call to a
  function whose stage is not loaded.
- **Test build** (`test_run.cpp`). Plays `TEST.SSI` from the disc and keeps hashes and times in memory, which `tools/ps1/exe/run.py` reads.
- The SDK is psyqo at a pinned commit, in `build/nugget`; `tools/ps1/exe/make.py` gets and builds it.
