# Changes to upstream's files

Base `b11d694`. Everything else of the port is in files of its own.

| File | Change | Why |
|---|---|---|
| `runtime/src/tables.c` | the tables' memory comes from large blocks, one item more than asked each | the state hashes on macOS (`docs/ps1/FEASIBILITY.md`); no value of the game changes |
| `ports/headless/state/state_places.c` | the scripts' made-up records in a block of their own | the same |
| `ports/headless/main.c` | the state in a block of its own; `--ps1-census PATH`; the calls to `ports/ps1/host/ps1_host.c` (home version only), also asking whether the PS1's renderer wants the picture | the same; the census; the PS1's tests |
| `CMakeLists.txt` | `ports/headless/ps1_census.c`; `segasonic_home_headless` (the console build without the LAN library) and `segasonic_ps1_headless` (`SEGASONIC_PS1`) | the census; the PS1's tests |
| `console/console.c`, `console.h` | `SEGASONIC_PS1` leaves WIDE out; `console_bitmap_hidden`, taken out of `console_draw_frame` | the PS1 has no wide picture (and WIDE is the only code with doubles); its renderer asks whether the bitmap shows |
| `console/console.c` (`CONTROLS_WAITING_TEXT`) | the PS1 says PRESS A BUTTON, as the Switch does | it has no keyboard |
| `console/console.c`, `console.h` | `console_ps1_lines` (off unless the PS1's program sets it): no MULTIPLAYER, EXIT, OPTIONS > VIDEO; `console_out_of_game`, `console_title_shown` | the PS1 has none of them; the memory card is written outside the stages; the version is drawn on the title |
| `console/console.c` (`DEAD_ZONE_AT_FIRST`) | the stick's dead zone is 30 % at first on the PS1, 15 % elsewhere as it was | a DualShock's stick rests further from the middle (`CONTROLS.md`) |
| `console/console.c`, `console.h` | `OPTION_VIBRATION` and the setting `vibration` (on at first), a line of the PS1's OPTIONS only | the DualShock's motors; the game never reads it |
| `runtime/src/video_draw.c`, `runtime/include/video/picture.h` | `picture_leave_out_sprites` | the image comparer |
| `runtime/include/game/platform.h`, `runtime/src/tables.c`, `src/stage/camera.c` (`start_stage_view`), `src/scenes/title.c` | `platform_stage_start`: a stage's (or the title's) data are about to be read; does nothing on the PC | the PS1 has one stage's data in memory |
| `runtime/include/video/native.h`, `runtime/src/video_layer_native.c` | `SEGASONIC_VIDEO_PACKED`: the tile memory as words, the two sprite lists the game draws in, no picture bitmap copies | the state takes 176 KB in place of 688; `make test-logic` compares its hash with the unpacked one's on every frame |
| the same two files | `video_marks`: which characters and colours were written (PS1 only) | the renderer uploads only those |
| `src/player/carried_states.c` (`trapped_struggle`) | no `animate()` without an animation | Mighty getting out of a trap ended the PC's program (the original's table is one short; the board read its program at 0). All it would change is written again right after, so the game is the same. Test: `through_volcano_3p-trapped` |
| `src/game.h` (`sprite_frame_record_by_tile`) | on the PS1 a frame past the table's end is an empty record | the flame machine's rods read one entry past their five when the machine breaks with them out of its wall (frame `FFB2`). The board's ROM has `FFFF` there and the PC's memory a record that draws nothing; the PS1's had whatever the linker put after the table, and in one build that was a sprite of junk |
| `src/system/main.c` (`run_vblank_copies`) | on the PS1 the 10th frame of stage 10's palette animation, whose table has 8, is taken from the ending's palettes, which follow it in the ROM | a stage's palette animation goes on from the frame the stage before left, which can be the 10th (stage 0A). The board then shows the ending's palette for 4 frames; the PC's and the PS1's memory have other things there. It does not show in that play (the pictures are the same). Found by `check_logic.py --guards`, `through_whole_3p` |
| `ports/headless/state/state_notes.c` (`note_row`) | a word of a raw structure is never taken for a function | macOS puts the program just above 0x100000000, so two numbers of the state side by side, the second a 1, read as a function's address: the hash of one frame of `through_desert_1p` was wrong in 1 run of 15. No reference changes |
| `README.md` | a note at the top and the section "PlayStation port (this fork)" | what this port is, with links to its guide and credits |
| `.github/workflows/build.yml` | a push builds upstream's packages on `main` only | this fork's branch is `ps1`, and none of those packages is its own |
