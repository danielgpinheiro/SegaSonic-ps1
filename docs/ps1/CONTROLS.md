# Controls (phase 6.2)

The board has a trackball for each player and one button. The game reads how many counts the ball turned since the last frame, as a
signed byte, and goes by the square of them: a player is at top speed on the ground from about 29 counts a frame, in a jump from about
36. `ports/ps1/platform/ball.c` makes those counts, in whole numbers; `make test-pads` checks it.

| Controller | Moves | Jump | Menus | Pause and join |
|---|---|---|---|---|
| Digital pad | the cross | X, square | cross, X picks, circle goes back | Start |
| DualShock | the left stick or the cross | X, square | the same | Start |
| PlayStation mouse | the mouse is the ball | left button | push it; left button picks | right button |

- **The cross** starts at 24 counts and reaches 36 after 4 frames (0.07 s): a tap is a smaller step, holding it is a run. A diagonal is as fast
  as a straight line. Letting go stops at once. (It was 12 counts and 12 frames, 11 % of the speed at first: it felt late.)
- **The stick**, set for a DualShock from psx-spx's measured pads ("Analog Joypad Range"). It rests up to 23 (SCPH-1200) and 38 (SCPH-110)
  of 127 from the middle, so the dead zone is 30 % at first (the PC's 15 % would creep). The older Dual Analog
  (SCPH-1150) can rest at 47: if Sonic creeps with one, DEAD ZONE at 40 % stops it. A new SCPH-1200 reaches 109 to its right, so
  all of the speed is there from 100 on. In between the speed goes with the lean: the counts by its root, as the game squares them. A save
  from before whose dead zone was the PC's gets the new one.
- **From the press to the picture**: the pads are read as a field starts, the logic has them at once, the GPU draws in the next field and the
  picture is on the screen in the one after. Until 2026-12-30 the wait was at the game's own end of a frame, after the pads: a field more
  (measured in DuckStation with one press in the menu: 5 fields to the first other picture, now 4, by the same count). A field less still would need
  the CPU's and the GPU's work in one field: 5 to 75 % of the frames are over that, so pictures would be repeated or left out.
- **The mouse** is upstream's rolling ball: what it is pushed adds speed, drag and friction take it away. At most 100 counts a frame, as the
  board's byte turns round past 127.
- **OPTIONS > TRACKBALL** changes the top speeds, the dead zone, the mouse's speed and how the ball rolls on.
- **OPTIONS > CONTROLS** shows each player's buttons and changes them (`buttons.c`, by the PC's rules): a button that another action had is
  swapped, and the menus' ACCEPT is never left without one. The pictures are Kenney's Input Prompts Pixel (CC0), upstream's own; the
  build makes rows of one colour of them (`tools/ps1/pack/prompts.py`).
- Players 2 and 3: port 2, or a multitap in port 1 (A, B, C).
- **OPTIONS > VIBRATION** (on at first): a DualShock shakes when its player loses vitality, longer and stronger the more it was. The board has
  nothing of the kind: `rumble.cpp` only reads the game's state, and a test plays without it. A pad right in port 1 or 2, not in a multitap. The
  first analog pads with one motor get the way they know. Not felt on a real pad yet.
- **A DualShock's stick is turned on by the program** (`rumble.cpp`, command 44h with the motors' settings): the pad is digital when it gets
  power, and again when nobody read it for some seconds. Its ANALOG button still works, and what the player chose stays: such a pad says 00h for
  5Ah (psx-spx; DuckStation leaves that out for a game it does not know, so it was not seen working). Pads in a multitap need the button.
- **A controller that is pulled out** leaves its player standing; put in again it goes on, as on a PC (`play.py --unplugged`).
- Kept on the memory card (`docs/ps1/CARD.md`).

What only a person can say: whether the numbers feel right. They are `BALL_START` and `BALL_RISE` in `ball.h`, `STICK_FULL` in `ball.c`, and the ones in OPTIONS.

`tools/ps1/exe/play.py` plays the release with a scripted pad, stick or mouse and says each second where the player is.
