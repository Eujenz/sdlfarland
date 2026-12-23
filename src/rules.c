/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Battle rules core (FS1), implemented from docs/engine/battle.md (recovered from FS.EXE).
 * Pure logic, no drawing.  Section numbers in comments refer to battle.md.
 * Confidence markers: M = medium / ambiguous in the spec, the most literal reading was taken. */
#include <stdlib.h>
#include <string.h>

#include "rules.h"

#define STAT_CAP 999
#define EXP_CAP 9899
#define LEVEL_CAP 99
#define MOVE_BUDGET 30

/* ---- small helpers ------------------------------------------------------- */
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int iabs(int a) { return a < 0 ? -a : a; }
static int isgn(int a) { return (a > 0) - (a < 0); }

static const int DX[4] = {0, 1, -1, 0}; /* 0 +y, 1 +x, 2 -x, 3 -y */
static const int DY[4] = {1, 0, 0, -1};

/* Unit slot occupied by a real battle unit (not a script sprite). */
static int slot_live(const Unit *u) { return u->used && u->id != 0; }

/* ---- 1. RNG (0x43d0c8) ----------------------------------------------------- */
static int rs_x = 0x00a7, rs_y = 0x4df8, rs_z = 0x141e;

void rng_seed_default(void)
{
    rs_x = 0x00a7;
    rs_y = 0x4df8;
    rs_z = 0x141e;
}

void rng_set(int x, int y, int z)
{
    rs_x = x;
    rs_y = y;
    rs_z = z;
}

void rng_get(int *x, int *y, int *z)
{
    *x = rs_x;
    *y = rs_y;
    *z = rs_z;
}

int rng(int n)
{
    rs_x = 171 * (rs_x % 177) - 2 * (rs_x / 177);
    if (rs_x < 0)
        rs_x += 30269;
    rs_y = 172 * (rs_y % 176) - 35 * (rs_y / 176);
    if (rs_y < 0)
        rs_y += 30307;
    rs_z = 170 * (rs_z % 178) - 63 * (rs_z / 178);
    if (rs_z < 0)
        rs_z += 30323;
    if (n <= 0)
        return 0;
    return (rs_x + rs_y + rs_z) % n;
}

/* ---- units ---------------------------------------------------------------- */
static int item_ok(int it) { return it > 0 && it < item_count(); }
static int item_f(int it, int off) { return item_ok(it) ? item_w(it, off) : 0; }

/* Sum an ITEM word over the given equipment slots (bitmask: 1 weapon, 2 armour, 4 acc1, 8 acc2). */
static int equip_sum(const Unit *u, int off, int slots)
{
    int s = 0;
    for (int k = 0; k < 4; k++)
        if (slots & (1 << k))
            s += item_f(u->equip[k], off);
    return s;
}

/* FS2 0x43e8bd(unit, code): one of the four equipment slots holds an item whose ITEM word +0x34 is `code`. FS1 has no such test. */
int unit_item_effect(const Unit *u, int code)
{
    if (tables_game() != 2)
        return 0;
    for (int k = 0; k < 4; k++)
        if (item_f(u->equip[k], 0x34) == code)
            return 1;
    return 0;
}

/* FS2 battle (0x401195, 0x402a15, 0x404422 ...): an ordinary ground race (RACE+0x3e == 99) that is levitating (state 11) or carries an
 * effect-11 item has unlimited climb / drop, no zone of control and no dash attack. */
int unit_levitating(const Unit *u)
{
    if (tables_game() != 2 || race_w(u->race, 0x3e) != 99)
        return 0;
    return u->state == ST_LEVITATE || unit_item_effect(u, 11);
}

int unit_atk(const Unit *u) { return u->str + u->buff[0] + equip_sum(u, 0x1a, 1 | 4 | 8); }
int unit_dfn(const Unit *u) { return u->def + u->buff[1] + equip_sum(u, 0x1c, 2 | 4 | 8); }
int unit_wis(const Unit *u) { return u->wis + u->buff[2] + equip_sum(u, 0x1e, 15); }
int unit_mgr(const Unit *u) { return u->mgr + u->buff[3] + equip_sum(u, 0x20, 15); }
int unit_agr(const Unit *u) { return u->agr + u->buff[4] + equip_sum(u, 0x22, 15); }

int unit_disabled(const Unit *u)
{
    int s = u->state;
    /* FS1 D = {1,3,4,5,8}; FS1's exe never compares +0x10 with 9. FS2 adds state 9 (a scripted unit
     * not revealed yet, see SYS 15) wherever D is tested: 0x402bb1 (AI), 0x4031fe (defeat count),
     * 0x406e34 (dodge gate); the FS2 victory count skips it too (0x403273, battle_won). */
    return s == 1 || s == 3 || s == 4 || s == 5 || s == 8 || (s == ST_9 && tables_game() == 2);
}

/* 0x4373f6 */
int units_hostile(const Unit *a, const Unit *b)
{
    /* exe 0x4373f6 (FS2 0x43f113): the two `== 1` tests read +0x12 = the MODE word (mode 1), not the state: dead units are still hostile,
     * the callers filter them. Testing state 1 here made the whole enemy phase stop once party slot 0 died (V4, FS2 ev 5). */
    if (a == b || a->mode == 7 || b->mode == 7 || a->mode == 1 || b->mode == 1)
        return 0;
    return ((a->mode != 0) != (b->mode != 0)) ^ (a->state == 7);
}

/* 0x43738d */
int dir_between(int x1, int y1, int x2, int y2)
{
    int dx = x2 - x1, dy = y2 - y1;
    if (iabs(dx) > iabs(dy))
        return dx < 0 ? 2 : 1;
    return dy >= 0 ? 0 : 3;
}

/* 3.2 LevelUp 0x4376de */
void unit_level_up(Unit *u, int randflag)
{
    int r = u->race;
    int16_t *stat[7] = {&u->maxhp, &u->maxmp, &u->str, &u->def, &u->wis, &u->mgr, &u->agr};
    for (int k = 0; k < 7; k++) {
        int noise = randflag ? rng(3) - 1 : 0;
        int v = *stat[k] + race_w(r, 0x18 + 4 * k) + noise;
        *stat[k] = (int16_t)imin(STAT_CAP, v);
    }
    u->hp = u->maxhp;
    u->mp = u->maxmp;
    if (u->mode == 0 && u->race != 12 && u->id >= 1) {
        int n = 0;
        memset(u->magic, 0, sizeof(u->magic));
        for (int i = 1; i < magic_count() && n < 10; i++) {
            int mask = magic_w(i, 0x34) & 0xffff;
            int ll = magic_w(i, 0x14);
            if ((mask & (1 << (u->id - 1))) && ll > 0 && ll <= u->level)
                u->magic[n++] = (int16_t)i;
        }
    }
}

/* AddUnit (0x437f3d) copies RACE+0x4e..0x55 (8 bytes = 4 words) to unit +0x38: for
 * ids >= 10 these are the race's spell list (e.g. generals 13 + 53, dragons 71..74
 * breath, fairies 13), NOT a name. unit +0x40..+0x4b stay 0. */
void unit_enemy_spells(Unit *u)
{
    if (u->id < 10 || u->mode == 7 || u->race < 0 || u->race >= race_count())
        return;
    memset(u->magic, 0, sizeof(u->magic));
    for (int k = 0; k < 4; k++)
        u->magic[k] = (int16_t)race_w(u->race, 0x4e + 2 * k);
    memset(u->name, 0, sizeof(u->name));
}

/* 3.1 step 4 (AddUnit stat part) */
void unit_init_stats(Unit *u)
{
    if (u->mode == 7 || u->race < 0 || u->race >= race_count())
        return;
    int r = u->race;
    u->maxhp = (int16_t)race_w(r, 0x16);
    u->hp = u->maxhp;
    u->maxmp = (int16_t)race_w(r, 0x1a);
    u->mp = u->maxmp;
    u->str = (int16_t)race_w(r, 0x1e);
    u->def = (int16_t)race_w(r, 0x22);
    u->wis = (int16_t)race_w(r, 0x26);
    u->mgr = (int16_t)race_w(r, 0x2a);
    u->agr = (int16_t)race_w(r, 0x2e);
    for (int k = 1; k < u->level; k++)
        unit_level_up(u, u->mode != 0);
    if (u->state == 1)
        u->hp = 0;
    else if (u->state != 0)
        u->persist = 100;
    u->exp = (int16_t)imin(EXP_CAP, imax(0, (u->level - 1) * 100));
    unit_enemy_spells(u);
}

/* ---- 5. Movement ------------------------------------------------------------- */
static int in_world(const Map *m, int x, int y)
{
    int wx, wy;
    map_tile_world(m, x, y, &wx, &wy);
    return wx >= 0 && wy >= 0 && wx < m->world_w && wy < m->world_h;
}

static const Unit *unit_at(const Stage *st, int x, int y, const Unit *ignore)
{
    int n = imin(st->nunits, BATTLE_SLOTS);
    for (int k = 0; k < n; k++) {
        const Unit *o = &st->units[k];
        if (!slot_live(o) || o == ignore || o->mode == 7)
            continue;
        if (o->x == x && o->y == y)
            return o;
    }
    return NULL;
}

static int cell_h(const Map *m, int x, int y)
{
    const MapCell *c = map_cell(m, x, y);
    return c ? c->height : 0;
}

void reach_free(Reach *r)
{
    free(r->remain);
    free(r->occ);
    r->remain = NULL;
    r->occ = NULL;
    r->n = 0;
}

/* Cost of stepping into (x,y) for race r (0x4372e2): terrain forced to 0 on attr1 or when a non-chest unit stands there. */
static int step_cost(const Map *m, const Stage *st, const Unit *u, const MapCell *c, int x, int y)
{
    int t = c->terrain & 7;
    if (c->attr1 != 0 || unit_at(st, x, y, u))
        t = 0;
    int cost = race_w(u->race, 0x3e + 2 * t);
    /* FS2 0x43efa9: an effect-11 item makes terrain 0 (water, occupied tiles) cost what terrain 1 costs; an effect-10 item takes 1 off every step */
    if (t == 0 && unit_item_effect(u, 11))
        cost = race_w(u->race, 0x40);
    if (unit_item_effect(u, 10))
        cost -= 1;
    return cost;
}

static int zoc_cell(const Map *m, const Stage *st, const Unit *u, int x, int y)
{
    int n = imin(st->nunits, BATTLE_SLOTS);
    int h = cell_h(m, x, y);
    for (int k = 0; k < n; k++) {
        const Unit *o = &st->units[k];
        if (!slot_live(o) || o == u || unit_disabled(o) || !units_hostile(u, o))
            continue;
        if (iabs(o->x - x) + iabs(o->y - y) != 1)
            continue;
        if (iabs(cell_h(m, o->x, o->y) - h) < 8)
            return 1;
    }
    return 0;
}

void reach_build(Reach *r, const Map *m, const Stage *st, const Unit *u)
{
    int n = m->n;
    r->n = n;
    r->remain = malloc((size_t)n * n);
    r->occ = calloc((size_t)n * n, 1);
    memset(r->remain, -1, (size_t)n * n);
    int cnt = imin(st->nunits, BATTLE_SLOTS);
    for (int k = 0; k < cnt; k++) {
        const Unit *o = &st->units[k];
        if (slot_live(o) && o->mode != 7 && o != u && o->x >= 0 && o->y >= 0 && o->x < n && o->y < n)
            r->occ[o->y * n + o->x] = 1;
    }
    if (u->x < 0 || u->y < 0 || u->x >= n || u->y >= n)
        return;
    r->remain[u->y * n + u->x] = MOVE_BUDGET;
    if (u->mode == 3 || u->race < 0 || u->race >= race_count()) /* 5: mode 3 units never run the flood */
        return;

    int climb = race_w(u->race, 0x3a), drop = race_w(u->race, 0x3c);
    int ground = race_w(u->race, 0x3e) == 99; /* ZOC applies to ordinary ground units only */
    if (unit_levitating(u)) /* FS2 0x401195 / 0x402a15: no height limits, no zone of control */
        climb = drop = 99, ground = 0;
    int *queue = malloc(sizeof(int) * (size_t)n * n * 8);
    int qh = 0, qt = 0;
    queue[qt++] = u->y * n + u->x;
    /* Label-correcting search for max remaining budget; result equals the depth-first relaxation of the exe. */
    while (qh < qt) {
        int cur = queue[qh++];
        int cx = cur % n, cy = cur / n, rem = r->remain[cur];
        if (rem <= 1)
            continue;
        int ch = cell_h(m, cx, cy);
        for (int d = 0; d < 4; d++) {
            int nx = cx + DX[d], ny = cy + DY[d];
            const MapCell *c = map_cell(m, nx, ny);
            if (!c || c->attr0 != 0 || !in_world(m, nx, ny))
                continue;
            int dh = c->height - ch;
            if (dh > climb || -dh > drop)
                continue;
            int cost = step_cost(m, st, u, c, nx, ny);
            int nv = rem - cost;
            if (nv < 1)
                continue;
            if (ground && !(nx == u->x && ny == u->y) && zoc_cell(m, st, u, nx, ny))
                nv = 1; /* reachable dead end */
            int idx = ny * n + nx;
            if (nv > r->remain[idx]) {
                r->remain[idx] = (int8_t)nv;
                if (qt >= n * n * 8) /* cannot happen in practice; keep memory safe */
                    qt = n * n * 8 - 1;
                queue[qt++] = idx;
            }
        }
    }
    free(queue);
}

int reach_ok(const Reach *r, int x, int y)
{
    if (!r->remain || x < 0 || y < 0 || x >= r->n || y >= r->n)
        return 0;
    int i = y * r->n + x;
    return r->remain[i] >= 1 && !r->occ[i];
}

int reach_path(const Reach *r, const Map *m, const Unit *u, int x, int y, char *dirs, int cap)
{
    int n = r->n;
    if (!r->remain || x < 0 || y < 0 || x >= n || y >= n || r->remain[y * n + x] < 1)
        return -1;
    int climb = race_w(u->race, 0x3a), drop = race_w(u->race, 0x3c);
    if (unit_levitating(u))
        climb = drop = 99;
    char rev[512];
    int len = 0, last = -1;
    int cx = x, cy = y;
    while (!(cx == u->x && cy == u->y)) {
        int cur = r->remain[cy * n + cx];
        int best = -1, bestv = cur; /* neighbour must have strictly more budget left */
        int ch = cell_h(m, cx, cy);
        for (int d = 0; d < 4; d++) {
            int nx = cx + DX[d], ny = cy + DY[d];
            if (nx < 0 || ny < 0 || nx >= n || ny >= n)
                continue;
            int v = r->remain[ny * n + nx];
            if (v < 0)
                continue;
            /* forward step nb -> cur: climb if cur is higher, drop if lower */
            int dh = ch - cell_h(m, nx, ny);
            if (dh > climb || -dh > drop)
                continue;
            if (v > bestv || (v == bestv && best >= 0 && d == last)) {
                best = d;
                bestv = v;
            }
        }
        if (best < 0 || len >= (int)sizeof(rev))
            return -1;
        rev[len++] = (char)best; /* backward direction; forward direction is the opposite */
        last = best;
        cx += DX[best];
        cy += DY[best];
    }
    if (len > cap)
        return -1;
    for (int k = 0; k < len; k++) {
        int back = rev[len - 1 - k];
        dirs[k] = (char)(3 - back); /* opposite: 0<->3, 1<->2 */
    }
    return len;
}

/* ---- 6.1 weapon targets -------------------------------------------------------- */
static int unit_hit_ok(const Map *m, const Unit *att, const Unit *t, int ignore_height)
{
    if (!slot_live(t) || t->state == 1 || t->mode == 7)
        return 0;
    if (!ignore_height && iabs(cell_h(m, att->x, att->y) - cell_h(m, t->x, t->y)) > 4)
        return 0;
    return 1;
}

static int weapon_range(const Unit *u, int *mn, int *mx, int *cls)
{
    int it = u->equip[0];
    *mn = item_f(it, 0x2a);
    *mx = item_f(it, 0x2c);
    *cls = item_f(it, 0x32);
    return *cls <= 3;
}

int weapon_targets_from(const Map *m, Stage *st, const Unit *u, int x, int y, Unit **out, int cap)
{
    int mn, mx, cls, n = 0;
    if (!weapon_range(u, &mn, &mx, &cls))
        return 0;
    int cnt = imin(st->nunits, BATTLE_SLOTS);
    int h0 = cell_h(m, x, y);
    for (int k = 0; k < cnt && n < cap; k++) {
        Unit *t = &st->units[k];
        /* 0x40bf95 (the exe's "attackable with the weapon" test, also what BuildRange marks red): hostile, and the target's
         * state (+0x10) is not 1 (dead) and its mode (+0x12) is not 7 (object). Without the state test the enemy AI went on
         * attacking the corpse of a fallen party unit turn after turn and the corpse showed a red mark (item 4). */
        if (!slot_live(t) || !units_hostile(u, t) || t->state == 1 || t->mode == 7)
            continue;
        int dx = t->x - x, dy = t->y - y, d = iabs(dx) + iabs(dy);
        if (d < mn || d > mx)
            continue;
        if (iabs(h0 - cell_h(m, t->x, t->y)) > 4 && cls != 3)
            continue;
        if (cls == 1 && dx != 0 && dy != 0)
            continue;
        out[n++] = t;
    }
    return n;
}

/* arc table 0x44d030: per facing the three directions {front-left?, front, front-right?} */
static const int ARC[4][3] = {{2, 0, 1}, {3, 1, 0}, {0, 2, 3}, {1, 3, 2}};

static int add_unit_at(const Map *m, Stage *st, const Unit *att, int x, int y, Unit **out, int n, int cap, int ignore_h)
{
    int cnt = imin(st->nunits, BATTLE_SLOTS);
    for (int k = 0; k < cnt && n < cap; k++) {
        Unit *t = &st->units[k];
        if (!slot_live(t) || t->x != x || t->y != y || !unit_hit_ok(m, att, t, ignore_h))
            continue;
        out[n++] = t;
    }
    return n;
}

int weapon_hit_list(const Map *m, Stage *st, const Unit *u, int tx, int ty, Unit **out, int cap)
{
    int mn, mx, cls, n = 0;
    if (!weapon_range(u, &mn, &mx, &cls))
        return 0;
    int f = dir_between(u->x, u->y, tx, ty); /* the unit turns to face the target tile first */
    switch (cls) {
    case 0:
        n = add_unit_at(m, st, u, tx, ty, out, n, cap, 0);
        break;
    case 3:
        n = add_unit_at(m, st, u, tx, ty, out, n, cap, 1);
        break;
    case 1:
        for (int r = mn; r <= mx; r++)
            n = add_unit_at(m, st, u, u->x + DX[f] * r, u->y + DY[f] * r, out, n, cap, 0);
        break;
    case 2:
        for (int k = 0; k < 3; k++) {
            int d = ARC[f][k];
            n = add_unit_at(m, st, u, u->x + DX[d], u->y + DY[d], out, n, cap, 0);
        }
        break;
    }
    return n;
}

/* ---- 7.6 spells: castable tiles / areas ------------------------------------------ */
static int spell_tier(const Unit *u, int magic)
{
    int d = u->level - magic_w(magic, 0x14);
    return d < 10 ? 0 : d < 20 ? 1 : 2;
}

/* 0x4371ff: may a spell line step onto this tile? The cell exists, attr0 == 0, and its centre is at least 16 / 8 px inside the world rect. */
const MapCell *spell_line_cell(const Map *m, int x, int y)
{
    const MapCell *c = map_cell(m, x, y);
    int wx, wy;
    if (!c || c->attr0)
        return NULL;
    map_tile_world(m, x, y, &wx, &wy);
    return wx >= 16 && wy >= 8 && wx < m->world_w - 16 && wy < m->world_h - 8 ? c : NULL;
}

/* Direction of a spell aimed at (tx,ty): 0x401440 turns the caster there first (0x43738d); aimed at its own tile it keeps its facing. */
static int aim_dir(const Unit *u, int tx, int ty)
{
    int f = tx == u->x && ty == u->y ? u->facing : dir_between(u->x, u->y, tx, ty);
    return f & 3; /* M: facing 4 "none" treated as +y */
}

/* Units an entry of the target list may hold, apart from the shape (FS1 0x401ad6..0x401b2d and 0x401e27..0x401f9e). */
static int spell_takes(const Unit *u, const Unit *t, int magic)
{
    if (!slot_live(t) || t->mode == 7)
        return 0;
    int shape = magic_w(magic, 0x32), side = magic_w(magic, 0x30);
    int wantdead = shape != 2 && (magic == 41 || magic == 64);
    if (wantdead ? t->state != 1 : t->state == 1)
        return 0;
    /* FS1 0x401f7b: spell 35 (QUAKE) takes ground units only; FS2 0x401f55.. has no such test (its 35 is the levitation spell, which
     * misses the others in the resolution) */
    if (magic == 35 && shape != 2 && tables_game() != 2 && race_w(t->race, 0x3e) != 99)
        return 0;
    /* FS2 0x401f1e..0x401f51 (V15): side 2 takes everyone; side 0 needs hostile(caster, unit), any other side needs NOT hostile (the
     * caster itself and mode-1 units count as not hostile, 0x43f113) */
    return side == 2 || units_hostile(u, t) == (side == 0);
}

/* The tiles of a forward line (shape 2) in direction f, nearest first; hit[k] = the unit taken on tile k or NULL.
 * FS1 0x401902..0x401bd2 (FS2 0x401a58..): r = 1.., each step 0x4371ff ends the line at a missing or outermost cell or one with
 * attr0 != 0 (that tile is not part of it); 60 also stops on attr1 != 0 or any height change to the previous tile, 62 on a tile higher than the caster's, 77 on
 * attr1 != 0 or a rise to the previous tile. A tile counts once r >= min. 62 ends at its first target; a target more than 4 lower than the
 * caster is skipped and the line goes on (0x401b54: the height difference was overwritten with the one to the caster at 0x401a21). */
#define LINE_CAP 32
static int spell_line(const Map *m, const Stage *st, const Unit *u, int magic, int f, int *xs, int *ys, const Unit **hit, int *entries)
{
    int mn = magic_w(magic, 0x1e), mx = magic_w(magic, 0x20), n = 0, any = 0;
    int ph = cell_h(m, u->x, u->y), ch0 = ph;
    int cnt = imin(st->nunits, BATTLE_SLOTS);
    for (int r = 1; r <= mx && n < LINE_CAP; r++) {
        int x = u->x + DX[f] * r, y = u->y + DY[f] * r;
        const MapCell *c = spell_line_cell(m, x, y);
        if (!c)
            break;
        int dh = c->height - ph;
        if ((magic == 60 && (c->attr1 || dh != 0)) || (magic == 62 && c->height > ch0) || (magic == 77 && (c->attr1 || dh > 0)))
            break;
        ph = c->height;
        if (r < mn)
            continue;
        const Unit *t = NULL;
        for (int k = 0; k < cnt && !t; k++)
            /* the tile search of FS2 (0x43f208) passes over units of state 9, except generic enemies */
            if (slot_live(&st->units[k]) && st->units[k].x == x && st->units[k].y == y &&
                !(tables_game() == 2 && st->units[k].state == ST_9 && st->units[k].id != generic_id()))
                t = &st->units[k];
        if (t && !spell_takes(u, t, magic))
            t = NULL;
        int low = t && magic == 62 && c->height - ch0 < -4;
        xs[n] = x;
        ys[n] = y;
        hit[n++] = low ? NULL : t;
        any |= t && !low;
        if (magic == 62 && any)
            break;
    }
    *entries = magic == 62 && !any ? 0 : n; /* 0x401b84: without a target the list of 62 is emptied, the marks stay */
    return n;
}

/* Is tile (x,y) inside the spell's shape for caster u aimed at (tx,ty)? All shapes but the forward line (2). */
static int in_shape(const Unit *u, int magic, int tx, int ty, int x, int y)
{
    int mn = magic_w(magic, 0x1e), mx = magic_w(magic, 0x20);
    int dx = x - u->x, dy = y - u->y, d = iabs(dx) + iabs(dy);
    switch (magic_w(magic, 0x32)) {
    case 0:
        return x == tx && y == ty;
    case 1:
        return iabs(x - tx) + iabs(y - ty) <= spell_tier(u, magic);
    case 3:
        return d >= mn && d <= mx;
    case 4:
        return 1;
    case 5: {
        int f = aim_dir(u, tx, ty);
        int along = (f == 0 || f == 3) ? (dx == 0) : (dy == 0);
        return along && d >= mn && d <= mx;
    }
    }
    return 0;
}

/* The tiles marked for the choice of the target (FS1 0x402350..0x40266d, FS2 0x402416..; a click needs 0x40131d: attr0 and attr1 clear).
 * Shapes 0 / 1: min..max around the caster, at most 10 tiles per axis. Shapes 2 / 5: lines in all FOUR directions, r = min .. max - 1 (the
 * loop ends at `r >= max`: the last tile of the effect is not marked). Shapes 3 / 4 have no choice: they are aimed at the caster's own
 * tile at once (0x4183a0). */
int spell_castable(const Map *m, const Unit *u, int magic, int tx, int ty)
{
    const MapCell *c = map_cell(m, tx, ty);
    if (magic <= 0 || magic >= magic_count() || !c)
        return 0;
    int mn = magic_w(magic, 0x1e), mx = magic_w(magic, 0x20);
    int shape = magic_w(magic, 0x32);
    int dx = tx - u->x, dy = ty - u->y, d = iabs(dx) + iabs(dy);
    if (shape == 3 || shape == 4)
        return d == 0;
    if (c->attr0 || c->attr1 || iabs(dx) > 10 || iabs(dy) > 10)
        return 0;
    if (shape == 0 || shape == 1)
        return d >= mn && d <= mx;
    if ((shape != 2 && shape != 5) || (dx != 0 && dy != 0) || d < 1 || d < mn || d >= mx)
        return 0;
    int f = dir_between(u->x, u->y, tx, ty), ph = cell_h(m, u->x, u->y);
    for (int r = 1; r <= d; r++) {
        const MapCell *p = spell_line_cell(m, u->x + DX[f] * r, u->y + DY[f] * r);
        if (!p)
            return 0;
        if (r >= mn && ((magic == 60 && (p->attr1 || p->height != ph)) || (magic == 62 && (p->attr1 || p->height > ph))))
            return 0;
        ph = p->height;
    }
    return 1;
}

/* The tiles marked while the cast is confirmed: 0x401440 clears the marks and sets those of the effect, always the red ENEMY mark. */
int spell_area(const Map *m, const Stage *st, const Unit *u, int magic, int tx, int ty, int x, int y)
{
    const MapCell *c = map_cell(m, x, y);
    int shape = magic_w(magic, 0x32);
    if (magic <= 0 || magic >= magic_count() || !c || c->attr0 || c->attr1 || shape == 4)
        return 0;
    if (shape == 2) {
        int xs[LINE_CAP], ys[LINE_CAP], cnt;
        const Unit *hit[LINE_CAP];
        int n = spell_line(m, st, u, magic, aim_dir(u, tx, ty), xs, ys, hit, &cnt);
        for (int k = 0; k < n; k++)
            if (xs[k] == x && ys[k] == y)
                return 1;
        return 0;
    }
    if (iabs(x - (shape != 1 && shape != 0 ? u->x : tx)) > 10 || iabs(y - (shape != 1 && shape != 0 ? u->y : ty)) > 10)
        return 0; /* the mark grid is 21 x 21 */
    if (shape == 3) /* 0x401d81: the whole diamond, the minimum distance is not cut out */
        return iabs(x - u->x) + iabs(y - u->y) <= magic_w(magic, 0x20);
    return in_shape(u, magic, tx, ty, x, y);
}

/* Can the cast be confirmed (count 0x450990 != 0)? A line keeps an entry for every tile, with or without a unit on it. */
int spell_has_entry(const Map *m, Stage *st, const Unit *u, int magic, int tx, int ty)
{
    if (magic > 0 && magic < magic_count() && magic_w(magic, 0x32) == 2) {
        int xs[LINE_CAP], ys[LINE_CAP], cnt;
        const Unit *hit[LINE_CAP];
        return spell_line(m, st, u, magic, aim_dir(u, tx, ty), xs, ys, hit, &cnt) > 0 && cnt > 0;
    }
    Unit *t[MAX_TARGETS];
    return spell_hit_list(m, st, u, magic, tx, ty, t, MAX_TARGETS) > 0;
}

int spell_hit_list(const Map *m, Stage *st, const Unit *u, int magic, int tx, int ty, Unit **out, int cap)
{
    if (magic <= 0 || magic >= magic_count())
        return 0;
    int n = 0;
    if (magic_w(magic, 0x32) == 2) { /* entries in line order, nearest first */
        int xs[LINE_CAP], ys[LINE_CAP], cnt;
        const Unit *hit[LINE_CAP];
        int nl = spell_line(m, st, u, magic, aim_dir(u, tx, ty), xs, ys, hit, &cnt);
        for (int k = 0; k < nl && n < cap; k++)
            if (hit[k])
                out[n++] = (Unit *)hit[k];
        return n;
    }
    int cnt = imin(st->nunits, BATTLE_SLOTS);
    for (int k = 0; k < cnt && n < cap; k++) {
        Unit *t = &st->units[k];
        if (spell_takes(u, t, magic) && in_shape(u, magic, tx, ty, t->x, t->y))
            out[n++] = t;
    }
    if ((magic == 55 || magic == 81) && n < cap) {
        int have = 0;
        for (int k = 0; k < n; k++)
            have |= out[k] == u;
        if (!have)
            out[n++] = (Unit *)u;
    }
    return n;
}

/* ---- 6.5 success rolls -------------------------------------------------------------- */
int hit_chance(const Unit *att, const Unit *def, int base, int magic)
{
    int p = imax(base, 1);
    if (unit_disabled(def))
        p *= 3;
    else if (att->facing == def->facing)
        p *= 2;
    else if (att->facing != (def->facing ^ 3))
        p += p / 2;
    int A, D;
    if (magic) {
        A = unit_wis(att) + unit_agr(att);
        D = unit_mgr(def) + unit_agr(def);
    } else {
        A = unit_agr(att);
        D = unit_agr(def);
    }
    if (D == 0)
        D = 1; /* M: guard against division by zero (the exe would fault) */
    return imax(1, p * A / D);
}

static int hit_roll(const Unit *att, const Unit *def, int base, int magic)
{
    return rng(100) < hit_chance(att, def, base, magic);
}

/* ---- 7.5 element step ----------------------------------------------------------------- */
static int elem_total(const Unit *u, int k)
{
    return race_w(u->race, 0x32 + 2 * k) + u->elem_bonus[k] + equip_sum(u, 0x24 + 2 * k, 15);
}

int unit_elem(const Unit *u, int k) { return elem_total(u, k); }

/* magic: the sign test uses the attacker's race element and the weapon's (action 0, 0x4065bb) or the SPELL's own one (0x406d58) */
static int element_step(const Unit *att, const Unit *def, int base, int magic)
{
    int k_last = -1, best = -1;
    for (int k = 0; k < 3; k++) {
        int A = elem_total(att, k), D = elem_total(def, k);
        if (A == 0 || D == 0)
            continue;
        int sr = isgn(race_w(att->race, 0x32 + 2 * k));
        int sw = isgn(magic > 0 ? magic_w(magic, 0x18 + 2 * k) : item_f(att->equip[0], 0x24 + 2 * k));
        /* FS1 never updates its running maximum ([ebp-0x30], 0x406677 / 0x406e07): the LAST active element wins. FS2 does (0x406d7b /
         * 0x407576): the one with the largest |A - D|, the first of equals. */
        if ((isgn(A) == sr || isgn(A) == sw) && iabs(A - D) > best) {
            k_last = k;
            if (tables_game() == 2)
                best = iabs(A - D);
        }
    }
    if (k_last < 0)
        return base;
    int A = elem_total(att, k_last), D = elem_total(def, k_last);
    if ((A >= 0) == (D >= 0)) {
        int mm = (iabs(D) - iabs(A) + 100) / 4;
        return imax(1, base * (100 - mm) / 100);
    }
    int mm = iabs(D - A) / 2;
    return imax(1, base * (100 + mm) / 100);
}

/* ---- 7. resolution ----------------------------------------------------------------------- */
static void apply_damage(Unit *t, Result *r, int dmg)
{
    r->value = imin(dmg, t->hp);
    t->hp = (int16_t)(t->hp - r->value);
    if (t->hp <= 0) {
        t->hp = 0;
        t->state = 1;
    }
}

static int physical_base(const Unit *att, const Unit *t)
{
    return imax(1, unit_atk(att) - unit_dfn(t));
}

static void resolve_weapon(Unit *att, Unit *t, Result *r, int dash)
{
    int base = physical_base(att, t);
    if (t->state == 3)
        t->state = 0;
    if (att->charged == 0) {
        if (hit_roll(att, t, 3, 0))
            r->crit = 1;
        if (!unit_disabled(t) && hit_roll(t, att, 3, 0)) {
            r->crit = 0;
            r->hit = 0;
            r->value = RES_MISS;
            t->facing = (int16_t)dir_between(t->x, t->y, att->x, att->y);
            return;
        }
    }
    (void)dash; /* dash crit was pre-set by the caller */
    if (t->mode == 0 || t->id == generic_id()) {
        int code = item_f(att->equip[0], 0x34);
        if (code != 0 && hit_roll(att, t, 20, 0))
            r->status = code;
    }
    base = element_step(att, t, base, 0);
    int Lc = 100;
    if (att->charged != 0)
        Lc += 200;
    if (r->crit)
        Lc += 80;
    /* 0x4044ed: the direction from the attacker to THIS target (0x43738d), not the attacker's facing; they differ for the side
     * tiles of an arc weapon (class 2), which hit a unit beside the attacker from the side */
    int adir = dir_between(att->x, att->y, t->x, t->y);
    if (adir == t->facing)
        Lc += 25;
    else if (adir != (t->facing ^ 3))
        Lc += 15;
    /* height of attacker tile - height of target tile; the tile heights are filled in by resolve_action */
    Lc += 2 * r->hdiff;
    apply_damage(t, r, imax(1, base * Lc / 100));
}

static int status_of_spell(int id, int *basep, int *elem)
{
    switch (id) {
    case 19: if (tables_game() != 2) break; *basep = 30; *elem = 0; return 5; /* FS2 0x405fc6 (ids 11 12 19 72) */
    case 26: if (tables_game() != 2) break; *basep = 30; *elem = 1; return 8; /* FS2 0x4065b5 (ids 26 74 79) */
    case 5: case 51: *basep = 30; *elem = 0; return 8;
    case 74: case 79: case 82: case 86: case 89: *basep = 30; *elem = 1; return 8;
    case 23: *basep = 40; *elem = 1; return 6;
    case 24: *basep = 30; *elem = 1; return 3;
    case 53: *basep = 30; *elem = 2; return 3;
    case 78: if (tables_game() == 2) break; *basep = 30; *elem = 0; return 5; /* FS2 0x406962: the missile only does damage */
    case 11: case 12: case 72: case 84: *basep = 30; *elem = 0; return 5;
    case 34: case 73: case 85: *basep = 40; *elem = 1; return 2;
    case 50: case 75: case 87: *basep = 20; *elem = 2; return 4;
    case 52: case 88: *basep = 50; *elem = 2; return 7;
    }
    return 0;
}

/* May the success roll of a status spell be made on this target? A party unit or a generic enemy that is not disabled; some groups also
 * take a unit that is already asleep (3) or paralysed (8): FS1 0x404a58 / 0x405a4a / 0x405f85 / 0x40614c, FS2 0x404f4f / 0x406038 /
 * 0x406627 / 0x4067f3. Petrification never works on one enemy race (FS1 45 at 0x4060ec, FS2 50 at 0x406785). */
static int status_allowed(const Unit *t, int code)
{
    if (t->mode != 0 && t->id != generic_id())
        return 0;
    if (code == 4 && t->mode != 0 && t->race == (tables_game() == 2 ? 50 : 45))
        return 0;
    if (!unit_disabled(t))
        return 1;
    if (t->state == 3)
        return code == 8 || code == 5 || code == 4;
    return t->state == 8 && (code == 5 || code == 4);
}

static void set_status(Unit *t, Result *r, int code)
{
    t->state = (int16_t)code;
    t->persist = 100;
    r->value = RES_STATUS;
}

static void resolve_magic_one(Unit *att, Unit *t, Result *r, int id, int *drained)
{
    int cost = magic_w(id, 0x16);
    int v = 0;
    for (int k = 0; k < 3; k++)
        if ((v = magic_w(id, 0x18 + 2 * k)) != 0)
            break;
    v = iabs(v);
    int skill = cost <= 0;
    int wis = unit_wis(att);
    int sbase, selem;
    int scode = status_of_spell(id, &sbase, &selem);
    int bi = -1, msg = 0;

    switch (id) {
    case 2: /* thaw only */
        if (t->state == 5) {
            t->state = 0;
            r->value = RES_WELL;
        } else
            r->value = RES_MISS;
        return;
    case 35: /* FS2 only (FS1's 35 is the QUAKE damage spell, which falls through to the damage tail) */
        if (tables_game() != 2)
            break;
        /* FS2 0x405836..0x4058c3 (V13, original: state 0 -> 11, HP unchanged): a target in any state but 0 -> miss; in battle the race
         * word +0x3e must be 99 and 0x43e8bd(unit, 0xb) (the sprite switch) must succeed; then +0x68 := caster level * 5 + 20,
         * state := 11, message 0x15f9a. No damage. */
        if (t->state != 0 || race_w(t->race, 0x3e) != 99 || unit_item_effect(t, 11)) {
            r->value = RES_MISS;
            return;
        }
        t->persist = att->level * 5 + 20;
        t->state = ST_LEVITATE;
        r->value = RES_LEVITATE;
        return;
    case 3: bi = 0; msg = RES_STR_UP; break;
    case 33: bi = 1; msg = RES_DEF_UP; break;
    case 44: bi = 3; msg = RES_MGR_UP; break;
    case 21: bi = 4; msg = RES_AGR_UP; break;
    case 10:
        if (t->state == 2) {
            t->state = 0;
            r->value = RES_WELL;
        } else
            r->value = RES_MISS;
        return;
    case 13: case 45:
        if (t->state != 0 && t->state != 1) {
            t->state = 0;
            r->value = RES_WELL;
        } else
            r->value = RES_MISS;
        return;
    case 22: case 32: case 40:
        if (t->state == 1) {
            r->value = RES_MISS;
            return;
        }
        {
            int heal = imax(0, imin(wis, t->maxhp - t->hp));
            t->hp = (int16_t)(t->hp + heal);
            r->value = -heal;
        }
        return;
    case 41: case 64:
        if (t->state == 1) {
            t->hp = (int16_t)imin(wis / 2, t->maxhp);
            if (t->hp < 1)
                t->hp = 1; /* M: guard so a revived unit is never at 0 HP */
            t->state = 0;
            r->value = -t->hp;
        } else
            r->value = RES_MISS;
        return;
    case 47: {
        int heal = t->maxhp - t->hp;
        t->hp = t->maxhp;
        t->state = 0;
        r->value = -heal;
        return;
    }
    case 25:
        t->moved = t->acted = 0;
        r->value = RES_STATUS;
        return;
    case 31: /* 號令 */
        /* 0x405166 / 0x405569..: no test of the id, a named enemy turns as well */
        if (!unit_disabled(t)) {
            int p = 60 - (elem_total(att, 1) - elem_total(t, 1));
            if (hit_roll(att, t, p, 1)) {
                t->facing = att->facing;
                r->value = RES_STATUS;
                return;
            }
        }
        r->value = RES_MISS;
        return;
    case 28: /* M: no roll, but the usual status gating (named enemies immune, disabled/dead skipped) */
        if ((t->mode == 0 || t->id == generic_id()) && !unit_disabled(t))
            set_status(t, r, 6);
        else
            r->value = RES_MISS;
        return;
    case 82:
        if (tables_game() != 2)
            break;
        /* FS2 0x406953 (V15, original: spell 82 on 9 units at distance 1..15, party and dummies: nothing changes, caster EXP +17 = 7 + 3 + 1 * 7):
         * the case only stores the message 0x15f90 - no damage, no state (the summoning of the animation is a presentation effect) */
        r->value = RES_STATUS;
        return;
    case 14: case 54:
        if (tables_game() != 2)
            break;
        /* fall through */
    case 63:
        /* FS2 0x40659c (ids 14, 54, 63 share it; V15: the three charge skills of the original, MP 99 -> 59 and charged 0 -> 1 on the caster):
         * target.+0x64 := 1, message 0x15f90.  The caster is the only unit at distance 0..0 */
        if (tables_game() == 2)
            t->charged = 1;
        else
            att->charged = 1;
        r->value = RES_STATUS;
        return;
    default:
        break;
    }
    if (bi >= 0) {
        int stat = bi == 0 ? t->str : bi == 1 ? t->def : bi == 3 ? t->mgr : t->agr; /* M: base stat, not total */
        /* FS2 0x404e63 (spell 3, STR): cap = stat / 4 (`sar eax, 2`); the DEF / MGR / AGR cases 0x4057c4 / 0x405b79 / 0x405116 and every FS1 case
         * cap at stat / 2 (V15: read from both exes) */
        int cap = (bi == 0 && tables_game() == 2) ? stat / 4 : stat / 2;
        int nb = imin(t->buff[bi] + stat / 10 + 1, cap);
        t->buff[bi] = (int16_t)nb;
        r->value = msg;
        return;
    }
    if (scode != 0) {
        /* FS1 0x4044xx..0x406282: every status case computes its MagicHit (0x40780b) and then jumps to the common tail
         * 0x4062a1 - hit or miss - which deals the damage wis + |v| - mgr (docs/engine/battle.md 7.4). The hit chance is
         * base + (E_att - E_def) for paralysis 5/51 / 74.. and silence / sleep 24, but base - (E_att - E_def) for
         * freeze, poison, sleep 53, petrify and charm (0x405b80, 0x405d32, 0x405ee4, 0x406282, 0x4057e5). */
        int pure = id == 23 || id == 24; /* FS1 0x404e2c / 0x404ff0, FS2 0x405188 / 0x405367: hit -> status, miss -> "miss", NO damage */
        int ladder = id == 53 && tables_game() == 2; /* FS2 0x406367: hit (30 - d), then one d100 picks the state (0x40652e..0x40658e) */
        if (status_allowed(t, scode)) {
            int d = elem_total(att, selem) - elem_total(t, selem);
            int neg = scode == 5 || scode == 2 || scode == 4 || scode == 7 || id == 53;
            int p = neg ? sbase - d : sbase + d;
            if (hit_roll(att, t, p, 1)) {
                if (ladder) {
                    int q = rng(100), c = 0;
                    if (q < 50) c = 3;
                    if (q < 40) c = 6;
                    if (q < 30) c = 2;
                    if (q < 20) c = 8;
                    if (q < 10) c = 7;
                    if (q < 5) c = 5;
                    if (q < 1) c = 4;
                    t->persist = 100;
                    if (c) {
                        t->state = (int16_t)c;
                        r->value = RES_STATUS;
                    }
                } else
                    set_status(t, r, scode);
                if (id == 24 && tables_game() == 1)
                    r->value = 0; /* FS1 0x404ffc: the hit sets the state but leaves the result value at 0 (FS2 0x40552e writes 0x15f90), so the
                                   * original pops a heal "0" (POP_0) on the sleeper (display list, t1 step s24-e) */
                if (pure)
                    return;
            } else if (pure) {
                r->value = RES_MISS;
                return;
            }
        } else if (pure) {
            r->value = RES_MISS;
            return;
        }
    }
    if (id == 1 || id == 9 || id == 71) { /* 71: FS1 0x4059ca, FS2 0x405faa */
        if (t->state == 5)
            t->state = 0;
    }
    int base;
    if (skill)
        base = imax(1, unit_atk(att) + v - unit_dfn(t));
    else
        base = imax(1, wis + v - unit_mgr(t));
    base = element_step(att, t, base, id);
    apply_damage(t, r, base); /* with a freeze, the damage number replaces the status message */
    if (id == 55 || id == 81)
        *drained += r->value;
}

/* Expected damage of `action` (0 = weapon, else a spell/skill id) from att on t, without rolling
 * (no RNG, nothing modified). Weapon: average of the facing multiplier. 0 for non-damage spells.
 * Used by the --autobattle harness only. */
static int estimate_damage_impl(const Unit *att, const Unit *t, int action, int with_status)
{
    if (action <= 0 || action >= 1000) {
        int base = element_step(att, t, physical_base(att, t), 0);
        return imax(1, base * 115 / 100);
    }
    switch (action) {
    case 2: case 3: case 10: case 13: case 21: case 22: case 25: case 28: case 31: case 32: case 33:
    case 40: case 41: case 44: case 45: case 47: case 63: case 64:
        return 0;
    }
    int sb, se;
    int code = status_of_spell(action, &sb, &se);
    if (code != 0 && !(code == 5 && (action == 11 || action == 12 || action == 72 || action == 78 || action == 84)) &&
        !(with_status && action != 23 && action != 24))
        return 0;
    int v = 0;
    for (int k = 0; k < 3; k++)
        if ((v = magic_w(action, 0x18 + 2 * k)) != 0)
            break;
    if (v == 0)
        return 0;
    v = iabs(v);
    int base;
    if (magic_w(action, 0x16) <= 0)
        base = imax(1, unit_atk(att) + v - unit_dfn(t));
    else
        base = imax(1, unit_wis(att) + v - unit_mgr(t));
    return element_step(att, t, base, action);
}

/* A status spell lands its status roll AND then the common damage tail 0x4062a1 (docs/archive/verify/v3-v5-battle.md D2), so it hurts like any other
 * spell; only the pure-status ids 23 / 24 (hit -> state, miss -> "miss", no damage) and the non-damage spells in the table above count 0.
 * (Until V23 estimate_damage left every status spell but the freeze group at 0; test harness only, no effect on the rules.) */
int estimate_damage(const Unit *att, const Unit *t, int action)
{
    return estimate_damage_impl(att, t, action, 1);
}

/* harness threat model: the same value (kept as a separate name for the enemy-threat callers) */
int estimate_damage_threat(const Unit *att, const Unit *t, int action)
{
    return estimate_damage_impl(att, t, action, 1);
}

int resolve_action(const Map *m, Unit *att, int action, Unit **targets, int ntargets, Result *res)
{
    return resolve_action_dash(m, att, action, targets, ntargets, res, 0);
}

/* Items (action >= 1000), FS1 0x404502..0x40732c / FS2 0x4049e3..0x407a92 (V15: read from both exes and checked against the original):
 * 1. a dead (state 1) or object (mode 7) target is a miss unless the item's +0x34 is 1 (revive); the special items below get no exemption
 * 2. +0x16 > 0: heal = min(+0x16, maxHP - HP), value = -heal;  +0x18 > 0: mp heal = min(+0x18, maxMP - MP), and when +0x16 == 0 the value is
 *    -(mp heal) (a plain number, like an HP heal - there is no MP message)
 * 3. byte table on id - 6 (FS1 0x40735d, FS2 0x407ac3): 6 any state -> well (else miss; the state is cleared either way), 7 states 1 / 3,
 *    8 and 9 states 1 / 5 (well, else miss), +5 on max HP / max MP / STR / DEF / WIS / MGR (FS1 175..180, FS2 155..160; value = the message
 *    0x15f98 / 99 / 91 / 92 / 93 / 94, capped 999; the heal of step 2 has happened already), FS1 183 / FS2 163 state := 0 (value untouched)
 * 4. every other id with +0x34 != 0: state == +0x34 -> state := 0 and (value 0 only) well, else value := miss (also over a heal value) */
static int item_case(int id)
{
    switch (id) {
    case 6: return 1;
    case 7: return 2;
    case 8: case 9: return 3;
    }
    int b = tables_game() == 2 ? 155 : 175;
    if (id >= b && id <= b + 5)
        return 4 + (id - b);
    if (id == (tables_game() == 2 ? 163 : 183))
        return 10;
    return 0;
}

static void resolve_item_one(Unit *t, Result *r, int id)
{
    int code = item_f(id, 0x34);
    if ((t->state == 1 || t->mode == 7) && code != 1) {
        r->value = RES_MISS;
        return;
    }
    int hp = item_f(id, 0x16), mp = item_f(id, 0x18);
    if (hp > 0) {
        int hh = imin(hp, t->maxhp - t->hp);
        r->value = -hh;
        t->hp = (int16_t)(t->hp + hh);
    }
    if (mp > 0) {
        int mh = imin(mp, t->maxmp - t->mp);
        t->mp = (int16_t)(t->mp + mh);
        if (hp == 0)
            r->value = -mh;
    }
    int c = item_case(id);
    switch (c) {
    case 1:
        r->value = t->state != 0 ? RES_WELL : RES_MISS;
        t->state = 0;
        return;
    case 2: case 3: {
        int a = c == 2 ? 3 : 5;
        if (t->state == 1 || t->state == a) {
            r->value = RES_WELL;
            t->state = 0;
        } else
            r->value = RES_MISS;
        return;
    }
    case 4: t->maxhp = (int16_t)imin(STAT_CAP, t->maxhp + 5); r->value = RES_HP_UP; return;
    case 5: t->maxmp = (int16_t)imin(STAT_CAP, t->maxmp + 5); r->value = RES_MP_UP; return;
    case 6: t->str = (int16_t)imin(STAT_CAP, t->str + 5); r->value = RES_STR_UP; return;
    case 7: t->def = (int16_t)imin(STAT_CAP, t->def + 5); r->value = RES_DEF_UP; return;
    case 8: t->wis = (int16_t)imin(STAT_CAP, t->wis + 5); r->value = RES_WIS_UP; return;
    case 9: t->mgr = (int16_t)imin(STAT_CAP, t->mgr + 5); r->value = RES_MGR_UP; return;
    case 10:
        t->state = 0;
        return;
    }
    if (code != 0) {
        if (t->state == code) {
            if (r->value == 0)
                r->value = RES_WELL;
            t->state = 0;
        } else
            r->value = RES_MISS;
    }
}

int resolve_action_dash(const Map *m, Unit *att, int action, Unit **targets, int ntargets, Result *res, int dash)
{
    int drained = 0, caster_idx = -1;
    if (action >= 1 && action < 1000 && action < magic_count()) {
        /* spells that need the caster state before anything else happens */
        if (action == 64) {
            /* 犧牲: the caster dies; wis total is taken before that */
        }
    }
    for (int i = 0; i < ntargets; i++) {
        Unit *t = targets[i];
        Result *r = &res[i];
        memset(r, 0, sizeof(*r));
        r->target = t;
        r->hit = 1;
        r->crit = dash ? 1 : 0;
        r->hdiff = cell_h(m, att->x, att->y) - cell_h(m, t->x, t->y);
        if (action == 0) {
            resolve_weapon(att, t, r, dash);
        } else if (action >= 1000) {
            r->crit = 0;
            resolve_item_one(t, r, action - 1000);
        } else {
            r->crit = 0;
            if ((action == 55 || action == 81) && t == att) {
                caster_idx = i; /* healed after the others took damage */
                continue;
            }
            resolve_magic_one(att, t, r, action, &drained);
        }
    }
    if (caster_idx >= 0) {
        Unit *t = targets[caster_idx];
        int heal = imax(0, imin(drained, t->maxhp - t->hp));
        t->hp = (int16_t)(t->hp + heal);
        res[caster_idx].value = -heal;
    }
    if (action == 64) {
        att->hp = 0;
        att->state = 1;
    }
    return ntargets;
}

/* ---- 9 steps 6/7: EXP ------------------------------------------------------------------------- */
int exp_for_results(const Unit *att, const Result *res, int n)
{
    if (att->mode != 0)
        return 0;
    int pool = 0, sup = 7;
    for (int i = 0; i < n; i++) {
        const Unit *t = res[i].target;
        int v = res[i].value;
        /* FS.EXE 0x403846..0x403a85 (FS2; FS1 0x402f51 state 6): entries with value 0 are skipped; an enemy (mode != 0) with a numeric
         * value (< 0x15f90) earns the damage EXP, EVERY other entry - a party target, or any status / buff / miss code (>= 0x15f90),
         * on whichever side - earns the support bonus 7, 3, 1, 1.. (V13: buff, cure, levitate and missed status spells give +7 in the
         * original; the port gave 0) */
        if (!t || v == 0)
            continue;
        int e;
        if (t->mode != 0 && v < RES_STATUS) {
            int eb = race_w(t->race, 0x14);
            e = t->maxhp > 0 ? eb * v / t->maxhp : 0;
            if (t->hp == 0)
                e += eb;
            if (t->id != generic_id())
                e *= 2;
            int f = imax(10, (t->level - att->level) * 20 + 100);
            e = imax(1, e * f / 100);
        } else {
            e = sup;
            sup = imax(1, sup / 2);
        }
        pool += e;
    }
    return pool;
}

int unit_gain_exp(Unit *u, int exp)
{
    int e = imin(EXP_CAP, u->exp + imax(0, exp));
    int gained = 0;
    u->exp = (int16_t)e;
    while (u->level + gained < LEVEL_CAP && e >= (u->level + gained) * 100)
        gained++;
    u->level = (int16_t)(u->level + gained);
    for (int k = 0; k < gained; k++)
        unit_level_up(u, 1);
    return gained;
}

/* ---- 6.3 / round reset / victory -------------------------------------------------------------- */
int status_tick(Unit *u)
{
    int dmg = 0;
    switch (u->state) {
    case 2:
        dmg = imin(u->hp, u->maxhp / 10 + 1);
        u->hp = (int16_t)(u->hp - dmg);
        if (u->hp <= 0) {
            u->hp = 0;
            u->state = 1;
            return dmg;
        }
        u->persist -= 10;
        break;
    case 3: u->persist -= 15; break;
    case 5: u->persist -= 10; break;
    case 6: u->persist -= 15; break;
    case 7: u->persist -= 10; break;
    case 8: u->persist -= 10; break;
    case ST_LEVITATE: u->persist -= 20; break; /* FS2 0x4085a5 */
    default:
        return 0; /* 4 petrified never recovers; 0,1,9,10 nothing */
    }
    if (u->persist < 0)
        u->persist = 0;
    if (rng(100) > u->persist)
        u->state = 0;
    return dmg;
}

void round_reset(Stage *st)
{
    int n = imin(st->nunits, BATTLE_SLOTS);
    for (int k = 0; k < n; k++) {
        Unit *u = &st->units[k];
        if (!slot_live(u))
            continue;
        u->moved = u->acted = 0;
        u->mp = (int16_t)imin(u->maxmp, u->mp + (u->maxmp + 9) / 10);
        for (int b = 0; b < 5; b++) {
            int v = u->buff[b];
            u->buff[b] = (int16_t)(v > 0 ? v - 1 : v < 0 ? v + 1 : 0);
        }
    }
}

int battle_won(const Stage *st)
{
    /* FS2 0x403223..0x403291 (FS1 0x4031a3): enemy slots with id != 0, HP > 0, mode not 1/7; FS2
     * also skips state 9 (0x403273), so unrevealed scripted units never block the victory */
    int fs2 = tables_game() == 2;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS && k < st->nunits; k++) {
        const Unit *u = &st->units[k];
        if (slot_live(u) && u->hp > 0 && u->mode != 1 && u->mode != 7 && !(fs2 && u->state == ST_9))
            return 0;
    }
    return 1;
}

int battle_lost(const Stage *st)
{
    for (int k = 0; k < PARTY_SLOTS && k < st->nunits; k++) {
        const Unit *u = &st->units[k];
        /* FS2 0x403181..0x40320e (GAMEOVER pushed at 0x403214; FS1 0x403112..0x403191): party slots
         * with id != 0 whose state is not in D. FS2's D includes state 9 (0x4031fe), so a party whose
         * only survivors are unrevealed (state 9) units has lost. */
        if (slot_live(u) && !unit_disabled(u))
            return 0;
    }
    return 1;
}
