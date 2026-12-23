/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Units: STAGE placement records (DATA/STAGEnnn.DAT, 28 bytes) and the
 * runtime unit table. Mirrors FS.EXE's 50-slot table (0x463840): slots 0-9
 * are the player team and survive between stages, 10-49 everything else;
 * slots 50+ hold script sprites (op 13/14). See docs/engine/battle.md section 3. */
#ifndef FARLAND_STAGE_H
#define FARLAND_STAGE_H

#include <stdint.h>

#include "apd.h"

#define MAX_UNITS 100
#define PARTY_SLOTS 10
#define BATTLE_SLOTS 50

/* unit states (word +0x10) */
enum { ST_OK = 0, ST_DEAD = 1, ST_POISON = 2, ST_SLEEP = 3, ST_STONE = 4, ST_FROZEN = 5, ST_SILENCE = 6,
       ST_CHARM = 7, ST_PARALYSIS = 8, ST_9 = 9, ST_HIDDEN = 10, ST_LEVITATE = 11 /* FS2 only: spell 35 */ };

typedef struct {
    /* --- record (STAGE file / runtime 0x7c struct) --- */
    int16_t id, race, level;
    int16_t facing;          /* 0 +y, 1 +x, 2 -x, 3 -y, 4 none */
    int32_t x, y;
    int16_t state, mode;     /* mode: 0 player team, else enemy team / AI class; 7 = object */
    int16_t equip[4];        /* weapon, armour, accessory 1, accessory 2 (ITEM index, 0 = none) */
    /* +0x1c..+0x23: enemies use the first two words as loot item / loot gold;
     * party units use all four as the pack (carried, unequipped items) */
    union {
        struct {
            int16_t loot_item, loot_gold;
        };
        int16_t pack[4];
    };
    int16_t maxhp, hp, maxmp, mp, exp;
    int16_t str, def, wis, mgr, agr;
    int16_t magic[10];       /* learned spell ids */
    int16_t buff[5];         /* STR DEF WIS MGR AGR temporary bonuses */
    int16_t elem_bonus[3];
    int32_t moved, acted, charged, persist;
    char name[16];           /* RACE+0x4e name for named units (Big5) */

    /* --- runtime / presentation --- */
    int used;
    char sprite[32];         /* APD name without extension */
    char variant;            /* letter for CHAR_%02d? sprites */
    int is_char;             /* sprite is CHAR_<race><variant> */
    int hidden;
    int stale_row;           /* another unit of the race was SET_VARIANTed: the shared APD row it points to is freed (0x436722) = invisible until a stance refresh / reload-all */
    int unanimated;          /* SET_VARIANT / RELOAD_SPRITE (0x40cf4f): fresh sprite instance without an animation = invisible until ANIM / PATH / SET_SIDE */
    Apd *apd;
    ApdPlayer anim;
    char anim_base[32];
    /* path walking (op 19 and battle moves) */
    char action[16];
    char path[160];
    int path_len, path_pos;
    int walk_phase;
    int moving;
    /* battle move over a height step (V18, FS1 0x42821a: |height difference * 8| > 0x10 chains JUMP1, JUMP2 (up) / DOWN2 (down), DOWN1) */
    int jump_ok;             /* set by the battle sequencer for its "run" paths */
    int jstage;              /* 0 none, 1 JUMP1 hold, 2 arc, 3 DOWN1 hold; 4 dash leap (battle.c drives joff, jdx / jdy = shadow) */
    Uint32 jt;
    int jdh, jdx, jdy;       /* height step (map units), screen delta src -> dst tile */
    int joff_x, joff_y;      /* pixel offset of the sprite from its tile while the arc runs */
    /* FS2 script effects (SYS 2 / 11 / 13 / 14), see fs2.c */
    int fx_shadow;           /* SYS 2: SYSTEM.APD LARGE.M ground shadow shown */
    int fx_sweat;            /* SYS 11: sweat-drop animation running */
    ApdPlayer fx_sweat_pl;
    int st_kind;             /* status overlay shown above the unit (SYSTEM.APD DEAD / POISON / SLEEP / MUTE / CHARM, 0x435ee0): anim index + 1 */
    ApdPlayer st_pl;
    int dead_hold;           /* revived by the running action: the DEAD overlay and pose stay until the next sprite reload (0x4366a8) */
    int fx_ms;               /* SYS 13/14: sprite dissolve; ms per dither level, 0 = finished */
    Uint32 fx_t0;
    int fx_from, fx_to;      /* dither level 0..8 (0 normal, 8 invisible) */
    int fx_alpha;            /* current level once a dissolve ran; valid when fx_set */
    int fx_set;
    int zprio;               /* SYS 33: draw priority, 0 normal, 1 behind all units, 5 in front of all */
    int dy;                  /* SYS 31: sprite lifted by dy pixels */
    int no_shadow;           /* SYS 39: ground shadow hidden */
    int shadow_anim;         /* FS2 SYS 26: anim index + 1 whose M steps also move the ground shadow (the effect copy carries it) */
    int px_set, px_x, px_y, px_tx, px_ty; /* op 0x26 SPR_OFFSET (0x433a96): sprite feet at screen pixel (px_x, px_y) while the unit stays on tile (px_tx, px_ty) */
} Unit;

/* A script sprite record (field_spawn: race 68, mode 1) has no race row of its own.  FS2 also has a genuine race 68 (CHAR_68A, the
 * EVENT17 boss, stage records with mode 4): only the mode 1 record is the placeholder (V21 b31 trace: the original shows the boss). */
#define UNIT_IS_PLACEHOLDER(u) ((u)->race == 68 && (u)->mode == 1)

typedef struct {
    int nunits; /* highest used index + 1 */
    Unit units[MAX_UNITS];
} Stage;

/* AddUnit semantics (FS.EXE 0x437f3d): frees slots 10-49, keeps party slots
 * (only x, y, facing, state are overwritten for an existing party id), adds
 * new units with stats from RACE + level-ups. Returns units added or -1. */
int stage_load_units(Stage *st, int stage_no);

/* AddUnit for one enemy-team record at runtime (the FS2 spell 82 summon): first free slot 10..49, NULL when none. */
Unit *stage_add_unit(Stage *st, const Unit *t);

/* Clear every slot (new game). */
void stage_clear(Stage *st);

#endif
