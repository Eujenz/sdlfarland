#include "battle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "audio.h"
#include "game.h"
#include "text.h"
#include "ui_strings.h"
#include "video.h"

#define HL_MOVE 0x603060FFu
#define HL_TARGET 0x70FF3030u
#define HL_CAST 0x5060FF60u

static Unit *unit_at(Stage *st, int x, int y)
{
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        Unit *u = &st->units[k];
        if (u->used && u->x == x && u->y == y && u->state != ST_HIDDEN)
            return u;
    }
    return NULL;
}

static int party_ready(const Unit *u)
{
    return u->used && u->mode == 0 && !unit_disabled(u) && u->state != ST_HIDDEN && !(u->moved && u->acted);
}

static void set_msg(Battle *b, const char *m, Uint32 now, int ms)
{
    snprintf(b->msg, sizeof(b->msg), "%s", m);
    b->msg_until = now + (Uint32)ms;
}

static void add_pop(Battle *b, Unit *u, const char *txt, uint32_t col, Uint32 now)
{
    if (b->npops >= 24)
        return;
    b->pops[b->npops].u = u;
    snprintf(b->pops[b->npops].txt, sizeof(b->pops[0].txt), "%s", txt);
    b->pops[b->npops].t0 = now;
    b->pops[b->npops].col = col;
    b->npops++;
}

/* Damage number with the original NUMBER.APD digits (POP_0..POP_9, 16 px advance). */
static void add_num_pop(Battle *b, Unit *u, int value, Uint32 now)
{
    Apd *num = apd_get("NUMBER");
    char txt[16];
    snprintf(txt, sizeof(txt), "%d", value);
    if (!num || b->npops >= 24) {
        add_pop(b, u, txt, 0xFFFFFF, now);
        return;
    }
    int k = b->npops++;
    memset(&b->pops[k], 0, sizeof(b->pops[k]));
    b->pops[k].u = u;
    b->pops[k].t0 = now;
    int n = (int)strlen(txt);
    if (n > 5)
        n = 5;
    for (int i = 0; i < n; i++) {
        char an[8];
        snprintf(an, sizeof(an), "POP_%c", txt[i]);
        apd_play(&b->pops[k].dig[i], num, apd_find_anim(num, an), APD_RUN, now);
    }
    b->pops[k].ndig = n;
}

/* ASCII anim id of a MAGIC record (8 bytes at 0x22). */
static void magic_anim_id(int m, char *out)
{
    for (int i = 0; i < 8; i += 2) {
        int w = magic_w(m, 0x22 + i);
        out[i] = (char)(w & 0xFF);
        out[i + 1] = (char)((w >> 8) & 0xFF);
    }
    out[8] = 0;
    for (int i = 0; i < 8; i++)
        if ((unsigned char)out[i] < 0x20 || (unsigned char)out[i] > 0x7E) {
            out[i] = 0;
            break;
        }
}

static int fx_busy(const Battle *b)
{
    for (int k = 0; k < b->nfx; k++)
        if (!b->fx[k].pl.finished && b->fx[k].pl.anim >= 0)
            return 1;
    return 0;
}

static Unit *first_party(Stage *st)
{
    for (int k = 0; k < PARTY_SLOTS; k++)
        if (st->units[k].used)
            return &st->units[k];
    return NULL;
}

/* ---------------------------------------------------------------------- */

static void clear_range(Game *g)
{
    field_hl_clear(&g->field);
}

static int weapon_targets_now(Game *g, Unit *u, int x, int y, Unit **out)
{
    return weapon_targets_from(g->field.map, &g->field.stage, u, x, y, out, MAX_TARGETS);
}

static void show_range(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    clear_range(g);
    reach_free(&b->reach);
    reach_build(&b->reach, f->map, &f->stage, u);
    int n = f->map->n;
    if (!u->moved)
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (reach_ok(&b->reach, x, y))
                    field_hl_set(f, x, y, HL_MOVE);
    if (!u->acted) {
        Unit *t[MAX_TARGETS];
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                if (!(x == u->x && y == u->y) && (u->moved || !reach_ok(&b->reach, x, y)))
                    continue;
                int nt = weapon_targets_now(g, u, x, y, t);
                for (int k = 0; k < nt; k++)
                    field_hl_set(f, t[k]->x, t[k]->y, HL_TARGET);
            }
    }
}

/* ---------------------------------------------------------------------- */
/* action pipeline                                                          */
/* ---------------------------------------------------------------------- */

static void start_action(Game *g, Unit *u, const char *dirs, int ndirs, int action, int tx, int ty, int from_ai,
                         Uint32 now)
{
    Battle *b = &g->battle;
    memset(&b->act, 0, sizeof(b->act));
    b->act.u = u;
    if (ndirs > 63)
        ndirs = 63;
    memcpy(b->act.dirs, dirs, (size_t)ndirs);
    b->act.ndirs = ndirs;
    b->act.action = action;
    b->act.tx = tx;
    b->act.ty = ty;
    b->act.from_ai = from_ai;
    b->act.stage = 0;
    b->act.t = now;
    b->state = BS_ACTING;
    clear_range(g);
    g->field.cursor_on = 0;
}

static void open_menu(Game *g, Unit *u);

static void finish_action(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    unit_set_variant(f, u, 'A', now);
    for (int k = 0; k < MAX_UNITS; k++)
        if (f->stage.units[k].used && f->stage.units[k].is_char && !f->stage.units[k].moving)
            unit_refresh(&f->stage.units[k], now);
    if (battle_lost(&f->stage)) {
        b->result = -1;
        b->state = BS_DONE;
        return;
    }
    if (battle_won(&f->stage)) {
        b->result = 1;
        b->state = BS_DONE;
        return;
    }
    if (b->act.from_ai == 2) { /* enemy phase */
        b->state = BS_ENEMY;
        return;
    }
    if (b->act.from_ai == 0 && !(u->moved && u->acted) && !unit_disabled(u)) {
        open_menu(g, u);
        return;
    }
    b->state = BS_PLAYER;
    g->field.cursor_on = !b->auto_party;
}

static void act_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    switch (b->act.stage) {
    case 0: /* walk */
        if (b->act.ndirs > 0) {
            static const char dc[4] = {'s', 'e', 'w', 'n'};
            char path[65];
            for (int k = 0; k < b->act.ndirs; k++)
                path[k] = dc[(unsigned char)b->act.dirs[k] & 3];
            path[b->act.ndirs] = 0;
            unit_set_variant(f, u, 'B', now);
            unit_start_path(u, "run", path, now);
            b->act.stage = 1;
        } else {
            b->act.stage = 2;
        }
        break;
    case 1:
        if (u->moving)
            break;
        u->moved = 1;
        unit_set_variant(f, u, 'A', now);
        b->act.stage = 2;
        break;
    case 2: { /* start the action */
        if (b->act.action < 0) {
            if (b->act.from_ai && b->pending_face >= 0) {
                u->facing = (int16_t)b->pending_face;
                b->pending_face = -1;
            }
            b->act.stage = 6;
            break;
        }
        Unit **t = b->act.targets;
        if (!b->act.hook_done) {
            int nt;
            if (!(b->act.tx == u->x && b->act.ty == u->y))
                u->facing = (int16_t)dir_between(u->x, u->y, b->act.tx, b->act.ty);
            if (b->act.action == 0)
                nt = weapon_hit_list(f->map, &f->stage, u, b->act.tx, b->act.ty, t, MAX_TARGETS);
            else if (b->act.action >= 1000) {
                Unit *x = unit_at(&f->stage, b->act.tx, b->act.ty);
                nt = 0;
                if (x)
                    t[nt++] = x;
            } else {
                nt = spell_hit_list(f->map, &f->stage, u, b->act.action, b->act.tx, b->act.ty, t, MAX_TARGETS);
            }
            b->act.ntargets = nt;
            b->act.hook_done = 1;
            /* battleNN hook before the attack (0x403e21): hostile pairs where
             * neither id is 10 and one side is the player team */
            for (int k = 0; k < nt; k++) {
                Unit *v = t[k];
                if (!units_hostile(u, v) || u->id == 10 || v->id == 10 || (u->mode != 0 && v->mode != 0))
                    continue;
                int nn = u->mode != 0 ? u->id : v->id;
                char label[16];
                snprintf(label, sizeof(label), "battle%02d", nn);
                if (game_hook(g, label))
                    return; /* the script runs; we come back to stage 2 */
            }
        }
        if (b->act.action > 0 && b->act.action < 1000) {
            int cost = magic_w(b->act.action, 0x16);
            if (cost > 0)
                u->mp = (int16_t)(u->mp - cost);
        }
        if (b->act.action >= 1000)
            game_inventory_take(g, b->act.action - 1000);
        b->act.nres = resolve_action(f->map, u, b->act.action, t, b->act.ntargets, b->act.res);
        u->acted = 1;
        /* attack animation (battle sprite B / E): ATTACK<group+1>, group =
         * weapon ITEM +0x30 (docs/battle-fx.md, guess), fallback ATTACK1 */
        b->nfx = 0;
        if (b->act.action == 0) {
            unit_set_variant(f, u, 'B', now);
            char an[16];
            int grp = item_w(u->equip[0], 0x30);
            snprintf(an, sizeof(an), "ATTACK%d", grp >= 0 && grp <= 5 ? grp + 1 : 1);
            u->anim.anim = -1;
            unit_play(u, an, APD_RUN, now);
            if (u->anim.anim < 0)
                unit_play(u, "ATTACK1", APD_RUN, now);
            audio_play_sfx("WAVE/SWING.WAV");
            if (SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "attack: unit %d at (%d,%d) -> (%d,%d) facing %d anim %s %s flip %d\n", u->id, u->x,
                        u->y, b->act.tx, b->act.ty, u->facing,
                        u->anim.anim >= 0 ? u->anim.apd->anims[u->anim.anim].name : "-", u->sprite,
                        (u->anim.flags & APD_HFLIP) != 0);
        } else {
            unit_set_variant(f, u, 'E', now);
            unit_play(u, "CAST1A", APD_RUN, now);
            if (b->act.action < 1000) {
                int snd = magic_w(b->act.action, 0x2E);
                if (snd > 0) {
                    char path[32];
                    snprintf(path, sizeof(path), "WAVE/MAGIC%02d.WAV", snd);
                    audio_play_sfx(path);
                }
                char id[9];
                magic_anim_id(b->act.action, id);
                Apd *e = id[0] ? apd_get(id) : NULL;
                if (e) {
                    int ai = apd_find_anim(e, "F.EFFECT");
                    if (ai < 0)
                        ai = apd_find_anim(e, "EFFECT");
                    if (ai < 0 && e->nanims > 0)
                        ai = 0;
                    int nt = b->act.ntargets > 0 ? b->act.ntargets : 1;
                    for (int k = 0; k < nt && b->nfx < MAX_TARGETS; k++) {
                        int x = b->act.ntargets > 0 ? b->act.targets[k]->x : b->act.tx;
                        int y = b->act.ntargets > 0 ? b->act.targets[k]->y : b->act.ty;
                        b->fx[b->nfx].x = x;
                        b->fx[b->nfx].y = y;
                        apd_play(&b->fx[b->nfx].pl, e, ai, APD_RUN, now);
                        b->nfx++;
                    }
                }
            }
        }
        b->act.t = now;
        b->act.stage = 3;
        break;
    }
    case 3: /* wait for the swing / spell effect, then show results */
        if (!((u->anim.finished && !fx_busy(b)) || now - b->act.t > 3500))
            break;
        b->nfx = 0;
        for (int k = 0; k < b->act.nres; k++) {
            Result *r = &b->act.res[k];
            char txt[24];
            uint32_t col = 0xFFFFFF;
            if (r->value >= RES_STATUS) {
                snprintf(txt, sizeof(txt), "%s", r->value == RES_MISS ? UI_MISS : "!");
                col = 0x80C0FF;
            } else if (r->value <= 0) {
                snprintf(txt, sizeof(txt), "%d", -r->value);
                col = 0x60FF60;
            } else {
                if (r->target->is_char)
                    unit_play(r->target, r->target->hp > 0 ? "S/DAMAGE" : "DOWN_DAMAGE", APD_RUN, now);
                audio_play_sfx("WAVE/BATTLE01.WAV");
                add_num_pop(b, r->target, r->value, now);
                continue;
            }
            add_pop(b, r->target, txt, col, now);
        }
        b->act.t = now;
        b->act.stage = 4;
        break;
    case 4: /* beatNN / afterNN hooks, then deaths and loot */
        if (now - b->act.t < 900)
            break;
        while (b->act.hook_idx < b->act.nres) {
            Unit *t = b->act.res[b->act.hook_idx++].target;
            if (t->mode == 0 || t->id == 10 || t->mode == 7)
                continue;
            char label[16];
            snprintf(label, sizeof(label), "%s%02d", t->hp <= 0 ? "beat" : "after", t->id);
            if (game_hook(g, label))
                return;
        }
        for (int k = 0; k < b->act.nres; k++) {
            Unit *t = b->act.res[k].target;
            if (b->act.res[k].status && t->hp > 0)
                t->state = (int16_t)b->act.res[k].status;
            if (t->hp > 0 || t->mode == 7)
                continue;
            t->state = ST_DEAD;
            if (t->mode != 0) {
                if (t->loot_item > 0 || t->loot_gold > 0) {
                    /* becomes a pickup object */
                    t->mode = 7;
                    t->state = 0;
                    t->race = t->loot_item > 0 ? 69 : 70;
                    t->is_char = 1;
                    unit_set_variant(f, t, 'A', now);
                } else if (t->id == 10 || t->id > 30) {
                    t->used = 0;
                }
            }
        }
        /* EXP for party attackers */
        if (u->mode == 0) {
            int e = exp_for_results(u, b->act.res, b->act.nres);
            if (e > 0) {
                char txt[24];
                snprintf(txt, sizeof(txt), "EXP+%d", e);
                add_pop(b, u, txt, 0x80FFFF, now);
                if (unit_gain_exp(u, e) > 0) {
                    add_pop(b, u, UI_LEVEL_UP, 0xFFFF60, now + 300);
                    audio_play_sfx("WAVE/levelup.WAV");
                }
            }
        }
        b->act.stage = 6;
        break;
    case 6: { /* pickups next to the acting party unit */
        if (u->mode == 0) {
            for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
                Unit *o = &f->stage.units[k];
                if (!o->used || o->mode != 7)
                    continue;
                int d = abs(o->x - u->x) + abs(o->y - u->y);
                if (d == 0 || (d == 1 && o->state == ST_HIDDEN)) {
                    if (o->state == ST_HIDDEN) {
                        o->state = 0;
                        unit_refresh(o, now);
                        set_msg(b, UI_FOUND, now, 1500);
                    }
                }
                if (d == 1 && o->state == 0 && (o->loot_item > 0 || o->loot_gold > 0)) {
                    char m[64];
                    if (o->loot_gold > 0) {
                        g->gold += o->loot_gold;
                        snprintf(m, sizeof(m), UI_GOLD_FMT, o->loot_gold);
                    } else {
                        snprintf(m, sizeof(m), "%s%s", UI_GOT_ITEM, item_name(o->loot_item));
                    }
                    set_msg(b, m, now, 1500);
                    o->used = 0;
                }
            }
        }
        finish_action(g, now);
        break;
    }
    }
}

/* ---------------------------------------------------------------------- */
/* AI-driven turns (enemies, and the party with --autobattle)              */
/* ---------------------------------------------------------------------- */

/* Testing harness only (--autobattle): a simple greedy player for the party.
 * Attack the weakest hostile reachable this turn; otherwise walk toward the
 * nearest hostile along walkable ground (BFS over map cells, so rivers are
 * routed around via bridges). Not part of the original game logic. */
static void auto_party_plan(Game *g, Unit *u, AiPlan *p)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    const Map *m = f->map;
    int n = m->n;
    p->dest_x = u->x;
    p->dest_y = u->y;
    p->action = -1;
    p->face = -1;
    reach_free(&b->reach);
    reach_build(&b->reach, f->map, &f->stage, u);

    /* 1. attack: best (weakest target, then shortest walk) */
    if (!u->acted) {
        int best_hp = 1 << 30, best_d = 1 << 30;
        Unit *t[MAX_TARGETS];
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                int here = x == u->x && y == u->y;
                if (!here && (u->moved || !reach_ok(&b->reach, x, y)))
                    continue;
                int nt = weapon_targets_from(f->map, &f->stage, u, x, y, t, MAX_TARGETS);
                int d = abs(x - u->x) + abs(y - u->y);
                for (int k = 0; k < nt; k++)
                    if (t[k]->hp < best_hp || (t[k]->hp == best_hp && d < best_d)) {
                        best_hp = t[k]->hp;
                        best_d = d;
                        p->dest_x = x;
                        p->dest_y = y;
                        p->action = 0;
                        p->target_x = t[k]->x;
                        p->target_y = t[k]->y;
                    }
            }
        if (p->action == 0)
            return;
    }
    if (u->moved)
        return;

    /* 2. approach: BFS distance field from all hostiles over walkable cells */
    int *dist = malloc(sizeof(int) * (size_t)n * n);
    int *queue = malloc(sizeof(int) * (size_t)n * n);
    if (!dist || !queue) {
        free(dist);
        free(queue);
        return;
    }
    for (int i = 0; i < n * n; i++)
        dist[i] = -1;
    int qh = 0, qt = 0;
    static const int DX[4] = {0, 1, -1, 0}, DY[4] = {1, 0, 0, -1};
    int climb = race_w(u->race, 0x3a), drop = race_w(u->race, 0x3c);
    /* goals: walkable tiles next to a hostile with |dh| <= 4 (melee reach) */
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
        Unit *e = &f->stage.units[k];
        if (!(e->used && e->hp > 0 && e->mode != 7 && units_hostile(u, e)))
            continue;
        const MapCell *ec = map_cell(m, e->x, e->y);
        for (int d = 0; d < 4; d++) {
            int gx = e->x + DX[d], gy = e->y + DY[d];
            const MapCell *gc = map_cell(m, gx, gy);
            if (!gc || gc->attr0 || gc->attr1 || !ec || abs(gc->height - ec->height) > 4)
                continue;
            if (dist[gy * n + gx] < 0) {
                dist[gy * n + gx] = 0;
                queue[qt++] = gy * n + gx;
            }
        }
    }
    /* backwards BFS: predecessor a of b is valid if the step a->b respects
     * the race's climb/drop limits */
    while (qh < qt) {
        int c = queue[qh++], cx = c % n, cy = c / n;
        const MapCell *bc = map_cell(m, cx, cy);
        for (int d = 0; d < 4; d++) {
            int nx = cx + DX[d], ny = cy + DY[d];
            if (nx < 0 || ny < 0 || nx >= n || ny >= n || dist[ny * n + nx] >= 0)
                continue;
            const MapCell *mc = map_cell(m, nx, ny);
            if (!mc || mc->attr0 || mc->attr1 || !bc)
                continue;
            int dh = bc->height - mc->height; /* climbing from a=mc to b=bc */
            if (dh > climb || -dh > drop)
                continue;
            dist[ny * n + nx] = dist[c] + 1;
            queue[qt++] = ny * n + nx;
        }
    }
    int best = dist[u->y * n + u->x] >= 0 ? dist[u->y * n + u->x] : 1 << 30;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (reach_ok(&b->reach, x, y) && dist[y * n + x] >= 0 && dist[y * n + x] < best) {
                best = dist[y * n + x];
                p->dest_x = x;
                p->dest_y = y;
            }
    free(dist);
    free(queue);
}

static int plan_and_start(Game *g, Unit *u, int who, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    AiPlan p;
    if (who == 1) {
        auto_party_plan(g, u, &p);
    } else if (ai_plan(f->map, &f->stage, u, &p) != 0) {
        u->moved = u->acted = 1;
        return 0;
    }
    char dirs[64];
    int nd = 0;
    if (p.dest_x != u->x || p.dest_y != u->y) {
        reach_free(&b->reach);
        reach_build(&b->reach, f->map, &f->stage, u);
        nd = reach_path(&b->reach, f->map, u, p.dest_x, p.dest_y, dirs, 63);
        if (nd < 0)
            nd = 0;
    }
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "ai unit %d (mode %d, %d,%d m%d a%d hp%d): dest %d,%d nd %d action %d -> %d,%d\n", u->id,
                u->mode, u->x, u->y, u->moved, u->acted, u->hp, p.dest_x, p.dest_y, nd, p.action, p.target_x,
                p.target_y);
    if (p.action < 0 && nd == 0) {
        if (p.face >= 0 && p.face <= 3)
            u->facing = (int16_t)p.face;
        u->moved = u->acted = 1;
        unit_refresh(u, now);
        return 0;
    }
    if (p.action < 0 && p.face >= 0 && p.face <= 3)
        b->pending_face = p.face;
    else
        b->pending_face = -1;
    start_action(g, u, dirs, nd, p.action, p.target_x, p.target_y, who, now);
    return 1;
}

static void begin_player_phase(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    b->turn++;
    if (b->auto_party && b->turn > 60) {
        fprintf(stderr, "autobattle: stalemate after 60 turns; remaining enemy-side units:\n");
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (e->used && e->hp > 0 && e->mode != 1 && e->mode != 7)
                fprintf(stderr, "  slot %d id %d race %d mode %d state %d hp %d at (%d,%d) hidden %d\n", k, e->id,
                        e->race, e->mode, e->state, e->hp, e->x, e->y, e->hidden);
        }
        for (int k = 0; k < PARTY_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (e->used)
                fprintf(stderr, "  party id %d hp %d state %d at (%d,%d)\n", e->id, e->hp, e->state, e->x, e->y);
        }
        b->result = -1;
        b->state = BS_DONE;
        return;
    }
    for (int k = 0; k < PARTY_SLOTS; k++)
        if (f->stage.units[k].used)
            status_tick(&f->stage.units[k]);
    Unit *p = first_party(&f->stage);
    if (p) {
        field_center_on(f, p->x, p->y);
        f->cursor_x = p->x;
        f->cursor_y = p->y;
    }
    b->state = BS_PLAYER;
    f->cursor_on = !b->auto_party;
    game_save(g, 31); /* per-turn autosave */
    char m[48];
    snprintf(m, sizeof(m), UI_TURN_FMT, b->turn);
    set_msg(b, m, now, 1200);
    audio_play_sfx("WAVE/myturn.WAV");
}

static void end_player_phase(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++)
        if (f->stage.units[k].used)
            status_tick(&f->stage.units[k]);
    clear_range(g);
    f->cursor_on = 0;
    b->state = BS_ENEMY;
    b->enemy_slot = 0;
    set_msg(b, UI_ENEMY_PHASE, now, 1200);
}

static void enemy_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (now < b->msg_until - 600 && b->enemy_slot == 0)
        return; /* let the banner show */
    /* re-run rule (0x40a320): same unit again while only one flag changed */
    if (b->ai_unit) {
        Unit *u = b->ai_unit;
        b->ai_unit = NULL;
        if (u->used && b->ai_steps < 4 && ai_rerun_needed(b->ai_m0, b->ai_a0, u)) {
            b->ai_m0 = u->moved;
            b->ai_a0 = u->acted;
            b->ai_steps++;
            b->ai_unit = u;
            if (plan_and_start(g, u, 2, now))
                return;
            b->ai_unit = NULL;
        }
    }
    while (b->enemy_slot < BATTLE_SLOTS) {
        Unit *u = &f->stage.units[b->enemy_slot++];
        if (!ai_unit_eligible(&f->stage, u) || u->state == ST_HIDDEN || unit_disabled(u))
            continue;
        if (u->moved && u->acted)
            continue;
        b->ai_m0 = u->moved;
        b->ai_a0 = u->acted;
        b->ai_steps = 0;
        b->ai_unit = u;
        if (plan_and_start(g, u, 2, now)) {
            field_center_on(f, u->x, u->y);
            return;
        }
        b->ai_unit = NULL;
    }
    round_reset(&f->stage);
    for (int k = 0; k < MAX_UNITS; k++)
        if (f->stage.units[k].used && f->stage.units[k].is_char)
            unit_refresh(&f->stage.units[k], now);
    begin_player_phase(g, now);
}

/* ---------------------------------------------------------------------- */
/* menus                                                                    */
/* ---------------------------------------------------------------------- */

static void menu_add(Battle *b, const char *txt, int id, int ok)
{
    if (b->menu_n >= MENU_MAX)
        return;
    snprintf(b->menu_text[b->menu_n], sizeof(b->menu_text[0]), "%s", txt);
    b->menu_id[b->menu_n] = id;
    b->menu_ok[b->menu_n] = ok;
    b->menu_n++;
}

static void open_menu(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Unit *t[MAX_TARGETS];
    b->sel = u;
    b->menu_n = 0;
    b->menu_sel = 0;
    b->menu_kind = 0;
    int can_attack = !u->acted && weapon_targets_now(g, u, u->x, u->y, t) > 0;
    int has_magic = 0;
    for (int k = 0; k < 10; k++)
        has_magic |= u->magic[k] > 0;
    menu_add(b, UI_MOVE, 1, !u->moved);
    menu_add(b, UI_ATTACK, 2, can_attack);
    menu_add(b, UI_MAGIC, 3, !u->acted && has_magic && u->state != ST_SILENCE);
    int has_items = 0;
    for (int k = 0; k < 80; k++)
        has_items |= g->inv[k].count > 0 && item_w(g->inv[k].item, 0x2E) >= 3;
    menu_add(b, UI_ITEM, 6, !u->acted && has_items);
    menu_add(b, UI_WAIT, 4, 1);
    menu_add(b, UI_CANCEL, 5, 1);
    while (b->menu_sel < b->menu_n - 1 && !b->menu_ok[b->menu_sel])
        b->menu_sel++;
    clear_range(g);
    b->state = BS_MENU;
}

static void open_spell_list(Game *g)
{
    Battle *b = &g->battle;
    Unit *u = b->sel;
    b->menu_n = 0;
    b->menu_sel = 0;
    b->menu_kind = 1;
    for (int k = 0; k < 10; k++) {
        int m = u->magic[k];
        if (m <= 0)
            continue;
        int cost = magic_w(m, 0x16);
        int c = cost < 0 ? -cost : cost;
        char line[64];
        snprintf(line, sizeof(line), "%s  MP%d", magic_name(m), c);
        menu_add(b, line, m, u->mp >= c);
    }
    menu_add(b, UI_CANCEL, -1, 1);
    b->state = BS_SUBLIST;
}

static void open_item_list(Game *g)
{
    Battle *b = &g->battle;
    b->menu_n = 0;
    b->menu_sel = 0;
    b->menu_kind = 2;
    for (int k = 0; k < 80 && b->menu_n < MENU_MAX - 1; k++) {
        int it = g->inv[k].item;
        if (g->inv[k].count <= 0 || item_w(it, 0x2E) < 3)
            continue;
        char line[64];
        snprintf(line, sizeof(line), "%s x%d", item_name(it), g->inv[k].count);
        menu_add(b, line, it, 1);
    }
    menu_add(b, UI_CANCEL, -1, 1);
    b->state = BS_SUBLIST;
}

static void begin_targeting(Game *g, int action)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->sel;
    b->pending_action = action;
    clear_range(g);
    int n = f->map->n;
    if (action == 0) {
        Unit *t[MAX_TARGETS];
        int nt = weapon_targets_now(g, u, u->x, u->y, t);
        for (int k = 0; k < nt; k++)
            field_hl_set(f, t[k]->x, t[k]->y, HL_TARGET);
    } else if (action >= 1000) {
        /* items: the unit itself or an adjacent unit (M: range not traced) */
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            Unit *t = &f->stage.units[k];
            if (t->used && t->mode != 7 && abs(t->x - u->x) + abs(t->y - u->y) <= 1)
                field_hl_set(f, t->x, t->y, HL_CAST);
        }
    } else {
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (spell_castable(f->map, u, action, x, y))
                    field_hl_set(f, x, y, HL_CAST);
    }
    f->cursor_on = 1;
    f->cursor_x = u->x;
    f->cursor_y = u->y;
    b->state = BS_TARGET;
}

static void menu_choose(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Unit *u = b->sel;
    if (!b->menu_ok[b->menu_sel])
        return;
    int id = b->menu_id[b->menu_sel];
    if (b->menu_kind == 1 || b->menu_kind == 2) {
        if (id < 0)
            open_menu(g, u);
        else
            begin_targeting(g, b->menu_kind == 2 ? 1000 + id : id);
        return;
    }
    switch (id) {
    case 1:
        b->sel_ox = u->x;
        b->sel_oy = u->y;
        show_range(g, u);
        g->field.cursor_on = 1;
        b->state = BS_RANGE;
        break;
    case 2:
        begin_targeting(g, 0);
        break;
    case 3:
        open_spell_list(g);
        break;
    case 4:
        g->field.cursor_on = 0;
        b->state = BS_FACING;
        break;
    case 6:
        open_item_list(g);
        break;
    default:
        b->state = BS_PLAYER;
        g->field.cursor_on = 1;
        break;
    }
    (void)now;
}

/* ---------------------------------------------------------------------- */
/* public                                                                   */
/* ---------------------------------------------------------------------- */

void battle_start(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    reach_free(&b->reach);
    memset(b, 0, sizeof(*b));
    b->auto_party = g->autobattle;
    b->turn = g->resume_turn; /* 0 for a new battle */
    g->resume_turn = 0;
    f->script_mode = 0;
    for (int k = 0; k < MAX_UNITS; k++) {
        Unit *u = &f->stage.units[k];
        if (!u->used)
            continue;
        if (k >= BATTLE_SLOTS) { /* script sprites do not take part */
            u->used = 0;
            continue;
        }
        if (u->is_char)
            unit_set_variant(f, u, 'A', now);
    }
    begin_player_phase(g, now);
}

static int confirm_tile(Game *g, int x, int y, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *at = unit_at(&f->stage, x, y);
    switch (b->state) {
    case BS_PLAYER:
        if (at && party_ready(at)) {
            b->sel = at;
            b->sel_ox = at->x;
            b->sel_oy = at->y;
            show_range(g, at);
            b->state = BS_RANGE;
        }
        return 1;
    case BS_RANGE: {
        Unit *u = b->sel;
        if (x == u->x && y == u->y) {
            open_menu(g, u);
            return 1;
        }
        Unit *t[MAX_TARGETS];
        if (at && at != u && f->hl && f->hl[y * f->map->n + x] == HL_TARGET && !u->acted) {
            /* attack: from here if possible, else from the nearest reachable tile */
            int best = -1, bx = u->x, by = u->y;
            char dirs[64];
            int nt = weapon_targets_now(g, u, u->x, u->y, t);
            for (int k = 0; k < nt; k++)
                if (t[k] == at)
                    best = 0;
            if (best < 0 && !u->moved) {
                int n = f->map->n;
                for (int yy = 0; yy < n; yy++)
                    for (int xx = 0; xx < n; xx++) {
                        if (!reach_ok(&b->reach, xx, yy))
                            continue;
                        int nt2 = weapon_targets_now(g, u, xx, yy, t);
                        for (int k = 0; k < nt2; k++)
                            if (t[k] == at) {
                                int d = abs(xx - u->x) + abs(yy - u->y);
                                if (best < 0 || d < best) {
                                    best = d;
                                    bx = xx;
                                    by = yy;
                                }
                            }
                    }
            }
            if (best < 0)
                return 1;
            int nd = 0;
            if (bx != u->x || by != u->y)
                nd = reach_path(&b->reach, f->map, u, bx, by, dirs, 63);
            start_action(g, u, dirs, nd > 0 ? nd : 0, 0, x, y, 0, now);
            return 1;
        }
        if (!u->moved && reach_ok(&b->reach, x, y)) {
            char dirs[64];
            int nd = reach_path(&b->reach, f->map, u, x, y, dirs, 63);
            if (nd > 0)
                start_action(g, u, dirs, nd, -1, x, y, 0, now);
        }
        return 1;
    }
    case BS_TARGET: {
        Unit *u = b->sel;
        if (!f->hl || !f->hl[y * f->map->n + x])
            return 1;
        start_action(g, u, NULL, 0, b->pending_action, x, y, 0, now);
        return 1;
    }
    default:
        return 0;
    }
}

static void cancel(Game *g)
{
    Battle *b = &g->battle;
    switch (b->state) {
    case BS_RANGE:
    case BS_MENU:
        clear_range(g);
        b->state = BS_PLAYER;
        g->field.cursor_on = 1;
        break;
    case BS_TARGET:
    case BS_SUBLIST:
    case BS_FACING:
        open_menu(g, b->sel);
        break;
    default:
        break;
    }
}

void battle_key(Game *g, SDL_Keycode key, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (b->auto_party || b->state == BS_ACTING || b->state == BS_ENEMY || b->state == BS_DONE)
        return;
    if (b->state == BS_MENU || b->state == BS_SUBLIST) {
        if (key == SDLK_UP && b->menu_sel > 0)
            b->menu_sel--;
        else if (key == SDLK_DOWN && b->menu_sel < b->menu_n - 1)
            b->menu_sel++;
        else if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_z)
            menu_choose(g, now);
        else if (key == SDLK_ESCAPE || key == SDLK_x)
            cancel(g);
        return;
    }
    if (b->state == BS_FACING) {
        Unit *u = b->sel;
        int fc = -1;
        /* screen arrows -> facing: up = -y (n), right = +x (e), down = +y (s), left = -x (w) */
        if (key == SDLK_UP)
            fc = 3;
        else if (key == SDLK_RIGHT)
            fc = 1;
        else if (key == SDLK_DOWN)
            fc = 0;
        else if (key == SDLK_LEFT)
            fc = 2;
        if (fc >= 0)
            unit_set_facing(u, fc, now);
        if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_z) {
            u->moved = u->acted = 1;
            unit_refresh(u, now);
            b->state = BS_PLAYER;
            f->cursor_on = 1;
        } else if (key == SDLK_ESCAPE || key == SDLK_x)
            cancel(g);
        return;
    }
    /* cursor states */
    int n = f->map->n;
    if (key == SDLK_UP)
        f->cursor_y = SDL_max(0, f->cursor_y - 1);
    else if (key == SDLK_DOWN)
        f->cursor_y = SDL_min(n - 1, f->cursor_y + 1);
    else if (key == SDLK_LEFT)
        f->cursor_x = SDL_max(0, f->cursor_x - 1);
    else if (key == SDLK_RIGHT)
        f->cursor_x = SDL_min(n - 1, f->cursor_x + 1);
    else if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_z)
        confirm_tile(g, f->cursor_x, f->cursor_y, now);
    else if (key == SDLK_ESCAPE || key == SDLK_x)
        cancel(g);
    else if ((key == SDLK_e || key == SDLK_F10) && b->state == BS_PLAYER)
        end_player_phase(g, now);
    else if ((key == SDLK_TAB || key == SDLK_F8) && b->state == BS_PLAYER) {
        /* next ready unit */
        for (int k = 0; k < PARTY_SLOTS; k++) {
            Unit *u = &f->stage.units[k];
            if (party_ready(u)) {
                f->cursor_x = u->x;
                f->cursor_y = u->y;
                field_center_on(f, u->x, u->y);
                break;
            }
        }
    }
}

void battle_motion(Game *g, int x, int y)
{
    Battle *b = &g->battle;
    int tx, ty;
    if (b->state == BS_PLAYER || b->state == BS_RANGE || b->state == BS_TARGET)
        if (field_pick_tile(&g->field, x, y, &tx, &ty)) {
            g->field.cursor_x = tx;
            g->field.cursor_y = ty;
        }
}

void battle_mouse(Game *g, int x, int y, int button, Uint32 now)
{
    Battle *b = &g->battle;
    if (b->auto_party)
        return;
    if (button == 3) {
        if (b->state == BS_PLAYER) {
            int tx, ty;
            if (field_pick_tile(&g->field, x, y, &tx, &ty)) {
                Unit *u = unit_at(&g->field.stage, tx, ty);
                if (u && party_ready(u))
                    open_menu(g, u);
            }
        } else
            cancel(g);
        return;
    }
    if (b->state == BS_MENU || b->state == BS_SUBLIST) {
        /* menu rows are drawn at fixed positions (see battle_draw) */
        int row = (y - 160) / 24;
        if (x >= 240 && x < 400 && row >= 0 && row < b->menu_n) {
            b->menu_sel = row;
            menu_choose(g, now);
        }
        return;
    }
    if (b->state == BS_FACING) {
        battle_key(g, SDLK_RETURN, now);
        return;
    }
    int tx, ty;
    if (field_pick_tile(&g->field, x, y, &tx, &ty))
        confirm_tile(g, tx, ty, now);
}

void battle_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    /* expire pops */
    int w = 0;
    for (int k = 0; k < b->npops; k++)
        if (now - b->pops[k].t0 < 1400 || (Sint32)(b->pops[k].t0 - now) > 0)
            b->pops[w++] = b->pops[k];
    b->npops = w;

    for (int k = 0; k < b->npops; k++)
        for (int i = 0; i < b->pops[k].ndig; i++)
            apd_update(&b->pops[k].dig[i], now);
    for (int k = 0; k < b->nfx; k++)
        apd_update(&b->fx[k].pl, now);

    switch (b->state) {
    case BS_ACTING:
        act_update(g, now);
        break;
    case BS_ENEMY:
        enemy_update(g, now);
        break;
    case BS_PLAYER:
        if (b->auto_party) {
            if (now < b->msg_until - 600)
                break;
            for (int k = 0; k < PARTY_SLOTS; k++) {
                Unit *u = &f->stage.units[k];
                if (party_ready(u)) {
                    b->sel = u;
                    if (!plan_and_start(g, u, 1, now))
                        u->moved = u->acted = 1;
                    return;
                }
            }
            end_player_phase(g, now);
        }
        break;
    default:
        break;
    }
}

static void draw_box(SDL_Surface *dst, int x, int y, int w, int h)
{
    SDL_Rect r = {x, y, w, h};
    SDL_FillRect(dst, &r, 0xFF101040u);
    SDL_Rect e[4] = {{x, y, w, 2}, {x, y + h - 2, w, 2}, {x, y, 2, h}, {x + w - 2, y, 2, h}};
    for (int k = 0; k < 4; k++)
        SDL_FillRect(dst, &e[k], 0xFFC09040u);
}

static void draw_text(SDL_Surface *dst, int x, int y, const char *s, uint32_t col)
{
    TextStyle st = text_style_default();
    st.color = col;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x000000;
    text_draw(dst, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

void battle_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    /* spell effects */
    for (int k = 0; k < b->nfx; k++) {
        int wx, wy;
        map_tile_world(f->map, b->fx[k].x, b->fx[k].y, &wx, &wy);
        apd_player_draw(&b->fx[k].pl, now, dst, wx - f->scroll_x, wy - f->scroll_y);
    }
    /* floating numbers */
    for (int k = 0; k < b->npops; k++) {
        if ((Sint32)(now - b->pops[k].t0) < 0 || !b->pops[k].u->used)
            continue;
        int sx, sy;
        field_unit_screen(f, b->pops[k].u, &sx, &sy);
        if (b->pops[k].ndig > 0) {
            int x0 = sx - 16 * b->pops[k].ndig / 2 + 8;
            for (int i = 0; i < b->pops[k].ndig; i++)
                apd_player_draw(&b->pops[k].dig[i], now, dst, x0 + 16 * i, sy - 56);
            continue;
        }
        int rise = (int)(now - b->pops[k].t0) / 30;
        draw_text(dst, sx - 12, sy - 64 - rise - 18 * (k % 2), b->pops[k].txt, b->pops[k].col);
    }
    /* unit info under the cursor */
    if (f->cursor_on) {
        Unit *u = unit_at(&f->stage, f->cursor_x, f->cursor_y);
        if (u && u->mode != 7) {
            char line[96];
            const char *nm = u->name[0] ? u->name : race_name(u->race);
            draw_box(dst, 8, 400, 220, 72);
            draw_text(dst, 18, 406, nm, u->mode == 0 ? 0x80C0FF : 0xFF8080);
            snprintf(line, sizeof(line), "Lv%d  HP %d/%d", u->level, u->hp, u->maxhp);
            draw_text(dst, 18, 426, line, 0xFFFFFF);
            snprintf(line, sizeof(line), "MP %d/%d  EXP %d", u->mp, u->maxmp, u->exp % 100);
            draw_text(dst, 18, 446, line, 0xFFFFFF);
        }
    }
    if (b->state == BS_MENU || b->state == BS_SUBLIST) {
        int h = 24 * b->menu_n + 16;
        draw_box(dst, 232, 152, 176, h);
        for (int k = 0; k < b->menu_n; k++) {
            uint32_t col = b->menu_ok[k] ? 0xFFFFFF : 0x707070;
            if (k == b->menu_sel) {
                SDL_Rect r = {238, 160 + 24 * k, 164, 22};
                SDL_FillRect(dst, &r, 0xFF4050A0u);
            }
            draw_text(dst, 248, 162 + 24 * k, b->menu_text[k], col);
        }
    }
    if (b->state == BS_FACING) {
        draw_box(dst, 220, 40, 200, 32);
        draw_text(dst, 236, 46, UI_CHOOSE_DIR, 0xFFFFFF);
    }
    if (b->msg[0] && (Sint32)(b->msg_until - now) > 0) {
        draw_box(dst, 200, 200, 240, 40);
        draw_text(dst, 220, 210, b->msg, 0xFFFF80);
    }
    /* gold / turn corner */
    char top[48];
    snprintf(top, sizeof(top), "%dG  T%d", g->gold, b->turn);
    draw_text(dst, 540, 6, top, 0xFFFFFF);
}
