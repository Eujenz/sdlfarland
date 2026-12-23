/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Headless test of src/rules.c against docs/engine/battle.md section 12 (STAGE001, map 01).
 *
 * Run:
 *   build/rules_test ["../extracted/TGL/FS"]
 * No window is opened (video.c is only linked for its BMP helpers).
 * Build: ninja -C build rules_test (sources: CMakeLists.txt). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/res.h"
#include "../src/rules.h"

static int g_fail, g_pass;
#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (cond) {                                       \
            g_pass++;                                     \
        } else {                                          \
            g_fail++;                                     \
            printf("FAIL line %d: ", __LINE__);           \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static Stage st;

static Unit *find_id(int id, int race)
{
    for (int k = 0; k < BATTLE_SLOTS; k++)
        if (st.units[k].used && st.units[k].id == id && (race < 0 || st.units[k].race == race))
            return &st.units[k];
    return NULL;
}

/* Attack with weapon: retry (fresh RNG draws) until the roll gives a hit; fills r. */
static int attack_until_hit(const Map *m, const Unit *a0, const Unit *t0, int dash, Result *r, Unit *att, Unit *tgt)
{
    for (int tries = 0; tries < 2000; tries++) {
        *att = *a0;
        *tgt = *t0;
        Unit *tl[1] = {tgt};
        resolve_action_dash(m, att, 0, tl, 1, r, dash);
        if (r->hit)
            return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "../extracted/TGL/FS";
    if (res_init(dir) != 0 || tables_load(1) != 0) {
        printf("cannot load data from %s\n", dir);
        return 2;
    }
    Map *m = map_load(1);
    if (!m) {
        printf("cannot load map 01\n");
        return 2;
    }
    stage_clear(&st);
    int added = stage_load_units(&st, 1);
    printf("stage 1: %d units, map n=%d\n", added, m->n);
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        Unit *u = &st.units[k];
        if (!u->used)
            continue;
        printf("  slot %2d id %2d race %2d L%d mode %d st %d (%2d,%2d) f%d hp %d/%d mp %d str %d def %d wis %d mgr %d agr %d eq %d,%d,%d,%d\n",
               k, u->id, u->race, u->level, u->mode, u->state, u->x, u->y, u->facing, u->hp, u->maxhp, u->mp, u->str, u->def,
               u->wis, u->mgr, u->agr, u->equip[0], u->equip[1], u->equip[2], u->equip[3]);
    }

    /* ---- RNG ---- */
    rng_seed_default();
    int a = rng(100), b = rng(100);
    rng_seed_default();
    CHECK(rng(100) == a && rng(100) == b, "rng reseed reproducible");
    int seen[3] = {0, 0, 0}, ok = 1;
    for (int i = 0; i < 3000; i++) {
        int v = rng(3);
        if (v < 0 || v > 2)
            ok = 0;
        else
            seen[v]++;
    }
    CHECK(ok && seen[0] > 700 && seen[1] > 700 && seen[2] > 700, "rng(3) covers 0..2 (%d %d %d)", seen[0], seen[1], seen[2]);
    printf("rng first draws after seed: %d %d\n", a, b);

    /* ---- hero stats ---- */
    Unit *hero = find_id(1, 0);
    CHECK(hero != NULL, "hero (id 1, race 0) present");
    if (!hero)
        return 1;
    CHECK(hero->level == 1, "hero level %d", hero->level);
    CHECK(hero->maxhp == 34 && hero->maxmp == 10 && hero->str == 28 && hero->def == 13 && hero->wis == 10 && hero->mgr == 14 &&
              hero->agr == 24,
          "hero stats HP%d MP%d STR%d DEF%d WIS%d MGR%d AGR%d", hero->maxhp, hero->maxmp, hero->str, hero->def, hero->wis, hero->mgr,
          hero->agr);
    printf("hero equip: weapon %d (%s) armour %d (%s)\n", hero->equip[0], item_name(hero->equip[0]), hero->equip[1],
           item_name(hero->equip[1]));
    CHECK(unit_atk(hero) == 33, "hero atk %d (expect 33)", unit_atk(hero));
    CHECK(unit_dfn(hero) == 19, "hero def total %d (expect 19)", unit_dfn(hero));

    /* ---- imp: base + growth, noise bounds (statistical over many units) ---- */
    Unit *imp = find_id(10, 34);
    CHECK(imp != NULL, "imp (id 10, race 34) present");
    if (!imp)
        return 1;
    printf("imp equip: weapon %d (%s)\n", imp->equip[0], item_name(imp->equip[0]));
    {
        Unit t;
        memset(&t, 0, sizeof t);
        t.id = 10;
        t.race = 34;
        t.level = 1;
        t.mode = 2;
        unit_init_stats(&t);
        CHECK(t.maxhp == 31 && t.str == 23 && t.def == 18 && t.agr == 21 && t.maxmp == 4 && t.wis == 6 && t.mgr == 8,
              "imp L1 HP%d MP%d STR%d DEF%d WIS%d MGR%d AGR%d", t.maxhp, t.maxmp, t.str, t.def, t.wis, t.mgr, t.agr);
        /* noise stays within +-(L-1) around base + (L-1)*growth */
        int worst = 0, any = 0;
        for (int L = 2; L <= 12; L++) {
            for (int rep = 0; rep < 40; rep++) {
                memset(&t, 0, sizeof t);
                t.id = 10;
                t.race = 34;
                t.level = (int16_t)L;
                t.mode = 2;
                unit_init_stats(&t);
                int vals[7] = {t.maxhp, t.maxmp, t.str, t.def, t.wis, t.mgr, t.agr};
                for (int s = 0; s < 7; s++) {
                    int expect = race_w(34, 0x16 + 4 * s) + (L - 1) * race_w(34, 0x18 + 4 * s);
                    int dev = vals[s] - expect;
                    if (dev < 0)
                        dev = -dev;
                    if (dev > worst)
                        worst = dev;
                    if (dev)
                        any = 1;
                    CHECK(dev <= L - 1, "noise L%d stat %d dev %d", L, s, dev);
                }
                CHECK(t.hp == t.maxhp && t.mp == t.maxmp && t.exp == (L - 1) * 100, "L%d hp/mp/exp init", L);
            }
        }
        CHECK(any, "noise actually occurs for mode != 0");
        printf("imp noise: worst deviation over L2..12 = %d\n", worst);
        /* party member (mode 0): no noise */
        memset(&t, 0, sizeof t);
        t.id = 1;
        t.race = 0;
        t.level = 5;
        t.mode = 0;
        unit_init_stats(&t);
        CHECK(t.maxhp == race_w(0, 0x16) + 4 * race_w(0, 0x18) && t.str == race_w(0, 0x1e) + 4 * race_w(0, 0x20),
              "party level-up is noise-free");
        printf("hero L5 learned magic:");
        for (int k = 0; k < 10; k++)
            printf(" %d", t.magic[k]);
        printf("\n");
        t.level = 40;
        unit_level_up(&t, 0);
        printf("hero L40 learned magic:");
        for (int k = 0; k < 10; k++)
            printf(" %d", t.magic[k]);
        printf("\n");
        CHECK(t.magic[0] != 0, "party learns spells by level");
        /* RACE+0x4e is empty for races 0/34/51 in this data set, so the name copy cannot be asserted. */
    }

    /* ---- damage ---- */
    {
        /* find two adjacent tiles of equal height, hero at A facing +x, imp at B facing -x */
        int ax = -1, ay = -1;
        for (int y = 0; y < m->n && ax < 0; y++)
            for (int x = 0; x + 1 < m->n; x++) {
                MapCell *c1 = map_cell(m, x, y), *c2 = map_cell(m, x + 1, y);
                if (c1 && c2 && c1->height == c2->height && c1->attr0 == 0 && c2->attr0 == 0) {
                    ax = x;
                    ay = y;
                    break;
                }
            }
        CHECK(ax >= 0, "found equal-height adjacent tiles");
        Unit h = *hero, e = *imp;
        h.x = ax; h.y = ay; h.facing = 1; h.charged = 0;
        e.x = ax + 1; e.y = ay; e.facing = 2; e.charged = 0;
        e.hp = e.maxhp = 31; e.state = 0;
        for (int k = 0; k < 5; k++) { h.buff[k] = 0; e.buff[k] = 0; }
        /* imp has race stats of an L1 noise-free imp for the numbers in section 12 */
        e.str = 23; e.def = 18; e.agr = 21; e.maxmp = e.mp = 4; e.wis = 6; e.mgr = 8;
        int chance_crit = hit_chance(&h, &e, 3, 0), chance_dodge = hit_chance(&e, &h, 3, 0);
        printf("crit chance %d%% (expect 3), dodge chance %d%% (expect 2)\n", chance_crit, chance_dodge);
        CHECK(chance_crit == 3 && chance_dodge == 2, "hit chances %d %d", chance_crit, chance_dodge);

        Result r;
        Unit att, tgt;
        /* from the front: attacker facing == defender facing ^ 3 -> no facing modifier */
        int got = 0, got_crit = 0;
        for (int tries = 0; tries < 4000 && !(got && got_crit); tries++) {
            if (!attack_until_hit(m, &h, &e, 0, &r, &att, &tgt))
                break;
            if (!r.crit && !got) {
                CHECK(r.value == 15 && tgt.hp == 16, "hero->imp front damage %d hp %d (expect 15 / 16)", r.value, tgt.hp);
                got = 1;
            }
            if (r.crit && !got_crit) {
                CHECK(r.value == 27, "crit damage %d (expect 27)", r.value);
                got_crit = 1;
            }
        }
        CHECK(got, "saw a plain hit");
        /* dash crit pre-set */
        attack_until_hit(m, &h, &e, 1, &r, &att, &tgt);
        printf("dash attack: value %d crit %d (expect 27)\n", r.value, r.crit);
        CHECK(r.crit == 1 && r.value == 27, "dash crit damage %d", r.value);
        /* V23 / V5: the odds of the weapon rolls, measured over many attacks (FS.EXE 0x4066b6 crit = HitRoll(att, tgt, 3), 0x40673a dodge =
         * HitRoll(tgt, att, 3), no dodge against states 1 4 5 3 8): P(crit and hit) = pc (1 - pd), P(miss) = pd (target not disabled). */
        {
            static const struct { const char *name; int face_e, state_e, agr_h, agr_e; } cfg[] = {
                {"behind, A/D = 4", 1, 0, 80, 20}, {"front, A/D = 8", 2, 0, 160, 20}, {"side, A/D = 3", 0, 0, 60, 20},
                {"frozen target, A/D = 3", 2, 5, 60, 20}, {"front, D/A = 3: dodge 9", 2, 0, 20, 60}};
            for (size_t c = 0; c < sizeof cfg / sizeof cfg[0]; c++) {
                Unit ha = h, eb = e;
                ha.agr = (int16_t)cfg[c].agr_h;
                eb.agr = (int16_t)cfg[c].agr_e;
                for (int k = 0; k < 5; k++) { ha.buff[k] = 0; eb.buff[k] = 0; }
                for (int k = 0; k < 4; k++) { ha.equip[k] = 0; eb.equip[k] = 0; }
                eb.facing = (int16_t)cfg[c].face_e;
                eb.state = (int16_t)cfg[c].state_e;
                eb.hp = eb.maxhp = 3000;
                int pc = hit_chance(&ha, &eb, 3, 0), pd = unit_disabled(&eb) ? 0 : hit_chance(&eb, &ha, 3, 0);
                if (pc > 100) pc = 100;
                if (pd > 100) pd = 100;
                rng_set(1234, 5678, 9012);
                int N = 40000, ncrit = 0, nmiss = 0;
                for (int k = 0; k < N; k++) {
                    Unit a2 = ha, t2 = eb;
                    Unit *tl3[1] = {&t2};
                    Result r3;
                    memset(&r3, 0, sizeof r3);
                    r3.hit = 1;
                    resolve_action_dash(m, &a2, 0, tl3, 1, &r3, 0);
                    ncrit += r3.crit;
                    nmiss += !r3.hit;
                }
                double ec = pc / 100.0 * (1 - pd / 100.0), em = pd / 100.0, fc = (double)ncrit / N, fm = (double)nmiss / N;
                printf("weapon odds %-26s: crit %d%% -> %.3f (expect %.3f), dodge %d%% -> %.3f (expect %.3f)\n", cfg[c].name, pc, fc, ec, pd, fm, em);
                CHECK(fc > ec - 0.012 && fc < ec + 0.012 && fm > em - 0.012 && fm < em + 0.012, "weapon odds %s: crit %.3f (expect %.3f) miss %.3f (expect %.3f)",
                      cfg[c].name, fc, ec, fm, em);
            }
        }
        /* three hits in a row and EXP */
        Unit imp3 = e;
        Unit *tl[1] = {&imp3};
        Result rr[3];
        Unit hh = h;
        int exp_total = 0, vals[3];
        for (int k = 0; k < 3; k++) {
            for (int tries = 0; tries < 2000; tries++) {
                Unit save_t = imp3, save_h = hh;
                resolve_action_dash(m, &hh, 0, tl, 1, &rr[k], 0);
                if (rr[k].hit && !rr[k].crit)
                    break;
                imp3 = save_t;
                hh = save_h;
            }
            vals[k] = rr[k].value;
            exp_total += exp_for_results(&hh, &rr[k], 1);
        }
        printf("3 hits: %d %d %d exp %d (expect 15 15 1 / 30), imp state %d hp %d\n", vals[0], vals[1], vals[2], exp_total,
               imp3.state, imp3.hp);
        CHECK(vals[0] == 15 && vals[1] == 15 && vals[2] == 1 && imp3.state == 1, "3-hit sequence");
        CHECK(exp_total == 30, "EXP for 3 hits = %d (expect 7+7+16 = 30)", exp_total);
        CHECK(battle_lost(&st) == 0 && battle_won(&st) == 0, "stage not won/lost at start");
        Unit lvl = hh;
        int gained = unit_gain_exp(&lvl, 100);
        CHECK(gained == 1 && lvl.level == 2 && lvl.hp == lvl.maxhp && lvl.maxhp >= 34 + race_w(0, 0x18) - 1 && lvl.maxhp <= 34 + race_w(0, 0x18) + 1, "level gain %d -> L%d", gained, lvl.level);

        /* imp -> hero */
        Unit i2 = e, h2 = h;
        i2.facing = 2; h2.facing = 1;
        int okk = attack_until_hit(m, &i2, &h2, 0, &r, &att, &tgt);
        CHECK(okk && !r.crit && r.value == 6, "imp->hero damage %d (expect 6)", r.value);
        printf("imp->hero damage %d (expect 6), atk %d def %d\n", r.value, unit_atk(&i2), unit_dfn(&h2));
        /* behind: +25% and 2x on rolls (the attacker faces the target, the target faces the same way) */
        i2.facing = (int16_t)dir_between(i2.x, i2.y, h2.x, h2.y); h2.facing = i2.facing;
        for (int tries = 0; tries < 2000; tries++) {
            tgt = h2;
            att = i2;
            Unit *tl2[1] = {&tgt};
            resolve_action(m, &att, 0, tl2, 1, &r);
            if (r.hit && !r.crit)
                break;
        }
        printf("imp->hero from behind: %d (6*125/100 = 7)\n", r.value);
        CHECK(r.value == 7, "behind damage %d", r.value);
        /* V37: the behind / side multiplier takes the direction from the attacker to THIS target (0x4044ed), not the attacker's
         * facing (they differ for the side tiles of an arc weapon): attacker facing elsewhere, target turned away -> still behind */
        h2.facing = (int16_t)dir_between(i2.x, i2.y, h2.x, h2.y);
        i2.facing = (int16_t)((h2.facing + 1) & 3);
        for (int tries = 0; tries < 2000; tries++) {
            tgt = h2;
            att = i2;
            Unit *tl2[1] = {&tgt};
            resolve_action(m, &att, 0, tl2, 1, &r);
            if (r.hit && !r.crit)
                break;
        }
        CHECK(r.value == 7, "behind by position, attacker facing elsewhere: damage %d (expect 7)", r.value);
    }

    /* ---- movement on map 01 ---- */
    {
        int hx = hero->x, hy = hero->y;
        Reach rc;
        reach_build(&rc, m, &st, hero);
        int cnt = 0, bad = 0;
        for (int y = 0; y < rc.n; y++)
            for (int x = 0; x < rc.n; x++) {
                if (reach_ok(&rc, x, y) && !(x == hx && y == hy)) {
                    cnt++;
                    for (int k = 0; k < BATTLE_SLOTS; k++) {
                        Unit *o = &st.units[k];
                        if (o->used && o != hero && o->mode != 7 && o->x == x && o->y == y)
                            bad++;
                    }
                }
            }
        printf("hero at (%d,%d): %d reachable tiles (excluding own)\n", hx, hy, cnt);
        CHECK(bad == 0, "no reachable tile occupied (%d)", bad);
        CHECK(cnt > 0, "some tiles reachable");
        /* ASCII render around the hero */
        int x0 = hx - 12, x1 = hx + 12, y0 = hy - 8, y1 = hy + 8;
        printf("reach grid (@ hero, # enemy/other unit, o chest, digits = remaining budget/4 hex-ish, . blocked, ' ' no cell):\n");
        for (int y = y0; y <= y1; y++) {
            printf("  y%2d ", y);
            for (int x = x0; x <= x1; x++) {
                char ch = ' ';
                const MapCell *c = map_cell(m, x, y);
                if (c) {
                    int v = x >= 0 && y >= 0 && x < rc.n && y < rc.n ? rc.remain[y * rc.n + x] : -1;
                    ch = v >= 1 ? (char)('0' + (v > 29 ? 9 : v / 4)) : '.';
                    if (v >= 1 && reach_ok(&rc, x, y) == 0)
                        ch = '!';
                }
                for (int k = 0; k < BATTLE_SLOTS; k++) {
                    Unit *o = &st.units[k];
                    if (o->used && o->x == x && o->y == y)
                        ch = o == hero ? '@' : (o->mode == 7 ? 'o' : '#');
                }
                putchar(ch);
            }
            putchar('\n');
        }
        /* path check */
        int px = -1, py = -1, best = 0;
        for (int y = 0; y < rc.n; y++)
            for (int x = 0; x < rc.n; x++)
                if (reach_ok(&rc, x, y) && rc.remain[y * rc.n + x] > 0 && (30 - rc.remain[y * rc.n + x]) > best && !(x == hx && y == hy)) {
                    best = 30 - rc.remain[y * rc.n + x];
                    px = x;
                    py = y;
                }
        char dirs[256];
        int len = px >= 0 ? reach_path(&rc, m, hero, px, py, dirs, sizeof dirs) : -1;
        int wx = hx, wy = hy;
        for (int k = 0; k < len; k++) {
            static const int DXX[4] = {0, 1, -1, 0}, DYY[4] = {1, 0, 0, -1};
            wx += DXX[(int)dirs[k]];
            wy += DYY[(int)dirs[k]];
        }
        printf("farthest tile (%d,%d) cost %d, path length %d, walks to (%d,%d)\n", px, py, best, len, wx, wy);
        CHECK(len > 0 && wx == px && wy == py, "path ends at destination");
        reach_free(&rc);

        /* budget arithmetic from section 12: road (terrain 1) cost 4 -> 7 tiles; terrain 3 cost 6 -> 4 tiles */
        int c1 = race_w(0, 0x3e + 2 * 1), c3 = race_w(0, 0x3e + 2 * 3);
        int n1 = 0, n3 = 0;
        for (int rem = 30 - c1; rem >= 1; rem -= c1)
            n1++;
        n1++; /* first step already counted by the initial subtraction */
        n1 = 0;
        for (int tot = c1; 30 - tot >= 1; tot += c1)
            n1++;
        for (int tot = c3; 30 - tot >= 1; tot += c3)
            n3++;
        printf("hero cost terrain1=%d terrain3=%d -> %d road tiles, %d terrain-3 tiles\n", c1, c3, n1, n3);
        CHECK(n1 == 7 && n3 == 4, "budget tiles %d / %d", n1, n3);

        /* synthetic empty-world check on the real map: walk along a straight stretch of terrain-1 cells */
        Stage solo;
        stage_clear(&solo);
        solo.units[0] = *hero;
        Reach r2;
        reach_build(&r2, m, &solo, &solo.units[0]);
        int c2cnt = 0, max_cost = 0;
        for (int y = 0; y < r2.n; y++)
            for (int x = 0; x < r2.n; x++)
                if (reach_ok(&r2, x, y) && !(x == hx && y == hy)) {
                    c2cnt++;
                    if (30 - r2.remain[y * r2.n + x] > max_cost)
                        max_cost = 30 - r2.remain[y * r2.n + x];
                }
        printf("hero alone: %d reachable tiles (max cost %d)\n", c2cnt, max_cost);
        CHECK(max_cost <= 29, "max cost within budget");
        reach_free(&r2);
    }

    /* ---- weapon target lists, hostility ---- */
    {
        Unit *tl[MAX_TARGETS];
        int found = 0;
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            Unit *e = &st.units[k];
            if (!e->used || e->mode == 0 || e->mode == 7)
                continue;
            CHECK(units_hostile(hero, e) && units_hostile(e, hero), "hero hostile to enemy id %d", e->id);
            Unit h = *hero;
            h.x = e->x - 1;
            h.y = e->y;
            h.facing = 1;
            Stage s2 = st;
            for (int q = 0; q < BATTLE_SLOTS; q++)
                if (s2.units[q].used && s2.units[q].mode == 0)
                    s2.units[q].used = 0;
            int n = weapon_targets_from(m, &s2, &h, h.x, h.y, tl, MAX_TARGETS);
            int nh = weapon_hit_list(m, &s2, &h, e->x, e->y, tl, MAX_TARGETS);
            if (n >= 1 && nh >= 1)
                found++;
            break;
        }
        CHECK(found == 1, "weapon target list finds adjacent enemy");
        CHECK(!units_hostile(hero, hero), "unit not hostile to itself");
    }

    /* ---- spells / items / status ---- */
    {
        Unit w = *hero;
        w.state = 0;
        w.hp = 10;
        Unit *tl[1] = {&w};
        Result r;
        resolve_action(m, hero, 1000 + 1, tl, 1, &r); /* ITEM 1 = herb */
        CHECK(r.value < 0 && w.hp > 10, "herb heals (value %d hp %d)", r.value, w.hp);
        w.state = 2;
        w.persist = 100;
        int dmg = status_tick(&w);
        CHECK(dmg == 34 / 10 + 1 && w.persist == 90, "poison tick %d persist %d", dmg, w.persist);
        round_reset(&st);
        CHECK(hero->moved == 0 && hero->acted == 0, "round reset flags");
    }

    /* ---- V15: FS1 item cases (FS1 0x404502.. / byte table 0x40735d) and charge skill ---- */
    {
        Unit u = *hero, a = *hero;
        Unit *ul[1] = {&u};
        Result q;
        u.maxhp = 100; u.maxmp = 50; u.hp = 10; u.mp = 50; u.state = 5;
        memset(&q, 0, sizeof q);
        resolve_action(m, &a, 1000 + 183, ul, 1, &q); /* FS1 183: full heal, state := 0 whatever it was */
        CHECK(u.state == 0 && u.hp == 100 && u.mp == 50 && q.value == -90, "FS1 item 183 (st %d hp %d v %d)", u.state, u.hp, q.value);
        u.hp = 10; u.maxhp = 100;
        memset(&q, 0, sizeof q);
        resolve_action(m, &a, 1000 + 175, ul, 1, &q); /* FS1 175: heals 5 first, then max HP +5 */
        CHECK(u.maxhp == 105 && u.hp == 15 && q.value == RES_HP_UP, "FS1 item 175 (mhp %d hp %d)", u.maxhp, u.hp);
        u.str = 40;
        memset(&q, 0, sizeof q);
        resolve_action(m, &a, 1000 + 177, ul, 1, &q);
        CHECK(u.str == 45 && q.value == RES_STR_UP, "FS1 item 177 STR +5 (%d)", u.str);
        u.state = 1; u.hp = 0;
        memset(&q, 0, sizeof q);
        resolve_action(m, &a, 1000 + 6, ul, 1, &q); /* FS1 6 has no revive code: a dead target is a miss */
        CHECK(q.value == RES_MISS && u.state == 1, "FS1 item 6 on a dead unit misses");
        a.charged = 0;
        memset(&q, 0, sizeof q);
        {
            Unit *al[1] = {&a};
            resolve_action(m, &a, 63, al, 1, &q); /* FS1 63 charges the caster; FS1 14 / 54 are plain damage skills */
        }
        CHECK(a.charged == 1 && q.value == RES_STATUS, "FS1 spell 63 charges (%d)", a.charged);
    }

    /* ---- spell shapes and targets against the original's own code (docs/engine/battle.md 7.6 / 7.7), FS1, flat ground ---- */
    {
        Map *fm = map_load(1);
        CHECK(fm != NULL, "flat map");
        if (fm) {
            for (int i = 0; i < fm->n * fm->n; i++)
                if (map_cell(fm, i % fm->n, i / fm->n)) {
                    MapCell *c = map_cell(fm, i % fm->n, i / fm->n);
                    c->height = 0;
                    c->attr0 = c->attr1 = 0;
                }
            Stage s2;
            memset(&s2, 0, sizeof s2);
            s2.nunits = BATTLE_SLOTS;
            Unit *c = &s2.units[0], *e1 = &s2.units[10], *e2 = &s2.units[11];
            int cx = fm->n / 2, cy = fm->n / 2;
            *c = *hero;
            c->x = cx; c->y = cy; c->facing = 0; c->state = 0; c->level = 30;
            *e1 = *c; e1->id = 10; e1->mode = 2; e1->x = cx - 2;
            *e2 = *e1; e2->x = cx - 4;
            int mx = magic_w(62, 0x20);
            CHECK(spell_castable(fm, c, 62, cx - 1, cy) && spell_castable(fm, c, 62, cx + 1, cy) && spell_castable(fm, c, 62, cx, cy - 1) &&
                      spell_castable(fm, c, 62, cx, cy + 1), "a line spell can be aimed in all four directions");
            CHECK(spell_castable(fm, c, 62, cx - (mx - 1), cy) && !spell_castable(fm, c, 62, cx - mx, cy), "the last tile of a line is not marked");
            Unit *t[MAX_TARGETS];
            int n = spell_hit_list(fm, &s2, c, 62, cx - 4, cy, t, MAX_TARGETS);
            CHECK(n == 1 && t[0] == e1, "62 ends at its first target (%d)", n);
            CHECK(spell_area(fm, &s2, c, 62, cx - 4, cy, cx - 2, cy) && !spell_area(fm, &s2, c, 62, cx - 4, cy, cx - 3, cy), "62: marks up to the target");
            n = spell_hit_list(fm, &s2, c, 60, cx - 1, cy, t, MAX_TARGETS);
            CHECK(n == 2 && t[0] == e1 && t[1] == e2, "60 hits the whole line, nearest first (%d)", n);
            CHECK(spell_hit_list(fm, &s2, c, 60, cx + 1, cy, t, MAX_TARGETS) == 0 && spell_has_entry(fm, &s2, c, 60, cx + 1, cy),
                  "60 can be cast on an empty line");
            CHECK(!spell_has_entry(fm, &s2, c, 62, cx + 1, cy), "62 cannot");
            map_cell(fm, cx - 1, cy)->height = 1;
            CHECK(spell_hit_list(fm, &s2, c, 60, cx - 1, cy, t, MAX_TARGETS) == 0, "60 stops at a height change");
            CHECK(spell_hit_list(fm, &s2, c, 62, cx - 1, cy, t, MAX_TARGETS) == 0, "62 stops at a higher tile");
            CHECK(spell_castable(fm, c, 4, cx, cy) && !spell_castable(fm, c, 4, cx + 1, cy), "a spell around the caster has no tile to choose");
            CHECK(spell_area(fm, &s2, c, 4, cx, cy, cx, cy) && spell_hit_list(fm, &s2, c, 4, cx, cy, t, MAX_TARGETS) == 1, "4: the diamond, one enemy within 3");
            /* 71 thaws a frozen target, then damages it */
            Result q;
            memset(&q, 0, sizeof q);
            e1->state = 5;
            t[0] = e1;
            resolve_action(fm, c, 71, t, 1, &q);
            CHECK(e1->state != 5, "71 thaws (state %d)", e1->state);
            map_free(fm);
        }
    }

    /* ---- V13 (docs/archive/verify/v13-fs2-targeted-spells.md): FS2 data - support EXP of every non-damage entry, spell 35 = levitate ---- */
    {
        char d2[1100];
        size_t ld = strlen(dir);
        snprintf(d2, sizeof d2, "%s", argc > 2 ? argv[2] : dir);
        if (argc <= 2 && ld >= 2 && !strcmp(dir + ld - 2, "FS"))
            snprintf(d2 + ld, sizeof d2 - ld, "2");
        const Map *m2 = m; /* the FS1 map is only read for tile heights (weapons); spells do not need one */
        if (res_init(d2) == 0 && tables_load(2) == 0) {
            Unit a, t, e;
            Result r, rs[3];
            memset(&a, 0, sizeof a);
            a.used = 1; a.id = 3; a.race = 2; a.level = 12; a.mode = 0; a.maxhp = a.hp = 60; a.maxmp = a.mp = 99;
            a.str = a.def = a.wis = a.mgr = a.agr = 50; a.x = 5; a.y = 5;
            t = a;
            t.id = 2; t.race = 0; t.level = 2; t.maxhp = 40; t.hp = 10; t.x = 6;
            Unit *tl[1] = {&t};
            memset(&r, 0, sizeof r);
            resolve_action(m2, &a, 35, tl, 1, &r);
            CHECK(t.state == ST_LEVITATE && t.hp == 10 && r.value == RES_LEVITATE && t.persist == 12 * 5 + 20,
                  "FS2 spell 35 levitates (state %d hp %d value %x persist %d)", t.state, t.hp, r.value, t.persist);
            memset(&r, 0, sizeof r);
            resolve_action(m2, &a, 35, tl, 1, &r);
            CHECK(r.value == RES_MISS && t.state == ST_LEVITATE, "levitate on a levitating unit misses");
            t.state = 0;
            t.race = 4; /* RACE+0x3e != 99 */
            CHECK(race_w(4, 0x3e) != 99 && race_w(0, 0x3e) == 99, "FS2 race table (4: %d, 0: %d, game %d)", race_w(4, 0x3e), race_w(0, 0x3e), tables_game());
            memset(&r, 0, sizeof r);
            resolve_action(m2, &a, 35, tl, 1, &r);
            CHECK(r.value != RES_LEVITATE && t.state == 0, "levitate needs RACE+0x3e == 99 (value %x state %d)", r.value, t.state);
            t.race = 0;
            t.state = ST_LEVITATE;
            t.persist = 72;
            status_tick(&t);
            CHECK(t.persist == 52, "levitate tick: persist -20 (%d)", t.persist);
            /* EXP: FS.EXE 0x403846..0x403a85: every entry with value != 0 that is not a numeric enemy result earns the support bonus */
            memset(rs, 0, sizeof rs);
            rs[0].target = &t; rs[0].value = RES_STR_UP;
            CHECK(exp_for_results(&a, rs, 1) == 7, "buff on a friend: 7 EXP (%d)", exp_for_results(&a, rs, 1));
            rs[1].target = &t; rs[1].value = RES_LEVITATE;
            rs[2].target = &t; rs[2].value = -5;
            CHECK(exp_for_results(&a, rs, 3) == 7 + 3 + 1, "support bonus 7, 3, 1 (%d)", exp_for_results(&a, rs, 3));
            rs[0].value = 0;
            CHECK(exp_for_results(&a, rs, 1) == 0, "value 0 earns nothing");
            e = a;
            e.id = 8; e.race = 10; e.mode = 1; e.maxhp = 100; e.hp = 100; e.level = 12;
            rs[0].target = &e; rs[0].value = RES_MISS;
            CHECK(exp_for_results(&a, rs, 1) == 7, "missed / status message on an enemy: support bonus 7 (%d)", exp_for_results(&a, rs, 1));
            rs[0].value = RES_STATUS;
            CHECK(exp_for_results(&a, rs, 1) == 7, "status message on an enemy: 7 (%d)", exp_for_results(&a, rs, 1));
            rs[0].value = 20;
            CHECK(exp_for_results(&a, rs, 1) >= 1 && exp_for_results(&a, rs, 1) != 7 + 0x7fff, "numeric enemy result: damage EXP (%d)",
                  exp_for_results(&a, rs, 1));
            /* ---- V15: self-centred spells (FS2) ---- */
            {
                Unit u = a, v = a;
                Unit *vl[1] = {&v};
                Result q;
                v.hp = 33; v.state = 0;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &u, 82, vl, 1, &q);
                CHECK(v.hp == 33 && v.state == 0 && q.value == RES_STATUS, "FS2 82 changes nothing, message only (hp %d st %d v %x)", v.hp, v.state, q.value);
                static const int charge_ids[3] = {14, 54, 63};
                for (int ci = 0; ci < 3; ci++) {
                    int id = charge_ids[ci];
                    u.charged = 0;
                    memset(&q, 0, sizeof q);
                    vl[0] = &u;
                    resolve_action(m2, &u, id, vl, 1, &q);
                    CHECK(u.charged == 1 && q.value == RES_STATUS, "FS2 charge skill %d sets charged (%d, v %x)", id, u.charged, q.value);
                }
                /* STR buff: new = min(buff + str / 10 + 1, str / 4) in FS2 (DEF / MGR / AGR keep str / 2) */
                v = a;
                v.str = 80; v.def = 80; v.buff[0] = 15; v.buff[1] = 15;
                vl[0] = &v;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &u, 3, vl, 1, &q);
                CHECK(v.buff[0] == 20 && q.value == RES_STR_UP, "FS2 spell 3: STR buff capped at str / 4 (%d)", v.buff[0]);
                memset(&q, 0, sizeof q);
                resolve_action(m2, &u, 33, vl, 1, &q);
                CHECK(v.buff[1] == 24, "FS2 spell 33: DEF buff 15 + 9 = 24 under the str / 2 cap (%d)", v.buff[1]);
                v.def = 40; v.buff[1] = 15;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &u, 33, vl, 1, &q);
                CHECK(v.buff[1] == 20, "FS2 spell 33: DEF buff capped at def / 2 (%d)", v.buff[1]);
            }
            /* ---- V15: item cases (FS2 0x4049e3 / byte table 0x407ac3) ---- */
            {
                Unit u = a;
                u.maxhp = 100; u.maxmp = 50;
                Unit *ul[1] = {&u};
                Result q;
                /* item 6: heals 10 first, then the message is well / miss by the state, the state is cleared either way */
                u.hp = 10; u.mp = 50; u.state = 3;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1006, ul, 1, &q);
                CHECK(q.value == RES_WELL && u.state == 0 && u.hp == 20, "item 6 cures sleep + heals 10 (v %x st %d hp %d)", q.value, u.state, u.hp);
                u.state = 1; u.hp = 0;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1006, ul, 1, &q);
                CHECK(q.value == RES_MISS && u.state == 1 && u.hp == 0, "item 6 on a dead unit misses (no exemption)");
                /* item 7 revives (+0x34 == 1) and cures sleep, not poison */
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1007, ul, 1, &q);
                CHECK(u.state == 0 && u.hp == 20 && q.value == RES_WELL, "item 7 revives with 20 HP (st %d hp %d)", u.state, u.hp);
                u.state = 2;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1007, ul, 1, &q);
                CHECK(q.value == RES_MISS && u.state == 2, "item 7 misses poison");
                /* FS2 155 / 156 / 157..160: heal first, then +5 on max HP / max MP / STR..MGR; 163 clears any state */
                u.state = 0; u.hp = 10; u.maxhp = 100;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1155, ul, 1, &q);
                CHECK(u.maxhp == 105 && u.hp == 100 && q.value == RES_HP_UP, "item 155: heal to the old max, then max HP +5 (mhp %d hp %d)", u.maxhp, u.hp);
                u.str = 50;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1157, ul, 1, &q);
                CHECK(u.str == 55 && q.value == RES_STR_UP, "item 157: STR +5 (%d)", u.str);
                u.state = 5; u.hp = 10;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1163, ul, 1, &q);
                CHECK(u.state == 0 && u.hp > 10 && q.value < 0, "item 163 clears any state, keeps the heal value (st %d v %d)", u.state, q.value);
                /* an MP-only potion reports its heal as a plain negative number */
                u.hp = 100; u.mp = 10;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1161, ul, 1, &q);
                CHECK(u.mp == 40 && q.value == -30, "MP potion 161: value -30 (mp %d v %d)", u.mp, q.value);
                /* item 2 (+0x34 == 2): poison -> well, anything else -> miss */
                u.state = 2;
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1002, ul, 1, &q);
                CHECK(u.state == 0 && q.value == RES_WELL, "item 2 cures poison");
                memset(&q, 0, sizeof q);
                resolve_action(m2, &a, 1002, ul, 1, &q);
                CHECK(q.value == RES_MISS, "item 2 on a healthy unit misses");
            }
            /* ---- V16 (docs/archive/verify/v16-levitate-shadow.md): levitation in the reach flood.  The original was compared cell by cell in 15 cases
             * (tools/origtrace/v16reach.py / v16port.py); here the same rules on a synthetic 11 x 11 map ---- */
            {
                enum { N = 11 };
                static MapCell mc[N * N];
                static MapCell *mg[N * N];
                static Map sm;
                static Stage ss;
                memset(&sm, 0, sizeof sm);
                memset(mc, 0, sizeof mc);
                sm.n = N;
                sm.w = sm.h = 6;
                sm.ox = 3000;
                sm.oy = 3000;
                sm.world_w = sm.world_h = 100000;
                sm.grid = mg;
                for (int y = 0; y < N; y++)
                    for (int x = 0; x < N; x++) {
                        MapCell *c = &mc[y * N + x];
                        c->x = (int16_t)x;
                        c->y = (int16_t)y;
                        c->terrain = 1;
                        mg[y * N + x] = c;
                    }
                mc[5 * N + 6].height = 20; /* (6,5): a 20 high ledge, the climb limit of race 0 is 4 */
                mc[5 * N + 4].attr1 = 1;   /* (4,5): water: no entry, terrain forced to 0 (cost 99) */
                Unit h;
                memset(&h, 0, sizeof h);
                h.used = 1; h.id = 1; h.race = 0; h.mode = 0; h.x = 5; h.y = 5;
                CHECK(race_w(0, 0x3e) == 99 && race_w(0, 0x40) == 5 && race_w(0, 0x3a) == 4, "FS2 race 0: terrain 0 cost %d, terrain 1 cost %d, climb %d",
                      race_w(0, 0x3e), race_w(0, 0x40), race_w(0, 0x3a));
                CHECK(unit_item_effect(&h, 11) == 0 && !unit_levitating(&h), "plain unit is not levitating");
                Reach rc;
                memset(&ss, 0, sizeof ss);
                ss.units[0] = h;
                ss.nunits = 1;
                /* state 0: ledge and water are out of reach, the flat tile behind is 5 away */
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[5 * N + 6] < 0 && rc.remain[5 * N + 4] < 0 && rc.remain[6 * N + 5] == 25, "state 0: ledge %d, water %d, flat %d",
                      rc.remain[5 * N + 6], rc.remain[5 * N + 4], rc.remain[6 * N + 5]);
                reach_free(&rc);
                /* state 11: unlimited climb (and drop), but NOT the water */
                ss.units[0].state = ST_LEVITATE;
                CHECK(unit_levitating(&ss.units[0]), "state 11 on a ground race levitates");
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[5 * N + 6] == 25 && rc.remain[5 * N + 4] < 0, "state 11: ledge %d (25), water %d (unreachable)", rc.remain[5 * N + 6],
                      rc.remain[5 * N + 4]);
                reach_free(&rc);
                /* ... and back down: a unit on the ledge reaches the flat ground, state 0 does not */
                ss.units[0].x = 6;
                ss.units[0].y = 5;
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[5 * N + 5] == 25, "state 11: drop from the ledge %d", rc.remain[5 * N + 5]);
                reach_free(&rc);
                ss.units[0].state = 0;
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[5 * N + 5] < 0, "state 0 cannot drop 20 (%d)", rc.remain[5 * N + 5]);
                reach_free(&rc);
                ss.units[0].x = 5;
                ss.units[0].y = 5;
                /* an effect-11 item (accessory 126): same height rules, and terrain 0 costs what terrain 1 costs: the water is crossable */
                ss.units[0].equip[2] = 126;
                CHECK(unit_item_effect(&ss.units[0], 11) && unit_levitating(&ss.units[0]), "item 126 has effect 11");
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[5 * N + 6] == 25 && rc.remain[5 * N + 4] == 25, "item 11: ledge %d, water %d (both 25)", rc.remain[5 * N + 6],
                      rc.remain[5 * N + 4]);
                reach_free(&rc);
                /* an effect-10 item (accessory 96, not levitating): every step costs 1 less */
                ss.units[0].equip[2] = 96;
                CHECK(unit_item_effect(&ss.units[0], 10) && !unit_levitating(&ss.units[0]), "item 96 has effect 10");
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(rc.remain[6 * N + 5] == 26 && rc.remain[7 * N + 5] == 22 && rc.remain[5 * N + 6] < 0, "item 10: flat %d (26) %d (22), ledge %d",
                      rc.remain[6 * N + 5], rc.remain[7 * N + 5], rc.remain[5 * N + 6]);
                reach_free(&rc);
                ss.units[0].equip[2] = 0;
                /* zone of control: a hostile unit next to a tile makes it a dead end (remain 1); a levitating unit has none */
                Unit en;
                memset(&en, 0, sizeof en);
                en.used = 1; en.id = 20; en.race = 0; en.mode = 6; en.x = 5; en.y = 9; en.hp = en.maxhp = 30;
                ss.units[1] = en;
                ss.nunits = 2;
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                int zoc_a = rc.remain[8 * N + 5], zoc_b = rc.remain[7 * N + 5];
                reach_free(&rc);
                ss.units[0].state = ST_LEVITATE;
                reach_build(&rc, &sm, &ss, &ss.units[0]);
                CHECK(zoc_a == 1 && zoc_b == 20 && rc.remain[8 * N + 5] == 15, "ZOC: next to the enemy %d (1), two away %d (20); levitating %d (15)", zoc_a, zoc_b,
                      rc.remain[8 * N + 5]);
                reach_free(&rc);
                /* a flier (race 4, terrain 0 cost 4) is no ground race: state 11 changes nothing for it */
                ss.units[0].race = 4;
                CHECK(!unit_levitating(&ss.units[0]), "race 4 (RACE+0x3e == 4) never levitates");
                /* levitate (spell 35) on a unit that carries an effect-11 item misses (0x40587b..0x40588d) */
                Unit lv = h, caster = h;
                caster.id = 3; caster.race = 2; caster.level = 12; caster.mp = 99;
                lv.id = 2; lv.x = 6; lv.equip[2] = 126;
                Unit *tl2[1] = {&lv};
                Result r2;
                memset(&r2, 0, sizeof r2);
                resolve_action(m2, &caster, 35, tl2, 1, &r2);
                CHECK(r2.value == RES_MISS && lv.state == 0, "levitate on a unit with an effect-11 item misses (value %x state %d)", r2.value, lv.state);
            }
        } else
            printf("FS2 data not available at %s: V13 checks skipped\n", d2);
    }

    /* ---- V23 / V5: HitRoll (FS1 0x4074f4, FS2 0x407c47) and MagicHit (0x40780b) probability, read off the disassembly ----
     *   p = max(base, 1); target in {1 3 4 5 8} (FS2 also 9): p *= 3; else attacker facing == target facing (from behind): p *= 2;
     *   else facing != target facing ^ 3 (from the side): p += p / 2 (front: unchanged); chance = max(1, p * A / D), success = rand(100) < chance,
     *   A / D = AGR (weapon) or WIS + AGR / MGR + AGR (MagicHit), each with the buff word and the four equipment slots. */
    {
        Unit a, d;
        memset(&a, 0, sizeof a);
        memset(&d, 0, sizeof d);
        a.agr = 40; d.agr = 20; a.wis = 30; d.mgr = 10;
        a.facing = 1;
        struct { int face_d, state_d, base, magic, expect; const char *what; } t[] = {
            {2, 0, 3, 0, 6, "front 3"},      {1, 0, 3, 0, 12, "behind 3"},    {0, 0, 3, 0, 8, "side 3"},      {2, 4, 3, 0, 18, "stone 3 (x3)"},
            {1, 5, 3, 0, 18, "frozen from behind: x3 only"},                  {2, 1, 3, 0, 18, "dead x3"},    {2, 3, 3, 0, 18, "sleep x3"},
            {2, 8, 3, 0, 18, "paralysis x3"}, {2, 2, 3, 0, 6, "poison: no change"}, {2, 6, 3, 0, 6, "silence: no change"},
            {2, 9, 3, 0, tables_game() == 2 ? 18 : 6, "state 9: x3 in FS2 only (FS2 0x407cb8), plain in FS1"},
            {2, 0, 20, 0, 40, "front 20"},   {1, 0, 20, 0, 80, "behind 20"}, {2, 5, 20, 0, 120, "disabled 20 (no clamp at 100)"},
            {2, 0, 0, 0, 2, "base 0 -> 1"},  {2, 0, -5, 0, 2, "base < 1 -> 1"},
            {2, 0, 30, 1, 70, "magic: (wis + agr) / (mgr + agr) = 70 / 30"}, {1, 0, 30, 1, 140, "magic behind"}, {2, 5, 30, 1, 210, "magic disabled"}};
        for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
            d.facing = (int16_t)t[i].face_d;
            d.state = (int16_t)t[i].state_d;
            int got = hit_chance(&a, &d, t[i].base, t[i].magic);
            CHECK(got == t[i].expect, "hit_chance %s: %d (expect %d)", t[i].what, got, t[i].expect);
        }
        /* truncation of p * A / D and the floor of 1 */
        d.facing = 2; d.state = 0;
        a.agr = 7; d.agr = 20;
        CHECK(hit_chance(&a, &d, 3, 0) == 1, "21 / 20 truncates to 1");
        d.facing = 1;
        CHECK(hit_chance(&a, &d, 3, 0) == 2, "behind 6 * 7 / 20 = 2");
        d.facing = 0;
        CHECK(hit_chance(&a, &d, 3, 0) == 1, "side 4 * 7 / 20 = 1");
        a.agr = -50; d.facing = 2;
        CHECK(hit_chance(&a, &d, 3, 0) == 1, "a non-positive attacker agility floors at 1");
        a.agr = 20; a.buff[4] = 20; d.agr = 20; d.buff[4] = 0;
        CHECK(hit_chance(&a, &d, 3, 0) == 6, "buff word +0x54 counts in A (40 / 20)");
        a.buff[4] = 0; a.agr = 40; d.buff[4] = 20; d.agr = 0;
        CHECK(hit_chance(&a, &d, 3, 0) == 6, "buff word +0x54 counts in D (40 / 20)");
    }

    printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    map_free(m);
    return g_fail ? 1 : 0;
}
