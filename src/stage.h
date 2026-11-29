/* Stage unit placement (DATA/STAGEnnn.DAT, 28-byte records) and the runtime
 * unit list. See docs/formats/stage.md. */
#ifndef FARLAND_STAGE_H
#define FARLAND_STAGE_H

#include <stdint.h>

#include "apd.h"

#define MAX_UNITS 64

typedef struct {
    /* from the file */
    int16_t id, race, level, side;
    int32_t x, y;
    int16_t state, mode;
    int16_t equip[4];
    /* runtime */
    int alive;
    int facing;      /* 0..3, see unit_facing_* */
    Apd *apd;
    ApdPlayer anim;
} Unit;

typedef struct {
    int nunits;
    Unit units[MAX_UNITS];
} Stage;

/* Load DATA/STAGEnnn.DAT into st. Returns number of units or -1. */
int stage_load_units(Stage *st, int stage_no);

#endif
