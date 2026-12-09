/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "stage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "rules.h"

static int16_t rd16s(const uint8_t *p)
{
    return (int16_t)(p[0] | (p[1] << 8));
}

static int32_t rd32s(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

void stage_clear(Stage *st)
{
    memset(st, 0, sizeof(*st));
    st->nunits = MAX_UNITS;
}

static Unit *free_slot(Stage *st, int lo, int hi)
{
    for (int k = lo; k < hi; k++)
        if (!st->units[k].used)
            return &st->units[k];
    return NULL;
}

int stage_load_units(Stage *st, int stage_no)
{
    char path[64];
    snprintf(path, sizeof(path), "DATA/STAGE%03d.DAT", stage_no);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    st->nunits = MAX_UNITS;
    /* free enemy-side slots and script sprites; party slots survive */
    for (int k = PARTY_SLOTS; k < MAX_UNITS; k++)
        memset(&st->units[k], 0, sizeof(Unit));
    if (!buf)
        return -1;
    int added = 0;
    int n = (int)(sz / 28);
    for (int k = 0; k < n; k++) {
        const uint8_t *q = buf + 28 * k;
        Unit t;
        memset(&t, 0, sizeof(t));
        t.id = rd16s(q + 0);
        t.race = rd16s(q + 2);
        t.level = rd16s(q + 4);
        t.facing = rd16s(q + 6);
        t.x = rd32s(q + 8);
        t.y = rd32s(q + 12);
        t.state = rd16s(q + 16);
        t.mode = rd16s(q + 18);
        t.equip[0] = rd16s(q + 20);
        t.equip[1] = rd16s(q + 22);
        /* words 12/13 are loot item / loot gold; accessories start empty */
        t.loot_item = rd16s(q + 24);
        t.loot_gold = rd16s(q + 26);

        Unit *u = NULL;
        if (t.mode == 0) {
            for (int s = 0; s < PARTY_SLOTS; s++)
                if (st->units[s].used && st->units[s].id == t.id) {
                    u = &st->units[s];
                    break;
                }
            if (u) {
                u->x = t.x;
                u->y = t.y;
                u->facing = t.facing;
                u->state = t.state;
                u->moved = u->acted = 1;
                u->apd = NULL;
                added++;
                continue;
            }
            u = free_slot(st, 0, PARTY_SLOTS);
        } else {
            u = free_slot(st, PARTY_SLOTS, BATTLE_SLOTS);
        }
        if (!u) {
            fprintf(stderr, "stage %d: no free slot for unit %d\n", stage_no, t.id);
            break;
        }
        *u = t;
        u->used = 1;
        if (u->race >= 0 && u->race < race_count() && u->mode != 7)
            unit_init_stats(u);
        u->moved = u->acted = 1;
        added++;
    }
    free(buf);
    return added;
}

/* AddUnit (FS2 0x43f94c, called by the spell 82 summon 0x4251d1) for an enemy-team record: first free slot in 10..49, stats rebuilt from
 * RACE + level-ups with noise, moved / acted flags 1.  `t` carries id, race, level, facing, x, y, state, mode, equip, loot. */
Unit *stage_add_unit(Stage *st, const Unit *t)
{
    if (t->mode == 0)
        return NULL;
    Unit *u = free_slot(st, PARTY_SLOTS, BATTLE_SLOTS);
    if (!u)
        return NULL;
    memset(u, 0, sizeof(*u));
    u->id = t->id;
    u->race = t->race;
    u->level = t->level;
    u->facing = t->facing;
    u->x = t->x;
    u->y = t->y;
    u->state = t->state;
    u->mode = t->mode;
    u->equip[0] = t->equip[0];
    u->equip[1] = t->equip[1];
    u->loot_item = t->loot_item;
    u->loot_gold = t->loot_gold;
    u->used = 1;
    if (u->race >= 0 && u->race < race_count() && u->mode != 7)
        unit_init_stats(u);
    u->moved = u->acted = 1;
    return u;
}
