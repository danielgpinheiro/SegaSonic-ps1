# Sound (phase 7)

The arcade's sound program plays the music and the effects on 8 sampled voices and a synthesizer. The program's own C (`src/sound`) is
upstream's and is not changed. What is under it is new: `ports/ps1/sound/layer.c` in the place of the PC's mixer.

## How it works

- **Nothing is synthesized on the console.** The synthesizer's patches are short samples with a loop, made at build time with the
  samples, all as the PS1's ADPCM (`tools/ps1/pack/sounds.py`). The envelopes are worked out by the layer: the chip's own are not used.
- **A set a stage.** `SOUND.BIN` has what every stage plays and stays in the sound memory; `SOUND_NN.BIN` has the rest and the stage's
  songs. It is read when a stage starts, while nothing is shown. The songs lie at the end of the stage's room.
- **Time.** The program's main loop and its tick are 19,740 and 3,290 times a second. They are run 84 passes together, in the same order,
  from root counter 2: a batch each 4.255 ms, whatever the game is doing, loads included. The program has its own stack of 1.5 KB.
- **A note after a note** of the synthesizer waits its 1.35 ms, as upstream measured on the board.
- **A test's time** is the game's own in place of the timer, so its events come at the same frames each time and can be compared.

## Rules

- When a set changes, a song that the new one lacks stops. On the PC it would go on into the next scene for some frames; the arcade's
  display is off then.
- The notes such a song had on are let go (`sound_music_ends`): the program goes on in the load, but nothing would end them, and the last
  ones sounded until the game went on. The program is not told, so its events stay the PC's. SOUND TEST's songs that are read first: the same.
- An effect that is still sounding when its set leaves is cut ("tails" in the layer's counts).
- **The pause** holds the timer and the voices' pitches: all goes on from there. EXIT starts the program afresh.
- A sound that is asked for in a stage whose set lacks it is silent and is counted ("missing").

## What a set has

All that the tests' 98 + 101 scripts asked for there, what random play asked for (`asked.txt`, from `tools/ps1/test/wander.py`), and the
sounds asked for in 6 stages or more. Each sound's samples and patches come from playing it alone for five minutes.

Where a set is over the sound memory's 508 KB, some samples are kept at a lower rate, the ones with least to lose first, the same in every
stage. The build prints them with the noise it adds.

## SOUND TEST

It is reached from the scenes' set, which has no room for every song in its usual load (it is read between stages too, where a second more
would show). A song that a set lacks is noticed (`soundLacks`), and `SOUND_13.BIN`, the scenes' sounds with every song (498 KB of sound
memory, 209 KB of songs), is read then, once; the picture stays. The song starts when it is in.

## The timer

The program's batches run from root counter 2 at a target that moves. Two rules came from a program that stopped for good at about field
1,087 in PCSX-Redux: the target is never 0xFFFF or 0 (`target()`), and once a field `soundWatch()` starts the timer again if no batch has run
since the last (`g_soundTime.lost` counts them: none any more). Until the evening of 2026-12-30 the music waited 16 ms once in some 3,000 fields (REG-046): each time
the target was within 2 counts of where the counter goes round, and the emulators give no interrupt then. `pastTheRound()` waits 64 counts (15 us) more.
And the BIOS's own handler of the timer, which comes after ours, does not acknowledge it any more (`syscall_setTimerAutoAck`): by its code it could take
one that ended in between; that was not seen to happen.

**During loads** the program goes on from the timer: over a play with the title, a stage, game over and the demos, no batch was more than
0.09 ms late (`tools/ps1/exe/play.py` says it at its end; PCSX-Redux). Only while a set is written to the chip is it held. **Fades** are the sound
program's own, by levels: they are among the events that are compared.

## Checks

| Check | What | Result |
|---|---|---|
| `tools/ps1/sound/compare.py` | on the host, each note, pitch, level and end the program asks for, against the PC's; and how loud both are in bands | the same events in every script |
| `tools/ps1/sound/loads.py` | 1.5 s of waiting at each set, as a load: no note of a cut song still sounds at its end | 184 such loads, none (135 without the rule) |
| `tools/ps1/exe/run.py` | the same events from the console's program in an emulator, against the host's | every script it runs; `make test-ps1` |
| `tools/ps1/sound/songs.py` | each line of SOUND TEST alone for five minutes, against the PC's program: every song the game has (04 to 11) is in one of them | 10 of 10 the same, nothing missing; 7 come round and still play at the end, 3 end where the PC's do |
| `run.py --pause` | the events after a pause are those of a play without it | the same |
| `tools/ps1/pack/verify_sounds.c` | every packed sound decoded against the game's | in `make ps1-data` |

What only a person can say: whether it sounds right. The PS1's own interpolation and ADPCM's noise are different from the arcade's.

## Cost

5.8 to 7.1 % of the CPU in play, and 24 to 29 of a field's 263 lines at the most (DuckStation, 32 whole stages).
