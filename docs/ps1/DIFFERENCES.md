# What is not as on the arcade board

The game itself is the same: the logic is upstream's C, and its whole state is the PC version's in every frame that is compared (`docs/ps1/TESTING.md`).

## From the arcade

| What | Why |
|---|---|
| A stick, the cross or a mouse in place of a trackball | `docs/ps1/CONTROLS.md` |
| Menus, options, continues, TIME ATTACK, stage select, English captions | upstream's home version |
| No test mode, no coins | a cabinet's |
| Loads between the title, player select and the stages; a small picture moves at the bottom right (`BUILD.md`) | a disc |
| The mixing of water, glass and lights is by halves; a few edges are a pixel off | `docs/ps1/RENDER_DIFFS.md` |
| The sounds are ADPCM samples, the synthesizer's instruments too | the PS1 has no FM chip; pitches, levels and times are the game's own |
| Some samples are at a lower rate, in the stages whose sounds are more than 508 KB | the sound memory |

## From upstream's home version on a PC

| What | Why |
|---|---|
| No MULTIPLAYER over a network, no VIDEO page, no EXIT | there is none of it on a PS1. Three players play on one console |
| No WIDE picture | plan |
| The settings are on a memory card, asked for first | |
| OPTIONS > VIBRATION | a DualShock has motors; nothing of the game depends on them |
| VOLUME over 5 is less loud than on a PC | 5 is near the chip's most; each voice is raised as far as it goes |

## With two or three players

A character's picture can be late from the disc when players far apart ask for many at once: the last one stays until it is there. One player's
never are (numbers in `docs/ps1/STREAMING.md`). The game's logic does not wait for it.
