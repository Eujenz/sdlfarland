/* Field: a loaded stage scene — map + units with sprites, camera, drawing.
 * Rules from docs/engine-exe.md "M1 answers" and docs/script-semantics.md. */
#ifndef FARLAND_FIELD_H
#define FARLAND_FIELD_H

#include "map.h"
#include "stage.h"

typedef struct {
    Map *map;
    Stage stage;
    int scroll_x, scroll_y;
    int script_mode; /* use 'v' sprite variants for named units */
    Apd *system;     /* SPRITE/SYSTEM.APD: shadows, status overlays, cursor */
    /* battle overlays: per-tile highlight colour (0 none, ARGB otherwise) */
    uint32_t *hl;     /* map->n * map->n */
    int cursor_x, cursor_y, cursor_on;
} Field;

/* Highlights (battle range display). */
void field_hl_clear(Field *f);
void field_hl_set(Field *f, int x, int y, uint32_t argb);
/* Tile under screen point (sx,sy); returns 0 if none. */
int field_pick_tile(Field *f, int sx, int sy, int *x, int *y);
/* Screen position of a unit's feet (incl. walk offset). */
void field_unit_screen(Field *f, const Unit *u, int *sx, int *sy);

/* Load map `map_no` (and units from STAGE`stage_no` unless < 0). */
int field_load(Field *f, int map_no, int stage_no);
/* Replace the map only (keeps units). */
int field_load_map(Field *f, int map_no);
/* Replace the units from STAGE`stage_no`. */
int field_load_units(Field *f, int stage_no);
void field_free(Field *f);

void field_center_on(Field *f, int x, int y);
void field_update(Field *f, Uint32 now);
void field_draw(Field *f, SDL_Surface *dst, Uint32 now);
/* FS2 SYS 13/14 dissolve: the unit's current alpha 0..255; g_unit_dim: SYS 29 unit brightness (256 = normal) */
int unit_fx_alpha(Unit *u, Uint32 now);
extern int g_unit_dim;

/* Units ------------------------------------------------------------------ */
Unit *field_unit(Field *f, int id);
Unit *field_spawn(Field *f, const char *sprite, int id, int x, int y);
void field_remove(Field *f, int id);

/* Play anim `base` ("STAND", "WALK1", "talk", "open"...) with the unit's
 * facing prefix (F./B.) and flip; falls back to the bare name. */
void unit_play(Unit *u, const char *base, int flags, Uint32 now);
void unit_set_facing(Unit *u, int facing, Uint32 now); /* 4 = keep; always refreshes */
/* Reload the idle pose (SET in script mode, else state anim). */
void unit_refresh(Unit *u, Uint32 now);
void unit_set_variant(Field *f, Unit *u, char letter, Uint32 now);
void unit_start_path(Unit *u, const char *action, const char *path, Uint32 now);
int unit_busy(const Unit *u);

/* Tile delta of a path letter n/e/s/w and the matching facing code. */
int path_dir(char c, int *dx, int *dy);

#endif
