# Testing

`make test-fast` (about a minute, before each commit) looks for every problem that was found once and can be seen without an emulator; `make test-full` (5 to 6
minutes, before a feature is called done) for the others too, in PCSX-Redux and DuckStation. [REGRESSIONS.md](REGRESSIONS.md) has a line for each: what it was, its cause,
its fix and its test. They need the data of `make ps1-data` and the scripts of `make test-home`; what is not there is SKIPPED, which is no pass. `KNOWN` is a problem listed
as open or accepted, no worse than it was. `tools/ps1/prove_regress.py REG-018` puts a problem back in a copy of the repository and shows that its test fails; the copies go to
`../../work/worktrees`. What nobody but a person or a console can see is in [REGRESSION_MANUAL.md](REGRESSION_MANUAL.md).

`python3 tools/ps1/exe/idle.py` leaves the release alone for two hours of the game (PCSX-Redux, or some minutes with `--on duckstation`) and compares what it does with the PC build left alone.

`make test-host` runs everything the Mac can. `make test-home` is its short part (4 minutes): run it after a change of the game's code.

`make test-logic` (10 minutes, after a `make test-home`, whose scripts and references it uses) runs the logic compiled for the
PS1, on the data as the PS1 has it, in our CPU simulator: the hashes must be the references', and a read of a stage's data that would
not be in memory stops it. `make ps1-data` makes the data and checks it against the originals (`docs/ps1/ASSETS.md`).

`python3 tools/ps1/sim/check_logic.py --guards` (4 minutes) does it with a mark after every table and record and says which instruction reads one. The original
reads past the end of some tables: the board had the next table there, a PC's memory mostly something harmless, and the PS1 whatever the
linker put. It was made after a trapped Mighty's animation came from such a place: right in one build, an address error in the next.

`make test-ps1` and `make test-duck` play the scripts on the real program in PCSX-Redux and DuckStation (`docs/ps1/PROGRAM.md`).
DuckStation is shared with other sessions: the runner waits until none runs.
`run.py --kind test-slow --paced` is a disc that only goes at single speed. With `--paced` a script of two or three players (`_2p`, `_3p`) or of a death may have
late sprites and still passes: the line says how many. No other script may.

`make test-cd` (a minute) makes up what a real drive may do, on every Nth sector: skipped, taken too late, silence, given up
in the middle (A), an error, not ready, a wrong bit, or every Nth read's last Pause refused. Each has to be noticed and the game stay the same; and with a check off (the small letters) the run has to go wrong. `run.py
--cd "S 20" -- SCRIPT` does one of them, `--on duckstation` too. With `"E 1"` nothing can be read and the stop screen has to come.
Every other run fails when the disc's counters are not 0.

`through_whole_1p` at the console's pace is over 65,500 fields, and a listener of PCSX-Redux's Lua hears no more than that: `run.py` puts another in its
place every 30,000 (`eachField`). It takes six minutes there and four in DuckStation.

| Check | What it compares | Reference |
|---|---|---|
| `tools/check_scenarios.py` | the arcade version, 98 scripts, 1.5 million frames: state, picture, sound | `tests/reference.txt`, upstream's |
| `tools/ps1/test/check_home.py` | the PS1 configuration, 105 scripts, 905,000 frames: state, picture, sound, compact state | `tests/ps1/home_reference.txt` |
| `tools/ps1/sim/check_unpack.py` | the assembly that unpacks sprites, against the C: all 11,180 frames, any alignment, nothing written outside | |
| `tools/ps1/test/test_image_diff.py` | the image comparer itself | |
| `tools/ps1/test/prove_harness.py` (`make prove`) | a jump 1/65536 of a pixel a frame faster must be caught | |

**Whole stages** (`through_*`, since phase 6). The scripts made before them walk at random, and their `heal` never worked (it writes to the wrong
objects), so the players died early: `ice_1p` saw 27 % of its stage, others a tenth. **What Gates 1 to 5 said of those stages was true
only of their beginnings**, and later parts were wrong: Icy Isle's picture broke down for 1,225 frames when its list ran out of
room. `tools/ps1/test/play_through.py` finds a play that clears a stage: it tries many moves, 24 frames at a time, and keeps the ones that got
furthest with the most vitality. The moves found are numbers in `tests/ps1/through`. Every stage is cleared by one player; with
two and three all but the ones named in `docs/ps1/STATUS.md`. A play that ends the program is kept in `build/ps1test`.

**The whole game** (`through_whole_1p`, `through_whole_3p`): one play from START GAME through all the stages to the ending, 55,600 frames each, with one player
and with three. The first is Sonic's: Ray and Mighty with the same controls end in stage 08, and have each stage alone.

`python3 tools/ps1/test/sanitized.py` plays every script with the compiler's checks for bad memory and undefined arithmetic (half a minute).

**The home reference** is written by `segasonic_home_headless`: upstream's console code as it is, WIDE included and off,
without the LAN library. It plays text scripts through upstream's own script reader. The PS1 configuration
(`segasonic_ps1_headless`) plays the same scripts as binary files, so a mistake in the configuration, in the binary
format or in its player shows as a difference. Never write the reference from the PS1 configuration.

Its pictures were written again on 2026-12-30. Until then our host made Eggman's English lines a second time (`console_prepare_sprites`), so
the reference had the fault the console had, and no check could see it. Upstream's own build of `b11d694`, nothing of ours in it, settled
it: its pictures are ours of now in 102 of the 104 scripts it plays to their end, and were the old reference's in 45. The other two show OPTIONS > TRACKBALL,
whose DEAD ZONE is 30 % on the PS1 at first: the reference is played with that one setting. State and sound stayed as they were.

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
