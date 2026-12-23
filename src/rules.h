/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Battle rules (FS1), recovered from FS.EXE: docs/engine/battle.md.
 * Pure game logic, no drawing: tables, RNG, unit stats, movement reach,
 * targets, hit rolls, damage/spell resolution, status ticks, EXP. */
#ifndef FARLAND_RULES_H
#define FARLAND_RULES_H

#include <stdint.h>

#include "map.h"
#include "stage.h"

/* ---- data tables (DATA/RACE.DAT, ITEM.DAT, MAGIC.DAT) ---------------- */
int tables_load(int game);  /* 0 on success */
/* Game number given to tables_load (1 or 2) and the per-game "generic enemy" unit id: FS1 10, FS2 8
 * (FS.EXE compares id==10 / id==8, docs/engine/defeat-occupancy.md). */
int tables_game(void);
int generic_id(void);
/* races that keep their normal sprite in script mode (no V variant): FS1 66/71/72 (0x4366a8),
 * FS2 0x17/0x48/0x49 (0x43e311) */
static inline int script_plain_race(int race)
{
    return tables_game() == 2 ? (race == 0x17 || race == 0x48 || race == 0x49) : (race == 66 || race == 71 || race == 72);
}
int race_count(void);
int item_count(void);
int magic_count(void);
/* Raw signed 16-bit field at byte offset `off` of a record (0 if out of range). */
int race_w(int race, int off);
int item_w(int item, int off);
int magic_w(int magic, int off);
const char *race_name(int race);   /* Big5, may be "" */
/* Applied to every name the tables return (main.c: text_cp950_blank); none in the unit tests. */
void tables_set_name_filter(void (*f)(char *));
const char *item_name(int item);
const char *magic_name(int magic);

/* ---- RNG (Wichmann-Hill, fixed seed, 0x43d0c8) ------------------------ */
void rng_seed_default(void);
int rng(int n); /* 0..n-1 */
void rng_set(int x, int y, int z); /* test aid (V3-V5): the three generator words (exe 0x44efb8 / FS2 0x4605f4) */
void rng_get(int *x, int *y, int *z);

/* ---- units ------------------------------------------------------------- */
/* Initialise a freshly added unit's stats from RACE + (level-1) level-ups. */
void unit_init_stats(Unit *u);
/* One level-up (0x4376de). randflag adds -1..+1 noise per stat. */
void unit_level_up(Unit *u, int randflag);
void unit_enemy_spells(Unit *u); /* RACE+0x4e spell list -> unit magic[0..3] (ids >= 10) */
int unit_elem(const Unit *u, int k); /* element affinity k (0 fire/ice, 1 wind/earth, 2 light/dark): race + bonus + equipment */
int unit_item_effect(const Unit *u, int code); /* FS2 0x43e8bd: an equipped item has ITEM word +0x34 == code */
int unit_levitating(const Unit *u); /* FS2: ground race, state 11 or an effect-11 item: unlimited climb / drop, no ZOC, no dash attack */
int unit_disabled(const Unit *u); /* state in D = {1,3,4,5,8} */
int units_hostile(const Unit *a, const Unit *b); /* 0x4373f6 */
/* Totals including buffs and the 4 equipment slots. */
int unit_atk(const Unit *u);
int unit_dfn(const Unit *u);
int unit_wis(const Unit *u);
int unit_mgr(const Unit *u);
int unit_agr(const Unit *u);
int dir_between(int x1, int y1, int x2, int y2); /* 0x43738d */

/* ---- movement (section 5) ---------------------------------------------- */
typedef struct {
    int n;            /* grid is n x n (map tile range) */
    int8_t *remain;   /* remaining budget per tile, -1 = unreachable */
    uint8_t *occ;     /* (added) 1 = tile occupied by another non-chest unit */
} Reach;
void reach_build(Reach *r, const Map *m, const Stage *st, const Unit *u);
void reach_free(Reach *r);
int reach_ok(const Reach *r, int x, int y); /* reachable destination (not occupied) */
/* Path of direction codes (0..3) from u's tile to (x,y); returns length or -1. */
int reach_path(const Reach *r, const Map *m, const Unit *u, int x, int y, char *dirs, int cap);

/* ---- actions (sections 6-7) -------------------------------------------- */
#define MAX_TARGETS 32
#define RES_MISS 0x15f96
#define RES_STATUS 0x15f90
/* (added) message codes of 7: 0x15f91.. */
#define RES_STR_UP 0x15f91
#define RES_DEF_UP 0x15f92
#define RES_WIS_UP 0x15f93
#define RES_MGR_UP 0x15f94
#define RES_AGR_UP 0x15f95
#define RES_WELL 0x15f97
#define RES_HP_UP 0x15f98
#define RES_MP_UP 0x15f99
#define RES_LEVITATE 0x15f9a /* FS2 0x4058b0 */
typedef struct {
    Unit *target;
    int hit, crit;
    int value;     /* >0 damage, <=0 heal, >= RES_STATUS message codes */
    int status;    /* status to apply after the action (weapon effects) */
    int hdiff;     /* (added) internal: height(attacker tile) - height(target tile) */
} Result;

/* Hostile units the weapon can hit from tile (x,y) (6.1). */
int weapon_targets_from(const Map *m, Stage *st, const Unit *u, int x, int y, Unit **out, int cap);
/* Units hit when attacking tile (tx,ty) from the unit's tile/facing (class shapes). */
int weapon_hit_list(const Map *m, Stage *st, const Unit *u, int tx, int ty, Unit **out, int cap);
const MapCell *spell_line_cell(const Map *m, int x, int y); /* the cell if a spell line may step onto it (0x4371ff), else NULL */
/* Tiles a spell can be cast at, and the units it would affect when cast at (tx,ty). */
int spell_castable(const Map *m, const Unit *u, int magic, int tx, int ty);
/* Tile (x,y) is marked while a cast at (tx,ty) is confirmed; whether that cast can be confirmed at all. */
int spell_area(const Map *m, const Stage *st, const Unit *u, int magic, int tx, int ty, int x, int y);
int spell_has_entry(const Map *m, Stage *st, const Unit *u, int magic, int tx, int ty);
int spell_hit_list(const Map *m, Stage *st, const Unit *u, int magic, int tx, int ty, Unit **out, int cap);

/* Resolve an action (0x40448a): action 0 = weapon, 1..89 = magic/skill,
 * >= 1000 = item (index action-1000). Fills results, applies HP changes.
 * The caller pays MP for spells. Returns number of results. */
int resolve_action(const Map *m, Unit *att, int action, Unit **targets, int ntargets, Result *res);
/* Expected damage (no RNG, nothing modified; 0 for non-damage spells). Harness/AI estimates only. */
int estimate_damage(const Unit *att, const Unit *t, int action);
int estimate_damage_threat(const Unit *att, const Unit *t, int action);

/* (added) same as resolve_action; dash != 0 pre-sets crit on every target (6.2 dash attack). */
int resolve_action_dash(const Map *m, Unit *att, int action, Unit **targets, int ntargets, Result *res, int dash);
/* (added) HitRoll success percentage (6.5); magic != 0 gives MagicHit (WIS+AGR vs MGR+AGR). */
int hit_chance(const Unit *att, const Unit *def, int base, int magic);

/* EXP earned by a party attacker for these results (section 9 step 6). */
int exp_for_results(const Unit *att, const Result *res, int n);
/* Add EXP; returns number of levels gained (stats grow via unit_level_up). */
int unit_gain_exp(Unit *u, int exp);

/* Per-phase status tick for one unit (6.3). Returns poison damage dealt. */
int status_tick(Unit *u);
/* Round reset (0x438626) for every unit. */
void round_reset(Stage *st);

/* Victory / defeat tests (4.2): 1 = all enemies gone / all party disabled. */
int battle_won(const Stage *st);
int battle_lost(const Stage *st);

#endif
