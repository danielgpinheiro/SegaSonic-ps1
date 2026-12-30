# For the author of segasonic-port: a draft

**Not sent. Nobody was contacted.** It is for the owner of this repository to send, change or leave.

---

Hello! I made a PlayStation (1994) version of the game on top of your port, and would like to know whether you want it in your repository.

- It runs your C as it is, at 60 fields a second, on a console with 2 MB. Its whole state is the same as your PC build's in every frame of
  your 98 arcade scripts and of 105 more for the home version, with one to three players.
- What is new is in `ports/ps1`, `tools/ps1` and `docs/ps1`. The shared files it touches are in a list with the reason for each
  (`docs/ps1/UPSTREAM_CHANGES.md`); your builds and scripts give what they gave.
- As in your port, there is no game data: a player builds the disc from their own ROM set, with one command.
- It uses psyqo (MIT) and is under your licence.

Some of it may be of use without the PS1:

- two places where the original reads past the end of a table, one of which stopped the PC's program, and
  the check that looks for them;
- the states' hashes changed with where macOS puts the program in memory; two small changes make them steady;
- a packed form of the video's state, 176 KB in place of 688;
- 105 scripts for the home version, among them the whole game to its ending with one and with three players.

I could send all of it as `ports/ps1`, only the general fixes, or nothing: as you prefer. If it stays apart, it will say whose the game's code is.
