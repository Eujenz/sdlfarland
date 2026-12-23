/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* State trace for original-vs-port comparison (docs/testing/state-trace.md). */
#ifndef FARLAND_TRACE_H
#define FARLAND_TRACE_H


#include <SDL.h>

struct Game;

extern int g_trace_step;
int trace_open(const char *path);
void trace_close(void);
/* call once per main-loop iteration after game_update(); emits a line when the state changed (>= 33 ms apart) */
void trace_frame(struct Game *g, Uint32 now);

/* ---- test hooks for tools/uiflow (the --ctl harness; docs/testing/ui-flows.md) ------------------------------------------ */
/* the full state record of this frame plus the UI probe ("p" object: popup, dialog, overlays, floating numbers, text and
 * control rectangles ...); `extra` = JSON members (no braces) the caller adds to "p", or NULL.  Returns a malloc'd string. */
char *trace_probe(struct Game *g, Uint32 now, const char *extra);
/* text / control rectangle log of one frame (text.c text_draw, bui.c w95_window / w95_bevel call these when g_uilog_on) */
extern int g_uilog_on;
void uilog_reset(void);
int uilog_text_count(void);
int uilog_text_get(int i, int *x, int *y, int *w, int *h, char *s48); /* tests/bar_test.c */
void uilog_text(int x, int y, int w, int h, const char *s, int len, int ui);
void uilog_rect(int kind, int x, int y, int w, int h); /* kind 0 window, 1 raised bevel, 2 sunken bevel */

#endif
