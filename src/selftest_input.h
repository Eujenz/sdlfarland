/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* --selftest-input: in-process input sweep (src/selftest_input.c).  Opens every UI screen and modal box of the running game
 * (FS1 or FS2, whichever the data dir is), clicks each registered button with real SDL mouse events through main.c's own
 * event path, and asserts an observable effect.  Test code: only reachable through the command-line flag. */
#ifndef FARLAND_SELFTEST_INPUT_H
#define FARLAND_SELFTEST_INPUT_H

#include <SDL.h>

#include "game.h"

/* the host (main.c) */
void st_frame(Game *g);                          /* one main-loop frame: events, update, draw */
void st_mouse(const char *cmd, int x, int y);    /* "down" / "up" / "move" / "click" with the left button, queued like --ctl does */
void st_key(SDL_Keycode k);                      /* key down + up */
unsigned st_host_sig(void);                      /* quit box, options screen, quit flag */
int st_quit_flag(void);
void st_quit_reset(void);
void st_opt_open(void);                          /* the options screen, never writing farland.cfg */
int st_opt_is_open(void);
int st_qdlg_is_open(void);

/* the sweep; returns the number of failures (0 = pass).  Prints the result lines. */
int selftest_input_run(int game_no);

#endif
