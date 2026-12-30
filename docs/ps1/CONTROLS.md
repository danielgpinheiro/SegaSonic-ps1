# Controls (phase 6.2)

The board has a trackball for each player and one button. The game reads how many counts the ball turned since the last frame, as a
signed byte, and goes by the square of them: a player is at top speed on the ground from about 29 counts a frame, in a jump from about
36. `ports/ps1/platform/ball.c` makes those counts, in whole numbers; `make test-pads` checks it.

| Controller | Moves | Jump | Menus | Pause and join |
|---|---|---|---|---|
| Digital pad | the cross | X, square | cross, X picks, circle goes back | Start |
| DualShock, analog on | the left stick or the cross | X, square | the same | Start |
| PlayStation mouse | the mouse is the ball | left button | push it; left button picks | right button |

- **The cross** starts at 12 counts and reaches 36 after 12 frames (0.2 s): a tap is a small step, holding it is a run. A diagonal is as fast
  as a straight line. Letting go stops at once.
- **The stick** gives counts by how far it is pushed, past a dead zone, and all of them short of its edge: worn sticks reach it too.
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
- **A controller that is pulled out** leaves its player standing; put in again it goes on, as on a PC (`play.py --unplugged`).
- Kept on the memory card (`docs/ps1/CARD.md`).

What only a person can say: whether the numbers feel right. They are `BALL_START` and `BALL_RISE` in `ball.h`, and the ones in OPTIONS.

`tools/ps1/exe/play.py` plays the release with a scripted pad, stick or mouse and says each second where the player is.
