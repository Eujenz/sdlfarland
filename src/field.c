/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "field.h"
#include "weather.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dlog.h"
#include "res.h"
#include "rules.h"
#include "video.h"

static const char *facing_prefix(int facing)
{
    return (facing == 2 || facing == 3 || facing == 4) ? "B." : "F.";
}

/* name builders FS1 0x4244a4 / FS2 0x42c2a4 (V37): a unit of these races is never mirrored (FS1 66 71 72: the EVENT25 space objects; FS2 23 73) */
int race_no_flip(int race)
{
    return tables_game() == 2 ? race == 23 || race == 73 : race == 66 || race == 71 || race == 72;
}

static int facing_flip(int facing)
{
    return facing == 1 || facing == 2;
}

int path_dir(char c, int *dx, int *dy)
{
    /* screen compass: n = up-right (-y), e = down-right (+x),
     * s = down-left (+y), w = up-left (-x)  -- see script-semantics.md */
    switch (tolower((unsigned char)c)) {
    case 'n': *dx = 0; *dy = -1; return 3;
    case 'e': *dx = 1; *dy = 0; return 1;
    case 's': *dx = 0; *dy = 1; return 0;
    case 'w': *dx = -1; *dy = 0; return 2;
    default: *dx = *dy = 0; return -1;
    }
}

int unit_play(Unit *u, const char *base, int flags, Uint32 now)
{
    if (!u->apd)
        return 0;
    char name[48];
    snprintf(name, sizeof(name), "%s%s", facing_prefix(u->facing), base);
    int ai = apd_find_anim(u->apd, name);
    if (ai < 0)
        ai = apd_find_anim(u->apd, base);
    if (ai < 0)
        return 0; /* keep current anim */
    if (facing_flip(u->facing) && apd_find_anim(u->apd, base) != ai && !race_no_flip(u->race))
        flags |= APD_HFLIP;
    snprintf(u->anim_base, sizeof(u->anim_base), "%s", base);
    apd_play(&u->anim, u->apd, ai, flags, now);
    return 1;
}

static const char *state_anim(const Unit *u)
{
    if (u->state == 10)
        return "HIDE";
    if (u->state == 11)
        return "LEVITATE"; /* FS2 spell 35: F./B.LEVITATE (anim name table of the exe) */
    if (u->state == 4)
        return "S/DAMAGE";
    if (u->state == 5)
        return "A/DAMAGE";
    if (u->state == 1 || u->state == 2 || u->state == 3 || u->state == 8 || u->state == 9)
        return "DOWN_DAMAGE";
    return "STAND";
}

/* game mode 4 (script) as the unit reload 0x435ee0 sees it; set by the game loop (Game.mode == 0) */
int g_unit_script_mode;

const char *unit_idle_base(const Unit *u, const char *prefix)
{
    char nm[24];
    /* 0x435ee0: in script mode a unit with id < 30 (not the generic one) whose two turn-done flags (+0x5c, +0x60) are
     * set rests on F./B.SET, whatever its sprite letter (SET_VARIANT 'd' units too, V1 P3); plain races excepted */
    if (u->is_char && g_unit_script_mode && u->id != generic_id() && u->id < 30 && u->moved && u->acted &&
        u->mode != 7 && !script_plain_race(u->race) && u->apd) {
        snprintf(nm, sizeof(nm), "%sSET", prefix);
        if (apd_find_anim(u->apd, nm) >= 0)
            return "SET";
    }
    /* battle: a party unit that moved and acted shows COMPLETE */
    if (u->mode == 0 && u->moved && u->acted && u->state == 0 && u->variant == 'A' && u->apd) {
        snprintf(nm, sizeof(nm), "%sCOMPLETE", prefix);
        if (apd_find_anim(u->apd, nm) >= 0)
            return "COMPLETE";
    }
    return state_anim(u);
}

static void unit_idle(Unit *u, Uint32 now)
{
    u->dead_hold = 0; /* a reload (0x435ee0) rebuilds the status sprite from the current state */
    const char *base = unit_idle_base(u, facing_prefix(u->facing));
    /* 0x4361e0: a unit whose two turn-done flags are set (LoadStageUnits sets them) and whose mode is neither 0 (party: COMPLETE) nor 7 (object)
     * gets STAND without the run / loop bits and with 0x80 (start stopped): it stands frozen on the first pattern.  EVENT25's race 71 / 72
     * objects (STAND = M0,-4 | M0,4) stand still in the original; the port made them bob. */
    int frozen = (u->state == 0 || u->state == 6 || u->state == 7) && strcmp(base, "STAND") == 0 && u->moved && u->acted && u->mode != 7 &&
                 u->mode != 0;
    if (!unit_play(u, base, frozen ? 0 : APD_RUN | APD_LOOP, now) && g_unit_script_mode && u->is_char && u->apd) {
        /* 0x435ee0 / 0x433a13: the row has no such anim: the fresh instance stays without an animation (invisible)
         * until an ANIM / PATH (V1 P10, EVENT10 unit 99 after `21 99` + PATH: CHAR_21B has no STAND) */
        u->hidden = 1;
        u->unanimated = 1;
    }
}

/* a hidden placeholder (state 10) or, in FS2, a party record that is away (state 9, mode 0: the exe loads no sprite row for it,
 * V1 FS2 C6) keeps no visible sprite until something shows it again (SYS 15 / 18 revive a state-9 record first) */
int unit_absent(const Unit *u)
{
    return (u->state == ST_HIDDEN && u->mode != 7) || (tables_game() == 2 && u->state == ST_9);
}

void unit_refresh(Unit *u, Uint32 now)
{
    if (!u->is_char)
        return;
    /* The reload (FS.EXE 0x4366a8 -> 0x435ee0) always sets the body and
     * shadow sprites visible (0x433c31(sprite, 1)), so a unit hidden by
     * SYS 5 reappears on 1F / WAIT_UNIT / CLEAR_SCENE (EVENT02 princess). */
    if (!unit_absent(u))
        u->hidden = 0;
    unit_idle(u, now);
}

/* 0x4366a8 / 0x436777 re-fetch the race's cached sprite row: a stale unit shows again */
static char g_row_letter[256]; /* see unit_row_letter below */
static void load_char_sprite(Unit *u, char letter);

void unit_unstale(Unit *u)
{
    if (u->stale_row) {
        u->stale_row = 0;
        u->hidden = 0;
        /* the refetch gets the race's current row = the variant the SET_VARIANT unit loaded (V1 P10, EVENT10: the
         * other race units show `..B` after their first ANIM) */
        char rl = u->race >= 0 && u->race < 256 ? g_row_letter[u->race] : 0;
        if (rl && u->is_char && u->variant != rl)
            load_char_sprite(u, rl);
    }
}

void unit_set_facing(Unit *u, int facing, Uint32 now)
{
    if (facing != 4)
        u->facing = facing;
    unit_unstale(u);
    if (u->unanimated) { /* 0x4366a8 starts the idle animation again */
        u->unanimated = 0;
        if (!unit_absent(u))
            u->hidden = 0;
    }
    unit_refresh(u, now);
}

static void load_char_sprite(Unit *u, char letter)
{
    char name[32];
    snprintf(name, sizeof(name), "CHAR_%02d%c", u->race, toupper((unsigned char)letter));
    Apd *a = apd_get(name);
    if (!a && letter != 'A') {
        snprintf(name, sizeof(name), "CHAR_%02dA", u->race);
        a = apd_get(name);
        letter = 'A';
    }
    u->apd = a;
    u->variant = (char)toupper((unsigned char)letter);
    snprintf(u->sprite, sizeof(u->sprite), "%s", name);
}

void unit_set_variant(Field *f, Unit *u, char letter, Uint32 now)
{
    (void)f;
    if (!u->is_char)
        return;
    load_char_sprite(u, letter);
    unit_idle(u, now);
}

/* The race's cached sprite row (0x462b70[race], 0x435ee0): the first unit of a race loaded since the cache was freed
 * picks the letter (script mode: 'v' for ids < 30 except the generic one, else 'a'), later units share the row whatever
 * their own letter would be. LOAD_UNITS frees only the rows of races >= 18 (0x437f3d), CLEAR_SCENE / END free all. */
void field_rows_clear(int from_race)
{
    for (int r = from_race < 0 ? 0 : from_race; r < 256; r++)
        g_row_letter[r] = 0;
}

void field_row_set(int race, char letter)
{
    if (race >= 0 && race < 256)
        g_row_letter[race] = (char)toupper((unsigned char)letter);
}

char unit_row_letter(const Field *f, const Unit *u)
{
    int r = u->race;
    if (r < 0 || r >= 256)
        return 'A';
    if (!g_row_letter[r])
        g_row_letter[r] =
            (f->script_mode && u->id != generic_id() && u->id < 30 && !script_plain_race(r)) ? 'V' : 'A';
    return g_row_letter[r];
}

static void unit_setup(Field *f, Unit *u, Uint32 now)
{
    u->apd = NULL;
    u->is_char = 0;
    u->unanimated = 0;
    u->stale_row = 0;
    if (UNIT_IS_PLACEHOLDER(u) || u->race >= race_count()) {
        u->hidden = 1; /* invisible placeholder */
        return;
    }
    char letter = unit_row_letter(f, u); /* hidden state-10 records load their row too */
    if (u->state == 10 && u->mode != 7) {
        u->hidden = 1;
        return;
    }
    u->is_char = 1;
    u->hidden = unit_absent(u); /* (re)loaded units are visible (party slots keep old flags) */
    load_char_sprite(u, letter);
    if (!u->apd)
        return;
    unit_idle(u, now);
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "unit id=%d race=%d at (%d,%d) %s anim=%s\n", u->id, u->race, u->x, u->y, u->sprite,
                u->anim_base);
}

void unit_start_path(Unit *u, const char *action, const char *path, Uint32 now)
{
    unit_unstale(u);
    if (u->unanimated) {
        u->unanimated = 0;
        u->hidden = 0;
    }
    snprintf(u->action, sizeof(u->action), "%s", action);
    snprintf(u->path, sizeof(u->path), "%s", path);
    u->path_len = (int)strlen(u->path);
    u->path_pos = 0;
    u->walk_phase = 0;
    u->moving = u->path_len > 0;
    /* a finished one-shot anim (ANIM ... 0) must not count as a completed first step (FS2 EVENT01 gohome:
     * the cafe NPC jumped a tile without walking and kept the old facing) */
    if (u->moving && u->anim.anim >= 0 && !(u->anim.flags & APD_LOOP))
        u->anim.anim = -1;
    (void)now;
}

int unit_busy(const Unit *u)
{
    return u->moving || (u->apd && u->anim.apd && u->anim.anim >= 0 && !u->anim.finished &&
                         !(u->anim.flags & APD_LOOP));
}

/* Map a path action to the APD anim base for one tile. */
static void action_anim(const Unit *u, int phase, char *out, size_t cap)
{
    const char *a = u->action;
    if (!SDL_strcasecmp(a, "walk"))
        snprintf(out, cap, "WALK%d", 1 + (phase & 1));
    else if (!SDL_strcasecmp(a, "run"))
        snprintf(out, cap, "RUN%d", 1 + (phase & 1));
    else {
        /* other actions are anim names themselves (walka, fly, roll, dragged...) */
        snprintf(out, cap, "%s", a);
        for (char *p = out; *p; p++)
            *p = (char)toupper((unsigned char)*p);
    }
}

/* V18 (FS1 0x42821a / 0x42fed9 / 0x42fc14, traced in the original): a battle step over a height difference of more than 2 (|dh * 8| > 0x10) is
 * not a RUN step but three chained anims on the actor: JUMP1 (a single pattern, held about 140 ms), JUMP2 when the step goes up / DOWN2 when it
 * goes down (5 ticks of 70 ms along the arc) and DOWN1 (about 140 ms), 0.58 s per step against 0.17 s for a plain one.  The arc is the exe's
 * builder: tick c = 0..N (N = 4): position = c / N * (screen delta of the two tiles) and a parabola of height H = 8 px,
 * y -= H - 4 H (N / 2 - c)^2 / N^2 (0x42fc14, called with p5 = 8, p7 = 4, p6 = 70 ms per tick). */
static const Map *g_pmap;
#define JUMP_H 8
#define JUMP_N 4
#define JUMP_TICK 70
#define JUMP_HOLD1 140
#define JUMP_HOLD3 140

static int jump_begin(Unit *u, int dx, int dy, Uint32 now)
{
    if (!u->jump_ok || !g_pmap || SDL_strcasecmp(u->action, "run") != 0)
        return 0;
    const MapCell *c0 = map_cell(g_pmap, u->x, u->y), *c1 = map_cell(g_pmap, u->x + dx, u->y + dy);
    if (!c0 || !c1 || abs(c1->height - c0->height) * 8 <= 0x10)
        return 0;
    int up = c1->height > c0->height;
    char pre[8];
    snprintf(pre, sizeof pre, "%s", facing_prefix(u->facing));
    char n1[24], n2[24], n3[24];
    snprintf(n1, sizeof n1, "%sJUMP1", pre);
    snprintf(n2, sizeof n2, "%s%s", pre, up ? "JUMP2" : "DOWN2");
    snprintf(n3, sizeof n3, "%sDOWN1", pre);
    if (!u->apd || apd_find_anim(u->apd, n1) < 0 || apd_find_anim(u->apd, n2) < 0 || apd_find_anim(u->apd, n3) < 0)
        return 0; /* the races with a single JUMP / DOWN anim keep the plain step */
    int wx0, wy0, wx1, wy1;
    map_tile_world(g_pmap, u->x, u->y, &wx0, &wy0);
    map_tile_world(g_pmap, u->x + dx, u->y + dy, &wx1, &wy1);
    u->jdh = c1->height - c0->height;
    u->jdx = wx1 - wx0;
    u->jdy = wy1 - wy0;
    u->jstage = 1;
    u->jt = now;
    u->joff_x = u->joff_y = 0;
    unit_play(u, "JUMP1", APD_RUN, now);
    return 1;
}

/* returns 1 while the jump runs; at its end the caller commits the tile */
static int jump_update(Unit *u, Uint32 now)
{
    Uint32 el = now - u->jt;
    if (u->jstage == 1) {
        if (el < JUMP_HOLD1)
            return 1;
        u->jstage = 2;
        u->jt = now;
        unit_play(u, u->jdh > 0 ? "JUMP2" : "DOWN2", APD_RUN, now);
        return 1;
    }
    if (u->jstage == 2) {
        int c = (int)(el / JUMP_TICK);
        if (c >= JUMP_N) {
            u->jstage = 3;
            u->jt = now;
            u->joff_x = u->jdx;
            u->joff_y = u->jdy;
            unit_play(u, "DOWN1", APD_RUN, now);
            return 1;
        }
        double u2 = JUMP_N / 2.0 - c;
        u->joff_x = u->jdx * c / JUMP_N;
        u->joff_y = u->jdy * c / JUMP_N + (int)(4.0 * JUMP_H / (JUMP_N * JUMP_N) * u2 * u2 - JUMP_H);
        return 1;
    }
    if (el < JUMP_HOLD3)
        return 1;
    u->jstage = 0;
    u->joff_x = u->joff_y = 0;
    return 0;
}

static void path_begin_step(Unit *u, Uint32 now)
{
    u->hidden = 0;
    int dx, dy;
    int fc = path_dir(u->path[u->path_pos], &dx, &dy);
    if (fc >= 0)
        u->facing = fc;
    if (jump_begin(u, dx, dy, now))
        return;
    char base[32];
    action_anim(u, u->walk_phase, base, sizeof(base));
    if (!unit_play(u, base, APD_RUN, now)) {
        /* V21 (FS2 EVENT3 goodnight): `PATH 1 "dragged"` plays the two-step pair DRAGGED1 / DRAGGED2 like WALK1 / WALK2 (the APD has no
         * plain DRAGGED); the port found nothing and teleported the unit with its idle pose */
        char b2[40];
        snprintf(b2, sizeof(b2), "%s%d", base, 1 + (u->walk_phase & 1));
        unit_play(u, b2, APD_RUN, now);
    }
}

static void path_update(Unit *u, Uint32 now)
{
    if (!u->moving)
        return;
    if (u->jstage) {
        if (jump_update(u, now))
            return;
        /* the jump is over: commit the tile like a finished step */
        int jdx, jdy;
        path_dir(u->path[u->path_pos], &jdx, &jdy);
        u->x += jdx;
        u->y += jdy;
        u->walk_phase++;
        if (++u->path_pos >= u->path_len) {
            u->moving = 0;
            apd_player_zero_offset(&u->anim, now);
            return;
        }
        path_begin_step(u, now);
        return;
    }
    if (u->anim.anim < 0 || u->anim.flags & APD_LOOP) {
        /* not started yet (or idle loop): start the first step */
        path_begin_step(u, now);
        if (u->anim.anim < 0 || (u->anim.flags & APD_LOOP)) {
            /* no walk anim available: teleport tile by tile */
            int dx, dy;
            path_dir(u->path[u->path_pos], &dx, &dy);
            u->x += dx;
            u->y += dy;
            if (++u->path_pos >= u->path_len)
                u->moving = 0;
            return;
        }
        return;
    }
    if (!u->anim.finished)
        return;
    /* step done: commit the tile move, reset the sprite offset */
    int dx, dy;
    path_dir(u->path[u->path_pos], &dx, &dy);
    u->x += dx;
    u->y += dy;
    u->walk_phase++;
    if (++u->path_pos >= u->path_len) {
        /* sprite stays on the last walk frame until refreshed, placed on
         * the final tile with offset 0 (FS.EXE 0x4121a2 step 3) */
        u->moving = 0;
        apd_player_zero_offset(&u->anim, now);
        return;
    }
    path_begin_step(u, now);
}

int field_load_map(Field *f, int map_no)
{
    Map *m = map_load(map_no);
    if (!m)
        return -1;
    map_free(f->map);
    f->map = m;
    f->map_no = map_no;
    free(f->hl);
    f->hl = NULL;
    weather_set_map(map_no);
    return 0;
}

int field_load_units(Field *f, int stage_no)
{
    if (stage_load_units(&f->stage, stage_no) < 0) {
        fprintf(stderr, "field: no units for stage %d\n", stage_no);
        return -1;
    }
    Uint32 now = SDL_GetTicks();
    field_rows_clear(18); /* 0x437f3d frees the cached rows of races >= 18; the party races keep theirs */
    for (int k = 0; k < MAX_UNITS; k++)
        if (f->stage.units[k].used)
            unit_setup(f, &f->stage.units[k], now);
    return 0;
}

/* One enemy-team unit added to the running stage (AddUnit + the sprite row, FS2 0x4251d1): NULL when no slot is free. */
Unit *field_add_unit(Field *f, const Unit *rec, Uint32 now)
{
    Unit *u = stage_add_unit(&f->stage, rec);
    if (u)
        unit_setup(f, u, now);
    return u;
}

int field_load(Field *f, int map_no, int stage_no)
{
    int sm = f->script_mode;
    field_rows_clear(0);
    memset(f, 0, sizeof(*f));
    stage_clear(&f->stage);
    f->script_mode = sm;
    f->system = apd_get("SYSTEM");
    if (field_load_map(f, map_no) != 0)
        return -1;
    if (stage_no >= 0)
        field_load_units(f, stage_no);
    const Unit *first = NULL;
    for (int k = 0; k < MAX_UNITS && !first; k++)
        if (f->stage.units[k].used)
            first = &f->stage.units[k];
    if (first)
        field_center_on(f, first->x, first->y);
    else {
        f->scroll_x = (f->map->world_w - SCREEN_W) / 2;
        f->scroll_y = (f->map->world_h - SCREEN_H) / 2;
    }
    return 0;
}

void field_free(Field *f)
{
    map_free(f->map);
    f->map = NULL;
    free(f->hl);
    f->hl = NULL;
    weather_clear();
}

void field_hl_clear(Field *f)
{
    if (!f->map)
        return;
    size_t n = (size_t)f->map->n * f->map->n;
    if (!f->hl)
        f->hl = calloc(n, sizeof(uint32_t));
    else
        memset(f->hl, 0, n * sizeof(uint32_t));
}

void field_hl_set(Field *f, int x, int y, uint32_t kind)
{
    if (!f->map)
        return;
    if (!f->hl)
        field_hl_clear(f);
    if (x >= 0 && y >= 0 && x < f->map->n && y < f->map->n)
        f->hl[y * f->map->n + x] = kind;
}

int field_pick_tile(Field *f, int sx, int sy, int *ox, int *oy)
{
    if (!f->map)
        return 0;
    int wx = sx + f->scroll_x, wy = sy + f->scroll_y;
    int best = -1;
    /* FS.EXE 0x415582: diagonals x+y from the front, x ascending, first diamond hit wins; cells with attr0 or attr1 set
     * (trees, water, rim) are skipped, so a tall tree in front does not hide the tiles its top covers */
    for (int k = 0; k < f->map->ncells; k++) {
        const MapCell *c = &f->map->cells[k];
        if (c->attr0 || c->attr1)
            continue;
        int cx, cy;
        map_tile_world(f->map, c->x, c->y, &cx, &cy);
        int dx = abs(wx - cx), dy = abs(wy - cy);
        if (dx + dy * 2 <= 32 && (c->x + c->y > best || (c->x + c->y == best && c->x < *ox))) {
            best = c->x + c->y;
            *ox = c->x;
            *oy = c->y;
        }
    }
    return best >= 0;
}

void field_unit_screen(Field *f, const Unit *u, int *sx, int *sy)
{
    int wx, wy;
    map_tile_world(f->map, u->x, u->y, &wx, &wy);
    int ox, oy;
    if (u->px_set && u->px_tx == u->x && u->px_ty == u->y) {
        *sx = u->px_x;
        *sy = u->px_y;
        return;
    }
    apd_player_offset(&u->anim, SDL_GetTicks(), &ox, &oy);
    *sx = wx - f->scroll_x + ox + (u->jstage ? u->joff_x : 0);
    *sy = wy - f->scroll_y + oy + (u->jstage ? u->joff_y : 0);
}

/* Highlight / cursor tile marker: SYSTEM.APD patterns drawn with the colour key (FS.EXE 0x41b830: the anim named
 * ENEMY / FRIEND, 0x43cd09 draws its patterns at the tile centre incl. -8h). The frames are already stippled
 * (every other pixel), so the ground shows through without any blending. */
static void draw_sys_anim(Field *f, SDL_Surface *dst, const char *name, int x, int y, int sx, int sy)
{
    if (!f->system)
        return;
    int ai = apd_find_anim(f->system, name);
    if (ai < 0)
        return;
    int cx, cy;
    map_tile_world(f->map, x, y, &cx, &cy);
    const ApdAnim *an = &f->system->anims[ai];
    for (int k = 0; k < an->nentries; k++)
        apd_draw_pattern(f->system, an->entries[k].pattern, dst, cx - sx, cy - sy, 0);
}

static void draw_hl_tile(Field *f, SDL_Surface *dst, int x, int y, uint32_t kind, int sx, int sy)
{
    draw_sys_anim(f, dst, kind == HL_ENEMY ? "ENEMY" : "FRIEND", x, y, sx, sy);
}

void field_center_on(Field *f, int x, int y)
{
    if (!f->map)
        return;
    int wx, wy;
    map_tile_world(f->map, x, y, &wx, &wy);
    f->scroll_x = wx - SCREEN_W / 2;
    f->scroll_y = wy - SCREEN_H / 2;
    map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
}

Unit *field_unit(Field *f, int id)
{
    for (int k = 0; k < f->stage.nunits; k++)
        if (f->stage.units[k].used && f->stage.units[k].id == id)
            return &f->stage.units[k];
    return NULL;
}

Unit *field_spawn(Field *f, const char *sprite, int id, int x, int y)
{
    /* 0x437c0d only looks for an existing record when the mode word is 0 (party): script sprites (mode 1) always
     * take a new slot, so EVENT03 holds two units with id 300 (V1 P2) */
    Unit *u = NULL;
    for (int k = BATTLE_SLOTS; k < MAX_UNITS && !u; k++)
        if (!f->stage.units[k].used)
            u = &f->stage.units[k];
    if (!u)
        return NULL; /* all script slots in use: op skipped */
    memset(u, 0, sizeof(*u));
    u->used = 1;
    u->id = (int16_t)id;
    u->race = 68; /* no sprite of its own */
    u->mode = 1;
    u->x = x;
    u->y = y;
    snprintf(u->sprite, sizeof(u->sprite), "%s", sprite);
    u->apd = apd_get(sprite);
    u->hidden = 1; /* shown by the first ANIM (op 08) */
    u->anim.anim = -1;
    return u;
}

void field_remove(Field *f, int id)
{
    Unit *u = field_unit(f, id);
    if (u)
        u->used = 0;
}

void field_update(Field *f, Uint32 now)
{
    g_pmap = f->map;
    for (int k = 0; k < f->stage.nunits; k++) {
        Unit *u = &f->stage.units[k];
        if (!u->used || !u->apd)
            continue;
        if (!f->anim_hold)
            apd_update(&u->anim, now);
        path_update(u, now);
    }
}

/* depth key: while stepping toward +x/+y use the destination tile */
int unit_depth(const Unit *u)
{
    int d = u->x + u->y;
    if (u->moving && u->path_pos < u->path_len) {
        int dx, dy;
        path_dir(u->path[u->path_pos], &dx, &dy);
        if (dx + dy > 0)
            d += dx + dy;
    }
    return d;
}

static FieldFxHook g_fx_hook;
static void *g_fx_ud;
void field_set_fx_hook(FieldFxHook fn, void *ud)
{
    g_fx_hook = fn;
    g_fx_ud = ud;
}

typedef struct {
    Field *f;
    Uint32 now;
} DrawCtx;

/* FS2 SYS 13/14 sprite dissolve (0x43bc6b / 0x43bd11): the level (+0x24) moves one step every fx_ms from
 * fx_from towards fx_to; 0 = normal, 8 = invisible, 1..7 dither (0x45fac0 masks, see apd_draw_pattern_lvl). */
int unit_fx_level(Unit *u, Uint32 now)
{
    if (!u->fx_set)
        return 0;
    if (u->fx_ms > 0) {
        Sint32 el = (Sint32)(now - u->fx_t0);
        int d = u->fx_to - u->fx_from;
        int n = el < 0 ? 0 : el / u->fx_ms;
        if (n >= (d < 0 ? -d : d)) {
            u->fx_alpha = u->fx_to;
            u->fx_ms = 0;
        } else {
            u->fx_alpha = u->fx_from + (d < 0 ? -n : n);
        }
    }
    return u->fx_alpha;
}

/* shared-palette range of the unit's sprite (script op 0x13 loader 0x411a3c: id >= 4000 -> 0xd0, >= 1000 -> 0x20,
 * else 0x90; battle / party characters load at 0x90) */
static const PalSpec *unit_spec(const Unit *u)
{
    if (u->is_char)
        return &PALSPEC_CHAR;
    if (u->id >= 4000)
        return &PALSPEC_UNITD;
    if (u->id >= 1000)
        return &PALSPEC_MAP;
    return &PALSPEC_CHAR;
}

/* Sheets are cached and shared, so every draw grades the one it shows. After a row change (cast pose -> stand) u->anim still plays the previous
 * row, which kept the shade of its last grading, down to the black of a fade-out. */
void unit_grade_sheet(const Unit *u, const Apd *sheet)
{
    Apd *a = (Apd *)sheet; /* every Apd is a mutable cache entry (apd_get) */
    if (!u->is_char && u->id >= 1000 && u->id < 4000)
        apd_use_map_palette(a); /* objects first take the map's shared palette */
    else
        apd_use_own_palette(a);
    apd_regrade(a, unit_spec(u));
}

Apd *field_unit_sheet(const Field *f, const Unit *u)
{
    Apd *a = u->apd;
    if (!a && u->used && u->race >= 0 && !UNIT_IS_PLACEHOLDER(u)) {
        /* the original rebuilds the sprite from the race's row whenever the roster draws it (FS1 0x435ee0, FS2 0x43da80) */
        char letter = unit_row_letter(f, u), name[32];
        snprintf(name, sizeof(name), "CHAR_%02d%c", u->race, letter);
        a = apd_get(name);
        if (!a && letter != 'A') {
            snprintf(name, sizeof(name), "CHAR_%02dA", u->race);
            a = apd_get(name);
        }
    }
    if (!a)
        return NULL;
    /* a sprite last graded while hidden behind a fade keeps those colours until it is graded again: the party members who
     * left the FS2 map during a fade-out showed as black silhouettes in the shop roster (owner report, v1.0.8) */
    unit_grade_sheet(u, a);
    return a;
}

/* Colour of the ground shadows: index 10 of the palette group of the unit that is drawn (see shadow_draw). */
static Uint32 shadow_colour(Unit *u)
{
    Uint32 col = 0xFF111111u;
    if (u && u->apd && u->apd->nsheets > 0 && u->apd->sheets[0] && u->apd->sheets[0]->format->palette &&
        u->apd->sheets[0]->format->palette->ncolors > 10) {
        unit_grade_sheet(u, u->apd);
        const SDL_Color *c = &u->apd->sheets[0]->format->palette->colors[10];
        col = 0xFF000000u | ((Uint32)c->r << 16) | ((Uint32)c->g << 8) | c->b;
    }
    return col;
}

/* One "<SIZE>.M" pattern of SYSTEM.APD at (x, y): plot every non-key pixel of its frames in `col`.  The ".M" frames of the sheet hold the
 * ground shadow already as a 50 % checkerboard (every other pixel of the ellipse, i + j even in the frame, V16): the exe (0x43e1b8..0x43e24e)
 * names the shadow sprite "<SMALL|MIDDLE|LARGE|HUGE>" + ".M" (string 0x4602ac) and blits it with the plain colour-keyed Blt like any sprite
 * (0x40aebb, level 0), so the pattern is anchored to the sprite, whatever the camera or the pixel offsets of a walking unit. */
static void shadow_pattern_draw(Field *f, int ai, SDL_Surface *dst, int x, int y, Uint32 col)
{
    SDL_Surface *sheet = f->system->sheets[0];
    const ApdAnim *an = &f->system->anims[ai];
    const ApdPattern *pt = &f->system->patterns[an->entries[0].pattern];
    if (g_dl_on && dst == video_screen())
        dl_sprite(f->system->name, f->system->nframes, f->system->npatterns, f->system->nanims, an->entries[0].pattern, x, y, 0, 0);
    if (SDL_MUSTLOCK(sheet))
        SDL_LockSurface(sheet);
    for (int k = 0; k < pt->count; k++) {
        const ApdFrame *fr = &f->system->frames[pt->frames[k]];
        if (fr->sheet != 0)
            continue;
        for (int r = 0; r < fr->h; r++) {
            int Y = y - (int16_t)pt->h2 + fr->oy + r;
            if (Y < 0 || Y >= dst->h)
                continue;
            const Uint8 *row = (const Uint8 *)sheet->pixels + (size_t)(fr->y + r) * sheet->pitch + fr->x;
            Uint32 *out = (Uint32 *)((Uint8 *)dst->pixels + (size_t)Y * dst->pitch);
            for (int c = 0; c < fr->w; c++) {
                int X = x + fr->ox + c;
                if (X < 0 || X >= dst->w || row[c] == fr->key)
                    continue;
                out[X] = col;
            }
        }
    }
    if (SDL_MUSTLOCK(sheet))
        SDL_UnlockSurface(sheet);
}

/* SYS 2 (FS2 0x4132d7): the LARGE.M ground shadow of a script-spawned sprite */
static void fx_shadow_draw(Field *f, SDL_Surface *dst, int x, int y)
{
    int ai = f->system ? apd_find_anim(f->system, "LARGE.M") : -1;
    if (ai < 0 || f->system->anims[ai].nentries == 0 || f->system->nsheets == 0 || dst->format->BitsPerPixel != 32)
        return;
    shadow_pattern_draw(f, ai, dst, x, y, 0xFF111111u);
}

/* Ground shadow of a character: the "<SIZE>.M" pattern of SYSTEM.APD (race word +0x38 -> SMALL / MIDDLE / LARGE / HUGE), a 50 % checkerboard
 * baked into the sheet (see shadow_pattern_draw).  Colour: index 10 of the unit's own palette group.  The system sheet and the character
 * sheets share the 8-bit hardware slots 0x90.., the character that loaded last decides, so FS1 shows (17,17,17) and FS2 (5,5,5), the colour
 * of the unit's own outline (V14).  History: the first port blended the solid "<SIZE>" ellipse with an SDL surface alpha (ignored for a
 * colour-keyed 8-bit sheet: almost nothing showed), the second drew the solid ellipse with a world-anchored parity; both were stand-ins for
 * the ".M" frames. */
static void shadow_draw(Field *f, const Unit *u, SDL_Surface *dst, int x, int y, int sx, int sy)
{
    static const char *names[] = {NULL, "SMALL.M", "MIDDLE.M", "LARGE.M", "HUGE.M"};
    (void)sx;
    (void)sy;
    if (!f->system || u->state == 10 || !u->is_char || u->no_shadow)
        return;
    int s = race_w(u->race, 0x38);
    if (s <= 0)
        return;
    if (s > 4)
        s = 4;
    int ai = apd_find_anim(f->system, names[s]);
    if (ai < 0 || f->system->anims[ai].nentries == 0 || f->system->nsheets == 0 || dst->format->BitsPerPixel != 32)
        return;
    shadow_pattern_draw(f, ai, dst, x, y, shadow_colour(u));
}

/* The status sprite the unit reload 0x435ee0 puts above a unit (instance +0x78, SYSTEM.APD, looping, placed 0x38 px above the
 * tile centre, layer 5): state 1 DEAD (party side only, +0x12 == 0), 2 POISON, 3 SLEEP, 6 MUTE, 7 CHARM. A dead party unit also
 * holds the single-frame DOWN_DAMAGE pose; without this sprite it just looked like a unit kneeling on the ground. */
static const char *status_overlay_name(const Unit *u)
{
    switch (u->state) {
    case 0: return u->dead_hold && u->mode == 0 ? "DEAD" : NULL;
    case 1: return u->mode == 0 ? "DEAD" : NULL;
    case 2: return "POISON";
    case 3: return "SLEEP";
    case 6: return "MUTE";
    case 7: return "CHARM";
    default: return NULL;
    }
}

static void status_overlay_draw(Field *f, Unit *u, SDL_Surface *dst, int x, int y, Uint32 now)
{
    const char *nm = f->system && u->is_char ? status_overlay_name(u) : NULL;
    if (!nm) {
        u->st_kind = 0;
        return;
    }
    int ai = apd_find_anim(f->system, nm);
    if (ai < 0 || f->system->anims[ai].nentries == 0) {
        u->st_kind = 0;
        return;
    }
    if (u->st_kind != ai + 1) {
        u->st_kind = ai + 1;
        apd_play(&u->st_pl, f->system, ai, APD_RUN | APD_LOOP, now);
    }
    apd_update(&u->st_pl, now);
    apd_player_draw(&u->st_pl, now, dst, x, y);
}

/* Sprites with x+y == diagonal: shadows (priority 2) then bodies (4). */
static void draw_sprites(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy)
{
    DrawCtx *c = ud;
    Field *f = c->f;
    if (palfx_on && f->system)
        apd_regrade(f->system, &PALSPEC_SYSTEM);
    if (f->hl || f->cursor_on) {
        int n = f->map->n;
        for (int x = 0; x < n; x++) {
            int y = diagonal - x;
            if (y < 0 || y >= n)
                continue;
            if (f->hl && f->hl[y * n + x])
                draw_hl_tile(f, dst, x, y, f->hl[y * n + x], sx, sy);
            if (f->cursor_on && !f->cursor_hidden && f->cursor_x == x && f->cursor_y == y)
                draw_sys_anim(f, dst, "CURSOR", x, y, sx, sy);
        }
    }
    /* passes: 0 shadows, 1 bodies; SYS 33 priority 1 bodies are drawn first (pass 2 below), priority 5 last */
    static const int pass_order[4] = {2, 0, 1, 3};
    for (int pi = 0; pi < 4; pi++) {
        if (g_fx_hook && pi == 2) /* shadows (2) are down, the bodies (4) are next: B.EFFECT (3) */
            g_fx_hook(g_fx_ud, diagonal, 0, dst, sx, sy, c->now);
        if (g_fx_hook && pi == 3) /* bodies done: F.EFFECT (5), then the priority 5 units */
            g_fx_hook(g_fx_ud, diagonal, 1, dst, sx, sy, c->now);
        for (int k = 0; k < f->stage.nunits; k++) {
            int pass = pass_order[pi];
            Unit *u = &f->stage.units[k];
            if (!u->used || !u->apd || u->hidden || unit_depth(u) != diagonal)
                continue;
            if (pass == 2 ? u->zprio != 1 : pass == 3 ? u->zprio < 5 : (pass == 1 && (u->zprio == 1 || u->zprio >= 5)))
                continue;
            if (pass >= 2)
                pass = 1;
            int wx, wy;
            map_tile_world(f->map, u->x, u->y, &wx, &wy);
            if (u->px_set && u->px_tx == u->x && u->px_ty == u->y) {
                /* SPR_OFFSET: absolute screen position (the instance's +0x2e/+0x30), independent of the scroll */
                wx = u->px_x + sx;
                wy = u->px_y + sy;
            }
            if (pass == 0) {
                /* while walking a path the step anim's M offset moves the
                 * unit along the ground, so the shadow follows it; in-place
                 * anims (jumps, SURPRISE) keep the shadow on the ground */
                int ox = 0, oy = 0;
                if (u->moving)
                    apd_player_offset(&u->anim, c->now, &ox, &oy);
                else if (u->shadow_anim && u->anim.anim == u->shadow_anim - 1 && u->anim.apd == u->apd) {
                    /* FS2 SYS 26 effect anim: the copy's shadow slides along the ground under it, the lift in the M steps
                     * does not move it. Measured on the original (V1 FS2 EVENT00 kick, caught at dx -51: the shadow
                     * 25 px up, 10 px below the body's own offset): dy follows the 2:1 ground line of dx. */
                    apd_player_offset(&u->anim, c->now, &ox, &oy);
                    oy = -(ox < 0 ? -ox : ox) / 2;
                } else if (u->jstage == 4) { /* dash leap: the shadow runs along the ground under the arc */
                    ox = u->jdx;
                    oy = u->jdy;
                }
                if (unit_fx_level(u, c->now) >= 8)
                    continue; /* the dissolved sprite's shadow sprite (+0x74) goes with it */
                shadow_draw(f, u, dst, wx - sx + ox, wy - sy + oy, sx, sy);
                if (u->fx_shadow && !u->is_char)
                    fx_shadow_draw(f, dst, wx - sx, wy - sy);
            } else {
                int lvl = unit_fx_level(u, c->now);
                if (lvl >= 8)
                    continue;
                unit_grade_sheet(u, u->anim.apd);
                apd_player_draw_lvl(&u->anim, c->now, dst, wx - sx + (u->jstage ? u->joff_x : 0), wy - sy - u->dy + (u->jstage ? u->joff_y : 0), lvl);
                status_overlay_draw(f, u, dst, wx - sx, wy - sy - 0x38, c->now);
                if (u->fx_sweat && f->system) {
                    apd_update(&u->fx_sweat_pl, c->now);
                    if (u->fx_sweat_pl.finished)
                        u->fx_sweat = 0;
                    else
                        apd_player_draw(&u->fx_sweat_pl, c->now, dst, wx - sx, wy - sy);
                }
            }
        }
    }
}

static int g_see_fs2, g_see_opt;
void field_set_see(int fs2, int opt)
{
    g_see_fs2 = fs2;
    g_see_opt = opt;
}

void field_draw(Field *f, SDL_Surface *dst, Uint32 now)
{
    if (!f->map)
        return;
    DrawCtx c = {f, now};
    if (!farland_nodraw)
        map_regrade(f->map); /* recolours the cached map surfaces for the current palette: pure rendering */
    if (f->system && (f->hl || f->cursor_on) && (Sint32)(now - f->hl_last) >= 60) {
        /* 0x41b873: one rotation step of the highlight colours when >= 60 ms passed since the last one */
        f->hl_last = now;
        f->hl_phase = (f->hl_phase + 1) & 7;
        apd_hl_cycle(f->system, f->hl_phase);
    }
    weather_set_scroll(f->scroll_x, f->scroll_y);
    weather_update(now, !f->script_mode);
    if (!f->script_mode) /* 0x4197b7 / 0x4198f1: the palette animations of 0x419766 do not run in the script mode (mode word 0x45de6c == 4) */
        weather_update_map(f->map, now);
    if (farland_nodraw) /* soak mode: the state side effects above (highlight phase, weather palette flashes) only */
        return;
    {
        int bgx, bgy;
        map_bg_origin(f->map, f->scroll_x, f->scroll_y, &bgx, &bgy);
        weather_draw_back(dst, bgx, bgy);
    }
    /* 0x41c86b: option on and mode word 0x47020c == 1 (field / battle UI), or Shift held (GetAsyncKeyState(VK_SHIFT)) */
    if (g_dl_on)
        dl_map(f->map_no, f->scroll_x, f->scroll_y);
    map_set_see_through(g_see_fs2 && ((g_see_opt && !f->script_mode) || (SDL_GetModState() & KMOD_SHIFT)));
    map_set_after_bg(weather_draw_stars);
    map_set_bg_shift(f->map->bg ? weather_bg_shift(f->map->bg->w) : 0);
    map_draw(f->map, dst, f->scroll_x, f->scroll_y, draw_sprites, &c);
    map_set_see_through(0);
    map_set_after_bg(NULL);
    weather_draw_front(dst);
    if (f->cursor_on && !f->cursor_hidden && f->system && f->cursor_x >= 0 && f->cursor_y >= 0 && f->cursor_x < f->map->n &&
        f->cursor_y < f->map->n) {
        /* 0x422510: pattern 1 (the thin diamond outline) is drawn over the finished frame at the cursor tile */
        int cx, cy;
        map_tile_world(f->map, f->cursor_x, f->cursor_y, &cx, &cy);
        apd_draw_pattern(f->system, 1, dst, cx - f->scroll_x, cy - f->scroll_y, 0);
    }
}
