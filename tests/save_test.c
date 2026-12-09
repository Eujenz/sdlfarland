/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Build: ninja -C build save_test (sources: CMakeLists.txt; tools/check_all.sh runs it)
 * Run: timeout 60 build/save_test.exe [gamedata_FS_dir]   (writes only below out/savetest/, from the checkout root) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "exe.h"
#include "res.h"
#include "save.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void mkdirp(const char *p)
{
    char cmd[512];
    snprintf(cmd, sizeof cmd, "mkdir \"%s\" >nul 2>&1", p);
    (void)system(cmd);
}

static void check_units(const SaveGame *a, const SaveGame *b)
{
    for (int i = 0; i < SAVE_NUM_UNITS; i++) {
        const Unit *x = &a->units[i], *y = &b->units[i];
        CHECK(x->used == y->used);
        if (!x->used) continue;
        CHECK(x->id == y->id && x->race == y->race && x->level == y->level && x->facing == y->facing);
        CHECK(x->x == y->x && x->y == y->y && x->state == y->state && x->mode == y->mode);
        CHECK(memcmp(x->equip, y->equip, sizeof x->equip) == 0);
        CHECK(x->loot_item == y->loot_item && x->loot_gold == y->loot_gold);
        CHECK(x->maxhp == y->maxhp && x->hp == y->hp && x->maxmp == y->maxmp && x->mp == y->mp && x->exp == y->exp);
        CHECK(x->str == y->str && x->def == y->def && x->wis == y->wis && x->mgr == y->mgr && x->agr == y->agr);
        CHECK(memcmp(x->magic, y->magic, sizeof x->magic) == 0);
        CHECK(memcmp(x->buff, y->buff, sizeof x->buff) == 0);
        CHECK(memcmp(x->elem_bonus, y->elem_bonus, sizeof x->elem_bonus) == 0);
        CHECK(x->moved == y->moved && x->acted == y->acted && x->charged == y->charged && x->persist == y->persist);
        /* Unit.name is derived from the race table, not stored in the 0x7c byte record: not part of the round trip */
    }
}

int main(int argc, char **argv)
{
    const char *orig = argc > 1 ? argv[1] : "../gamedata/FS";
    const char *tmp = "out/savetest";
    mkdirp(tmp);

    /* 1. original SAVE dir (read only) */
    res_init(orig);
    save_set_root(orig);
    int used = 0;
    for (int i = 0; i < SAVE_SLOTS; i++) {
        char d[200];
        SaveGame *s = calloc(1, sizeof *s);
        int r = save_slot_info(i, d, sizeof d);
        int rr = save_read(i, s);
        if (r == 1) { used++; printf("orig slot %d: %s\n", i, d); }
        CHECK(r >= 0);
        if (r == 0) CHECK(rr == -1);
        free(s);
    }
    printf("original SAVE dir: %d of %d slots hold data\n", used, SAVE_SLOTS);

    /* 2. synthetic round trip in out/savetest */
    res_init(tmp);
    save_set_root(tmp);
    exe_load(); /* harmless if tmp has no FS.EXE */
    SaveGame *a = calloc(1, sizeof *a), *b = calloc(1, sizeof *b);
    a->event = 7; a->turn = 12; a->bgm = 5; a->gold = 123456;
    for (int i = 0; i < SAVE_NUM_VARS; i++) a->vars[i] = (int16_t)(i * 37 - 200);
    for (int i = 0; i < 12; i++) { a->inv_item[i] = (int16_t)(100 + i); a->inv_count[i] = (int16_t)(i + 1); }
    a->inv_count[11] = 99;
    a->blob_tail[2] = 0x5a;
    for (int i = 0; i < 20; i++) {
        Unit *u = &a->units[i];
        if (i == 12) continue; /* hole */
        u->used = 1; u->id = (int16_t)(i < 9 ? i + 1 : 10 + i); u->race = (int16_t)(i + 3); u->level = (int16_t)(i + 1);
        u->facing = i % 5; u->x = i * 3; u->y = 40 - i; u->state = i % 4; u->mode = i < 9 ? 0 : (int16_t)(i % 7 + 1);
        for (int k = 0; k < 4; k++) u->equip[k] = (int16_t)(i * 4 + k);
        u->loot_item = (int16_t)i; u->loot_gold = (int16_t)(i * 10);
        u->maxhp = 100 + i; u->hp = 90 + i; u->maxmp = 50 + i; u->mp = 40 + i; u->exp = 300 + i;
        u->str = 10 + i; u->def = 20 + i; u->wis = 30 + i; u->mgr = 40 + i; u->agr = 50 + i;
        for (int k = 0; k < 10; k++) u->magic[k] = (int16_t)(k + i);
        for (int k = 0; k < 5; k++) u->buff[k] = (int16_t)(k - 2);
        for (int k = 0; k < 3; k++) u->elem_bonus[k] = (int16_t)(k + 1);
        u->moved = i & 1; u->acted = (i >> 1) & 1; u->charged = i == 5; u->persist = i * 5;
        if (u->id >= 10) { strcpy(u->name, "Orc"); u->magic[0] = u->magic[1] = u->magic[2] = u->magic[3] = 0; }
    }
    int slots[] = {0, 13, 29, 30, 31};
    for (unsigned si = 0; si < sizeof slots / sizeof *slots; si++) {
        int sl = slots[si];
        CHECK(save_write(sl, a) == 0);
        CHECK(save_read(sl, b) == 0);
        CHECK(b->event == a->event && b->turn == a->turn && b->bgm == a->bgm && b->gold == a->gold);
        CHECK(memcmp(b->vars, a->vars, sizeof a->vars) == 0);
        CHECK(memcmp(b->inv_item, a->inv_item, sizeof a->inv_item) == 0);
        CHECK(memcmp(b->inv_count, a->inv_count, sizeof a->inv_count) == 0);
        CHECK(memcmp(b->blob_tail, a->blob_tail, 4) == 0);
        CHECK(b->time[0] >= 2024 && b->time[1] >= 1 && b->time[1] <= 12);
        check_units(a, b);
        char d[200];
        CHECK(save_slot_info(sl, d, sizeof d) == 1);
        printf("slot %d: %s\n", sl, d);
    }
    char d[200];
    CHECK(save_slot_info(5, d, sizeof d) == 0);
    CHECK(save_read(5, b) == -1);
    CHECK(save_write(32, a) == -1 && save_read(-1, b) == -1);
    FILE *f = fopen("out/savetest/SAVE/SAVE00.DAT", "rb");
    long sz = 0;
    if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); fclose(f); }
    CHECK(sz == 0x194 + 50 * 0x7c);
    printf("file size %ld\n", sz);

    /* 3. the FS2 format (header 0x1d4, title, stage, town block): same slots, own directory */
    {
        const char *tmp2 = "out/savetest_fs2";
        mkdirp(tmp2);
        res_init(tmp2);
        save_set_root(tmp2);
        a->fs2 = 1;
        a->stage = 7;
        memcpy(a->title, "\xa4\xa4\xa4\xe5 episode", 12);
        a->turn = 12;
        for (int i = 0; i < SAVE_FS2_TOWN; i++) a->town[i] = (uint8_t)(i * 7 + 3);
        a->town[0] = SAVE_FS2_TOWN; a->town[1] = a->town[2] = a->town[3] = 0; /* the size dword is rewritten by save_write */
        for (unsigned si = 0; si < sizeof slots / sizeof *slots; si++) {
            int sl = slots[si];
            memset(b, 0xAA, sizeof *b);
            CHECK(save_write(sl, a) == 0);
            CHECK(save_read(sl, b) == 0);
            CHECK(b->fs2 == 1);
            CHECK(b->event == a->event && b->turn == a->turn && b->bgm == a->bgm && b->gold == a->gold);
            CHECK(b->stage == a->stage);
            CHECK(memcmp(b->title, a->title, 0x1f) == 0);
            CHECK(memcmp(b->vars, a->vars, sizeof a->vars) == 0);
            CHECK(memcmp(b->inv_item, a->inv_item, sizeof a->inv_item) == 0);
            CHECK(memcmp(b->inv_count, a->inv_count, sizeof a->inv_count) == 0);
            CHECK(memcmp(b->town, a->town, SAVE_FS2_TOWN) == 0);
            CHECK(b->time[0] >= 2024 && b->time[1] >= 1 && b->time[1] <= 12 && b->time[3] >= 1 && b->time[3] <= 31);
            check_units(a, b);
            CHECK(save_slot_info(sl, d, sizeof d) == 1);
            printf("FS2 slot %d: %s\n", sl, d);
        }
        CHECK(save_slot_info(5, d, sizeof d) == 0);
        CHECK(save_read(5, b) == -1);
        /* negative stage (town hub) and a different turn survive */
        a->stage = -1; a->turn = 0;
        CHECK(save_write(3, a) == 0 && save_read(3, b) == 0 && b->stage == -1 && b->turn == 0);
        f = fopen("out/savetest_fs2/SAVE/SAVE00.DAT", "rb");
        sz = 0;
        if (f) { fseek(f, 0, SEEK_END); sz = ftell(f); fclose(f); }
        CHECK(sz == 0x1d4 + 50 * 0x7c + SAVE_FS2_TOWN);
        printf("FS2 file size %ld\n", sz);
        /* the original FS2 SAVE dir (read only): the sibling of the FS1 folder */
        char fs2dir[512];
        size_t ol = strlen(orig);
        if (ol >= 2 && ol < sizeof fs2dir - 2 && !strcmp(orig + ol - 2, "FS")) {
            snprintf(fs2dir, sizeof fs2dir, "%s2", orig);
            res_init(fs2dir);
            save_set_root(fs2dir);
            int used2 = 0;
            for (int i = 0; i < SAVE_SLOTS; i++) {
                SaveGame *g = calloc(1, sizeof *g);
                int r = save_slot_info(i, d, sizeof d);
                int rr = save_read(i, g);
                CHECK(r >= 0);
                if (r == 1) { used2++; CHECK(rr == 0 && g->time[0] >= 1990); } /* any layout: the folder may hold a file of either format */
                if (r == 0) CHECK(rr == -1);
                free(g);
            }
            printf("original FS2 SAVE dir: %d of %d slots hold data\n", used2, SAVE_SLOTS);
        }
    }
    free(a); free(b);
    printf(fails ? "SAVE TEST FAILED (%d of %d checks)\n" : "SAVE TEST OK (%d checks)\n", fails ? fails : checks, checks);
    return fails != 0;
}
