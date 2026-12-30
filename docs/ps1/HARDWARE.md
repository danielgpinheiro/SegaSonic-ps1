# To try on a console (phase 10.1)

Nothing here was done yet. The disc is `build/ps1/release/segasonic.cue`; it is not licensed unless `PS1_LICENSE` was set (`BUILD.md`), and a CD-R needs a console that starts such discs either way. Write down the
console's number (SCPH-...), CD-R or drive emulator, and which pads.

| # | Do | Should happen | What it proves |
|---|---|---|---|
| 1 | Power on, wait | logos, title, demos, ranking, again and again; music in all | the boot, the drive, the sound |
| 2 | Leave it for two hours | still going, no numbers on a coloured screen | long running, the drive's wear |
| 3 | Start, START GAME, Sonic; play Icy Isle's or the first stages with the cross | the picture never stops or tears; no sprite is missing | the GPU's real speed |
| 4 | The same with a DualShock's stick (Analog lit), then a mouse in port 1 | the ball follows; X and square, or the left button, jump | 6.2 |
| 5 | Get hit with a DualShock | it shakes shortly; off in OPTIONS > VIBRATION | 9.6 |
| 6 | Pull the pad out in a stage, put it in again | the character stands; then goes on | 10.2 |
| 7 | A second pad in port 2, then a multitap in port 1 with three | each joins with Start | 9.1 |
| 8 | Change VOLUME with a card in; say yes to its question; power off, on | VOLUME is as it was; the BIOS shows the file with its icon (yours from `art/`, or a ring) | 9.5 |
| 9 | Open the lid in a stage, close it | it goes on, if the lid is closed within 20 s; characters may be missing meanwhile. Later: numbers on a purple box. Only made up in emulators so far | the drive's errors |
| 10 | Listen to each line of OPTIONS > SOUND TEST | the songs as you know them | 7.5 |
| 11 | With the debug disc: read the line `CD S E C` after some stages, and write the numbers down | 0 0 0, or numbers and a game that goes on | what the drive does wrong, and that it is put right |

An early console (SCPH-1001 to 5501) and a late one (7501 or later, or a PSone) matter most: their GPUs and drives are different.

**If numbers on a coloured screen come**: a photo of it is all that is needed (`crash.cpp` says where the program was).
