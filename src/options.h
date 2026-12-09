/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* In-game F11 settings screen (docs/system-ui.md 2.3, dialog 109) with volume sliders, window
 * scale and fullscreen. Same shape as ui.h: modal; route every SDL event to options_event(),
 * call options_update() once per frame, options_draw() on top of the game (dims what is below),
 * and options_close() once options_done() reports 1. Logical size 640x480, mouse coordinates
 * already in logical pixels. Needs text_init() and the SYSTEM apd (res_init()).
 *
 * The screen edits *cfg in place. After EVERY change `apply(cfg, ud)` is called so the caller can
 * react live (audio volumes, fullscreen, window scale, music device, ...). OK (Enter / button)
 * keeps the values and writes them to `save_path` (skipped if NULL); Cancel / Esc / right click
 * restores the values from options_open() time and calls apply() once more. */
#ifndef FARLAND_OPTIONS_H
#define FARLAND_OPTIONS_H

#include <SDL.h>

#include "config.h"

typedef struct OptionsScreen OptionsScreen;
typedef void (*OptionsApply)(const Config *cfg, void *ud);

OptionsScreen *options_open(Config *cfg, const char *save_path, OptionsApply apply, void *ud);
/* Returns 1 if consumed (always, while open). */
int  options_event(OptionsScreen *s, const SDL_Event *e);
void options_update(OptionsScreen *s, Uint32 now);
void options_draw(OptionsScreen *s, SDL_Surface *dst_argb, Uint32 now);
/* 1 when finished; *result = 1 OK (saved), 0 cancelled. */
int  options_done(const OptionsScreen *s, int *result);
void options_close(OptionsScreen *s);
/* --selftest-input: out[0] = OK, out[1] = Cancel */
void options_test_buttons(SDL_Rect out[2]);

#endif
