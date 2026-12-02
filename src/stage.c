/* SPDX-License-Identifier: GPL-3.0-or-later */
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
