/*
 *    ps1_host.h: the headless game's options for the PS1 port's tests (home version only)
 *
 *    license:BSD-3-Clause
 *    --ps1-input FILE plays a binary input file (ports/ps1/test/input_script.h) in the place of --script and --actions;
 *    --ps1-hashes FILE writes each frame's compact state hash and its three parts (state_compact.h);
 *    --ps1-graphics FILE writes the tiles, then the sprites with the home version's captions, and ends;
 *    --ps1-progress FILE writes ten numbers a frame, how far the game is (ps1_host_frame_done), for tools/ps1/test/play_through.py.
 *    --ps1-branch FRAME PATH COUNT goes on from a frame in COUNT ways (branch).
 *    --ps1-explain FRAME FILE writes what each pixel of a frame is made of, for tools/ps1/test/image_diff.py: a byte a
 *    pixel, the layers whose absence changes it (bits by VIDEO_MIX_, frame.h), then a text line for each sprite drawn.
 *    It needs the picture (--video-hashes or --video-dump)
 */
#ifndef PS1_HOST_H
#define PS1_HOST_H

#include <stdbool.h>
#include <stdint.h>

int ps1_host_option(int argc, char **argv, int *index);    /* as console_run_option */
bool ps1_host_wants_picture(void);                         /* --ps1-render (tools/ps1/render) */
uint32_t ps1_host_frames(void);                            /* the input file's frames, or 0 */
void ps1_host_start(void);                                 /* after the game's hooks are set */
bool ps1_host_controls(void);                              /* true: the frame's controls are given */
void ps1_host_frame_done(void);
void ps1_host_end(void);

#endif
