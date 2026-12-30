# Status

**Phase 0 done 2026-12-29: Gate 0 passed on memory** (`docs/ps1/FEASIBILITY.md`). Phase 1 in progress, branch `phase-1`.

- Mode (user, 2026-12-29): fully autonomous through the phases; ask only what cannot be decided here. Rule 8 of `PLAN.md`
  still holds: no pushes unless asked.
- ROM set: `rom/` (the zip and its 18 files; the build reads the loose files).
- Baseline: `python3 tools/check_scenarios.py`, 98 of 98, about 5 minutes with 8 jobs. Run it in the background.
- Open risk: the CPU time of the logic on the PS1 is not measured. Measure it as soon as phase 3 can boot a stage.

Decisions made here:

| Decision | Why |
|---|---|
| Repo `ports/SegaSonic-ps1`, cloned from the local PC clone; `upstream` cannot be pushed to | nobody is contacted without approval |
| psyqo, base layer from Sonic Rush | newest, 60 Hz, tested on the retail BIOS |
| Port documents in `docs/ps1/` | upstream owns `docs/` |
| LZ4 for sprites, each frame alone | best size for its cost of the codecs tried |
| The home version's reference is upstream's own console build | nothing is approved by hand |

Traps met:

- zsh does not split `$VAR` into words, and macOS `xargs -I` stops at long lines but still exits 0: count the results of a batch.
- Memory just above 0x100000000 on macOS reads as numbers of the state (`docs/ps1/UPSTREAM_CHANGES.md`).
