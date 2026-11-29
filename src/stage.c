#include "stage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"

static int16_t rd16s(const uint8_t *p)
{
    return (int16_t)(p[0] | (p[1] << 8));
}

static int32_t rd32s(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

int stage_load_units(Stage *st, int stage_no)
{
    char path[64];
    snprintf(path, sizeof(path), "DATA/STAGE%03d.DAT", stage_no);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    memset(st, 0, sizeof(*st));
    if (!buf)
        return -1;
    int n = (int)(sz / 28);
    if (n > MAX_UNITS)
        n = MAX_UNITS;
    for (int k = 0; k < n; k++) {
        const uint8_t *q = buf + 28 * k;
        Unit *u = &st->units[k];
        u->id = rd16s(q + 0);
        u->race = rd16s(q + 2);
        u->level = rd16s(q + 4);
        u->side = rd16s(q + 6);
        u->x = rd32s(q + 8);
        u->y = rd32s(q + 12);
        u->state = rd16s(q + 16);
        u->mode = rd16s(q + 18);
        for (int e = 0; e < 4; e++)
            u->equip[e] = rd16s(q + 20 + 2 * e);
        u->used = 1;
        u->facing = u->side;
    }
    st->nunits = n;
    free(buf);
    return n;
}
