/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* FM2 stage map (MAP/STAGEnn.MAP). See docs/formats/map.md and the
 * "M1 answers" section of docs/engine/engine-exe.md (geometry from FS.EXE 0x4154c8).
 *
 * Tiles have coordinates (x,y), 0 <= x,y < W+H-1; a tile holds a cell iff
 * |x-y| <= W-1 and W-1 <= x+y <= W+2H-3. World pixel of a tile:
 *   wx = 32*(x-y) + OX,  wy = 16*(x+y) + OY - 8*height
 * with OX = -32*(L-T), OY = -16*(L+T) from the header ints (L,T,R,B) at 0x30. */
#ifndef FARLAND_MAP_H
#define FARLAND_MAP_H

#include <SDL.h>
#include <stdint.h>

#include "palfx.h"

#define MAP_MAX_SHEETS 16

typedef struct {
    uint8_t sheet, flag; /* flag: 0 = drawn behind units on the same diagonal, 1 = in front */
    uint16_t x0, y0, x1, y1;
    int16_t ox, oy;
} MapPart;

typedef struct {
    int16_t height;
    uint8_t attr0;   /* != 0: move cost 99 */
    uint8_t attr1;   /* != 0: no entry */
    uint8_t terrain; /* 0..7 */
    uint8_t nparts;
    int16_t x, y;
    MapPart *parts;
} MapCell;

typedef struct {
    int w, h;
    int32_t hdr[8];          /* ints at 0x20..0x3C */
    int L, T, R, B;          /* = hdr[4..7] */
    int ox, oy;              /* world offset */
    int world_w, world_h;    /* pixels */
    int nsheets;
    SDL_Surface *sheets[MAP_MAX_SHEETS]; /* ARGB, colour key applied */
    SDL_Surface *bg;                     /* optional background picture (header +0x10) */
    /* FS2 palette grading: the 8-bit sources are kept and the ARGB copies re-baked when the shared palette changes */
    SDL_Surface *raw[MAP_MAX_SHEETS], *bg_raw;
    int key[MAP_MAX_SHEETS];
    PalSurf ps[MAP_MAX_SHEETS], bg_ps;
    int ncells;
    MapCell *cells;  /* file order */
    int n;           /* W+H-1: tile coordinate range */
    MapCell **grid;  /* n*n, NULL where no cell */
    MapCell ***diag; /* per x+y: NULL-terminated list of cells */
    MapPart *part_pool;
} Map;

Map *map_load(int map_no);
/* Rewrite the palette of an 8-bit map-range image (indices 0xa..0x8f) with the shared palette of the loaded map (the last
 * sheet wins, see docs/formats/map-palette.md); call before converting the image. No-op before the first map_load. */
void map_shared_palette_fix(SDL_Surface *raw);
/* generation of the shared palette (0 = none loaded); and the rewrite of entries 0x0a..0x8f of a palette with it */
unsigned map_shared_palette_gen(void);
int map_shared_palette_mapno(void); /* map number the shared palette belongs to (debug trace) */
int map_shared_palette_mapno(void); /* map number the shared palette belongs to (debug trace) */
int map_shared_palette_apply(SDL_Color *c, int n);
void map_free(Map *m);
/* FS2: bring the sheets in line with the current palette state (palfx.h); no-op when nothing changed */
void map_regrade(Map *m);
void map_pal_cycle(Map *m, int first, int n);
void map_pal_copy(Map *m, int dst, const int *src, int n);

MapCell *map_cell(const Map *m, int x, int y);

/* World pixel (diamond centre) of tile (x,y), including height. */
void map_tile_world(const Map *m, int x, int y, int *wx, int *wy);

/* Clamp a camera scroll (top-left of the 640x480 view) to the world. */
void map_clamp_scroll(const Map *m, int *sx, int *sy);

/* Callback used to draw sprites interleaved with the map, per diagonal x+y. */
typedef void (*MapSpriteFn)(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy);

/* Draw background, then for each diagonal t: flag-0 parts, sprites(t), flag-1 parts. */
/* FS2 see-through (obstacles dithered over units); applies to the following map_draw() calls. */
void map_set_see_through(int on);
/* called after the parallax background is blitted (star fields); applies to the following map_draw() calls */
/* origin of the parallax background layer for scroll (sx, sy) (0, 0 without a picture; the anchor of FS2 animated sea) */
void map_bg_origin(const Map *m, int sx, int sy, int *x, int *y);
void map_set_after_bg(void (*fn)(SDL_Surface *dst));
void map_set_bg_shift(int cols); /* the bg picture is drawn rotated to the left by this many columns (0 = as stored) */
void map_draw(const Map *m, SDL_Surface *dst, int sx, int sy, MapSpriteFn fn, void *ud);

#endif
