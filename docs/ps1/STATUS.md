# Status

**Phase 0 done 2026-12-29: Gate 0 passed on memory** (`docs/ps1/FEASIBILITY.md`). 

**Phase 1 done 2026-12-29: Gate 1 passed** (`docs/ps1/TESTING.md`). `make test-host` passes: arcade 98 of 98, home version 45 of
45. A jump one unit faster is caught in 4 of 4 scripts.

**Phase 2 done 2026-12-29: Gate 2 passed** (`docs/ps1/ASSETS.md`: formats, checks, sizes by stage). `make ps1-data` makes the data.

**Phase 3 done 2026-12-30: Gate 3 passed** (`docs/ps1/PROGRAM.md`). `make test-ps1`, `make test-duck`.

**Phase 4 done 2026-12-30: Gate 4 passed for the drawing** (`docs/ps1/RENDERER.md`, `docs/ps1/RENDER_DIFFS.md`). `make test-render`.

**Phase 5 done 2026-12-30: Gate 5 passed in the emulator** (`docs/ps1/STREAMING.md`). `make test-disc`. No sprite missing or late with one
player; two and three measured.

**Phases 6 to 10: what could be done without a person or a console is reported gate by gate in `docs/ps1/GATES.md`.** Branch `ps1` (`phase-6` until 2026-12-30).
The user's first console test (2026-12-30) found five things, all fixed: `GATES.md`, "Your console test". A disc with them awaits the user.
Open for the user: the mixing by halves (`RENDER_DIFFS.md`), how the controls feel, how it sounds, and everything on a console.

- Mode (user, 2026-12-29): fully autonomous through the phases; ask only what cannot be decided here. Rule 8 of `PLAN.md`
  still holds: no pushes unless asked. Asked on 2026-12-30: public at `danielgpinheiro/SegaSonic-ps1`, remote `fork`, branch `ps1`.
- ROM set: `rom/` (the zip and its 18 files; the build reads the loose files).
- Baseline: `python3 tools/check_scenarios.py`, 98 of 98, about 5 minutes with 8 jobs. Run it in the background.
- The logic's CPU time, estimated by our R3000A simulator (`tools/ps1/sim/mipsim.c`): medians 31,000 to 95,000 cycles a frame,
  95 % 72,000 to 113,000, of a budget of 225,000 (40 % of 564,480); 8 to 34 frames a script are over a whole frame (scene loads,
  15.2 million at most). On the emulators the medians are 11 to 44 lines of a field's 263; a console was not tried.

Decisions made here:

| Decision | Why |
|---|---|
| Packed sprites in blocks of 5 sectors, by route and by character | a read is short, and one player's always fit |
| A character's last frame stays while the next one is read | better than nobody there; counted as late |
| Repo `ports/SegaSonic-ps1`, cloned from the local PC clone; `upstream` cannot be pushed to | nobody is contacted without approval |
| psyqo, base layer from Sonic Rush | newest, 60 Hz, tested on the retail BIOS |
| Port documents in `docs/ps1/` | upstream owns `docs/` |
| The program's data is linked at build time into blocks at one address | no loader, no relocation on the console; the simulator proves nothing outside the block is read |
| The title's block goes at the end of the stages' room | a new game reads the floors of the stage played before it |
| 8 samples kept at a lower rate | five stages were over the sound memory; the least noise added |
| LZ4 for sprites, each frame alone | best size for its cost of the codecs tried |
| The home version's reference is upstream's own console build | nothing is approved by hand |
| The home reference is recorded without the LAN library | a script that opens MULTIPLAYER must not use the network, and the PS1 has none |
| The video's state is packed (`SEGASONIC_VIDEO_PACKED`) | 176 KB in place of 688; the hash of its contents is the same on all frames of the 45 scripts |
| A stage's own C is in its block; what another stage may call stays resident (`tools/ps1/pack/overlays.py`) | 40 KB less resident; the simulator stops at an instruction read outside the block, and the lists of what each stage spawns are followed too, for what no script meets |
| The cabinet's test mode is left out (`ports/ps1/game/no_test_mode.c`) | nothing opens it without the cabinet's switch |
| MULTIPLAYER (the LAN's), EXIT and OPTIONS > VIDEO are left out by a flag that the tests leave off (`console_ps1_lines`) | the PS1 has no use for them, and the scripts go through the menus as they are on the PC |
| VOLUME over 5 raises each voice, up to the chip's most | the chip's own volume is already at its most at 5, the game's own level |

Plays that were looked for and not found (`tools/ps1/test/play_through.py`; more players make a stage harder for a search that moves them all
alike): the opening with two, Trap Tower (03) with three, stage 0F with three, stage 0B with two and with three. The whole game with
three players (`through_whole_3p`) goes through all of these stages to the ending, so each is finished by three there.

Traps met:

- psyqo puts an entry in its queue of 32 callbacks at each end of the GPU's DMA, an empty one too, and loses the oldest when the queue is
  full: a disc read's end was lost so, and the program waited for ever (`gpu.cpp`).
- The CPU has no FPU, and such an instruction stops the program only where it is met (a mouse in the port, once): the build looks for them.
- A timer's target of 0xFFFF never comes in PCSX-Redux (`SOUND.md`).
- What the logic reads outside a table depends on what the linker put there. One such read of the original's (the flame machine's rods) drew
  nothing on the board and junk here in one build of two (`UPSTREAM_CHANGES.md`), and an empty entry at a table's end, cut off when the data was packed,
  could stop the program when Mighty got out of a trap: `check_logic.py --guards` looks for them all. A fault that comes and goes with unrelated changes is
  this kind.
- After a frame longer than a field psyqo starts the next at once: "once a field" can be twice in one.

- zsh does not split `$VAR` into words, and macOS `xargs -I` stops at long lines but still exits 0: count the results of a batch.
- Memory just above 0x100000000 on macOS reads as numbers of the state (`docs/ps1/UPSTREAM_CHANGES.md`).
