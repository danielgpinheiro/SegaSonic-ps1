# Problems found in this port, so that none comes back unseen

Written 2026-12-30 at `e702db3`; the tests were made from it the same day. One entry for each cause; an ID is never used twice.

- **Evidence**: `CC hh:mm` is the Claude Code session `3dad2981` of 2026-12-30, UTC (it began on 2026-12-29, 21:38 local time); "user" is what the
  user reported in it. A name in capitals is a document in this folder.
- **Fix**: the first commit that has it. Much was found and put right before the first commit of the code in question; it is listed all the same.
  Paths without a beginning are in `ports/ps1`.
- **Environment**: where it was seen. PX is PCSX-Redux, DS DuckStation with the SCPH-101's BIOS, "Mac" the programs of `make host`. The user's
  test of 2026-12-30 was of a disc made for a console; which console was not written down. **No fix has been seen on a console yet.**
- **Check**: the test's name in `tests/ps1/regress/fast.py` (`make test-fast`) or `full.py` (`make test-full`). "Proven": with the problem put
  back (`tests/ps1/regress/breaks.py`, `tools/ps1/prove_regress.py`) it failed with its own message, and it passed again without. "By hand": the
  line of [REGRESSION_MANUAL.md](REGRESSION_MANUAL.md). The older checks (`make test-render`, `test-disc`, `test-cd` ...) look at many of them too, in every script.

## Counts

| Group | Entries | Fixed | Fixed then returned | Open | Open, accepted |
|---|---|---|---|---|---|
| Disc reading and the disc's image | 7 | 7 | 0 | 0 | 0 |
| Program, memory and what the logic reads | 11 | 11 | 0 | 0 | 0 |
| Drawing: lists, textures, video memory | 14 | 12 | 2 | 0 | 0 |
| Data made at build time | 5 | 4 | 1 | 0 | 0 |
| Sprites from the disc in time | 7 | 6 | 0 | 0 | 1 |
| Sound | 7 | 7 | 0 | 0 | 0 |
| Pads, stick, mouse, vibration | 5 | 5 | 0 | 0 | 0 |
| Speed | 6 | 5 | 0 | 1 | 0 |
| Building it | 5 | 4 | 1 | 0 | 0 |
| The tests themselves | 12 | 10 | 2 | 0 | 0 |
| **All** | **79** | **71** | **6** | **1** | **1** |

## Disc reading and the disc's image

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-001 | The program stopped or stood still for 3 s in the first load after EXIT, in 1 of 4 tries | psyqo queues a callback at each end of a GPU DMA; 224 small uploads in a frame filled its queue of 32, and the oldest, the end of a disc read, was lost | `78086d3` `platform/gpu.cpp` (`interruptsOff`) | CC 10:26-10:35; STATUS, traps | PX | fixed | high | full: `no_interrupt_of_the_gpus_dma`, proven; by hand: 1 |
| REG-002 | Abort `CDRomDevice::irq() called with no action` after a cancelled read | the read ended before its own Pause was complete, and psyqo aborts at an answer nobody waits for | `78086d3` `platform/cd.cpp` (`abort`) | CC 10:27-10:35 | PX | fixed | high | full: `a_read_given_up`, proven; by hand: 1 |
| REG-003 | One sector too many written, behind the buffer | the retry after a refused last Pause asked for the sector after the last | `7526906` `platform/cd.cpp` (`cdDone`) | CC 18:06-18:20; GATES | found by reading the code | fixed | high | full: `a_refused_pause`, proven |
| REG-004 | A damaged sector would be used as it is: wrong pictures, sound or a crash | only a sector's address was checked, not what is in it | `7526906` `platform/cd.cpp` (`check`) | user 17:45; CC 17:45 | never seen in this port; a risk found by comparing with Sonic R | fixed | high | full: `a_damaged_sector`, proven; by hand: 1 |
| REG-005 | After an error of the drive or an opened lid the retry came at once and could fail for good | no Nop and Pause before the retry, no patience while the drive is not ready | `7526906` `platform/cd.cpp` (LOOK, CALM) | CC 17:45; workspace `docs/hardware/84-cd-read-error-tolerance.md` | never seen in this port; seen in GH3 on a console | fixed | medium | full: `a_drives_error`, proven; by hand: 2 |
| REG-006 | A stage's file was replaced by a disc image: `files moved between the two images` | macOS takes `stage_09.bin` for `STAGE_09.BIN` | `03014a4` `tools/ps1/exe/disc.py` (`discs/`) | CC 03:30 | build | fixed | high | fast: `images_have_names_of_their_own`, proven |
| REG-007 | A disc without a licence kept bytes of one | mkpsxiso writes over an old image and leaves what it does not fill | `316d869` `tools/ps1/exe/disc.py` | CC 16:23 | build | fixed | high | fast: `an_older_image_leaves_nothing`, proven |

## Program, memory and what the logic reads

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-008 | A sprite of junk, and hundreds late or missing, in stage 04 in one build of two | the original reads one entry past the flame machine's rods; the PS1 had there what the linker put | `e456bba` `src/game.h` | CC 12:26-12:38; UPSTREAM_CHANGES | PX, simulator | fixed | high | fast: `nothing_past_the_frames_table`, proven |
| REG-009 | The program stopped when Mighty got out of a trap (5 of 105 scripts) | the packer cut an empty entry off the end of a table | `e456bba` `tools/ps1/pack/program.py` | CC 13:19-13:24 | simulator | fixed | high | fast: `nothing_past_mightys_animations`, proven |
| REG-010 | Wrong colours from frame 35,328 of the three-player game | stage 10 reads palette 10 of 8, left over from stage 0A | `e456bba` `src/system/main.c` | CC 13:47-14:09 | simulator | fixed | high | full: `nothing_past_stage_10s_palettes`, proven |
| REG-011 | The game crashed when Mighty left a trap, on the PC too | upstream animates without an animation (a null pointer) | `75f4495` `src/player/carried_states.c` | CC 08:02-08:04 | Mac | fixed | high | fast: `mighty_leaves_the_trap`, proven |
| REG-012 | A stage's code called while another stage is in memory | shared code calls functions packed into a stage's file | `4f84cac` `tools/ps1/pack/overlays.py` | CC 02:40-02:49 | simulator | fixed | high | fast: `resident_code_calls_no_stage`, proven |
| REG-013 | Wrong state in `death` and in the ending after another stage | the title and the ending go on reading the stage before (floors, camera lists) | `b32e2c7` `tools/ps1/pack/blocks.py` | CC 01:56-02:19 | simulator | fixed | high | fast: `the_title_after_a_stage`, proven |
| REG-014 | The program stopped with a mouse in the port: coprocessor unusable | floating-point instructions; the CPU has no FPU | `17b6484` `tools/ps1/exe/make.py` (soft float, and the build looks for such instructions) | CC 10:44-10:45 | DS | fixed | high | fast: `no_fpu_instructions`, proven |
| REG-015 | Crash at the first start | the linker left the SDK's section `.ramtext` out | `03014a4` `tools/ps1/exe/link.ld` | CC 03:29 | PX | fixed | high | fast: `every_section_is_placed`, proven |
| REG-016 | Endless loop in `memset` and `memcpy` | the compiler turned the C library's own loops into calls to themselves | `b32e2c7`, `03014a4` (a pragma in the C libraries) | CC 01:56 | simulator | fixed | medium | fast: `the_c_library_does_not_call_itself`, proven |
| REG-017 | Two tables became one and a pointer was lost | two of the game's tables have the same name (`text_font`) | `b32e2c7` `tools/ps1/pack/program.py` | CC 01:59 | build | fixed | high | fast: `every_table_has_its_name`, proven |
| REG-078 | Trap Tower does not end: after the climb the roller goes over the floor without breaking it, and the game waits for ever while the sound plays | the fire of a vent outlives its vent when the climb is quick; the vent's object is the last roller's by then, and the fire's end writes 255 into the number of the roller's next event (in the C's `union`; on the board it is a byte that does no harm). On the PC too | `src/objects/stage_03.c` (`fire_vent_burst_animate`), the commit of this entry | user, 2026-12-31, on the disc of `4a502a34`; UPSTREAM_CHANGES | user's test; Mac | fixed | high | fast: `trap_tower_ends`, proven |

## Drawing: lists, textures, video memory

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-018 | Lines beside cutscene sprites (the run at the tower, the jaws, the ending) | a scaled sprite could sample the texel after its own at the last column or row | first `cf379e2`, again `ad85d92` `render/render.c` | user 16:33; CC 04:24, 16:37-16:40 | user's console test, Mac | fixed then returned | high | fast: `scaled_sprites_keep_to_their_texels`, proven; by hand: 10 |
| REG-019 | Pieces of the picture missing: white-out of stage 05, stage 11, then 1,225 frames of Icy Isle, Desert Dodge | fixed-size lists (16 clips, packets, regions) as large as the scripts of the day needed | `cf379e2`, `1e7cfe8`, `fb7d5ba`, `75f4495` `render/render.c` | CC 04:24, 05:00, 07:51-07:58 | Mac | fixed then returned | high | fast: `no_list_is_full`, proven |
| REG-020 | A mirrored sprite squeezed by one row or column (stage 0C) | texel 256 does not fit a byte, and 255 squeezed the whole piece | `501ecb4` `render/render.c` (`quad_add`) | CC 04:53-05:03 | DS | fixed | high | fast: `the_last_column_of_a_page`, proven |
| REG-021 | A small mirrored sprite (snow puff) damaged, only in some builds | a variable read before it was set (`side_find`) | `4261bbd` `render/render.c` | CC 07:18-07:28 | Mac and DS differed | fixed | high | fast: `nothing_unset_is_read`, proven |
| REG-022 | A packet with a word that is no command, on Eggman's monitor after a stage: a console's GPU could hang | a sprite whose window is off the screen was drawn all the same, with a negative width | `75f4495` `render/render.c` | CC 07:58-08:01 | Mac's GPU model | fixed | high | fast: `windows_off_the_screen`, proven |
| REG-023 | Hang at frame 333, the GPU waits for ever | an upload with an odd number of halfwords | `1e7cfe8` `platform/gpu.cpp` | CC 04:30-04:31 | DS | fixed | high | fast: `uploads_are_whole_words`, proven |
| REG-024 | Wrong packets in the menus | memory for a palette taken while another packet was open | `1e7cfe8` `render/render.c` (`palette_for`) | CC 04:48 | Mac | fixed | high | fast: `no_wrong_commands`, proven |
| REG-025 | The full-screen black sprite of stage 06 missing | the GPU drops a quad over 1023 x 511 | `cf379e2` `render/render.c` | CC 04:24 | Mac's GPU model | fixed | high | fast: `large_sprites_are_cut`, proven |
| REG-026 | Sprites drawn over one another in video memory after a change of set | cells still in use were given away | `cf379e2` `render/sprites.c` (`taken`) | CC 04:24 | Mac | fixed | high | fast: `one_sprite_a_cell`, proven |
| REG-027 | The title's two largest sprites never came | the room for unpacking was smaller than they are | `73de2f8` `tools/ps1/pack/sprites.py`, `render/sprites.c` | CC 03:58-04:24 | Mac | fixed | high | fast: `the_largest_sprites_fit`, proven |
| REG-028 | Remains of sprites that erase others | the mask bits of the frame before were left | `cf379e2` `render/render.c` | CC 04:24 | Mac | fixed | medium | fast: `the_mask_bits_are_cleared`, proven; by hand: 10 |
| REG-029 | The pause showed the frame before in grey | the picture on show was taken for the one just made | `78086d3` `platform/gpu.cpp` | CC 10:18-10:24 | PX | fixed | high | full: `the_pause_shows_the_frame`, proven |
| REG-030 | The first loading picture jumped 8 lines at boot | the display's 224 lines were set after the first reads | `e58b72b` `platform/gpu.cpp` | CC 15:41-15:44 | DS | fixed | high | full: `the_first_picture_has_its_place`, proven; by hand: 3 |
| REG-075 | Parts of the pause's rows with words stay in colour (a red patch beside PAUSE in the volcano) | the frame is drawn a second time for the words, from a state that already moved on, and what changed is taken for the words | `platform/pause.cpp` (`first`): drawn without the words too, and compared with that | the test of REG-029, 2026-12-30 | PX | fixed | high | full: `the_pauses_rows_are_grey`, proven |

## Data made at build time

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-031 | Eggman's lettering unreadable | the build made the English lines twice, and the second time the black outline became white | `7027875` `tools/ps1/pack/sprites.py`, `host/ps1_host.c` | user 16:33; CC 16:40-16:41 | user's console test, DS | fixed | high | fast: `eggmans_lines_have_their_outline`, proven; by hand: 11 |
| REG-032 | Sprites no test had met missing: Ray in stage 0B, name entry, other characters | the sets held only what the scripts of the day showed | `fc00bc3`, `3b7dbbd`, `5e77412` `tools/ps1/pack/layout.py`, `also.txt` | CC 06:14-07:15, 10:46-11:09 | Mac | fixed then returned | high | fast: `every_sprite_is_on_the_disc`, proven |
| REG-033 | Every background tile scrambled, and the checker said they were right | the board's order of a tile's bytes was left out of the converter and of its checker | `f5d9095` `tools/ps1/pack/tiles.py` | CC 02:18-02:19 | build | fixed | high | fast: `the_tiles_are_the_games`, proven |
| REG-034 | A mix of old and new data: `the set's sounds` on the console, 688 wrong tiles | a step was run again and the one after it was not | `b17a481` and by hand | CC 09:25-09:37 | build | fixed | medium | fast: `the_disc_has_the_data_that_was_made`, proven |
| REG-035 | The card's icon blue and pink in place of grey | the reduction to 15 colours mixed them | `e58b72b` `tools/ps1/pack/art.py` | CC 15:41-15:45 | build | fixed | medium | fast: `a_grey_icon_stays_grey`, proven; by hand: 14 |

## Sprites from the disc in time

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-036 | Characters' pictures late with one player: the commonest frames were dropped first | the oldest arrival left first, and that is the commonest | `ea636ec` `render/store.c` | CC 05:42-05:49 | Mac | fixed | high | fast: `common_animations_stay`, proven |
| REG-037 | Late when a player joined, at a stage's start, and in Volcanic Vault | nobody's frames were wanted between players; the set opened at the old place of the route; one stretch ahead was too few | `ea636ec` `render/store.c`, `platform/gpu.cpp` | CC 05:41, 07:15 | Mac | fixed | high | fast: `what_comes_is_read_before`, proven |
| REG-038 | `opening_1p` 2 late on the console and 0 on the Mac | the two gave the renderer different room | `fc00bc3` (`render_memory_needs`) | CC 06:26, 07:15 | PX | fixed | high | fast: `one_function_says_the_room`, proven |
| REG-039 | Two or three late in stage 11 after sprites were unpacked over two fields | too much was put off to the next field | `3b051a9` `render/sprites.c` (`PUT_OFF`) | CC 13:24-13:31 | Mac | fixed | high | full: `the_escapes_sprites_come_in_time`, proven |
| REG-040 | 11 to 15 late with one player in the test build | 3.6 KB of new code took a block of the sprites' room | `7526906` `tools/ps1/exe/make.py` (`HEAP_LEAST`) | CC 18:03-18:11 | PX | fixed | high | fast: `the_sprites_have_their_room`, proven |
| REG-041 | Late with two and three players (1,829 in a whole game), and in `death` | more frames wanted at once than the room and the drive give | none | GATES, decision 3; user 19:44 | DS, PX | open, accepted | high | full: `late_with_three_players`, proven; by hand: 13 |
| REG-042 | 48 late in the one-player whole game (82 in the test build) | the whole game was made after the sets: what its player asked for, and where on the way, was not in them, so those blocks were not wanted in time | `727f13b` `tools/ps1/pack/uses.txt` (`render.py --also through_whole_1p`. With the plays of three in them as well, three players had a third more late) | CC 15:51-16:07, 19:42; the evening of 2026-12-30 | DS | fixed | high: in the recorded plays. A player may still do something nobody did there | full: `late_in_the_whole_game`; by hand: 13 |

## Sound

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-043 | The last note sounds on through a load | a song the next set lacks was cut, its notes never let go | `e719f31` `platform/sound.cpp`, `sound/layer.c` | user 16:33; CC 16:42-16:44 | user's console test, Mac | fixed | high | fast: `no_note_stays_on_in_a_load`, proven; by hand: 4 |
| REG-044 | Sound stopped for good at about field 1,100 of the release | the timer's target became 0xFFFF, which PCSX-Redux never reaches | `646f332` `platform/sound.cpp` (`target`) | CC 11:13-11:17 | PX | fixed | high | fast: `the_timers_target`, proven; by hand: 5 |
| REG-045 | The timer taken for stopped and started again | `once a field` can be twice in one after a long frame, and just after a change of set | `fce8aed` `platform/sound.cpp` (`soundWatch`) | CC 12:48-12:52, 13:31 | DS | fixed | high | fast: `the_timer_is_let_alone`, proven; by hand: 5 |
| REG-046 | The music waits 16 ms once in 3,000 to 9,000 fields | the timer's target was within 2 counts of where the counter goes round: the emulators give no interrupt there. (Not psyqo's way of acknowledging, as was written here) | `727f13b` `platform/sound.cpp` (`pastTheRound`); `soundWatch` caught it since `646f332` | CC 13:31; GATES, gate 7; the evening of 2026-12-30: every one of 7 lost had such a target | DS, PX | fixed | high in the emulators | fast: `the_timer_waits_past_the_round`; full: `the_timers_lost_interrupts`; by hand: 5 |
| REG-047 | SOUND TEST silent for some songs | the menus' set lacks the stages' songs | `646f332` (`SOUND_13.BIN`) | CC 11:11-11:17 | PX | fixed | high | fast: `sound_test_has_every_song`, proven |
| REG-048 | The SEGA jingle 4 semitones off | two instruments only the home version plays were not in the survey | `bd5dad6` `tools/ps1/pack/sounds.py` | CC 09:06-09:08 | Mac | fixed | high | fast: `the_jingles_instruments`, proven |
| REG-049 | An endless loop where a set has no song | an empty song ended at once and the list began again | `bd5dad6` `sound/layer.c` | CC 09:14, 09:24 | Mac | fixed | medium | fast: `a_set_without_the_song`, proven |

## Pads, stick, mouse, vibration

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-050 | Buttons a little late | the pads were read a field before the logic used them; the cross took 0.2 s to full speed | `22f9df8` `platform/game.cpp`, `platform/ball.h` | user 16:33; CC 16:45-16:52 | user's console test, DS | fixed | high | fast: `the_cross_is_quick`, proven; full: `from_a_press_to_the_picture`, proven; by hand: 6 |
| REG-051 | The stick did nothing until ANALOG was pressed, and went off after a long load | the program never turned it on; a pad not read for seconds goes back to digital | `946e848` `platform/rumble.cpp` | CC 16:57-17:24 | DS | fixed | high | full: `the_stick_is_on_from_the_start`, proven; by hand: 7 |
| REG-052 | TRACKBALL's numbers wrong for a DualShock | they were the PC's | `c42bf20` `console/console.c`, `platform/ball.c`, `platform/card.cpp` | user 16:57 | user's console test | fixed | high | fast: `the_sticks_dead_zone`, proven; by hand: 8 |
| REG-079 | OPTIONS > TRACKBALL: Sonic blinks for 2 s after he has walked off the screen; the second time he dies, and CONTINUE counts down over the settings | the page is the game's own how to play: a fall costs 8 of his vitality and he comes back as after a hit. On the PC too | `console/console.c` (`run_trackball`), the commit of this entry | user, 2026-12-31 | user's test; Mac | fixed | high | fast: `nothing_is_lost_in_trackball`, proven |
| REG-053 | The second pad shook at the end of the player select | the end of the choice was taken for lost vitality | `1ac8a60` `game/vitality.c` | CC 14:11-14:16 | PX | fixed | high | fast: `a_choice_is_no_hit`, proven; by hand: 9 |

## Speed

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-054 | White-outs and zoomed planes over a field for about 100 frames | two divisions and a full `quad_add` a cell; a plane cut into lines | `6aaba29`, `9cdbb88` `render/render.c` | CC 05:14-05:26 | DS | fixed | high | full: `the_planes_are_quick`, proven; by hand: 12 |
| REG-055 | The sparkles at a stage's end over a field (104 % of the GPU) | large, nearly empty sprites drawn whole | `3b7dbbd` `render/render.c`, `tools/ps1/pack/sprites.py` | CC 08:21-08:43 | Mac's GPU model | fixed | high | fast: `the_gpu_has_time_to_spare`, proven; by hand: 12 |
| REG-056 | Icy Isle's worst part 118 % of a field | mirrored tiles drawn as quads | `007b8af`, `c859b24`, `10b64bc` `render` | CC 09:14-09:59 | simulator, PX | fixed | high | full: `mirrored_tiles_are_quick`, proven; by hand: 12 |
| REG-057 | Single frames over a field in stage 04 | 16 to 28 KB sprites unpacked at 12 cycles a byte | `3b051a9` `common/lz4_block.S` | CC 12:01-12:20 | DS | fixed | high | fast: `unpacking_is_quick`, proven |
| REG-058 | The text layer looked at all its rows every frame | the marks for letters and for rows were one, and they share memory | `205aebe` `render/render.c` | CC 04:50 | Mac | fixed | medium | full: `the_text_is_quick`, proven |
| REG-059 | 89 frames of the whole game over a field, 31 of them with a picture shown, 8 of those a field late | a new level's 56 pages were cleared a cell at a time (241 lines); a bitmap's place was freed by a walk through all sprites for each cell (302 lines). What is left is work: several large sprites unpacked at once, with much to draw | `727f13b` `video_layer_native.c` (`video_pages_fill`), `render/sprites.c` (`sprites_room_take`): 11 or 12 with a picture shown, by the disc's timing, none a field late | GATES, gate 8; the evening of 2026-12-30 | DS | open: 12 of 55,840, much better | high | full: `frames_over_a_field`; by hand: 12 |

## Building it

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-060 | A fresh clone does not build | the tables' list used before it is made; mkpsxiso and submodules taken for there; notes only an old build had | `4d90a8d`, `fc7330b`, `4f663c3`, `8a67884` | CC 11:49-12:07 | build | fixed then returned | high | fast: `what_a_fresh_clone_needs`, proven; full: `a_fresh_clone_makes_the_disc`, proven |
| REG-061 | The same source gives another disc in another folder, with the user's folder names in it | `__FILE__` in the SDK's asserts | `3b051a9` `tools/ps1/exe/make.py` | CC 12:08 | build | fixed | high | fast: `no_folder_names_in_the_program`, proven |
| REG-062 | The Mac's menu picture changed | the PS1's version text was given to the Mac's program too | `501ecb4` `CMakeLists.txt` | CC 05:41 | Mac | fixed | high | fast: `the_menus_picture`, proven |
| REG-063 | The guide named the wrong ROM set, and an install line failed | written from memory | `8e5f312`, `0a0c47e` `docs/ps1/BUILD.md` | CC 17:37-17:39 | docs | fixed | high | fast: `the_guides_rom_set`, proven |
| REG-076 | The first build in a fresh clone fails now and then (`adpcm_encode.dylib`, the linker) | six threads find the encoder's library missing and each compiles it, into one file | `tools/ps1/pack/sounds.py` (`encoder`): a lock, one thread compiles it | the test of REG-060, 2026-12-30: once in 4 clones, and 7 of 60 compiles made at once | build | fixed | high | fast: `one_thread_compiles`, proven |

## The tests themselves

| ID | Symptom | Root cause | Fix | Evidence | Environment | Status | Confidence | Check |
|---|---|---|---|---|---|---|---|---|
| REG-064 | 105 scripts passed with unreadable lettering | the reference's pictures were made with the same fault | `dfa047d` `tests/ps1/home_reference.txt` | CC 17:02-17:12; TESTING | Mac | fixed | high | fast: `the_reference_is_upstreams`, proven |
| REG-065 | State hashes differ at random: 16 of 98 scripts, later 1 run of 15 | macOS puts the program just above 0x100000000, and two numbers read as an address | `e3cf5e4`, again `e456bba` `ports/headless/state/state_notes.c` | CC 01:26, 13:40-13:59 | Mac | fixed then returned | high | fast: `two_numbers_are_no_address`, proven |
| REG-066 | Gates 1 to 5 passed on the first tenth of some stages | the scripts died early | `75f4495` (whole stages played) | CC 07:34-07:51; TESTING | Mac | fixed | high | fast: `every_stage_is_played_to_its_end`, proven |
| REG-067 | `the same as the PC` with nothing compared | a leftover number was taken for the frame count | `60c0e46` `tools/ps1/exe/idle.py` | CC 15:28, 15:33 | PX | fixed | high | fast: `nothing_compared_is_no_pass`, proven |
| REG-068 | A check that failed was not reported | an empty message was taken for no failure | `4f84cac` `tools/ps1/sim/check_logic.py` | CC 02:49 | Mac | fixed | medium | fast: `silent_failures_are_told`, proven |
| REG-069 | The game played by itself in the attract mode | PCSX-Redux read a gamepad connected to the Mac | `0467efd` `tools/ps1/exe` | CC 14:46-14:51 | PX | fixed | high | fast: `no_gamepad_of_the_macs`, proven |
| REG-070 | A test disc without a file the program needs: a hang, later a crash loop and a 112 GB log | the test's disc is made from a shorter list than the release's | `fc00bc3`, again `7320c59` `tools/ps1/exe/run.py` | CC 06:43, 17:01 | PX | fixed then returned | high | fast: `the_tests_discs_have_every_file`, proven |
| REG-071 | Wrong numbers, or a run that dies, after a rebuild while it runs | the run reads addresses from the new program | `59a98d0` `tools/ps1/exe/make.py` (`hold`): a lock by program | CC 08:06, 10:46, 11:22, 13:17 | tools | fixed | high | fast: `no_build_under_a_run`, proven |
| REG-072 | PCSX-Redux ended too early on a busy Mac | the limit was in the Mac's seconds | `0467efd` `tools/ps1/exe/run.py` | CC 08:47, 15:19 | PX | fixed | medium | fast: `the_limit_is_in_fields`, proven |
| REG-073 | A frame-by-frame check that starts again each frame | `testOpen` was called on every frame | `807d48e` `platform/test_run.cpp` | CC 11:57 | PX | fixed | medium | full: `every_frame_is_compared`, proven |
| REG-074 | `through_whole_1p` does not end in PCSX-Redux | its Lua leaves a value on a listener's stack at each call, and that has room for 65,500 | `727f13b` `tools/ps1/exe/run.py` (`eachField`: another listener every 30,000; without, PCSX-Redux ends after 30,000 to 65,500) | CC 14:51, 19:42; TESTING; the evening of 2026-12-30 | PX | fixed | high | full: `a_script_hears_every_field`, `the_whole_game_for_one`, `the_whole_game_in_duckstation` |
| REG-077 | A play said to be paced had no sound and no paced times, and passed | two runs of one program at once: each writes its settings into the same file for a moment | `727f13b` `tools/ps1/exe/run.py` (`patched`: one at a time; and a paced play without sound fails) | the evening of 2026-12-30 | tools | fixed | high | fast: `one_run_at_a_time_changes_the_program` |
