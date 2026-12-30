# What has to be checked by hand

`make test-full` cannot see these: the emulators do not have it, or somebody has to look or listen. For a console, burn or load the image of
`make ps1` (or of `make debug`, whose last line counts the disc's faults: S sectors skipped, E errors, C wrong sums). Write down the console's model, how
the disc is read (CD-R, an optical drive emulator) and the version at the title's bottom left. **None of this has been done on a console since the fixes
of 2026-12-30.**

| # | Entries | Where | What to do | What has to happen |
|---|---|---|---|---|
| 1 | REG-001, 002, 004 | console | Start a stage, pause, choose EXIT, start again. Ten times | Each time the stage comes; the loading picture moves; no stop screen |
| 2 | REG-005 | console with a lid (the emulators we use have none) | In a stage, open the lid when the music plays, wait 5 s, close it. Again in a loading picture | The game goes on, or waits and then goes on, within some 10 s of closing. A stop screen only if the lid stays open |
| 3 | REG-030 | console, on the television itself | Watch the first loading picture after the power on | It does not jump up or down |
| 4 | REG-043 | console, sound on | Finish a stage; leave one by EXIT; start one from the menu | No note goes on under the loading picture |
| 5 | REG-044, 045, 046 | console, sound on | Leave the title alone for 10 minutes, then play for 10 | The music never stops, stumbles or changes its speed |
| 6 | REG-050 | console | Roll left and right with the cross, jump, walk through the menu | It answers at once. (Counted in PCSX-Redux: 3 fields from the press to the picture) |
| 7 | REG-051 | console, DualShock | Power on without touching ANALOG and roll with the stick. Then press ANALOG twice, and pull the pad out and put it back | The light is on from the start and the stick rolls. After ANALOG was pressed off, the stick is still until it is pressed again. The pad put back works |
| 8 | REG-052 | console, DualShock | Let the stick go; push it a little; push it to the end; OPTIONS > TRACKBALL as it was at first | Sonic stands still; rolls slowly; rolls at full speed |
| 9 | REG-053 | console, two DualShocks | Choose the players for two, then get hit with each | No pad shakes at the choice; only the pad of the one who was hit does |
| 10 | REG-018, 028 | console | Watch the opening (the run at the tower) and the ending, and the TIME ATTACK menu | No lines beside a sprite, no remains of one that is gone |
| 11 | REG-031 | console, on the television itself | Watch Eggman speak in the opening | The letters have a dark outline and can be read |
| 12 | REG-054, 055, 056, 059 | console, `make debug` | Stages 5, 7 and 10 (hexadecimal 0A), and the sparkles at a stage's end | 60 pictures a second nearly always. Write down where it is less, and how much |
| 13 | REG-041, 042 | console | Play a stage alone, then with three | Alone, no character's picture comes late in what you see; with three it may for a moment (accepted) |
| 14 | REG-035 | console's own memory card screen | Look at the game's save | The icon has its own colours, not blue and pink |
