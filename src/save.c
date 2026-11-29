#include "save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

#include "exe.h"
#include "res.h"

#define HDR_SIZE 0x194
#define REC_SIZE 0x7c
#define FILE_SIZE (HDR_SIZE + SAVE_NUM_UNITS * REC_SIZE)

static char g_root[1024];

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
    if (u->id >= 10) { /* first 8 bytes of the magic area hold the short name */
        size_t l = strlen(u->name);
        memset(r + 0x38, 0, 8);
        memcpy(r + 0x38, u->name, l < 8 ? l : 8);
    }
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
    if (u->id >= 10) { /* name stored in the magic area; those words are not spell ids */
        memcpy(u->name, r + 0x38, 8);
        u->name[8] = 0;
        for (int i = 0; i < 4; i++)
            u->magic[i] = 0;
    }
    for (int i = 0; i < 5; i++)
        u->buff[i] = get16(r + 0x4c + 2 * i);
    for (int i = 0; i < 3; i++)
        u->elem_bonus[i] = get16(r + 0x56 + 2 * i);
    u->moved = get32(r + 0x5c);
    u->acted = get32(r + 0x60);
    u->charged = get32(r + 0x64);
    u->persist = get32(r + 0x68);
}

static int slot_ok(int slot) { return slot >= 0 && slot < SAVE_SLOTS; }

/* The shipped files are named inconsistently (SAVE00.DAT .. Save13.dat); reuse an existing
 * spelling so case-sensitive file systems do not get duplicates. */
static void slot_path(int slot, char *out, size_t cap)
{
    static const char *fmt[] = {"%sSAVE/SAVE%02d.DAT", "%sSAVE/Save%02d.dat", "%sSAVE/save%02d.dat"};
    for (int i = 0; i < 3; i++) {
        snprintf(out, cap, fmt[i], g_root, slot);
        FILE *f = fopen(out, "rb");
        if (f) {
            fclose(f);
            return;
        }
    }
    snprintf(out, cap, fmt[0], g_root, slot);
}

int save_write(int slot, const SaveGame *s)
{
    if (!slot_ok(slot) || !s || !g_root[0])
        return -1;
    uint8_t *buf = calloc(1, FILE_SIZE);
    if (!buf)
        return -1;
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

    char path[1300], dir[1300];
    snprintf(dir, sizeof dir, "%sSAVE", g_root);
    MKDIR(dir);
    slot_path(slot, path, sizeof path);
    FILE *f = fopen(path, "wb");
    int ok = f && fwrite(buf, 1, FILE_SIZE, f) == FILE_SIZE;
    if (f && fclose(f) != 0)
        ok = 0;
    free(buf);
    return ok ? 0 : -1;
}

static uint8_t *load_slot(int slot, size_t *n, uint32_t *hdr)
{
    char rel[64];
    snprintf(rel, sizeof rel, "SAVE/SAVE%02d.DAT", slot);
    uint8_t *b = res_load(rel, n);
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

int save_slot_info(int slot, char *desc, int cap)
{
    size_t n;
    uint32_t hdr = 0;
    if (!slot_ok(slot) || !desc || cap < 1)
        return -1;
    uint8_t *b = load_slot(slot, &n, &hdr);
    if (!b) {
        snprintf(desc, (size_t)cap, "%2d:   <empty>", slot + 1);
        return 0;
    }
    int ev = get16u(b + 4), turn = get16u(b + 6) + 1;
    if (turn > 999)
        turn = 999;
    const char *title = exe_string_table(0x44e48c, ev);
    snprintf(desc, (size_t)cap, "%2d: Stage%2d:Turn%-3d  %s  %2d/%2d %2d:%02d", slot + 1, ev, turn,
             title ? title : "", get16u(b + 0x3c), get16u(b + 0x40), get16u(b + 0x42), get16u(b + 0x44));
    free(b);
    return 1;
}
