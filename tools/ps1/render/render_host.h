/*
 *    render_host.h: the hooks of render_host.c in the headless game's PS1 configuration
 *
 *    license:BSD-3-Clause
 */
#ifndef RENDER_HOST_H
#define RENDER_HOST_H

#include <stdbool.h>

int render_host_option(int argc, char **argv, int *index);    /* as ps1_host_option */
bool render_host_wants_picture(void);
void render_host_start(void);
void render_host_branch(const char *path);    /* a way of --ps1-branch begins */
void render_host_end(void);

#endif
