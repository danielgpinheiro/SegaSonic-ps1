# The PS1 port's commands (the PC game is built with CMake: README.md)
#   make host        the Mac's test programs
#   make test-home   the home version's scripts on the PS1 configuration (about 50 s), and the image comparer
#   make test-host   that and the arcade version's 98 scripts (about 5 minutes)
#   make ps1-data    the PS1's data out of the assets, checked against the originals, with each stage's sizes (build/ps1pack)
#   make test-logic  the logic compiled for the PS1, on the data as the PS1 has it, in the CPU simulator (about 1.5 minutes)
#   make prove       a one-unit speed change is caught
PYTHON ?= python3
HOST := build/cmake
PROGRAMS := sonic_game_headless segasonic_home_headless segasonic_ps1_headless

.PHONY: host test-home test-arcade test-host test-logic ps1-data prove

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

prove: host
	$(PYTHON) tools/ps1/test/prove_harness.py
