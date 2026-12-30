# Changes to upstream's files

Base `b11d694`. Everything else of the port is in files of its own.

| File | Change | Why |
|---|---|---|
| `runtime/src/tables.c` | the tables' memory comes from large blocks, one item more than asked each | the state hashes on macOS (`docs/ps1/FEASIBILITY.md`); no value of the game changes |
| `ports/headless/state/state_places.c` | the scripts' made-up records in a block of their own | the same |
| `ports/headless/main.c` | the state in a block of its own; `--ps1-census PATH` | the same; the census |
| `CMakeLists.txt` | `ports/headless/ps1_census.c` | the census |
