/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Map draw order / occlusion invariant (coverage audit G1, O12).
 *
 * The original's rule (docs/engine/engine-exe.md redraw loop 0x4357ef / 0x4157db, docs/testing/occlusion.md): every drawable has a sort key, the tile record x + y;
 * the frame is painted diagonal by diagonal: first the layer-0 parts of the tiles on diagonal t, then the sprites whose key is t, then the layer-1 (front)
 * parts of diagonal t.  map_draw() paints that sequentially.  This test states the rule once more in a different shape: it collects every part of every
 * cell (from the tile record x, y of m->cells, not from the per-diagonal lists map_draw walks) and every probe sprite as (rank, x, id) items with
 *     rank = 5 * key + {0 layer-0 part, 1 B.EFFECT (priority 3), 2 unit body (4), 3 F.EFFECT (5), 4 layer-1 part}
 * sorts them and paints in that order.  Pixel equality with map_draw() is required.
 *
 * Cases, for every map of both games (the FS1 stages and the FS2 maps):
 *   sweep   a 28 x 46 probe on every tile that has a cell (2 interleaved classes per camera position, ((x + y) / 2) mod 2: tiles differing by (1, 1) are 32 px apart vertically and would touch);
 *   pairs   two probes on adjacent diagonals, on one diagonal (id order breaks the tie) and on the same tile;
 *   effect  B.EFFECT / F.EFFECT probes through field_draw() and its per-diagonal effect hook (audit G2, the battle's tile effects): same rank rule, so a tree crown
 *           of a later diagonal covers an effect on a tile behind it
 *   walk    a walking unit (audit O12): the probe moves from tile A to its neighbour B in four sub-steps; its key is the real unit_depth() of src/field.c
 *           (the larger tile key, which the original also uses: original_walk_rule() holds the traced steps, see below).
 *           Expected: the reference key = the larger of the two tile keys (the port's documented rule), i.e. the unit never sorts behind the tile it is
 *           leaving towards +x / +y, and never in front of the tile it has not left yet towards -x / -y.  The same frames are also painted with the key of the
 *           nearer tile centre; the number of frames whose pixels differ is REPORTED (data for the owner), not asserted.
 * Also two self-checks that the comparison can see: a reference painted with every probe key one too high must differ from map_draw() somewhere.
 * Usage: draworder_test <gamedata dir holding FS and FS2>    (SDL_VIDEODRIVER=offscreen)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "clock.h"
#include "field.h"
#include "map.h"
#include "res.h"
#include "video.h"

#define PW 28
#define PH 46

static int g_checks, g_fail;
#define FAIL(...) do { g_fail++; if (g_fail <= 30) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    int key;        /* tile record x + y */
    int x, y, ox, oy; /* tile (for the tie order) and the pixel offset from the tile centre */
    int id;         /* creation order = unit slot order */
    uint32_t col;
    int pri;        /* 0 a unit body (priority 4), -1 B.EFFECT (3), +1 F.EFFECT (5): the sprite priority word inside one diagonal */
} Probe;

typedef struct {
    int rank, x, id;
    const MapPart *pt;
    const MapCell *c;
    const Probe *pr;
} Item;

static int item_cmp(const void *a, const void *b)
{
    const Item *p = a, *q = b;
    if (p->rank != q->rank) return p->rank < q->rank ? -1 : 1;
    if (p->x != q->x) return p->x < q->x ? -1 : 1;
    return p->id < q->id ? -1 : p->id > q->id;
}

typedef struct {
    const Probe *pr;
    int n;
} Probes;

static const Map *g_m;

static void draw_probe(SDL_Surface *dst, const Probe *p, int sx, int sy)
{
    int wx, wy;
    map_tile_world(g_m, p->x, p->y, &wx, &wy);
    SDL_Rect r = {wx + p->ox - sx - PW / 2, wy + p->oy - sy - PH + 12, PW, PH};
    SDL_FillRect(dst, &r, p->col);
}

/* map_draw() side: the sprite callback paints the probes of the diagonal in id order */
static void sprite_fn(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy)
{
    const Probes *ps = ud;
    for (int i = 0; i < ps->n; i++)
        if (ps->pr[i].key == diagonal)
            draw_probe(dst, &ps->pr[i], sx, sy);
}

static Item *g_items;
static size_t g_items_cap;

/* the reference painter: all items sorted by (rank, x, id), then painted */
static void ref_paint(SDL_Surface *dst, int sx, int sy, const Probe *pr, int n, int keyshift)
{
    const Map *m = g_m;
    size_t need = (size_t)n;
    for (int ci = 0; ci < m->ncells; ci++)
        need += m->cells[ci].nparts;
    if (need > g_items_cap) {
        g_items = realloc(g_items, need * sizeof *g_items);
        g_items_cap = need;
    }
    size_t k = 0;
    for (int ci = 0; ci < m->ncells; ci++) {
        const MapCell *c = &m->cells[ci];
        for (int p = 0; p < c->nparts; p++) {
            g_items[k++] = (Item){5 * (c->x + c->y) + (c->parts[p].flag ? 4 : 0), c->x, p, &c->parts[p], c, NULL};
        }
    }
    for (int i = 0; i < n; i++)
        g_items[k++] = (Item){5 * (pr[i].key + keyshift) + 2 + pr[i].pri, 0, i, NULL, NULL, &pr[i]};
    qsort(g_items, k, sizeof *g_items, item_cmp);
    for (size_t i = 0; i < k; i++) {
        const Item *it = &g_items[i];
        if (it->pr) {
            draw_probe(dst, it->pr, sx, sy);
            continue;
        }
        const MapPart *pt = it->pt;
        if (pt->sheet >= m->nsheets || !m->sheets[pt->sheet])
            continue;
        int wx, wy;
        map_tile_world(m, it->c->x, it->c->y, &wx, &wy);
        SDL_Rect src = {pt->x0, pt->y0, pt->x1 - pt->x0, pt->y1 - pt->y0};
        SDL_Rect d = {wx + pt->ox - sx, wy + pt->oy - sy, 0, 0};
        SDL_BlitSurface(m->sheets[pt->sheet], &src, dst, &d);
    }
}

static SDL_Surface *g_a, *g_b;
static long g_frames;

static int surf_diff(const SDL_Rect *clip)
{
    int nd = 0;
    for (int y = clip->y; y < clip->y + clip->h; y++) {
        const uint32_t *pa = (const uint32_t *)((const uint8_t *)g_a->pixels + (size_t)y * g_a->pitch);
        const uint32_t *pb = (const uint32_t *)((const uint8_t *)g_b->pixels + (size_t)y * g_b->pitch);
        for (int x = clip->x; x < clip->x + clip->w; x++)
            nd += pa[x] != pb[x];
    }
    return nd;
}

/* paint map_draw() into g_a and the reference into g_b (both limited to `clip`); returns the number of differing pixels */
static int run_frame(int sx, int sy, const Probe *pr, int n, int keyshift, SDL_Rect clip)
{
    Probes ps = {pr, n};
    SDL_SetClipRect(g_a, &clip);
    SDL_SetClipRect(g_b, &clip);
    SDL_FillRect(g_a, &clip, 0xFF303030u);
    SDL_FillRect(g_b, &clip, 0xFF303030u);
    map_draw(g_m, g_a, sx, sy, sprite_fn, &ps);
    ref_paint(g_b, sx, sy, pr, n, keyshift);
    g_frames++;
    return surf_diff(&clip);
}

typedef struct {
    long tiles, partial, hidden, head_only;
    long pair_frames, walk_frames, walk_nearer_diff, walk_frames_total, fx_frames, fx_old_diff;
} Stat;

static uint32_t col_of(int i) { return 0xFF800000u | (uint32_t)(i & 0xFFFF); }

static int in_screen(const Map *m, int x, int y, int sx, int sy)
{
    int wx, wy;
    map_tile_world(m, x, y, &wx, &wy);
    int px = wx - sx, py = wy - sy;
    return px - PW / 2 >= 0 && px + PW / 2 <= 640 && py - PH + 12 >= 0 && py + 12 <= 480;
}

static void sweep(const char *tag, Stat *st, int *bite_ok)
{
    const Map *m = g_m;
    int n = m->n;
    Probe *pr = malloc(sizeof(Probe) * (size_t)(n * n));
    int *cnt = malloc(sizeof(int) * (size_t)(n * n));
    int maxsx = m->world_w - 640 > 0 ? m->world_w - 640 : 0, maxsy = m->world_h - 480 > 0 ? m->world_h - 480 : 0;
    SDL_Rect full = {0, 0, 640, 480};
    for (int sy = 0; sy <= maxsy + 479; sy += 480) {
        for (int sx = 0; sx <= maxsx + 639; sx += 640) {
            int cx = sx > maxsx ? maxsx : sx, cy = sy > maxsy ? maxsy : sy;
            for (int cls = 0; cls < 2; cls++) {
                int np = 0;
                for (int y = 0; y < n; y++)
                    for (int x = 0; x < n; x++) {
                        if (!m->grid[y * n + x] || (((x + y) >> 1) & 1) != cls || !in_screen(m, x, y, cx, cy))
                            continue;
                        pr[np] = (Probe){x + y, x, y, 0, 0, np, col_of(np), 0};
                        np++;
                    }
                if (!np)
                    continue;
                int nd = run_frame(cx, cy, pr, np, 0, full);
                g_checks++;
                if (nd) {
                    FAIL("%s sweep @%d,%d class %d: %d pixels differ between map_draw and the reference painter", tag, cx, cy, cls, nd);
                    continue;
                }
                /* data: how much of every probe stays visible */
                memset(cnt, 0, sizeof(int) * (size_t)np);
                for (int y = 0; y < 480; y++) {
                    const uint32_t *row = (const uint32_t *)((const uint8_t *)g_a->pixels + (size_t)y * g_a->pitch);
                    for (int x = 0; x < 640; x++)
                        if ((row[x] & 0xFFFF0000u) == 0xFF800000u && (int)(row[x] & 0xFFFFu) < np)
                            cnt[row[x] & 0xFFFFu]++;
                }
                for (int i = 0; i < np; i++) {
                    int pct = cnt[i] * 100 / (PW * PH);
                    st->tiles++;
                    if (pct < 98 && pct >= 40) st->partial++;
                    else if (pct < 40 && pct > 5) st->hidden++;
                    else if (pct <= 5) st->head_only++;
                }
                if (!*bite_ok && np >= 8) { /* the comparison must see a wrong key: every probe one diagonal too late */
                    SDL_Surface *keep = g_b;
                    (void)keep;
                    SDL_FillRect(g_b, &full, 0xFF303030u);
                    ref_paint(g_b, cx, cy, pr, np, 1);
                    if (surf_diff(&full) > 0) *bite_ok = 1;
                }
            }
        }
    }
    free(pr);
    free(cnt);
}

static SDL_Rect clip_around(const Map *m, int x, int y, int sx, int sy)
{
    int wx, wy;
    map_tile_world(m, x, y, &wx, &wy);
    SDL_Rect r = {wx - sx - 96, wy - sy - 100, 192, 150};
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > 640) r.w = 640 - r.x;
    if (r.y + r.h > 480) r.h = 480 - r.y;
    return r;
}

static void cam_for(const Map *m, int x, int y, int *sx, int *sy)
{
    int wx, wy;
    map_tile_world(m, x, y, &wx, &wy);
    *sx = wx - 320;
    *sy = wy - 240;
    map_clamp_scroll(m, sx, sy);
}

/* battle effects: the hook field_draw() calls per diagonal paints the effect probes (what battle_fx_hook does with the real effect sprites) */
static const Probe *g_fxp;
static int g_nfxp;
static void test_fx_hook(void *ud, int diagonal, int layer, SDL_Surface *dst, int sx, int sy, Uint32 now)
{
    (void)ud;
    (void)now;
    for (int i = 0; i < g_nfxp; i++)
        if (g_fxp[i].key == diagonal && g_fxp[i].pri == (layer ? 1 : -1))
            draw_probe(dst, &g_fxp[i], sx, sy);
}

static const MapCell *cell_at(const Map *m, int x, int y)
{
    return x < 0 || y < 0 || x >= m->n || y >= m->n ? NULL : m->grid[y * m->n + x];
}

/* G2: the effect sprites go through field_draw (the path battle_draw's tile effects take): B.EFFECT behind and F.EFFECT in front of a body on the same
 * tile, both covered by the front parts of later diagonals.  Compared with the same reference painter. */
static void fx_frames(const char *tag, Stat *st, int step)
{
    const Map *m = g_m;
    static Field f;
    for (int ci = 0; ci < m->ncells; ci += step) {
        const MapCell *c = &m->cells[ci];
        int sx, sy;
        cam_for(m, c->x, c->y, &sx, &sy);
        const MapCell *nb = cell_at(m, c->x + 1, c->y);
        if (!nb)
            nb = cell_at(m, c->x, c->y + 1);
        Probe pr[4] = {{c->x + c->y, c->x, c->y, 0, 0, 0, col_of(0), -1}, {c->x + c->y, c->x, c->y, 6, -4, 1, col_of(1), 1}, {0}, {0}};
        int n = 2;
        if (nb) {
            pr[2] = (Probe){nb->x + nb->y, nb->x, nb->y, 0, 0, 2, col_of(2), -1};
            pr[3] = (Probe){nb->x + nb->y, nb->x, nb->y, -6, -4, 3, col_of(3), 1};
            n = 4;
        }
        memset(&f, 0, sizeof f);
        f.map = (Map *)m;
        f.scroll_x = sx;
        f.scroll_y = sy;
        g_fxp = pr;
        g_nfxp = n;
        SDL_Rect clip = clip_around(m, c->x, c->y, sx, sy);
        SDL_SetClipRect(g_a, &clip);
        SDL_SetClipRect(g_b, &clip);
        SDL_FillRect(g_a, &clip, 0xFF303030u);
        SDL_FillRect(g_b, &clip, 0xFF303030u);
        field_set_fx_hook(test_fx_hook, NULL);
        field_draw(&f, g_a, 0);
        field_set_fx_hook(NULL, NULL);
        ref_paint(g_b, sx, sy, pr, n, 0);
        g_frames++;
        g_checks++;
        st->fx_frames++;
        int nd = surf_diff(&clip);
        /* data: the pre-2026-12-10 order (effects painted over the finished frame, B before F) */
        SDL_FillRect(g_a, &clip, 0xFF303030u);
        map_draw(m, g_a, sx, sy, NULL, NULL);
        for (int lay = -1; lay <= 1; lay += 2)
            for (int i = 0; i < n; i++)
                if (pr[i].pri == lay)
                    draw_probe(g_a, &pr[i], sx, sy);
        if (surf_diff(&clip))
            st->fx_old_diff++;
        if (nd)
            FAIL("%s effect frame at (%d,%d): %d pixels differ between field_draw with effect sprites and the reference painter", tag, c->x, c->y, nd);
    }
}

static void pairs_and_walk(const char *tag, Stat *st, int step)
{
    const Map *m = g_m;
    static const int adj[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    static const char dirc[4] = {'e', 's', 'w', 'n'};
    for (int ci = 0; ci < m->ncells; ci += step) {
        const MapCell *c = &m->cells[ci];
        int sx, sy;
        cam_for(m, c->x, c->y, &sx, &sy);
        /* pairs: neighbour on the next / previous diagonal, the other tile of the same diagonal, the same tile (id order) */
        static const int po[6][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, -1}, {0, 0}};
        for (int k = 0; k < 6; k++) {
            int x2 = c->x + po[k][0], y2 = c->y + po[k][1];
            if (!cell_at(m, x2, y2))
                continue;
            Probe pr[2] = {{c->x + c->y, c->x, c->y, 0, 0, 0, col_of(0), 0}, {x2 + y2, x2, y2, 0, 0, 1, col_of(1), 0}};
            int nd = run_frame(sx, sy, pr, 2, 0, clip_around(m, c->x, c->y, sx, sy));
            g_checks++;
            st->pair_frames++;
            if (nd)
                FAIL("%s pair (%d,%d)+(%d,%d): %d pixels differ", tag, c->x, c->y, x2, y2, nd);
        }
        /* a walking unit from this tile to each neighbour */
        for (int d = 0; d < 4; d++) {
            int x2 = c->x + adj[d][0], y2 = c->y + adj[d][1];
            if (!cell_at(m, x2, y2))
                continue;
            Unit u;
            memset(&u, 0, sizeof u);
            u.used = 1;
            u.x = c->x;
            u.y = c->y;
            u.moving = 1;
            u.path[0] = dirc[d];
            u.path_len = 1;
            u.path_pos = 0;
            int ka = c->x + c->y, kb = x2 + y2, want = ka > kb ? ka : kb;
            int got = unit_depth(&u);
            g_checks++;
            if (got != want)
                FAIL("%s walk (%d,%d)->(%d,%d): unit_depth %d, the larger tile key is %d", tag, c->x, c->y, x2, y2, got, want);
            int ax, ay, bx, by;
            map_tile_world(m, c->x, c->y, &ax, &ay);
            map_tile_world(m, x2, y2, &bx, &by);
            for (int q = 0; q < 4; q++) { /* offset q/4 of the way, q = 0 .. 3 */
                Probe p = {got, c->x, c->y, (bx - ax) * q / 4, (by - ay) * q / 4, 0, col_of(0), 0};
                SDL_Rect cl = clip_around(m, c->x, c->y, sx, sy);
                int nd = run_frame(sx, sy, &p, 1, 0, cl);
                g_checks++;
                st->walk_frames++;
                if (nd)
                    FAIL("%s walk (%d,%d)->(%d,%d) q%d: %d pixels differ", tag, c->x, c->y, x2, y2, q, nd);
                /* data: the same frame sorted by the nearer tile instead */
                Probe pn = p;
                pn.key = q < 2 ? ka : kb;
                Probes ps = {&pn, 1};
                SDL_FillRect(g_a, &cl, 0xFF303030u);
                SDL_SetClipRect(g_a, &cl);
                map_draw(m, g_a, sx, sy, sprite_fn, &ps);
                SDL_FillRect(g_b, &cl, 0xFF303030u);
                ref_paint(g_b, sx, sy, &p, 1, 0);
                st->walk_frames_total++;
                if (surf_diff(&cl))
                    st->walk_nearer_diff++;
            }
        }
    }
}

static int one_game(const char *root, const char *sub, const char *name, int *bite_ok, int quick_step)
{
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", root, sub);
    if (res_init(p) != 0) {
        printf("draworder_test: no game data at %s\n", p);
        return -1;
    }
    Stat st;
    memset(&st, 0, sizeof st);
    int maps = 0;
    for (int no = 0; no < 100; no++) {
        Map *m = map_load(no);
        if (!m)
            continue;
        maps++;
        SDL_Surface *bg = m->bg;
        m->bg = NULL; /* the parallax picture is not part of the draw-order rule */
        g_m = m;
        char tag[48];
        snprintf(tag, sizeof tag, "%s map %d", name, no);
        sweep(tag, &st, bite_ok);
        int step = m->ncells / quick_step;
        pairs_and_walk(tag, &st, step < 1 ? 1 : step);
        fx_frames(tag, &st, step < 1 ? 1 : step);
        m->bg = bg;
        map_free(m);
    }
    printf("  %s: %d maps, %ld probe tiles (%ld partly covered, %ld mostly covered, %ld nearly hidden), %ld pair frames, %ld walking frames "
           "(%ld of them differ when the unit is sorted by the nearer tile instead of the larger key), %ld effect frames (%ld of them differ from the old over-the-whole-frame order)\n",
           name, maps, st.tiles, st.partial, st.hidden, st.head_only, st.pair_frames, st.walk_frames, st.walk_nearer_diff, st.fx_frames, st.fx_old_diff);
    return maps;
}

/* O12 measured on the ORIGINAL (tools/origtrace/v31walk.py + v31sum.py, FS1 battle save, walker sprite 50, whole sprite table polled at
 * ~250 Hz; out/v31 not kept): while a unit steps from tile A to tile B the walker's sort word (+0x46) is the larger of the two tile keys:
 * +x and +y steps carry the destination's key (A + 1), -x and -y steps keep the source's (A).  Every traced step: (dx, dy, key - key(A)). */
static void original_walk_rule(void)
{
    static const struct {
        char dir;
        int dx, dy, rel;
    } traced[] = {
        {'e', 1, 0, 1}, {'e', 1, 0, 1}, {'e', 1, 0, 1}, /* 36 -> 39 along x: keys 66, 67, 68 from A = 65 */
        {'w', -1, 0, 0}, {'w', -1, 0, 0}, {'w', -1, 0, 0}, /* 39 -> 36: keys 68, 67, 66 (A = 68, 67, 66) */
        {'s', 0, 1, 1}, {'s', 0, 1, 1}, {'s', 0, 1, 1}, /* y 31 -> 33 and 30 -> 31: key = destination */
        {'n', 0, -1, 0}, {'n', 0, -1, 0}, {'n', 0, -1, 0}, /* y 33 -> 31 and 31 -> 30: key = source */
    };
    for (size_t i = 0; i < sizeof traced / sizeof traced[0]; i++) {
        Unit u;
        memset(&u, 0, sizeof u);
        u.used = 1;
        u.x = 34;
        u.y = 31;
        u.moving = 1;
        u.path[0] = traced[i].dir;
        u.path_len = 1;
        g_checks++;
        int got = unit_depth(&u) - (u.x + u.y);
        if (got != traced[i].rel)
            FAIL("original walk rule: step %c: key - key(A) = %d, the original's walker has %d", traced[i].dir, got, traced[i].rel);
    }
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "../gamedata";
    Uint64 t0 = SDL_GetTicks64();
    SDL_Init(0);
    g_a = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    g_b = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!g_a || !g_b)
        return 2;
    int bite = 0;
    original_walk_rule();
    int m1 = one_game(root, "FS", "FS1", &bite, 2);
    int m2 = one_game(root, "FS2", "FS2", &bite, 2);
    g_checks++;
    if (m1 < 1 || m2 < 1)
        FAIL("no maps loaded (FS1 %d, FS2 %d)", m1, m2);
    g_checks++;
    if (!bite)
        FAIL("self-check: a reference painted with every sprite key one too high never differed from map_draw (the comparison cannot see a key error)");
    printf("draworder_test: %ld frames, %d checks, %d failed, %llu ms: %s\n", g_frames, g_checks, g_fail, (unsigned long long)(SDL_GetTicks64() - t0),
           g_fail ? "FAIL" : "PASS");
    return g_fail != 0;
}
