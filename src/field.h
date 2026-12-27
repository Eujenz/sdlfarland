/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Field: a loaded stage scene — map + units with sprites, camera, drawing.
 * Rules from docs/engine/engine-exe.md "M1 answers" and docs/engine/script-semantics.md. */
#ifndef FARLAND_FIELD_H
#define FARLAND_FIELD_H

#include "map.h"
#include "stage.h"

typedef struct {
    Map *map;
    int map_no; /* number of the loaded map (state trace) */
    Stage stage;
    int scroll_x, scroll_y;
    int script_mode; /* use 'v' sprite variants for named units */
    Apd *system;     /* SPRITE/SYSTEM.APD: shadows, status overlays, cursor */
    /* battle overlays: per-tile highlight kind (HL_*, 0 none) */
    uint32_t *hl;     /* map->n * map->n */
    int cursor_x, cursor_y, cursor_on;
    int cursor_hidden; /* draw-only: the pointer is on a tile the current state does not accept (battle 0x417427) */
    int hl_phase;     /* colour rotation of the highlight palette entries (apd_hl_cycle) */
    Uint32 hl_last;   /* time of the last rotation step */
    int anim_hold;    /* battle number display (FS1 0x418c7e, mode word 1): unit anims are not advanced; they jump to the current time afterwards */
} Field;

/* Highlight kinds = the SYSTEM.APD anim drawn on the tile (FS.EXE 0x4013f8): the stippled diamond "ENEMY" (pattern 20,
 * reds: attackable hostile tile / hostile spell range) or "FRIEND" (pattern 19, blues: reachable tile / allied spell
 * range). The colours come from the palette entries 0x5a..0x69 which the original cycles (apd_hl_cycle). */
enum { HL_NONE = 0, HL_FRIEND = 1, HL_ENEMY = 2 };

/* Highlights (battle range display). */
void field_hl_clear(Field *f);
void field_hl_set(Field *f, int x, int y, uint32_t kind);
/* Tile under screen point (sx,sy); returns 0 if none. */
int field_pick_tile(Field *f, int sx, int sy, int *x, int *y);
int race_no_flip(int race);
/* Screen position of a unit's feet (incl. walk offset). */
void field_unit_screen(Field *f, const Unit *u, int *sx, int *sy);

/* Load map `map_no` (and units from STAGE`stage_no` unless < 0). */
int field_load(Field *f, int map_no, int stage_no);
/* Replace the map only (keeps units). */
int field_load_map(Field *f, int map_no);
/* Replace the units from STAGE`stage_no`. */
int field_load_units(Field *f, int stage_no);
Unit *field_add_unit(Field *f, const Unit *rec, Uint32 now); /* AddUnit at runtime (FS2 spell 82 summon) */
void field_free(Field *f);

void field_center_on(Field *f, int x, int y);
void field_update(Field *f, Uint32 now);
void field_draw(Field *f, SDL_Surface *dst, Uint32 now);
/* FS2 SYS 13/14 dissolve: the unit's current level 0..8 (0 normal, 8 invisible) */
int unit_fx_level(Unit *u, Uint32 now);

/* Units ------------------------------------------------------------------ */
Unit *field_unit(Field *f, int id);
Unit *field_spawn(Field *f, const char *sprite, int id, int x, int y);
void field_remove(Field *f, int id);

/* Play anim `base` ("STAND", "WALK1", "talk", "open"...) with the unit's
 * facing prefix (F./B.) and flip; falls back to the bare name. */
/* Battle effect sprites on tiles (F.EFFECT priority 5, B.EFFECT priority 3) sort with the units by the tile key x + y (FS.EXE 0x41cf80 / 0x41cfee:
 * sprite create with priority 5 / 3, 0x433dba stores x + y at +0x46), so the map's front parts of later diagonals cover them like a unit.  field_draw calls
 * the hook per diagonal: layer 0 after the shadows, before the bodies; layer 1 after the bodies.  NULL = none. */
typedef void (*FieldFxHook)(void *ud, int diagonal, int layer, SDL_Surface *dst, int sx, int sy, Uint32 now);
void field_set_fx_hook(FieldFxHook fn, void *ud);
int unit_depth(const Unit *u); /* the sprite's draw-order key (diagonal): x + y, the destination tile while stepping toward +x / +y */
int unit_play(Unit *u, const char *base, int flags, Uint32 now); /* 0 when the anim does not exist */
/* the idle pose the sprite reload (FS1 0x435ee0, FS2 0x43da80) picks from the unit record: SET / COMPLETE / the status pose
 * (DOWN_DAMAGE, S/DAMAGE, ...) / STAND; prefix = the facing's anim prefix ("F.", "B.") the SET / COMPLETE rows are looked up with */
const char *unit_idle_base(const Unit *u, const char *prefix);
void unit_unstale(Unit *u);
void field_rows_clear(int from_race);
void field_row_set(int race, char letter);
char unit_row_letter(const Field *f, const Unit *u);
int unit_absent(const Unit *u); /* no visible sprite until shown: state-10 placeholder, FS2 state-9 party record */
/* FS2 see-through option: fs2 = the game is FS2 (Shift always works), opt = the `EnablePermiation` option */
void field_set_see(int fs2, int opt);
extern int g_unit_script_mode; /* 1 while the script (game mode 4) runs: units with the turn-done flags rest on SET */
void unit_set_facing(Unit *u, int facing, Uint32 now); /* 4 = keep; always refreshes */
/* Reload the idle pose (SET in script mode, else state anim). */
void unit_refresh(Unit *u, Uint32 now);
void unit_set_variant(Field *f, Unit *u, char letter, Uint32 now);
/* The sprite a roster / status page draws for the unit: its own, else its race's cached row (a unit restored from a save
 * has none until the map loads it), graded for its palette class at the current palette state. NULL when it has none. */
Apd *field_unit_sheet(const Field *f, const Unit *u);
/* Grade the sheet that is about to be drawn for the unit (its own row or the one its animation still plays). */
void unit_grade_sheet(const Unit *u, const Apd *sheet);
void unit_start_path(Unit *u, const char *action, const char *path, Uint32 now);
int unit_busy(const Unit *u);

/* Tile delta of a path letter n/e/s/w and the matching facing code. */
int path_dir(char c, int *dx, int *dy);

#endif
