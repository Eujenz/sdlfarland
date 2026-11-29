/* FM2 stage map (MAP/STAGEnn.MAP). See docs/formats/map.md.
 *
 * Cells live on a half-tile lattice (i,j), i+j even, stored as an anti-diagonal
 * scan; a cell's screen anchor in "world pixels" is (16*(i-j), 8*(i+j)).
 * Each cell carries a list of sprite parts cut from the map's tile sheets. */
#ifndef FARLAND_MAP_H
#define FARLAND_MAP_H

#include <SDL.h>
#include <stdint.h>

#define MAP_MAX_SHEETS 16

typedef struct {
    uint8_t sheet, flag;
    uint16_t x0, y0, x1, y1;
    int16_t ox, oy;
} MapPart;

typedef struct {
    int16_t height;
    uint8_t attr0, attr1, terrain, nparts;
    int16_t i, j;
    MapPart *parts;
} MapCell;

typedef struct {
    int w, h;
    int32_t hdr[8]; /* header ints at 0x20..0x3C (meaning partly unknown) */
    int nsheets;
    SDL_Surface *sheets[MAP_MAX_SHEETS]; /* ARGB with colour key applied */
    int ncells;
    MapCell *cells; /* file (draw) order */
    MapCell **grid; /* (2W-1) x (2H-1) lookup by lattice (i,j); NULL where i+j odd */
    MapPart *part_pool;
    /* world-pixel bounding box of all parts */
    int min_x, min_y, max_x, max_y;
} Map;

/* Load MAP/STAGEnn.MAP. Returns NULL on failure. */
Map *map_load(int map_no);
void map_free(Map *m);

/* Cell at lattice (i,j) or NULL. */
MapCell *map_cell(const Map *m, int i, int j);

/* World-pixel anchor of lattice point (i,j). */
static inline void map_anchor(int i, int j, int *x, int *y)
{
    *x = 16 * (i - j);
    *y = 8 * (i + j);
}

/* Draw one cell's parts with the camera at world (camx,camy) = screen (0,0). */
void map_draw_cell(const Map *m, const MapCell *c, SDL_Surface *dst, int camx, int camy);

/* Draw the whole map in file order. */
void map_draw(const Map *m, SDL_Surface *dst, int camx, int camy);

#endif
