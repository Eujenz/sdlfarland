/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Display-list log (docs/testing/display-list.md): opt-in text log of WHAT was drawn / played, one record per primitive, grouped by frame.
 * `--dl FILE` turns it on; every hook is `if (g_dl_on) dl_xxx(...)`, one predictable branch when it is off. */
#ifndef FARLAND_DLOG_H
#define FARLAND_DLOG_H

#include <stdint.h>

extern int g_dl_on;
int dl_open(const char *path);
void dl_close(void);
/* end of one game frame (the original: the present / flip call) */
void dl_frame(uint32_t now);
/* APD pattern blit on the screen: apd name and its (frame, pattern, anim) counts (the original knows the loaded file by the counts only), pattern index, position as passed
 * to the blit (before the pattern's own y lift), flip bits (1 H, 2 V), dither level */
void dl_sprite(const char *apd, int nf, int np, int na, int pat, int x, int y, int flip, int level);
/* text run (TextOutA-level): position, Big5 bytes, font size */
void dl_text(int x, int y, const uint8_t *s, int len, int size, int ui);
/* the caller shifted y up by `dy` to suit the port's font; the log adds it back (the exe's own y) until the bias is set to 0 again */
void dl_text_bias(int dy);
/* the next dl_text is logged as this text at this position (the exe formats and positions it differently: the stage title card draws a format string at (0, 0) of a work surface) */
void dl_text_as(int x, int y, const uint8_t *s, int len);
/* portrait: face id, expression letter, 1 = top box */
void dl_face(int id, int letter, int top);
/* palette fade request: first entry, count, speed */
void dl_pal(int start, int count, int speed);
/* BGM start (n >= 0) / stop (-1) */
void dl_bgm(int n);
/* sound effect / voice: kind and path */
void dl_se(const char *kind, const char *rel);
/* the same unless that wave was logged within the last `frames` frames already (turbo logs the first wave start where other paths may have started it) */
void dl_se_unless_recent(const char *kind, const char *rel, unsigned frames);
/* the map under the sprites: map number and scroll */
void dl_map(int map_no, int sx, int sy);
/* ornate frame (game_draw_frame): position and size in 16 px cells */
void dl_box(int x, int y, int wcells, int hcells);
/* unit info panel: screen x of the cursor tile it was asked for */
void dl_panel(int tile_x);
/* a message the port redraws every frame while it is up (turn banner) is one event: returns 1 the first frame (or when the text changes), 0 while it goes on */
int dl_msg_new(const char *text);

#endif
