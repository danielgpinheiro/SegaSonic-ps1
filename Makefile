# The PS1 port's commands (the PC game is built with CMake: README.md)
#   make host        the Mac's test programs
#   make test-home   the home version's scripts on the PS1 configuration (about 5 minutes), and the image comparer
#   make test-host   that and the arcade version's 98 scripts (about 5 minutes)
#   make ps1-data    the PS1's data out of the assets, checked against the originals, with each stage's sizes (build/ps1pack)
#   make test-logic  the logic compiled for the PS1, on the data as the PS1 has it, in the CPU simulator (about 10 minutes)
#   make test-render the PS1's pictures against the game's, all 105 scripts, on a model of the GPU (about 10 minutes)
#   make ps1         the PS1's program (build/ps1); make test-ps1 plays the scripts on it in PCSX-Redux
#   make debug       the same with the debug overlay, L2 + R2 shows and hides it (build/ps1/debug)
#   make test-disc   the same at the console's pace: no sprite may come late from the disc with one player
#   make test-duck   a dozen scripts in DuckStation with the console's BIOS, when no other DuckStation runs
#   make test-card  the memory card: made, read again, refused, full, damaged, pulled out (about 3 minutes)
#   make prove       a one-unit speed change is caught
#   make test-fast   every problem found so far that this computer can look for (docs/ps1/REGRESSIONS.md): before each commit, about a minute
#   make test-full   the same and those that need the emulators (PCSX-Redux, DuckStation): about 6 minutes. What is not there is SKIPPED, never passed
PYTHON ?= python3
HOST := build/cmake
PROGRAMS := sonic_game_headless segasonic_home_headless segasonic_ps1_headless

.PHONY: debug host test-home test-arcade test-host test-logic test-render test-pads ps1-data ps1 test-ps1 test-disc test-cd test-duck test-card test-fast test-full prove

host:
	@test -f $(HOST)/CMakeCache.txt || cmake -S . -B $(HOST) -DCMAKE_BUILD_TYPE=Release
	@cmake --build $(HOST) --target $(PROGRAMS) -j8

test-home: host
	$(PYTHON) tools/ps1/test/test_image_diff.py > /dev/null
	$(PYTHON) tools/ps1/test/check_home.py

test-arcade: host
	$(PYTHON) tools/check_scenarios.py --jobs 8

test-host: test-home test-arcade

ps1-data: host
	$(PYTHON) tools/ps1/pack/make.py

test-logic: host
	$(PYTHON) tools/ps1/sim/check_logic.py

test-render: host
	$(PYTHON) tools/ps1/render/render.py --check
	$(PYTHON) tools/ps1/render/uninitialised.py

# the cross's ramp, the stick, the mouse's ball; the buttons CONTROLS gives
test-pads:
	@mkdir -p build
	cc -std=c11 -Wall -Wextra -O1 -fsanitize=undefined -fno-sanitize-recover ports/ps1/test/ball_test.c ports/ps1/platform/ball.c -o build/ball_test
	build/ball_test
	cc -std=c11 -Wall -Wextra -O1 -fsanitize=undefined -fno-sanitize-recover -Iconsole ports/ps1/test/buttons_test.c ports/ps1/platform/buttons.c -o build/buttons_test
	build/buttons_test

ps1:
	$(PYTHON) tools/ps1/exe/make.py release

debug:
	$(PYTHON) tools/ps1/exe/make.py debug

test-ps1:
	$(PYTHON) tools/ps1/exe/run.py --jobs 12

# as it is played, the disc in real time: no sprite late with one player, none missing
test-disc:
	$(PYTHON) tools/ps1/exe/run.py --jobs 10 --paced

# every fault a drive may have, made up: found, read again, the game the same; and with the check off it has to go wrong
test-cd:
	$(PYTHON) tools/ps1/exe/run.py --jobs 8 --cd "S 20" "L 20" "D 150" "A 20" "E 30" "R 60" "B 20" "P 3" "s 20" "b 5" -- menus

test-duck:
	$(PYTHON) tools/ps1/exe/run.py --on duckstation ice_1p ice_3p attract menus opening_2p desert_3p trap_2p volcano_1p stage_04 stage_06 stage_08 stage_0A stage_0C stage_10 stage_11

test-card:
	$(PYTHON) tools/ps1/test/card_test.py

prove: host
	$(PYTHON) tools/ps1/test/prove_harness.py

test-fast:
	$(PYTHON) tools/ps1/regress.py fast

test-full:
	$(PYTHON) tools/ps1/regress.py full
