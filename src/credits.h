/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Scrolling markup text: OPENING.TXT (story crawl), ENDING.TXT / STAFFLST.TXT (staff roll) and
 * the FS2 STAFF.LST. Behaviour reverse-engineered from FS.EXE 0x44145a / 0x44173e / 0x441a75 / 0x4426a6,
 * see docs/engine/system-ui.md section 6. The renderer is self-contained: it draws only the text (transparent
 * background, white text with a dark shadow); the caller paints the background picture first.
 *
 * Usage:
 *   Credits *c = credits_load("DATA/OPENING.TXT");
 *   each frame: fill/blit background into the ARGB screen, then
 *       if (credits_draw(c, screen, now - start_ms)) { done }
 *   credits_free(c);
 * text_init() must have been called. */
#ifndef FARLAND_CREDITS_H
#define FARLAND_CREDITS_H

#include <SDL.h>

typedef struct Credits Credits;

/* relpath relative to the game dir (res_load), e.g. "DATA/OPENING.TXT". The profile (font size, line
 * pitch, wrap width, left margin, duration) is chosen from the file name: OPENING.TXT, ENDING.TXT,
 * STAFFLST.TXT use the FS1 constants; a file with "/SIZE:" or "/SPACE/" directives (FS2 STAFF.LST) uses
 * the directive syntax. Returns NULL if the file cannot be read. */
Credits *credits_load(const char *relpath);
/* Audit hook: line i of the laid-out text (NULL / 0 past the end): its bytes, length and font size. Returns 1 if the line exists. */
int credits_line_info(const Credits *c, int i, const uint8_t **text, int *len, int *size);
void credits_free(Credits *c);

/* Draw the text for `elapsed_ms` since the start. Returns 1 once the scroll has finished
 * (elapsed >= duration), else 0. dst must be 32-bit ARGB; nothing is cleared. */
int credits_draw(Credits *c, SDL_Surface *dst_argb, Uint32 elapsed_ms);

/* Total scroll time in ms (original constants: opening 120000, ending 67000, FS1 stafflst 120000). */
Uint32 credits_duration(const Credits *c);
void credits_set_duration(Credits *c, Uint32 ms);

/* "/M" marks: times (ms from the start) at which each marked line enters at the bottom edge. The
 * original switches the opening background picture (GRPLIST V_OP0_01 -> V_OP0_02) at the marks.
 * Writes up to cap values, returns the number of marks. */
int credits_marks(const Credits *c, Uint32 *out_ms, int cap);

/* Override the total scroll distance in px (FS.EXE 0x445fa0: the STAFFLST.TXT sequence uses dist - 360, so the
 * last lines stay on screen). Applies to credits_draw and credits_marks. */
void credits_set_distance(Credits *c, int px);

/* Number of laid-out lines and total scroll distance in pixels (for tests/tools). */
int credits_scroll_distance(const Credits *c);

#endif
