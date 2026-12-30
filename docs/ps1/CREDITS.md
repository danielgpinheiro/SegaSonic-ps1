# PlayStation port: credits

*Back to the [project README](../../README.md#playstation-port-this-fork). How to build it: [BUILD.md](BUILD.md).*

| | |
|---|---|
| SegaSonic The Hedgehog, 1993 | SEGA. The game, its graphics, music and names are theirs; none of them is in this repository |
| The game's C, its PC, Switch and web versions, the test scripts | Sebastian Toyos (cheviman) and `segasonic-port`'s contributors, BSD 3-Clause, from `b11d694`. Without that work there would be nothing to port: every line of the game's logic here is theirs. `README.md` has their own credits |
| The PS1 version, `ports/ps1`, `tools/ps1`, `docs/ps1` | [danielgpinheiro](https://github.com/danielgpinheiro), under the same licence. Parts of the platform layer come from the same author's earlier PS1 ports |
| [psyqo and nugget](https://github.com/pcsx-redux/nugget) | the PCSX-Redux authors, MIT. Linked into the program; fetched when it is built, not kept here |
| [LZ4](https://lz4.org) | Yann Collet, BSD 2-Clause. The library packs on the computer; the PS1's unpacker is written for this port from the format's description |
| [mkpsxiso](https://github.com/Lameguy64/mkpsxiso) | Lameguy64 and contributors, GPL 2. A tool only, nothing of it is on the disc |
| ymfm, MAME's Sega System 32 sound chips | Aaron Giles, the MAME team, BSD 3-Clause (`tools/reference`). They play the synthesizer's instruments on the computer, which are then sampled |
| [psx-spx](https://psx-spx.consoledev.net) | Martin Korth (nocash) and those who keep it: what the console's chips do |
| [PCSX-Redux](https://github.com/grumpycoders/pcsx-redux), [DuckStation](https://github.com/stenzek/duckstation) | the emulators it was tested in |

It is not made, approved or licensed by SEGA or Sony.
