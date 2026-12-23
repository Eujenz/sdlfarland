/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Enemy AI (FS1): faithful transcription of FS.EXE 0x40a800 / 0x40a4a3 / 0x40a320.
 * Behaviour is documented in docs/engine/battle.md section 8.x; comments name the exe function each
 * block comes from.  Quirks of the original are kept on purpose and flagged "(quirk)".
 *
 * Layout of one window cell (exe: 0x14 bytes at 0x451858, 21x21, indexed [dx+10][dy+10]):
 *   +0 base score (s16, 0xd8f1 = -9999 = unusable)   +2 best weapon score   +4 best spell score
 *   +6 spell id   +8 weapon target-table index + 1   +0xc/+0x10 spell cast tile
 * Target table (0x453ad0, 16 bytes each): best attack tile + score + unit per hostile unit. */
#include <stdlib.h>

#include "ai.h"
#include "rules.h"

#define WIN 10
#define GW (2 * WIN + 1)
#define NOSCORE (-9999) /* 0xd8f1 stored as s16 */
#define NEAR_R 4        /* word at 0x44d32c */

/* TERRAIN score table (dwords at 0x44eb98), indexed by cell terrain 0..7. */
static const int TERRAIN_SCORE[8] = {0, 10, 15, 20, 40, 15, 20, 10};

typedef struct {
    int16_t base, w, s, sid;
    int wt;
    int sx, sy;
} Cell;

typedef struct {
    int x, y, score;
    Unit *unit;
} TgtEnt;

typedef struct {
    const Map *m;
    Stage *st;
    Unit *u;
    int type;
    Reach r;
    Cell g[GW][GW];
    TgtEnt tt[BATTLE_SLOTS];
    Unit *live[BATTLE_SLOTS];
    int nlive;
} Ai;

static int iabs(int a) { return a < 0 ? -a : a; }
static int dist4(int x1, int y1, int x2, int y2) { return iabs(x1 - x2) + iabs(y1 - y2); } /* 0x43716e */
static int H(const Unit *a, const Unit *b) { return units_hostile(a, b); }                  /* 0x4373f6 */

static int cell_h(const Map *m, int x, int y)
{
    const MapCell *c = map_cell(m, x, y);
    return c ? c->height : 0;
}

/* Slot-order list of live battle units; this is the iteration order of 0x4374eb. */
static void collect_live(Ai *a)
{
    int n = a->st->nunits < BATTLE_SLOTS ? a->st->nunits : BATTLE_SLOTS;
    a->nlive = 0;
    for (int k = 0; k < n; k++) {
        Unit *o = &a->st->units[k];
        if (o->used && o->id != 0)
            a->live[a->nlive++] = o;
    }
}

/* 0x4374eb(7, x, y, dmin, dmax): units whose Manhattan distance from (x,y) is in [dmin,dmax]. */
static int in_range(const Ai *a, int x, int y, int dmin, int dmax, Unit **out)
{
    int n = 0;
    for (int k = 0; k < a->nlive; k++) {
        Unit *o = a->live[k];
        int d = dist4(o->x, o->y, x, y);
        if (d >= dmin && d <= dmax)
            out[n++] = o;
    }
    return n;
}

/* 0x4374eb(5, x, y): first unit standing on the tile (any state, chests included). */
static Unit *unit_on(const Ai *a, int x, int y)
{
    for (int k = 0; k < a->nlive; k++)
        if (a->live[k]->x == x && a->live[k]->y == y)
            return a->live[k];
    return NULL;
}

/* 0x41b660: spell area radius from level - learn level. */
static int spell_tier_of(const Unit *u, int id)
{
    int d = u->level - (magic_w(id, 0x14) & 0xffff);
    return d >= 20 ? 2 : d >= 10 ? 1 : 0;
}

/* 0x4371ff: step (x,y) one tile in dir; 1 if the new tile exists, attr0 == 0 and is inside the world rect. */
static int step_ok(const Map *m, int *x, int *y, int dir)
{
    static const int DX[4] = {0, 1, -1, 0}, DY[4] = {1, 0, 0, -1};
    *x += DX[dir & 3];
    *y += DY[dir & 3];
    const MapCell *c = map_cell(m, *x, *y);
    if (!c || c->attr0 != 0)
        return 0;
    int wx, wy;
    map_tile_world(m, *x, *y, &wx, &wy);
    return wx >= 16 && wy >= 8 && wx < m->world_w - 16 && wy < m->world_h - 8;
}

/* ------------------------------------------------------------------------ */
/* public helpers                                                           */
/* ------------------------------------------------------------------------ */
int ai_type(const Unit *u)
{
    int type = u->mode ? u->mode : 4;
    if (type != 6 && (u->acted || unit_disabled(u)))
        type = 5;
    return type;
}

int ai_unit_eligible(const Stage *st, const Unit *u)
{
    if (!u->used || u->id == 0 || u->mode == 1 || u->mode == 7)
        return 0;
    return units_hostile(u, &st->units[0]);
}

int ai_rerun_needed(int moved_before, int acted_before, const Unit *after)
{
    if (moved_before != after->moved && after->acted == 0)
        return 1;
    if (acted_before != after->acted && after->moved == 0)
        return 1;
    return 0;
}

/* ------------------------------------------------------------------------ */
/* tile validity (0x40131d + the unit-on-tile test at 0x40a93e)             */
/* ------------------------------------------------------------------------ */
static int tile_valid(const Ai *a, int x, int y)
{
    const Unit *u = a->u;
    const MapCell *c = map_cell(a->m, x, y);
    if (!c || c->attr0 != 0 || c->attr1 != 0)
        return 0;
    if (x < 0 || y < 0 || x >= a->r.n || y >= a->r.n)
        return 0;
    int own = (x == u->x && y == u->y);
    if (u->moved && !own) /* BuildRange skips the flood once the unit has moved (0x402122) */
        return 0;
    if (!own && a->r.remain[y * a->r.n + x] < 1)
        return 0;
    const Unit *o = unit_on(a, x, y);
    return o == NULL || o == u;
}

/* ------------------------------------------------------------------------ */
/* weapon part of the tile score (0x40ac97 .. 0x40afad, helper 0x40bf95)     */
/* ------------------------------------------------------------------------ */
static void eval_weapon(Ai *a, Cell *c, int dx, int dy, int x, int y)
{
    Unit *u = a->u;
    int type = a->type;
    int item = u->equip[0];
    int mn = item_w(item, 0x2a) & 0xffff, mx = item_w(item, 0x2c) & 0xffff;
    Unit *cand[BATTLE_SLOTS];
    int nc = in_range(a, x, y, mn, mx, cand);
    if (nc == 0)
        return;

    /* 0x40bf95 = "hostile unit attackable with the weapon from this tile" (rules: weapon_targets_from) */
    Unit *can_hit[BATTLE_SLOTS];
    int nh = weapon_targets_from(a->m, a->st, u, x, y, can_hit, BATTLE_SLOTS);

    int w = type == 5 ? 5 : type == 6 ? 40 : 20;
    for (int i = 0; i < nc; i++) {
        Unit *t = cand[i];
        if (type == 2 && dx == 0 && dy == 0) {
            /* (quirk) runs for every unit in weapon range, attackable or not: the own-tile +10 base is
             * wiped and w grows by 10 per unit seen so far */
            a->g[WIN][WIN].base = 0;
            w += 10;
        }
        int ok = 0;
        for (int k = 0; k < nh; k++)
            ok |= can_hit[k] == t;
        if (!ok)
            continue;

        int ti = 0;
        while (a->tt[ti].unit != t && a->tt[ti].unit != NULL)
            ti++;
        a->tt[ti].unit = t;

        int d = dir_between(x, y, t->x, t->y);
        int bonus;
        if (d == t->facing)
            bonus = 8; /* from behind */
        else
            bonus = ((d ^ 3) != t->facing) ? 4 : 0; /* side : front */
        int wt = w;
        if (t->state == ST_CHARM)
            wt = 5;
        if (type == 5)
            bonus /= 4;
        if (u->mode == 0) { /* charmed party unit: dash-attack bonus (0x40aec6) */
            if ((x == t->x && x == u->x) || (y == t->y && y == u->y)) {
                if (dist4(u->x, u->y, x, y) >= 3)
                    bonus += 40;
            }
        }
        int total = wt + bonus;
        if (a->tt[ti].score < total) {
            a->tt[ti].x = x;
            a->tt[ti].y = y;
            a->tt[ti].score = total;
        }
        if (c->w < total) {
            c->w = (int16_t)total;
            c->wt = ti + 1;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* spell part of the tile score (0x40afc4 .. 0x40bb96)                      */
/* ------------------------------------------------------------------------ */

/* shape 2 (line): per direction 0..3 sum of target values, best direction wins (0x40b161..0x40b567). */
static void eval_line_spell(Ai *a, Cell *c, int x, int y, int id)
{
    Unit *u = a->u;
    int type = a->type;
    int mn = magic_w(id, 0x1e) & 0xffff, mx = magic_w(id, 0x20) & 0xffff;
    int side = magic_w(id, 0x30) & 0xffff;
    Unit *cand[BATTLE_SLOTS];
    int nc = in_range(a, x, y, mn, mx, cand);
    if (nc == 0 || id == 62)
        return;

    int arr[5] = {0, 0, 0, 0, 0};
    Unit *who[5] = {NULL, NULL, NULL, NULL, NULL};
    for (int i = 0; i < nc; i++) {
        Unit *t = cand[i];
        if (t->state == 1 || t->mode == 7 || t == u)
            continue;
        if (side != 2 && (side == 0) != H(u, t))
            continue;
        if (x != t->x && y != t->y)
            continue;
        int dir = dir_between(x, y, t->x, t->y);
        if (H(u, t)) {
            if (id == 77) { /* the ray stops when the ground rises: walk the line tile by tile */
                int cx = x, cy = y, left = dist4(x, y, t->x, t->y);
                for (; left > 0; left--) {
                    int px = cx, py = cy;
                    if (!step_ok(a->m, &cx, &cy, dir))
                        break;
                    if (cell_h(a->m, cx, cy) > cell_h(a->m, px, py))
                        break;
                }
                if (left > 0)
                    continue;
            }
            arr[dir] += type == 6 ? 40 : 20;
            if (id == 72 && t->state == 5)
                arr[dir] -= 20;
            if (id == 73 && t->state == 2)
                arr[dir] -= 20;
            if (id == 74 && t->state == 8)
                arr[dir] -= 20;
            if (id == 75 && t->state == 4)
                arr[dir] -= 20;
        } else {
            arr[dir] -= 40;
        }
        who[dir] = t;
    }
    int best = 4;
    for (int j = 0; j < 4; j++)
        if (arr[j] > arr[best])
            best = j;
    if (best != 4 && arr[best] > c->s) {
        c->sid = (int16_t)id;
        c->sx = who[best]->x;
        c->sy = who[best]->y;
        c->s = (int16_t)arr[best];
    }
}

/* Value contributed by one unit inside the spell area (0x40b740 .. 0x40bacc). v is the running total
 * (some cases assign instead of add - kept).  cx,cy = the cast tile. */
static int area_unit_value(const Ai *a, int id, const Unit *t, int cx, int cy, int v)
{
    const Unit *u = a->u;
    int type = a->type;
    int centre = (t->x == cx && t->y == cy);
    switch (id) {
    case 13:
    case 45: /* cure any state: value by the target's status (assigns) */
        if (!H(u, t) && t->state != 0) {
            switch (t->state) {
            case 2: v = 60; break;
            case 3: v = 50; break;
            case 4: v = 80; break;
            case 5: v = 70; break;
            case 7: v = 80; break;
            case 8: v = 60; break;
            default: break; /* 6 silence, 1 dead, 9, 10: nothing */
            }
        }
        if (v > 0 && centre)
            v += 1;
        return v;
    case 32:
    case 40: /* heal: missing HP percent of living allies */
        if (!H(u, t) && t->state != 1 && t->mode != 7 && t->hp < t->maxhp)
            v += (t->maxhp - t->hp) * 100 / t->maxhp;
        if (v > 0 && centre)
            v += 1;
        return v;
    case 41: /* revive (assigns 100 for any dead / object non-hostile unit) */
        if (!H(u, t) && (t->state == 1 || t->mode == 7))
            v = 100;
        return v;
    case 47: /* full heal */
        if (H(u, t))
            return v;
        if (t->state == 1 || t->mode == 7)
            v += 40;
        else
            v += (t->maxhp - t->hp) * 10 / t->maxhp;
        return v;
    case 55:
    case 81: /* drain: caster's missing HP minus target MGR/10 */
        if (u->hp < u->maxhp && H(u, t))
            v += (u->maxhp - u->hp) - t->mgr / 10;
        return v;
    default:
        if (H(u, t)) {
            v += type == 6 ? 50 : 30;
            if (centre)
                v += 1;
            /* do not re-apply a status the target already has (ids as read from the case table) */
            if ((id == 11 || id == 12 || id == 78) && t->state == 5)
                v -= 20;
            else if (id == 50 && t->state == 2)
                v -= 20;
            else if (id == 52 && t->state == 7)
                v -= 20;
            else if (id == 53 && t->state == 3)
                v -= 20;
        } else {
            v -= type == 6 ? 10 : 20;
        }
        return v;
    }
}

/* shapes 0,1,3,4: loop over cast tiles, sum the unit values of the area, keep the best cast tile. */
static void eval_area_spell(Ai *a, Cell *c, int dx, int dy, int x, int y, int idx, int id)
{
    Unit *u = a->u;
    int shape = magic_w(id, 0x32) & 0xffff;
    int side = magic_w(id, 0x30) & 0xffff;
    int mn = magic_w(id, 0x1e) & 0xffff, mx = magic_w(id, 0x20) & 0xffff;
    int A, B, C, D; /* A,B = cast tile distance max,min; C,D = area distance min,max around the cast tile */
    switch (shape) {
    case 0: B = mn; A = mx; C = 0; D = 0; break;
    case 1: B = mn; A = mx; C = 0; D = spell_tier_of(u, id); break;
    case 3: B = 0; A = 0; C = mn; D = mx; break;
    default: /* 4 */ B = 0; A = 0; C = 0; D = 9999; break;
    }
    for (int cy = y - A; cy <= y + A; cy++) {
        for (int cx = x - A; cx <= x + A; cx++) {
            const MapCell *cell = map_cell(a->m, cx, cy);
            int d = dist4(cx, cy, x, y);
            if (!cell || cell->attr0 != 0 || d < B || d > A)
                continue;
            Unit *cand[BATTLE_SLOTS];
            int nc = in_range(a, cx, cy, C, D, cand);
            if (nc == 0)
                continue;
            int v = 0;
            for (int i = 0; i < nc; i++) {
                Unit *t = cand[i];
                if (t->state == 1 || t->mode == 7) {
                    /* dead units / objects only count for the matching side filter (ally spells) */
                    if (side != 2 && (side == 0) != H(u, t))
                        continue;
                }
                v = area_unit_value(a, id, t, cx, cy, v);
            }
            if (v > 0 && dx == 0 && dy == 0)
                v += 5;
            v -= idx * 10; /* earlier spells in the list are preferred */
            if (v > c->s) {
                c->sid = (int16_t)id;
                c->sx = cx;
                c->sy = cy;
                c->s = (int16_t)v;
            }
        }
    }
}

static void eval_spells(Ai *a, Cell *c, int dx, int dy, int x, int y)
{
    Unit *u = a->u;
    for (int i = 0; i < 10; i++) {
        int id = u->magic[i];
        if (id == 0 || u->acted || unit_disabled(u) || u->state == ST_SILENCE)
            continue;
        /* (port) the exe indexes MAGIC with the raw word; out-of-range ids are ignored here */
        if (id < 0 || id >= magic_count())
            continue;
        int cost = magic_w(id, 0x16);
        if (cost < 0)
            cost = -cost;
        if (u->mp < cost || id == 31)
            continue;
        switch (magic_w(id, 0x32) & 0xffff) {
        case 2:
            eval_line_spell(a, c, x, y, id);
            break;
        case 0:
        case 1:
        case 3:
        case 4:
            eval_area_spell(a, c, dx, dy, x, y, i, id);
            break;
        default:
            break;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* base score of a tile (0x40a9d2 .. 0x40ac97)                              */
/* ------------------------------------------------------------------------ */
static void eval_position(Ai *a, Cell *c, int dx, int dy, int x, int y)
{
    Unit *u = a->u;
    int type = a->type;
    Unit *near[BATTLE_SLOTS];

    if (dx == 0 && dy == 0) {
        if (type == 2) {
            c->base = 10;
        } else if (type == 5) { /* 0x40aa13: stay put only if no active hostile within 4 */
            c->base = 10;
            int n = in_range(a, x, y, 1, NEAR_R, near);
            for (int i = 0; i < n; i++)
                if (H(near[i], u) && !unit_disabled(near[i]))
                    c->base = 0;
        }
    }

    const MapCell *mc = map_cell(a->m, x, y);
    c->base = (int16_t)(c->base + TERRAIN_SCORE[mc->terrain & 7] / (type == 5 ? 5 : 10));

    int cnt = 0; /* danger: hostile active units within 1..4, 1.5 per unit, growing */
    int n = in_range(a, x, y, 1, NEAR_R, near);
    for (int i = 0; i < n; i++) {
        if (type != 6 && H(u, near[i]) && !unit_disabled(near[i])) {
            c->base = (int16_t)(c->base - (cnt * 3) / 2);
            cnt++;
        }
    }

    if (type == 5 || cnt == 0) { /* flee / approach term: distance to the nearest hostile (disabled ones count) */
        int nd = 999;
        for (int k = 0; k < a->nlive; k++) {
            Unit *o = a->live[k];
            if (o == u || !H(u, o) || o->state == 1 || o->mode == 7)
                continue;
            int d = dist4(o->x, o->y, x, y);
            if (d < nd)
                nd = d;
        }
        if (type == 6)
            nd *= 2;
        if (type == 5)
            c->base = (int16_t)(c->base + nd);
        else
            c->base = (int16_t)(c->base - (nd - NEAR_R));
    }
}

/* ------------------------------------------------------------------------ */
/* 0x40a800 + 0x40a4a3                                                      */
/* ------------------------------------------------------------------------ */
int ai_plan(const Map *m, Stage *st, Unit *u, AiPlan *out)
{
    out->dest_x = u->x;
    out->dest_y = u->y;
    out->action = -1;
    out->target_x = out->target_y = 0;
    out->face = u->facing;
    if (!u->used || u->id == 0 || u->mode == 1 || u->mode == 7 || unit_disabled(u))
        return -1;

    Ai *a = calloc(1, sizeof(Ai));
    if (!a)
        return -1;
    a->m = m;
    a->st = st;
    a->u = u;
    a->type = ai_type(u);
    collect_live(a);
    reach_build(&a->r, m, st, u);

    /* --- 0x40a800: score every tile of the 21x21 window ------------------ */
    for (int dy = -WIN; dy <= WIN; dy++) {
        for (int dx = -WIN; dx <= WIN; dx++) {
            Cell *c = &a->g[dx + WIN][dy + WIN];
            int x = u->x + dx, y = u->y + dy;
            if (!tile_valid(a, x, y)) {
                c->base = NOSCORE;
                continue;
            }
            eval_position(a, c, dx, dy, x, y);
            if (!u->acted && !unit_disabled(u))
                eval_weapon(a, c, dx, dy, x, y);
            eval_spells(a, c, dx, dy, x, y);
        }
    }
    /* 0x40bba0: raise each cell's weapon score to the best entry recorded for its tile (no-op in practice) */
    for (int i = 0; i < BATTLE_SLOTS && a->tt[i].unit; i++) {
        Cell *c = &a->g[a->tt[i].x - u->x + WIN][a->tt[i].y - u->y + WIN];
        if (c->w < a->tt[i].score)
            c->w = (int16_t)a->tt[i].score;
    }
    /* 0x40bc5b: tile total = base + max(weapon, spell) */
    for (int dy = -WIN; dy <= WIN; dy++)
        for (int dx = -WIN; dx <= WIN; dx++) {
            Cell *c = &a->g[dx + WIN][dy + WIN];
            c->base = (int16_t)(c->base + (c->w > c->s ? c->w : c->s));
        }
    /* 0x40bd64: best total; ties go to the smaller Manhattan distance from the current tile */
    int best = NOSCORE, bestd = 999, bdx = 0, bdy = 0;
    for (int dy = -WIN; dy <= WIN; dy++) {
        for (int dx = -WIN; dx <= WIN; dx++) {
            int sc = a->g[dx + WIN][dy + WIN].base;
            if (sc == NOSCORE)
                continue;
            int d = iabs(dx) + iabs(dy);
            if (sc > best || (sc == best && d < bestd)) {
                best = sc;
                bestd = d;
                bdx = dx;
                bdy = dy;
            }
        }
    }
    int dest_x = u->x + bdx, dest_y = u->y + bdy;
    out->dest_x = dest_x;
    out->dest_y = dest_y;

    /* --- 0x40a4a3: choose the action at the destination ------------------- */
    const Cell *c = &a->g[bdx + WIN][bdy + WIN];
    if (c->sid != 0 && c->s > c->w) {
        if (dest_x == u->x && dest_y == u->y) {
            out->action = c->sid;
            out->target_x = c->sx;
            out->target_y = c->sy;
        } else {
            /* (quirk) the exe only walks there and turns toward the cast tile; the unit is run again */
            out->face = dir_between(dest_x, dest_y, c->sx, c->sy);
        }
    } else if (c->wt - 1 >= 0) {
        const TgtEnt *e = &a->tt[c->wt - 1];
        out->action = 0;
        out->target_x = e->unit->x;
        out->target_y = e->unit->y;
    } else {
        /* 0x40a4a3 leaves this counter ([ebp-0x24], compared at 0x40a78e) uninitialised. FS1 1-25 sweep (P5): stationary
         * enemies keep their facing in the original, i.e. the stack leftover is never above any distance, so
         * `d < nd` is never true. 0 reproduces that (the earlier 999 turned them to the nearest hostile). */
        int nd = (tables_game() != 2 && (dest_x != u->x || dest_y != u->y)) ? 999 : 0; /* FS2 (V4, ev 5 traced): moved units keep the walking direction too */
        for (int k = 0; k < a->nlive; k++) {
            Unit *o = a->live[k];
            if (o == u || !H(u, o) || o->state == 1 || o->mode == 7)
                continue;
            int d = dist4(o->x, o->y, dest_x, dest_y);
            if (d < nd) {
                out->face = dir_between(dest_x, dest_y, o->x, o->y);
                nd = d;
            }
        }
    }

    reach_free(&a->r);
    free(a);
    return 0;
}
