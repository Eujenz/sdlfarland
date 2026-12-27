/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* FS2 hardware-palette emulation (faithful model of FS.EXE 0x408df0 / 0x408bc1 / 0x44602e).
 *
 * The original draws every asset into one 8-bit screen whose 256-entry palette is shared: each image's palette is
 * relocated to a range (0x20..0x90 map and backdrops, 0x90..0xd0 characters and faces, 0xd0..0xf0 generic units,
 * 0x10..0x20 UI text; the picture op uses 0x20..0xf0) and every fade / grade is a per-entry palette operation.
 * The port keeps one palette per image instead, so each image is graded through this machine using the index it
 * would have had in the shared palette (PalSpec), which gives the exact ranges of the original:
 *
 *   0x408df0(pal, start, count, speed, flag): for the entries [start,start+count) from := previous target and
 *     target := pal (NULL = the master palette); speed 0 = immediate (and ends any running fade), else the fade
 *     level L = min(128, elapsed / speed) steps every `speed` ms and entry = from + (target - from) * L / 128
 *     (truncating); completing the fade copies target to from for all entries.
 *   0x44602e(start, count, pct, speed, flag): master palette entries scaled to pct percent, then 0x408df0.
 *
 * Operations are always relative to the master colour, so an entry is described by an op (scale / half way to
 * white / white) and the displayed colour is exactly the original's integer arithmetic. Only used for FS2. */
#ifndef FARLAND_PALFX_H
#define FARLAND_PALFX_H

#include <SDL.h>
#include <stdint.h>

typedef struct {
    int src, cnt, dst; /* image palette indices [src, src+cnt) are relocated to dst.. (0x445ee2) */
} PalRange;

typedef struct {
    int n;
    PalRange r[3];
} PalSpec;

typedef struct {
    uint8_t kind; /* PO_* */
    uint8_t pct[3]; /* R G B percent of the master colour (PO_SCALE) */
} PalOp;

enum { PO_SCALE, PO_HALF, PO_WHITE, PO_DUSK, PO_RGB };

extern const PalSpec PALSPEC_NONE;   /* identity relocation */
extern const PalSpec PALSPEC_MAP;    /* map sheets, 1000..3999 sprites, Town images: 0x20..0x90 */
extern const PalSpec PALSPEC_CHAR;   /* battle / party characters, dialogue faces: 0x90..0xd0 */
extern const PalSpec PALSPEC_UNITD;  /* sprites with id >= 4000: 0xd0..0xf0 */
extern const PalSpec PALSPEC_PICTURE; /* PICTURE op: 0x20..0xf0 */
extern const PalSpec PALSPEC_SYSTEM; /* SYSTEM.BMP: 0x90 / 0x10 / 0xd0 ranges */

extern int palfx_on; /* FS2 only; FS1 never grades */

/* all entries show the master colours (black = all 0xa..0xf5 black, as before the first FADE_IN) */
void palfx_reset(int black);
void palfx_tick(Uint32 now);     /* advance the fade (the original pumps it every frame) */
int palfx_busy(void);            /* a fade is running (0x408ba8) */
uint32_t palfx_serial(void);     /* changes whenever any displayed colour may have changed */

PalOp palfx_op_master(void);
PalOp palfx_op_scale(int r, int g, int b);
PalOp palfx_op_half(void);
PalOp palfx_op_white(void);
PalOp palfx_op_dusk(void); /* SYS 45 (0x414615): B x0.6, G x0.8, R + B'/2 */
PalOp palfx_op_rgb(int r, int g, int b); /* a fixed colour, independent of the master (a palette loaded into the entry: weather flash) */

/* 0x408df0 with the entries' ops (ops[count], or one op for all when `one`) */
void palfx_set(int start, int count, const PalOp *ops, int speed, Uint32 now);
void palfx_set_all(int start, int count, PalOp op, int speed, Uint32 now);

/* displayed colour of the master colour `in` (R G B) at shared-palette entry idx */
void palfx_rgb(int idx, const int in[3], int out[3]);
/* single-channel form for grey inputs (UI / fill colours): channel ch (0 R, 1 G, 2 B) of the grey value c */
int palfx_ch(int idx, int ch, int c);

/* graded copy of an image palette (n entries) whose indices are relocated by `sp` */
void palfx_grade_palette(const SDL_Color *orig, int n, const PalSpec *sp, SDL_Color *out);
uint32_t palfx_hash(const SDL_Color *c, int n);

/* Per-surface state for 8-bit images that are re-graded in place. */
typedef struct {
    SDL_Color orig[256];
    int n;
    uint32_t hash; /* hash of the palette currently set (0 = pristine) */
    uint32_t serial;
    const PalSpec *spec;
} PalSurf;

void palsurf_init(PalSurf *ps, const SDL_Surface *s8);
/* Returns 1 when the palette of s8 changed (the caller re-bakes an ARGB copy if it has one). */
int palsurf_apply(PalSurf *ps, SDL_Surface *s8, const PalSpec *sp);
/* Undo palsurf_apply: the image's own (master) palette again. */
void palsurf_ungrade(PalSurf *ps, SDL_Surface *s8);

#endif
