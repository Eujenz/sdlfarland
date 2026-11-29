/* Test aid: load slot <from>, raise every party unit to level N, optionally override spell lists,
 * write slot <to>.
 * Build: gcc -std=c99 -Wall -Isrc -DSDL_MAIN_HANDLED $(pkg-config --cflags sdl2) -o out/boost_save.exe tests/boost_save.c src/save.c src/rules.c src/tables.c src/map.c src/res.c src/exe.c src/video.c src/apd.c $(pkg-config --libs sdl2)
 * Run: out/boost_save.exe <game dir> [level=35] [from=30] [to=29] ["slot:m1,m2,.." ...]
 * (a "slot:list" argument replaces that party slot's spell list and maxes its MP) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "exe.h"
#include "res.h"
#include "rules.h"
#include "save.h"

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    int lvl = argc > 2 ? atoi(argv[2]) : 35, from = argc > 3 ? atoi(argv[3]) : 30, to = argc > 4 ? atoi(argv[4]) : 29;
    res_init(argv[1]);
    save_set_root(argv[1]);
    exe_load();
    tables_load(1);
    SaveGame *s = calloc(1, sizeof *s);
    if (save_read(from, s)) { printf("read fail\n"); return 1; }
    for (int i = 0; i < PARTY_SLOTS; i++) {
        Unit *u = &s->units[i];
        if (u->mode != 0 || u->level <= 0) continue;
        while (u->level < lvl) { u->level++; unit_level_up(u, 0); }
        u->exp = getenv("BOOST_EXP_NEAR") ? (int16_t)(u->level * 100 - 5) : 0; /* BOOST_EXP_NEAR: next hit levels up */
        for (int a = 5; a < argc; a++) {
            char *c = argv[a];
            if (atoi(c) != i || !strchr(c, ':')) continue;
            c = strchr(c, ':') + 1;
            for (int k = 0; k < 10; k++) u->magic[k] = 0;
            for (int k = 0; k < 10 && *c; k++) {
                u->magic[k] = (int16_t)atoi(c);
                while (*c && *c != ',') c++;
                if (*c == ',') c++;
            }
            u->maxmp = u->mp = 999;
        }
        printf("unit %d id %d race %d lvl %d hp %d mp %d magic:", i, u->id, u->race, u->level, u->maxhp, u->maxmp);
        for (int k = 0; k < 10; k++) printf(" %d", u->magic[k]);
        printf("\n");
    }
    if (save_write(to, s)) { printf("write fail\n"); return 1; }
    return 0;
}
