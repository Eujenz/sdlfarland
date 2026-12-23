/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* RACE / ITEM / MAGIC tables (docs/formats/tables.md, docs/engine/battle.md 2.x). */
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "rules.h"

#define RACE_SIZE 0x56
#define ITEM_SIZE 0x38

static uint8_t *g_race, *g_item, *g_magic;
static size_t g_race_sz, g_item_sz, g_magic_sz;
static int g_magic_size = 0x36; /* FS2: 0x40 */
static int g_game = 1;
static int g_loaded; /* game of the loaded tables */
int tables_game(void) { return g_game; }
int generic_id(void) { return g_game == 2 ? 8 : 10; }

int tables_load(int game)
{
    g_game = game == 2 ? 2 : 1;
    if (g_race && g_loaded == g_game)
        return 0;
    /* (V13) a second call for the other game reloads the tables (rules_test checks FS1 and FS2 rules in one process) */
    free(g_race);
    free(g_item);
    free(g_magic);
    g_race = g_item = g_magic = NULL;
    g_loaded = g_game;
    g_magic_size = game == 2 ? 0x40 : 0x36;
    g_race = res_load("DATA/RACE.DAT", &g_race_sz);
    g_item = res_load("DATA/ITEM.DAT", &g_item_sz);
    g_magic = res_load("DATA/MAGIC.DAT", &g_magic_sz);
    return g_race && g_item && g_magic ? 0 : -1;
}

int race_count(void) { return (int)(g_race_sz / RACE_SIZE); }
int item_count(void) { return (int)(g_item_sz / ITEM_SIZE); }
int magic_count(void) { return (int)(g_magic_sz / (size_t)g_magic_size); }

static int rec_w(const uint8_t *base, size_t total, int recsize, int idx, int off)
{
    if (!base || idx < 0 || off < 0 || off + 2 > recsize)
        return 0;
    size_t p = (size_t)idx * (size_t)recsize + (size_t)off;
    if (p + 2 > total)
        return 0;
    return (int16_t)(base[p] | (base[p + 1] << 8));
}

int race_w(int race, int off) { return rec_w(g_race, g_race_sz, RACE_SIZE, race, off); }
int item_w(int item, int off) { return rec_w(g_item, g_item_sz, ITEM_SIZE, item, off); }
int magic_w(int magic, int off) { return rec_w(g_magic, g_magic_sz, g_magic_size, magic, off); }

static void (*g_name_filter)(char *);
void tables_set_name_filter(void (*f)(char *)) { g_name_filter = f; }

static const char *rec_str(const uint8_t *base, size_t total, int recsize, int idx, int off, int maxlen)
{
    static char buf[4][32];
    static int slot;
    if (!base || idx < 0 || (size_t)(idx + 1) * (size_t)recsize > total)
        return "";
    char *b = buf[slot = (slot + 1) & 3];
    int n = maxlen < 31 ? maxlen : 31;
    memcpy(b, base + (size_t)idx * recsize + off, (size_t)n);
    b[n] = 0;
    if (g_name_filter) /* the Shift-JIS tails of the Japanese names (閃電刀 + ード): blank cells in the original (text_cp950_blank) */
        g_name_filter(b);
    return b;
}

const char *race_name(int race) { return rec_str(g_race, g_race_sz, RACE_SIZE, race, 0, 20); }
const char *item_name(int item) { return rec_str(g_item, g_item_sz, ITEM_SIZE, item, 0, 20); }
const char *magic_name(int magic) { return rec_str(g_magic, g_magic_sz, g_magic_size, magic, 0, 20); }
