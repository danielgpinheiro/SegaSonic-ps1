# Build SegaSonic The Hedgehog for PlayStation yourself

*Back to the [project README](../../README.md#playstation-port-this-fork). Whose work it is: [credits](CREDITS.md).*

You need your own ROM set of SegaSonic The Hedgehog: MAME's `sonic` (Japan, rev. C), the `sonic.zip` of 18 files. None of it is in this repository, and
the disc is made from it: **the image is yours alone, never share it.**

Checked on macOS (Apple silicon). Linux should work and was not tried; on Windows use WSL, not tried either.

## What you get

The whole game on an unmodified PlayStation (2 MB of RAM): every stage with Sonic, Ray and Mighty, one to three players, TIME ATTACK, STAGE SELECT, the
English captions, saves on a memory card and DualShock vibration. The game's own C runs at 60 frames a second, and its state is the PC version's on every
frame of the test scripts.

It was tested in DuckStation (with a console's BIOS) and PCSX-Redux. A first try on a real console (2026-12-30) found five problems, which are fixed since;
the fixes have **not been verified on a console yet**. In the busiest places some frames take longer than a 60th of a second, and with two or three
players a character's picture can come late from the disc.

## What has to be there

| Tool | For | macOS (Homebrew) |
|---|---|---|
| CMake 3.20 or later, a C and C++ compiler, `make` | the game on the computer, which makes and checks the data | `brew install cmake`, Xcode's tools |
| Python 3.10 or later with numpy | the converters | `python3 -m pip install numpy` |
| `mipsel-none-elf-gcc` (16.x was used) | the PS1's program | `brew tap pcsx-redux/mips`, then `brew install mipsel-none-elf-gcc`; Linux: nugget's [guide](https://github.com/pcsx-redux/nugget/blob/main/psyqo/GETTING_STARTED.md) |
| liblz4 | packing the sprites | `brew install lz4` |
| `mkpsxiso` 2.x (2.30 was used) | the disc's image | https://github.com/Lameguy64/mkpsxiso/releases; on the `PATH`, or `MKPSXISO=` its path |
| git | upstream's submodules, and psyqo, fetched at the pinned commit (the first build needs the network) | Xcode's tools |

About 2 GB of disk. No emulator, no Sony tools or libraries.

## The commands

```bash
git clone --recursive -b ps1 --single-branch https://github.com/danielgpinheiro/SegaSonic-ps1.git
cd SegaSonic-ps1
tools/ps1/make_disc.sh PATH_TO_YOUR_ROM_SET      # a folder with its files, or a .zip
```

With mkpsxiso somewhere else: `MKPSXISO=/path/to/mkpsxiso tools/ps1/make_disc.sh …`. Take the sources with git and not as GitHub's ZIP, which has neither
the submodules nor the commit the title shows.

It takes some minutes, most of it once. The disc is `build/ps1/release/segasonic.bin` with its `.cue`. The same sources and tools give the same
bytes.

**Pictures of your own** (they show the game's characters, so they are not in git; Python's `pillow` is needed for them). In a folder `art/`:
`loading.gif` (any animation on one plain colour) moves at the bottom right while the disc is read, and `card_icon.png` (or `.webp`) is the memory
card's icon. Without them it is eight turning dots and a ring. A card that has the game's file already keeps its icon.

The title shows at the bottom left which commit the program was made from (`-DIRTY`: with changes of your own); `VERSION.TXT` on the disc has it too.
So the image's bytes are the same only from the same commit, the same ROM set and the same pictures.

`make debug` makes `build/ps1/debug/segasonic.cue`: the same game with a box at the top right, counted each second: pictures shown a second, and what
is taken of the RAM, the VRAM and the sound chip's RAM (without its first 4 KB, which it uses itself). L2 and R2 together hide it and show it again.
Its box takes 8 KB of the sprites' memory. The last line is the disc's, since the start: S sectors the drive skipped, E reads that failed, C sectors whose
sum was wrong. All are put right by reading again; on a drive and a disc that are good they stay 0.

It is not licensed: no Sony text or logo is in it. An emulator plays it; a console needs what lets it start such discs. `PS1_LICENSE=your/LICENSE.DAT make debug`
(or `make ps1`) puts a licence file of your own in sectors 0 to 11, for a console that looks for it.

## Playing

Open `segasonic.cue` in an emulator, with a PlayStation BIOS of your own.

| | |
|---|---|
| The ball | the cross, a DualShock's left stick, or a PlayStation mouse |
| Jump | X or square |
| Join, pause | Start |
| Players 2 and 3 | port 2, or a multitap in port 1 |
| Saves | a memory card in slot 1 or 2, one block, asked for first (`docs/ps1/CARD.md`) |

OPTIONS > TRACKBALL sets how the cross and the stick roll Sonic. More in [CONTROLS.md](CONTROLS.md); what is not as on the arcade board in
[DIFFERENCES.md](DIFFERENCES.md).

## When a step fails

| What you see | What to do |
|---|---|
| `… is not there` | install what the line names, or put it on the `PATH` |
| `which ROM set?` | give the path of the folder or the zip; `rom/` has none yet |
| the ROM is refused, or a file is missing | `python3 tools/verify_rom.py` says which; it has to be the Japanese rev. C set, all 18 files |
| `build/nugget is at …` | delete `build/nugget`: the next build fetches it again at the right commit |
| something odd after an update | `git submodule update --init`, then the command again |

## Tests

`make` commands at the top of the `Makefile`. `make test-host test-logic test-render` need no emulator. `make test-ps1` and `make test-card` need PCSX-Redux,
`make test-duck` a headless DuckStation with a console's BIOS; where they are looked for is at the top of `tools/ps1/exe/run.py`.
