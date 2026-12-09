/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Bar / number boundary test.  Renders every bar drawer of the game into an offscreen surface and measures the pixels:
 *   - the battle HUD unit panel (bui_unit_panel): HP and MP, FS1 0x436d31 / FS2 0x43ea2e;
 *   - the roster rows (ui.c roster_draw): HP and MP, FS1 0x43b586;
 *   - the EXP meter (bui_exp_dialog): 3 px per percent of the level, capped at 300.
 * The original's rule for the strips: the lit strip is min(value, 150) px long, over a track of min(max, 150) px (a value above the max
 * shows a lit strip longer than the track).  For each value pair {0, 1, half, max, 149, 150, 151, 300, value > max, max = 0} the lit
 * and the track length are read back from the pixels (colours taken from the drawer's own full / empty renders, so no sheet
 * coordinates are assumed) and compared.  The "%3d/%3d" fields of the roster stat page and of the unit dialogs (big and small) are
 * checked at 999/999 to stay inside their boxes.
 * Usage: bar_test <game dir> [--fs2]    (SDL_VIDEODRIVER=offscreen; the dir holds BMP/, DATA/)
 * Build: ninja -C build bar_test (sources: CMakeLists.txt). Output: `bar-test: N checks, F fail` + one line per failure. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "bui.h"
#include "clock.h"
#include "exe.h"
#include "game.h"
#include "res.h"
#include "rules.h"
#include "save.h"
#include "text.h"
#include "trace.h"
#include "ui.h"
#include "video.h"

static int g_checks, g_fail, g_game_no;
static Game g_gm;
static SDL_Surface *g_s;

#define FAIL(...) do { g_fail++; printf(__VA_ARGS__); printf("\n"); } while (0)

static uint32_t px(const SDL_Surface *s, int x, int y)
{
    if (x < 0 || y < 0 || x >= s->w || y >= s->h)
        return 0xDEAD;
    return ((const uint32_t *)((const uint8_t *)s->pixels + (size_t)y * (size_t)s->pitch))[x] & 0xFFFFFFu;
}

static SDL_Surface *dup(SDL_Surface *s)
{
    return SDL_ConvertSurface(s, s->format, 0);
}

static void clear(void) { SDL_FillRect(g_s, NULL, 0xFF204020u); }

static int clampv(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }

typedef struct {
    int hp, mhp, mp, mmp;
} Vals;

/* ---- the drawers --------------------------------------------------------------------------------------------- */
static Unit g_unit;

static void unit_set(const Vals *v)
{
    memset(&g_unit, 0, sizeof g_unit);
    g_unit.used = 1;
    g_unit.id = 1;
    g_unit.race = 1;
    g_unit.level = 1;
    g_unit.hp = (int16_t)v->hp;
    g_unit.maxhp = (int16_t)v->mhp;
    g_unit.mp = (int16_t)v->mp;
    g_unit.maxmp = (int16_t)v->mmp;
}

static SDL_Surface *draw_hud(const Vals *v)
{
    clear();
    unit_set(v);
    bui_unit_panel(g_s, &g_unit, 0, 400);
    return g_s;
}

static SDL_Surface *draw_roster(const Vals *v)
{
    clear();
    unit_set(v);
    g_gm.field.stage.units[0] = g_unit;
    UiScreen *s = ui_roster_open(&g_gm);
    ui_draw(s, &g_gm, g_s, 0);
    ui_close(s);
    return g_s;
}

/* ---- measuring ----------------------------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    SDL_Surface *(*draw)(const Vals *v);
    int hp_band[2], mp_band[2]; /* y ranges the HP / MP bar lies in */
    int xmin, xmax;             /* x range of the bars */
} Drawer;

typedef struct {
    SDL_Surface *lit, *trk; /* renders with the bar full / empty-with-track */
    int x0, y, ncols, valid;
} Bar;

/* find the bar of one band from the difference between an all-zero render and a full one */
static void find_bar(Bar *b, const Drawer *d, const int band[2], int is_mp, SDL_Surface *base)
{
    Vals full = {150, 150, 150, 150}, track = {0, 150, 0, 150};
    SDL_Surface *a = dup(d->draw(&full));
    SDL_Surface *t = dup(d->draw(&track));
    int x0 = 9999, x1 = -1, y0 = 9999, y1 = -1;
    (void)is_mp;
    for (int y = band[0]; y < band[1]; y++)
        for (int x = d->xmin; x < d->xmax; x++)
            if (px(a, x, y) != px(base, x, y)) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    b->lit = a;
    b->trk = t;
    b->valid = x1 >= 0;
    b->x0 = x0;
    b->ncols = 170;
    /* a row where the lit and the track strips differ on most columns */
    int best = -1, bestn = -1;
    for (int y = y0; y <= y1 && b->valid; y++) {
        int n = 0;
        for (int x = x0; x < x0 + 150; x++)
            n += px(a, x, y) != px(t, x, y);
        if (n > bestn) {
            bestn = n;
            best = y;
        }
    }
    b->y = best;
}

/* lit / track lengths read from row b->y: leading columns equal to the lit render, then those equal to the track render */
static void measure(const Bar *b, SDL_Surface *img, int *lit, int *trk)
{
    int x = 0;
    while (x < b->ncols && px(img, b->x0 + x, b->y) == px(b->lit, b->x0 + x, b->y) && px(b->lit, b->x0 + x, b->y) != px(b->trk, b->x0 + x, b->y))
        x++;
    *lit = x;
    while (x < b->ncols && px(img, b->x0 + x, b->y) == px(b->trk, b->x0 + x, b->y) && px(b->lit, b->x0 + x, b->y) != px(b->trk, b->x0 + x, b->y))
        x++;
    *trk = x - *lit;
}

static const int PAIRS[][2] = {{0, 100}, {1, 100}, {50, 100}, {100, 100}, {149, 300}, {150, 300}, {151, 300}, {300, 300}, {120, 100},
                               {5, 0},   {0, 0},   {149, 149}, {150, 150}, {151, 151}, {300, 150}, {1, 1},     {75, 150}};

static void check_pair(const Drawer *d, const char *what, const Bar *b, int is_mp, const int pair[2])
{
    Vals v = {0, 0, 0, 0};
    if (is_mp) {
        v.mp = pair[0];
        v.mmp = pair[1];
        v.hp = pair[1] / 2;
        v.mhp = pair[1];
    } else {
        v.hp = pair[0];
        v.mhp = pair[1];
        v.mp = pair[1] / 2;
        v.mmp = pair[1];
    }
    SDL_Surface *img = d->draw(&v);
    int lit, trk;
    measure(b, img, &lit, &trk);
    int el = clampv(pair[0], 150), et = clampv(pair[1], 150);
    int etot = el > et ? el : et, etrk = etot - el;
    g_checks++;
    if (lit != el || trk != etrk)
        FAIL("%s/%s %d/%d: lit %d expected %d, track shown %d expected %d", d->name, what, pair[0], pair[1], lit, el, trk, etrk);
}

static void test_strip_drawer(const Drawer *d)
{
    Vals zero = {0, 0, 0, 0};
    SDL_Surface *base = dup(d->draw(&zero));
    Bar hp, mp;
    find_bar(&hp, d, d->hp_band, 0, base);
    find_bar(&mp, d, d->mp_band, 1, base);
    g_checks += 2;
    if (!hp.valid || hp.y < 0) {
        FAIL("%s/HP: no bar found between y %d and %d", d->name, d->hp_band[0], d->hp_band[1]);
    } else {
        for (size_t i = 0; i < sizeof PAIRS / sizeof PAIRS[0]; i++)
            check_pair(d, "HP", &hp, 0, PAIRS[i]);
    }
    if (!mp.valid || mp.y < 0) {
        FAIL("%s/MP: no bar found between y %d and %d", d->name, d->mp_band[0], d->mp_band[1]);
    } else {
        for (size_t i = 0; i < sizeof PAIRS / sizeof PAIRS[0]; i++)
            check_pair(d, "MP", &mp, 1, PAIRS[i]);
    }
}

/* ---- the EXP meter ------------------------------------------------------------------------------------------- */
static SDL_Surface *draw_exp(int from, int to, float t)
{
    clear();
    bui_exp_dialog(g_s, 10, from, to, t, 0);
    return g_s;
}

static void test_exp(void)
{
    /* the meter: 300 px = 100 % of the level, 3 px per percent, lit part up to the animated value, capped at 300 */
    SDL_Surface *lit = dup(draw_exp(0, 100, 1.f)), *trk = dup(draw_exp(0, 0, 1.f));
    const int x0 = 180, y = 366 + 6;
    Bar b = {lit, trk, x0, y, 310, 1};
    static const struct {
        int from, to;
        float t;
    } c[] = {{0, 0, 1}, {0, 1, 1}, {0, 50, 1}, {0, 99, 1}, {0, 100, 1}, {0, 101, 1}, {0, 150, 1}, {0, 200, 1}, {0, 100, 0.5f}, {20, 80, 0}, {20, 80, 1},
             {20, 80, 0.5f}, {0, 100, 0}, {50, 150, 1}};
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        SDL_Surface *img = draw_exp(c[i].from, c[i].to, c[i].t);
        int l, tr;
        measure(&b, img, &l, &tr);
        float p = (float)c[i].from + (float)(c[i].to - c[i].from) * c[i].t;
        int el = clampv((int)(p * 3.f), 300);
        g_checks++;
        if (l != el || l + tr != 300)
            FAIL("exp-meter %d->%d t=%.1f: lit %d expected %d, whole bar %d expected 300", c[i].from, c[i].to, c[i].t, l, el, l + tr);
    }
}

/* ---- numeric fields at 999 / 999 ------------------------------------------------------------------------------- */
static int dark(uint32_t p) { return (p & 0xFF) < 0x40 && ((p >> 8) & 0xFF) < 0x40 && ((p >> 16) & 0xFF) < 0x40; }

static void test_numbers(void)
{
    /* roster stat page: the stat box is x 334..511; every "%3d/%3d" and "%3d(+%2d)" line must end before its right border */
    Vals v = {999, 999, 999, 999};
    SDL_Surface *img = draw_roster(&v);
    for (int k = 0; k < 7; k++) {
        int y = 269 + (k * 113 + 3) / 6, right = -1;
        for (int yy = y; yy < y + 16; yy++)
            for (int x = 430; x < 516; x++)
                if (dark(px(img, x, yy)) && x > right)
                    right = x;
        g_checks++;
        if (right > 509)
            FAIL("roster stats line %d at 999: text ink reaches x %d, the box ends at 510", k, right);
    }
    /* the unit dialogs: the HP / MP value is a left-aligned static of vw dialog units (2 px each): big 32 -> 64 px, small 40 -> 80 px */
    for (int big = 0; big < 2; big++) {
        unit_set(&v);
        g_unit.id = big ? 1 : (int16_t)generic_id();
        clear();
        g_uilog_on = 1;
        uilog_reset();
        UiScreen *s = ui_unit_open(&g_gm, &g_unit);
        ui_draw(s, &g_gm, g_s, 0);
        ui_close(s);
        g_uilog_on = 0;
        int found = 0, limit = big ? 64 : 80;
        for (int i = 0; i < uilog_text_count(); i++) {
            int x, y, w, h;
            char t[48];
            uilog_text_get(i, &x, &y, &w, &h, t);
            if (strstr(t, "999/999")) {
                found++;
                g_checks++;
                if (w > limit)
                    FAIL("unit dialog (%s) \"%s\": text is %d px wide, its box %d", big ? "big" : "small", t, w, limit);
            }
        }
        g_checks++;
        if (found != 2)
            FAIL("unit dialog (%s): found %d HP / MP value texts at 999/999, expected 2", big ? "big" : "small", found);
    }
}

int main(int argc, char **argv)
{
    const char *dir = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fs2"))
            g_game_no = 2;
        else
            dir = argv[i];
    }
    if (!g_game_no)
        g_game_no = 1;
    if (!dir) {
        fprintf(stderr, "usage: bar_test <game dir> [--fs2]\n");
        return 2;
    }
    farland_turbo_init(1);
    tables_set_name_filter(text_cp950_blank);
    if (res_init(dir) != 0) {
        fprintf(stderr, "bar_test: bad game dir %s\n", dir);
        return 2;
    }
    save_set_root(dir);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0 || video_init("bar_test", 1) != 0) {
        fprintf(stderr, "bar_test: video: %s\n", SDL_GetError());
        return 2;
    }
    exe_set_game(g_game_no);
    tables_load(g_game_no);
    text_init(NULL);
    text_init_ui(NULL);
    game_init(&g_gm, g_game_no);
    g_s = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);

    Drawer hud = {"hud-panel", draw_hud, {420, 440}, {440, 462}, 100, 520};
    Drawer roster = {"roster-row", draw_roster, {60, 84}, {84, 108}, 100, 320};
    test_strip_drawer(&hud);
    test_strip_drawer(&roster);
    test_exp();
    test_numbers();
    printf("bar-test: %d checks, %d fail (FS%d)\n", g_checks, g_fail, g_game_no);
    return g_fail ? 1 : 0;
}
