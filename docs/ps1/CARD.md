# The memory card (phase 9.5)

`ports/ps1/platform/card.cpp`, one block (file `BASLUS-00000SEGASONIC`, shown as SEGASONIC THE HEDGEHOG with the icon in
`art/`, or a ring drawn by the program: `BUILD.md`).

**Kept:** the game's 384 bytes as the cabinet's battery kept them (settings, bookkeeping, rankings: `game_saved_get`), TIME ATTACK's best
times, CONTINUES, TRACKBALL, VIBRATION, VOLUME, the title's song, and each player's buttons.

| Sectors of the block | What |
|---|---|
| 0, 1 | title, icon |
| 4 on | first copy: `SSON`, version, size, a counter, a CRC-32, what is kept |
| 36 on | second copy |

- **Read** at the power on, from either slot. The newest good copy is used. With no file nothing is said.
- **Written** when settings, records or buttons changed and have stayed the same for half a second, on the title, the ranking or OPTIONS,
  never in a stage. The older copy is written, read back, and only then counts: a card pulled out while writing still has the one before.
  What a game adds to the bookkeeping alone does not cause a write; it goes along with the next.
- A sector every second field, about 0.4 s in all. The game goes on.
- **Asked** (in the pause's manner, X or Start picks): before the file is made, when both copies are damaged, before another file of the game is
  written over (another card was put in), when there is no card, no room or no format, and when writing failed (RETRY). After NO or CONTINUE
  nothing more is asked until the next power on.
- A card is never formatted, and nothing is written to one that the player did not agree to.

`make test-card` (`tools/ps1/test/card_test.py`) plays the release with a card's image for each case and looks at the image afterwards. The card
that is pulled out and the one that is swapped are played in PCSX-Redux only.

Not tried: a real card in a real console.

**A save from before 2026-12-30** has 0 in the copy's word at byte 12 (`Copy::feel`), a newer one 1. In such a save a DEAD ZONE of 15 %, the PC's, becomes
the DualShock's 30 %; any other was chosen and stays. `card_test.py` has the three cases.
