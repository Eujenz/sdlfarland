/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "save.h"
#include "u8file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "exe.h"
#include "res.h"

#define HDR_SIZE 0x194
#define REC_SIZE 0x7c
#define FILE_SIZE (HDR_SIZE + SAVE_NUM_UNITS * REC_SIZE)
#define HDR2_SIZE 0x1d4
#define FILE2_SIZE (HDR2_SIZE + SAVE_NUM_UNITS * REC_SIZE + SAVE_FS2_TOWN)

static char g_root[1024];
static int g_fs2; /* FS2 slot-list wording for empty slots */

void save_set_fs2(int on) { g_fs2 = on; }

void save_set_root(const char *dir)
{
    size_t n = dir ? strlen(dir) : 0;
    if (n == 0 || n >= sizeof(g_root) - 2) {
        g_root[0] = 0;
        return;
    }
    memcpy(g_root, dir, n + 1);
    if (g_root[n - 1] != '/' && g_root[n - 1] != '\\') {
        g_root[n] = '/';
        g_root[n + 1] = 0;
    }
}

static void put16(uint8_t *p, int v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, int32_t v)
{
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}
static uint16_t get16u(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t get16(const uint8_t *p) { return (int16_t)get16u(p); }
static int32_t get32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void unit_to_disk(const Unit *u, uint8_t *r)
{
    memset(r, 0, REC_SIZE);
    if (!u->used || u->id == 0)
        return;
    put16(r + 0x00, u->id);
    put16(r + 0x02, u->race);
    put16(r + 0x04, u->level);
    put16(r + 0x06, u->facing);
    put32(r + 0x08, u->x);
    put32(r + 0x0c, u->y);
    put16(r + 0x10, u->state);
    put16(r + 0x12, u->mode);
    for (int i = 0; i < 4; i++)
        put16(r + 0x14 + 2 * i, u->equip[i]);
    for (int k = 0; k < 4; k++) /* pack / loot (+0x1c..+0x23) */
        put16(r + 0x1c + 2 * k, u->pack[k]);
    put16(r + 0x24, u->maxhp);
    put16(r + 0x26, u->hp);
    put16(r + 0x28, u->maxmp);
    put16(r + 0x2a, u->mp);
    put16(r + 0x2c, u->exp);
    put16(r + 0x2e, u->str);
    put16(r + 0x30, u->def);
    put16(r + 0x32, u->wis);
    put16(r + 0x34, u->mgr);
    put16(r + 0x36, u->agr);
    for (int i = 0; i < 10; i++)
        put16(r + 0x38 + 2 * i, u->magic[i]);
    /* +0x38: spell ids as is (enemies: RACE+0x4e spells, not a name) */
    for (int i = 0; i < 5; i++)
        put16(r + 0x4c + 2 * i, u->buff[i]);
    for (int i = 0; i < 3; i++)
        put16(r + 0x56 + 2 * i, u->elem_bonus[i]);
    put32(r + 0x5c, u->moved);
    put32(r + 0x60, u->acted);
    put32(r + 0x64, u->charged);
    put32(r + 0x68, u->persist);
    /* 0x6c..0x7b: sprite cache id and handles, runtime only -> 0 */
}

static void unit_from_disk(Unit *u, const uint8_t *r)
{
    memset(u, 0, sizeof(*u));
    u->id = get16(r);
    if (u->id == 0)
        return;
    u->used = 1;
    u->race = get16(r + 2);
    u->level = get16(r + 4);
    u->facing = get16(r + 6);
    u->x = get32(r + 8);
    u->y = get32(r + 0xc);
    u->state = get16(r + 0x10);
    u->mode = get16(r + 0x12);
    for (int i = 0; i < 4; i++)
        u->equip[i] = get16(r + 0x14 + 2 * i);
    for (int k = 0; k < 4; k++)
        u->pack[k] = get16(r + 0x1c + 2 * k);
    u->maxhp = get16(r + 0x24);
    u->hp = get16(r + 0x26);
    u->maxmp = get16(r + 0x28);
    u->mp = get16(r + 0x2a);
    u->exp = get16(r + 0x2c);
    u->str = get16(r + 0x2e);
    u->def = get16(r + 0x30);
    u->wis = get16(r + 0x32);
    u->mgr = get16(r + 0x34);
    u->agr = get16(r + 0x36);
    for (int i = 0; i < 10; i++)
        u->magic[i] = get16(r + 0x38 + 2 * i);
    for (int i = 0; i < 5; i++)
        u->buff[i] = get16(r + 0x4c + 2 * i);
    for (int i = 0; i < 3; i++)
        u->elem_bonus[i] = get16(r + 0x56 + 2 * i);
    u->moved = get32(r + 0x5c);
    u->acted = get32(r + 0x60);
    u->charged = get32(r + 0x64);
    u->persist = get32(r + 0x68);
}

static int slot_ok(int slot) { return slot >= 0 && (slot < SAVE_SLOTS || slot == SAVE_SLOT_QUICK); }

/* SAVE/SAVExx.DAT; the port's quick slot (not in the original's list) is SAVE/QUICK.DAT, same format */
static void slot_name(int slot, char *out, size_t cap)
{
    if (slot == SAVE_SLOT_QUICK)
        snprintf(out, cap, "QUICK.DAT");
    else
        snprintf(out, cap, "SAVE%02d.DAT", slot);
}

/* The shipped files are named inconsistently (SAVE00.DAT .. Save13.dat); reuse an existing
 * spelling so case-sensitive file systems do not get duplicates. */
static void slot_path(int slot, char *out, size_t cap)
{
    char rel[32], nm[16];
    slot_name(slot, nm, sizeof nm);
    snprintf(rel, sizeof rel, "SAVE/%s", nm);
    const char *sd = getenv("FARLAND_SAVE_DIR"); /* test aid: saves in this directory instead of <root>/SAVE */
    if (sd && sd[0]) {
        snprintf(out, cap, "%s/%s", sd, nm);
        return;
    }
    if (res_resolve(rel, out, cap) != 0)
        snprintf(out, cap, "%s%s", g_root, rel);
}

int save_complete_flag(int set)
{
    char path[1100];
    if (!set && getenv("FARLAND_TEST_COMPLETE")) /* test aid (V22): the flag without a COMPLETE.FLG in the data dir */
        return 1;
    if (!g_root[0])
        return 0;
    const char *sd = getenv("FARLAND_SAVE_DIR"); /* test aid: the flag goes with the saves, never into the data dir */
    if (sd && sd[0])
        snprintf(path, sizeof path, "%s/COMPLETE.FLG", sd);
    else
        snprintf(path, sizeof path, "%sSAVE/COMPLETE.FLG", g_root);
    if (set) {
        FILE *f = u8_fopen(path, "wb");
        if (f) {
            fputc('1', f);
            fclose(f);
        }
    }
    FILE *f = u8_fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

int save_write(int slot, const SaveGame *s)
{
    if (!slot_ok(slot) || !s || !g_root[0])
        return -1;
    /* test aid (docs/archive/verify): FARLAND_SAVE_MIRROR=1 ("hi": only events 26..50) also keeps every battle-start autosave (slot 30) as slot <event> */
    static uint64_t mirrored; /* events 26..50 go to slots 1..25 (event - 25); only the FIRST slot-30 save of an event (the battle start) is kept; later ones (op 0x35 at `complete`) are not */
    if (slot == SAVE_SLOT_AUTO_SCRIPT && !s->fs2 && s->event > 0 && s->event <= 50 && getenv("FARLAND_SAVE_MIRROR") &&
        (s->event > 25 || strcmp(getenv("FARLAND_SAVE_MIRROR"), "hi") != 0) && !(mirrored & (1ull << s->event))) {
        mirrored |= 1ull << s->event;
        save_write(s->event > 25 ? s->event - 25 : s->event, s);
    }
    size_t fsize = s->fs2 ? FILE2_SIZE : FILE_SIZE;
    uint8_t *buf = calloc(1, fsize);
    if (!buf)
        return -1;
    if (s->fs2) {
        /* FS2 FS.EXE 0x444417: +0 size, +4 episode, +6 title, +0x26 stage, +0x28 Flag[] (i16), +0x5a time,
         * +0x6a bgm, +0x6c gold, +0x70 inventory (80 x 4 + 4), then 50 units, then the town block */
        uint8_t *h = buf;
        put32(h, HDR2_SIZE);
        put16(h + 4, s->event);
        memcpy(h + 6, s->title, 0x1f);
        put16(h + 0x26, s->stage);
        for (int i = 0; i < SAVE_NUM_VARS; i++)
            put16(h + 0x28 + 2 * i, s->vars[i]);
        time_t t2 = time(NULL);
        struct tm *l2 = localtime(&t2);
        if (l2) {
            put16(h + 0x5a, l2->tm_year + 1900);
            put16(h + 0x5c, l2->tm_mon + 1);
            put16(h + 0x5e, l2->tm_wday);
            put16(h + 0x60, l2->tm_mday);
            put16(h + 0x62, l2->tm_hour);
            put16(h + 0x64, l2->tm_min);
            put16(h + 0x66, l2->tm_sec);
        }
        put16(h + 0x6a, s->bgm);
        put32(h + 0x6c, s->gold);
        for (int i = 0; i < SAVE_INV_SLOTS; i++) {
            put16(h + 0x70 + 4 * i, s->inv_item[i]);
            put16(h + 0x72 + 4 * i, s->inv_count[i]);
        }
        put16(h + 0x1b0, s->turn);
        for (int i = 0; i < SAVE_NUM_UNITS; i++)
            unit_to_disk(&s->units[i], buf + HDR2_SIZE + REC_SIZE * i);
        memcpy(buf + HDR2_SIZE + SAVE_NUM_UNITS * REC_SIZE, s->town, SAVE_FS2_TOWN);
        put32(buf + HDR2_SIZE + SAVE_NUM_UNITS * REC_SIZE, SAVE_FS2_TOWN);
        goto write_file;
    }
    put32(buf, HDR_SIZE);
    put16(buf + 4, s->event);
    put16(buf + 6, s->turn);
    for (int i = 0; i < SAVE_NUM_VARS; i++)
        put16(buf + 8 + 2 * i, s->vars[i]);
    time_t t = time(NULL);
    struct tm *lt = localtime(&t);
    if (lt) {
        put16(buf + 0x3a, lt->tm_year + 1900);
        put16(buf + 0x3c, lt->tm_mon + 1);
        put16(buf + 0x3e, lt->tm_wday);
        put16(buf + 0x40, lt->tm_mday);
        put16(buf + 0x42, lt->tm_hour);
        put16(buf + 0x44, lt->tm_min);
        put16(buf + 0x46, lt->tm_sec);
        put16(buf + 0x48, 0);
    }
    put16(buf + 0x4a, s->bgm);
    put32(buf + 0x4c, s->gold);
    for (int i = 0; i < SAVE_INV_SLOTS; i++) {
        put16(buf + 0x50 + 4 * i, s->inv_item[i]);
        put16(buf + 0x52 + 4 * i, s->inv_count[i]);
    }
    memcpy(buf + 0x190, s->blob_tail, 4);
    for (int i = 0; i < SAVE_NUM_UNITS; i++)
        unit_to_disk(&s->units[i], buf + HDR_SIZE + REC_SIZE * i);

write_file:;
    char path[1300], dir[1300];
    if (res_resolve("SAVE", dir, sizeof dir) != 0)
        snprintf(dir, sizeof dir, "%sSAVE", g_root);
    u8_mkdir(dir);
    slot_path(slot, path, sizeof path);
    FILE *f = u8_fopen(path, "wb");
    int ok = f && fwrite(buf, 1, fsize, f) == fsize;
    if (f && fclose(f) != 0)
        ok = 0;
    free(buf);
    return ok ? 0 : -1;
}

static uint8_t *load_slot(int slot, size_t *n, uint32_t *hdr)
{
    char rel[64], nm[16];
    slot_name(slot, nm, sizeof nm);
    snprintf(rel, sizeof rel, "SAVE/%s", nm);
    uint8_t *b = NULL;
    if (getenv("FARLAND_SAVE_DIR") && getenv("FARLAND_SAVE_DIR")[0]) { /* test aid: read from the same directory slot_path writes to */
        char sp[1300];
        slot_path(slot, sp, sizeof sp);
        FILE *tf = u8_fopen(sp, "rb");
        if (tf) {
            fseek(tf, 0, SEEK_END);
            long sz = ftell(tf);
            fseek(tf, 0, SEEK_SET);
            b = malloc(sz > 0 ? (size_t)sz : 1);
            if (b && fread(b, 1, (size_t)sz, tf) == (size_t)sz)
                *n = (size_t)sz;
            else {
                free(b);
                b = NULL;
            }
            fclose(tf);
        }
    } else
        b = res_load(rel, n);
    if (!b)
        return NULL;
    if (*n < 8 || (*hdr = (uint32_t)get32(b)) < 0x50 || *hdr > 0x10000 ||
        *n < (size_t)*hdr + SAVE_NUM_UNITS * REC_SIZE) {
        free(b);
        return NULL;
    }
    return b;
}

int save_read(int slot, SaveGame *s)
{
    size_t n;
    uint32_t hdr = 0;
    if (!slot_ok(slot) || !s)
        return -1;
    uint8_t *b = load_slot(slot, &n, &hdr);
    if (!b)
        return -1;
    if (hdr >= HDR2_SIZE) { /* FS2 layout */
        const uint8_t *h = b;
        memset(s, 0, sizeof(*s));
        s->fs2 = 1;
        s->event = get16u(h + 4);
        memcpy(s->title, h + 6, 0x1f);
        s->stage = get16(h + 0x26);
        for (int i = 0; i < SAVE_NUM_VARS; i++)
            s->vars[i] = get16(h + 0x28 + 2 * i);
        for (int i = 0; i < 8; i++)
            s->time[i] = get16u(h + 0x5a + 2 * i);
        s->bgm = get16(h + 0x6a);
        s->gold = get32(h + 0x6c);
        for (int i = 0; i < SAVE_INV_SLOTS; i++) {
            s->inv_item[i] = get16(h + 0x70 + 4 * i);
            s->inv_count[i] = get16(h + 0x72 + 4 * i);
        }
        s->turn = get16u(h + 0x1b0);
        for (int i = 0; i < SAVE_NUM_UNITS; i++)
            unit_from_disk(&s->units[i], b + hdr + REC_SIZE * i);
        size_t to = (size_t)hdr + SAVE_NUM_UNITS * REC_SIZE;
        if (n >= to + 4) {
            size_t k = n - to < SAVE_FS2_TOWN ? n - to : SAVE_FS2_TOWN;
            memcpy(s->town, b + to, k);
        }
        free(b);
        return 0;
    }
    /* the original copies `hdr` bytes into a 0x194 buffer; shorter headers leave zeros */
    uint8_t h[HDR_SIZE] = {0};
    memcpy(h, b, hdr < HDR_SIZE ? hdr : HDR_SIZE);
    memset(s, 0, sizeof(*s));
    s->event = get16u(h + 4);
    s->turn = get16u(h + 6);
    for (int i = 0; i < SAVE_NUM_VARS; i++)
        s->vars[i] = get16(h + 8 + 2 * i);
    for (int i = 0; i < 8; i++)
        s->time[i] = get16u(h + 0x3a + 2 * i);
    s->bgm = get16(h + 0x4a);
    s->gold = get32(h + 0x4c);
    for (int i = 0; i < SAVE_INV_SLOTS; i++) {
        s->inv_item[i] = get16(h + 0x50 + 4 * i);
        s->inv_count[i] = get16(h + 0x52 + 4 * i);
    }
    memcpy(s->blob_tail, h + 0x190, 4);
    for (int i = 0; i < SAVE_NUM_UNITS; i++)
        unit_from_disk(&s->units[i], b + hdr + REC_SIZE * i);
    free(b);
    return 0;
}

/* the slot's save time as a sortable key (the SYSTEMTIME at +0x3a, FS2 +0x5a, without the weekday), 0 for an empty slot */
uint64_t save_slot_time(int slot)
{
    size_t n;
    uint32_t hdr = 0;
    if (!slot_ok(slot))
        return 0;
    uint8_t *b = load_slot(slot, &n, &hdr);
    if (!b)
        return 0;
    const uint8_t *t = b + (hdr >= HDR2_SIZE ? 0x5a : 0x3a);
    uint64_t k = get16u(t);
    k = k * 13 + get16u(t + 2);
    k = k * 32 + get16u(t + 6);
    k = k * 24 + get16u(t + 8);
    k = k * 60 + get16u(t + 10);
    k = k * 60 + get16u(t + 12);
    k = k * 1000 + get16u(t + 14);
    free(b);
    return k + 1;
}

int save_slot_info(int slot, char *desc, int cap)
{
    size_t n;
    uint32_t hdr = 0;
    if (!slot_ok(slot) || !desc || cap < 1)
        return -1;
    uint8_t *b = load_slot(slot, &n, &hdr);
    if (!b) {
        if (g_fs2) /* 0x460508 "%2d:" + 20 spaces + "not registered" */
            snprintf(desc, (size_t)cap, "%2d:                    \xa5\xbc\xb5n\xbf\xfd", slot + 1);
        else
            snprintf(desc, (size_t)cap, "%2d:         \xa5\xbc\xb5n\xbf\xfd", slot + 1); /* 0x44ef00: "%2d:" + 9 spaces + not-registered text */
        return 0;
    }
    if (hdr >= HDR2_SIZE) {
        /* FS2 list line (dialog proc 0x443b9f): left text, then a TAB and the date column (drawn at x=0x160):
         *   battle (turn field +0x26 >= 0): 0x460528 "%2d: day %2d   Turn%-3d %s"  (turn+1 capped at 999, title +6)
         *   town hub (+0x26 < 0):           0x460544 "%2d: day %2d<town name>   %s", a Shift-JIS leftover (93 FA) before the name shows as a blank cell */
        char t[0x20];
        memcpy(t, b + 6, 0x1f);
        t[0x1f] = 0;
        int ep = get16(b + 4), turn = get16(b + 0x26);
        char left[160];
        if (turn >= 0)
            snprintf(left, sizeof left, "%2d: \xb2\xc4%2d\xa4\xd1   Turn%-3d %s", slot + 1, ep, turn + 1 > 999 ? 999 : turn + 1, t);
        else
            snprintf(left, sizeof left, "%2d: \xb2\xc4%2d\xa4\xd1  \xb6\xf8\xbcw\xc4\xf5\xa7J\xb9" "F   %s", slot + 1, ep, t);
        snprintf(desc, (size_t)cap, "%s\t%2d/%2d %2d:%02d", left, get16u(b + 0x5c), get16u(b + 0x60), get16u(b + 0x62),
                 get16u(b + 0x64));
        free(b);
        return 1;
    }
    int ev = get16u(b + 4), turn = get16u(b + 6) + 1;
    if (turn > 999)
        turn = 999;
    const char *title = exe_string_table(0x44e48c, ev);
    /* 0x44ef10 "%2d: Stage%2d:Turn%-3d  %s"; the original draws the date 0x44ef2c on its own at x = 0x160 (0x43c0d1), which in
     * FS1's narrower list (276 du) would run under the scroll bar: the date stays appended to the line here (owner decision 2026-12-10) */
    snprintf(desc, (size_t)cap, "%2d: Stage%2d:Turn%-3d  %s  %2d/%2d %2d:%02d", slot + 1, ev, turn,
             title ? title : "", get16u(b + 0x3c), get16u(b + 0x40), get16u(b + 0x42), get16u(b + 0x44));
    free(b);
    return 1;
}
