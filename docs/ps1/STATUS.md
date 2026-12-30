# Status

Phase 0, branch `phase-0`. **Blocked: the ROM set is not on this Mac.**

- Mode (user, 2026-12-29): fully autonomous through the phases; ask only what cannot be decided here. Rule 8 of `PLAN.md`
  still holds: no pushes unless asked.
- Done: repository, pin, host build, code audit, reuse list (`docs/ps1/FEASIBILITY.md`).
- Next: put MAME's `sonic.zip` (Japan rev. C, 18 files) or its files in `rom/`, then
  `python3 tools/verify_rom.py`, rebuild, `python3 tools/check_scenarios.py`, then 0.4 to 0.8.

Decisions made here:

| Decision | Why |
|---|---|
| Repo `ports/SegaSonic-ps1`, cloned from the local PC clone; `upstream` cannot be pushed to | nobody is contacted without approval |
| psyqo, base layer from Sonic Rush | newest, 60 Hz, tested on the retail BIOS |
| Port documents in `docs/ps1/` | upstream owns `docs/` |
