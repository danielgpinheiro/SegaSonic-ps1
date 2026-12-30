# Where the PS1's picture differs from the game's

Measured on 394,045 frames of 45 scripts (`make test-render`). "Far" is a pixel more than 6 steps of 31 away over its three colours.
By script, the median frame has at most 0.4 % of far pixels, and 95 % of the frames at most 2.5 %.

| What | Why | Seen as |
|---|---|---|
| Mixing by halves | the arcade mixes by eighths, the PS1 by a half (or adds a quarter): the game's 3/8 and 5/8 become 1/2 | water, glass and lights a little lighter or darker. In the ice stages up to 60 % of the pixels are a step or two off, few are far |
| Black | the PS1 does not draw a colour of 0 | black inside a sprite or tile is the darkest blue, one step of 31 |
| Scaled sprites and zoomed planes | a quad's corners have whole texels | at some sizes a row or column of texels is one pixel off. It depends on where the sprite lies in VRAM. Never what lies beside it there: `strays` in `render.py` counts such pixels, and has to be 0 |
| Sprites that erase others, during mixing | the mask bit is asked for by both | the edge of such a sprite is not mixed |
| The title's first frame | its sprites are asked for when they must already show | not all of it for a frame (phase 5) |

**Waiting for the user's yes:** the mixing. Nothing nearer is possible in one pass; two more passes would cost the GPU another third of a
field in the ice stages.

`python3 tools/ps1/render/render.py --show ice_1p 2016` makes the pictures side by side in `build/ps1render` (they are the game's: they stay there).
