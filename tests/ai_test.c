/* Headless AI test: prints every enemy plan of the first enemy phase of stage 1.
 * Build (from port/, MSYS2 UCRT64 shell, PATH=/c/msys64/ucrt64/bin:$PATH):
 *   gcc -std=c99 -Wall -Wextra -Isrc tests/ai_test.c src/ai.c src/rules.c src/stage.c src/tables.c src/map.c src/res.c src/video.c src/apd.c src/clock.c -o out/ai_test.exe $(pkg-config --cflags --libs sdl2)
 * Run: out/ai_test.exe [GAME_DIR]   (default: C:/Users/USER/Documents/Farland Saga/extracted/TGL/FS)
 * Units are moved to their planned tile (and flagged moved/acted) so later enemies see them; no damage is resolved. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "res.h"
#include "rules.h"

static int g_bad;

#define CHECK(c, ...)            \
    do {                         \
        if (!(c)) {              \
            g_bad++;             \
            printf("  !! ");     \
            printf(__VA_ARGS__); \
            printf("\n");        \
        }                        \
    } while (0)

static void describe(const Stage *st, const Unit *u, const AiPlan *p)
{
    printf("slot %2d id %2d race %2d (%s) mode %d L%d hp %d (%d,%d) face %d -> ", (int)(u - st->units), u->id, u->race,
           race_name(u->race), u->mode, u->level, u->hp, u->x, u->y, u->facing);
    if (p->dest_x == u->x && p->dest_y == u->y)
        printf("stay");
    else
        printf("move (%d,%d)", p->dest_x, p->dest_y);
    if (p->action == 0)
        printf(", weapon at (%d,%d)", p->target_x, p->target_y);
    else if (p->action > 0)
        printf(", magic %d at (%d,%d)", p->action, p->target_x, p->target_y);
    else
        printf(", no action, face %d", p->face);
    printf("\n");
}

static int nearest_party(const Stage *st, const Unit *u, int x, int y)
{
    int best = 999;
    for (int k = 0; k < BATTLE_SLOTS && k < st->nunits; k++) {
        const Unit *o = &st->units[k];
        if (!o->used || o->id == 0 || !units_hostile(u, o) || o->state == 1)
            continue;
        int d = abs(o->x - x) + abs(o->y - y);
        if (d < best)
            best = d;
    }
    return best;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "C:/Users/USER/Documents/Farland Saga/extracted/TGL/FS";
    if (res_init(dir) != 0) {
        printf("res_init failed: %s\n", dir);
        return 2;
    }
    if (tables_load(1) != 0) {
        printf("tables_load failed\n");
        return 2;
    }
    Map *m = map_load(1);
    if (!m) {
        printf("map_load failed\n");
        return 2;
    }
    static Stage st;
    stage_clear(&st);
    int added = stage_load_units(&st, 1);
    printf("stage 1: %d units added, map %dx%d (n=%d)\n", added, m->w, m->h, m->n);
    for (int k = 0; k < BATTLE_SLOTS && k < st.nunits; k++) {
        const Unit *u = &st.units[k];
        if (u->used && u->id)
            printf("  slot %2d id %2d race %2d mode %d L%d hp %d/%d at (%d,%d) weapon %d\n", k, u->id, u->race, u->mode,
                   u->level, u->hp, u->maxhp, u->x, u->y, u->equip[0]);
    }

    for (int k = 0; k < BATTLE_SLOTS && k < st.nunits; k++)
        st.units[k].moved = st.units[k].acted = 0; /* a fresh stage leaves them set; cleared at the phase change */
    printf("\n== first enemy phase ==\n");
    for (int k = 0; k < BATTLE_SLOTS && k < st.nunits; k++) {
        Unit *u = &st.units[k];
        if (!ai_unit_eligible(&st, u) || unit_disabled(u))
            continue;
        for (int step = 0; step < 4; step++) { /* 0x40a320 replays a unit while only one flag changed */
            AiPlan p;
            int mb = u->moved, ab = u->acted;
            int before = nearest_party(&st, u, u->x, u->y);
            int rc = ai_plan(m, &st, u, &p);
            CHECK(rc == 0, "ai_plan failed");
            if (rc)
                break;
            printf("[%d] ", step);
            describe(&st, u, &p);

            /* plausibility / consistency checks against the rules */
            Reach r;
            reach_build(&r, m, &st, u);
            CHECK((p.dest_x == u->x && p.dest_y == u->y) || reach_ok(&r, p.dest_x, p.dest_y), "destination unreachable");
            if (p.action == 0) {
                Unit *t[MAX_TARGETS];
                int n = weapon_targets_from(m, &st, u, p.dest_x, p.dest_y, t, MAX_TARGETS), hit = 0;
                for (int i = 0; i < n; i++)
                    hit |= t[i]->x == p.target_x && t[i]->y == p.target_y;
                CHECK(hit, "weapon target not attackable from the destination");
            }
            reach_free(&r);
            if (p.action != 0 && p.dest_x != u->x)
                CHECK(nearest_party(&st, u, p.dest_x, p.dest_y) <= before || u->mode == 5 || u->moved,
                      "mover did not approach (%d -> %d)", before, nearest_party(&st, u, p.dest_x, p.dest_y));

            /* apply */
            if (p.dest_x != u->x || p.dest_y != u->y) {
                u->x = p.dest_x;
                u->y = p.dest_y;
                u->moved = 1;
            }
            if (p.action >= 0)
                u->acted = 1;
            if (p.action > 0) {
                int c = magic_w(p.action, 0x16);
                u->mp = (int16_t)(u->mp - (c < 0 ? -c : c));
            }
            if (p.action < 0)
                u->facing = (int16_t)p.face;
            if (!ai_rerun_needed(mb, ab, u))
                break;
        }
        u->moved = u->acted = 1;
    }
    printf("\n%s (%d check failures)\n", g_bad ? "FAIL" : "OK", g_bad);
    map_free(m);
    return g_bad ? 1 : 0;
}
