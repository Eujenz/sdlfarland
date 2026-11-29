/* Stage unit placement (DATA/STAGEnnn.DAT, 28-byte records) and the runtime
 * unit list. See docs/formats/stage.md. */
#ifndef FARLAND_STAGE_H
#define FARLAND_STAGE_H

#include <stdint.h>

#include "apd.h"

#define MAX_UNITS 96

typedef struct {
    /* from the file */
    int16_t id, race, level, side;
    int32_t x, y;
    int16_t state, mode;
    int16_t equip[4];
    /* runtime */
    int used;
    int facing;          /* 0 +y, 1 +x, 2 -x, 3 -y, 4 none (STAGE word 3 / op 1F) */
    char sprite[32];     /* APD name without extension */
    char variant;        /* letter for char_NN? sprites, 0 for named sprites */
    int is_char;         /* sprite is CHAR_%02d<variant> of race */
    int hidden;
    Apd *apd;
    ApdPlayer anim;
    char anim_base[32];  /* anim name without F./B. prefix, e.g. "STAND" */
    /* path walking (op 19) */
    char action[16];
    char path[160];
    int path_len, path_pos;
    int walk_phase;
    int moving;
} Unit;

typedef struct {
    int nunits;
    Unit units[MAX_UNITS];
} Stage;

/* Load DATA/STAGEnnn.DAT into st. Returns number of units or -1. */
int stage_load_units(Stage *st, int stage_no);

#endif
