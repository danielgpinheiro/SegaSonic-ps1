# Testing

`make test-host` runs everything the Mac can. `make test-home` is its short part (50 s): run it before each commit.

`make test-logic` (about 1.5 minutes, after a `make test-home`, whose scripts and references it uses) runs the logic compiled for the
PS1, on the data as the PS1 has it, in our CPU simulator: the hashes must be the references', and a read of a stage's data that would
not be in memory stops it. `make ps1-data` makes the data and checks it against the originals (`docs/ps1/ASSETS.md`).

`make test-ps1` and `make test-duck` play the scripts on the real program in PCSX-Redux and DuckStation (`docs/ps1/PROGRAM.md`).
DuckStation is shared with other sessions: the runner waits until none runs.

| Check | What it compares | Reference |
|---|---|---|
| `tools/check_scenarios.py` | the arcade version, 98 scripts, 1.5 million frames: state, picture, sound | `tests/reference.txt`, upstream's |
| `tools/ps1/test/check_home.py` | the PS1 configuration, 77 scripts, 616,000 frames: state, picture, sound, compact state | `tests/ps1/home_reference.txt` |
| `tools/ps1/test/test_image_diff.py` | the image comparer itself | |
| `tools/ps1/test/prove_harness.py` (`make prove`) | a jump 1/65536 of a pixel a frame faster must be caught | |

**Whole stages** (`through_*`, since phase 6). The scripts made before them walk at random, and their `heal` never worked (it writes to the wrong
objects), so the players died early: `ice_1p` saw 27 % of its stage, others a tenth. **What Gates 1 to 5 said of those stages was true
only of their beginnings**, and later parts were wrong: Icy Isle's picture broke down for 1,225 frames when its list ran out of
room. `tools/ps1/test/play_through.py` finds a play that clears a stage: it tries many moves, 24 frames at a time, and keeps the ones that got
furthest with the most vitality. The moves found are numbers in `tests/ps1/through`. Every stage is cleared by one player; with
two and three all but the ones named in `docs/ps1/STATUS.md`. A play that ends the program is kept in `build/ps1test`.

`python3 tools/ps1/test/sanitized.py` plays every script with the compiler's checks for bad memory and undefined arithmetic (half a minute).

**The home reference** is written by `segasonic_home_headless`: upstream's console code as it is, WIDE included and off,
without the LAN library. It plays text scripts through upstream's own script reader. The PS1 configuration
(`segasonic_ps1_headless`) plays the same scripts as binary files, so a mistake in the configuration, in the binary
format or in its player shows as a difference. Never write the reference from the PS1 configuration.

**The compact state hash** (`ports/ps1/test/state_compact.c`) is what the console can compute. It takes 773 kinds of
number by value, and pointers to objects by the object's number. It leaves out 14 raw structures whose layout holds
pointers, among them the part of an object that differs by its kind. What those do shows in positions a few frames later;
the host's full hash has them.

**Binary scripts** (`.ssi`, `ports/ps1/test/input_script.h`) have a 12-byte header and 14 bytes for each run of frames with the
same controls: up to 8 KB a script. `tools/ps1/test/scripts.py` makes them, always the same.

**A wrong picture**: `python3 tools/ps1/test/image_diff.py SCRIPT FRAME PICTURE` says how many pixels differ, where the first is,
which layers it is made of, and which sprites lie there.

Upstream faults found while writing the scripts, not fixed here because no player reaches them:

- Arcade scripts that poke the cabinet's settings (`ending`, `players_3`) crash the console build, which has no such cabinet.
- The debug section skip (F7, F8) crashes in stages 5 and 6, and past the end of others.
