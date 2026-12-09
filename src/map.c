/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "map.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "rules.h"
#include "video.h"

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

static void strip_name(char *name)
{
    size_t n = strlen(name);
    while (n > 0 && (name[n - 1] == '.' || name[n - 1] == ' '))
        name[--n] = '\0';
}

/* Shared map palette. The original draws every map image (the sheets, the background picture, the weather images) into
 * one 8-bit screen with one hardware palette: the loaders relocate the image's indices [0xa, 0x7a) to [0x20, 0x90)
 * (FS1 0x43dd17, FS2 0x445ee2) and every sheet then writes its relocated colours into that range (0x408264 / 0x40886e),
 * so the LAST sheet of the map's sheet list defines the colours of all of them; the background picture only writes its
 * palette when the map has no sheets (FS1 0x419206, FS2 0x42057b); the weather images never write.  The port keeps one
 * palette per image, so the loaders rewrite each image's palette with the shared one (docs/formats/map-palette.md). */
static SDL_Color g_shared[256];
static int g_shared_n;

static unsigned g_shared_gen = 1;
static int g_shared_map = -1;

int map_shared_palette_mapno(void) { return g_shared_map; }

unsigned map_shared_palette_gen(void) { return g_shared_n ? g_shared_gen : 0; }

/* rewrite entries 0x0a..0x8f of the palette `c` (n entries) with the shared colours; returns 1 if a shared palette exists */
int map_shared_palette_apply(SDL_Color *c, int n)
{
    if (!g_shared_n)
        return 0;
    for (int i = 0x0a; i < 0x90 && i < n; i++) {
        /* a pixel with index i shows hardware entry i; indices >= 0x7a are not relocated, so they read the entry that
         * the relocation wrote there (the image's own colour i - 0x16) */
        int src = i < 0x7a ? i : i - 0x16;
        if (src < g_shared_n)
            c[i] = g_shared[src];
    }
    return 1;
}

void map_shared_palette_fix(SDL_Surface *raw)
{
    if (!g_shared_n || !raw || raw->format->BitsPerPixel != 8 || !raw->format->palette)
        return;
    SDL_Color c[256];
    int n = raw->format->palette->ncolors > 256 ? 256 : raw->format->palette->ncolors;
    memcpy(c, raw->format->palette->colors, sizeof(SDL_Color) * (size_t)n);
    map_shared_palette_apply(c, n);
    SDL_SetPaletteColors(raw->format->palette, c, 0, n);
}

/* colour key = palette index of the top-left pixel (FS.EXE 0x418fd6) */
static int sheet_key(const SDL_Surface *raw)
{
    if (raw->format->BitsPerPixel != 8 || raw->w <= 0 || raw->h <= 0)
        return -1;
    int k = ((const uint8_t *)raw->pixels)[0];
    /* FS2 0x420531: when the top-left pixel is a palette colour (0x0a..0xf5) the key is 0xf9, the system red the sheets
     * paint their holes with (map 42: the hold's windows and hatch show the sea, the black around it is opaque; map 26:
     * the sky under the cliff); only a system colour there is the key itself. FS1 keys the top-left pixel. */
    if (tables_game() == 2 && k >= 0x0a && k < 0xf6)
        k = 0xf9;
    return k;
}

Map *map_load(int map_no)
{
    char path[64];
    snprintf(path, sizeof(path), "MAP/STAGE%02d.MAP", map_no);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    if (!buf)
        return NULL;
    Map *m = calloc(1, sizeof(*m));
    if (!m || sz < 0x40 || memcmp(buf, "FM2", 4) != 0)
        goto fail;
    m->w = rd32(buf + 4);
    m->h = rd32(buf + 8);
    m->nsheets = rd32(buf + 0xC);
    for (int k = 0; k < 8; k++)
        m->hdr[k] = rd32(buf + 0x20 + 4 * k);
    if (m->w <= 0 || m->h <= 0 || m->w > 512 || m->h > 512 || m->nsheets < 0 || m->nsheets > MAP_MAX_SHEETS)
        goto fail;
    m->L = m->hdr[4];
    m->T = m->hdr[5];
    m->R = m->hdr[6];
    m->B = m->hdr[7];
    m->ox = -32 * (m->L - m->T);
    m->oy = -16 * (m->L + m->T);
    m->world_w = imax(SCREEN_W, 32 * ((m->R - m->B) - (m->L - m->T)));
    m->world_h = imax(SCREEN_H, 16 * ((m->R + m->B) - (m->L + m->T)));

    int W = m->w, H = m->h;
    m->n = W + H - 1;
    m->ncells = W * H + (W - 1) * (H - 1);
    size_t tbl = 0x40 + 16 * (size_t)m->nsheets;
    if (tbl + 4 * (size_t)m->ncells > sz)
        goto fail;

    size_t total_parts = 0;
    for (int c = 0; c < m->ncells; c++) {
        uint32_t off = (uint32_t)rd32(buf + tbl + 4 * c);
        if (off + 6 > sz)
            goto fail;
        total_parts += buf[off + 5];
    }
    m->cells = calloc((size_t)m->ncells, sizeof(MapCell));
    m->part_pool = calloc(total_parts ? total_parts : 1, sizeof(MapPart));
    m->grid = calloc((size_t)m->n * m->n, sizeof(MapCell *));
    if (!m->cells || !m->part_pool || !m->grid)
        goto fail;

    /* file order (FS.EXE 0x414c7d) */
    MapPart *pp = m->part_pool;
    int c = 0;
    for (int a = 0; a <= W + H - 2; a++) {
        int blo = imax(W - 1 - a, a - (W - 1));
        int bhi = imin(a + W - 1, W + 2 * H - 3 - a);
        for (int b = blo; b <= bhi; b++) {
            if (c >= m->ncells)
                goto fail;
            uint32_t off = (uint32_t)rd32(buf + tbl + 4 * c);
            const uint8_t *r = buf + off;
            MapCell *cell = &m->cells[c];
            cell->height = (int16_t)rd16(r);
            cell->attr0 = r[2];
            cell->attr1 = r[3];
            cell->terrain = r[4];
            cell->nparts = r[5];
            cell->x = (int16_t)a;
            cell->y = (int16_t)b;
            if (off + 6 + 14u * cell->nparts > sz)
                goto fail;
            cell->parts = pp;
            for (int p = 0; p < cell->nparts; p++) {
                const uint8_t *q = r + 6 + 14 * p;
                MapPart *pt = pp++;
                pt->sheet = q[0];
                pt->flag = q[1];
                pt->x0 = rd16(q + 2);
                pt->y0 = rd16(q + 4);
                pt->x1 = rd16(q + 6);
                pt->y1 = rd16(q + 8);
                pt->ox = (int16_t)rd16(q + 10);
                pt->oy = (int16_t)rd16(q + 12);
            }
            if (b >= 0 && b < m->n)
                m->grid[b * m->n + a] = cell;
            c++;
        }
    }
    if (c != m->ncells)
        goto fail;

    /* per-diagonal lists for depth-ordered drawing */
    int nd = 2 * m->n - 1;
    int *cnt = calloc((size_t)nd, sizeof(int));
    m->diag = calloc((size_t)nd, sizeof(MapCell **));
    if (!cnt || !m->diag) {
        free(cnt);
        goto fail;
    }
    for (int k = 0; k < m->ncells; k++)
        cnt[m->cells[k].x + m->cells[k].y]++;
    for (int t = 0; t < nd; t++) {
        m->diag[t] = calloc((size_t)cnt[t] + 1, sizeof(MapCell *));
        cnt[t] = 0;
    }
    /* within a diagonal draw by increasing x (back to front is irrelevant
     * on one diagonal; parts never overlap their neighbours' fronts) */
    for (int k = 0; k < m->ncells; k++) {
        MapCell *cell = &m->cells[k];
        int t = cell->x + cell->y;
        if (m->diag[t])
            m->diag[t][cnt[t]++] = cell;
    }
    free(cnt);

    /* the sheets in file order, then the optional background picture (name at +0x10); the shared palette comes first */
    SDL_Surface *raws[MAP_MAX_SHEETS] = {0}, *bgr = NULL;
    for (int k = 0; k < m->nsheets; k++) {
        char name[17], bpath[64];
        memcpy(name, buf + 0x40 + 16 * k, 16);
        name[16] = 0;
        strip_name(name);
        snprintf(bpath, sizeof(bpath), "MAP/%s", name);
        raws[k] = video_load_bmp(bpath);
        if (!raws[k])
            fprintf(stderr, "map: missing sheet %s\n", bpath);
    }
    {
        char name[17];
        memcpy(name, buf + 0x10, 16);
        name[16] = 0;
        strip_name(name);
        if (name[0] && strchr(name, '.')) {
            char bpath[64];
            snprintf(bpath, sizeof(bpath), "MAP/%s", name);
            bgr = video_load_bmp(bpath);
        }
    }
    g_shared_n = 0;
    g_shared_gen++;
    g_shared_map = map_no;
    {
        const SDL_Surface *pal_src = NULL;
        for (int k = m->nsheets - 1; k >= 0 && !pal_src; k--)
            if (raws[k] && raws[k]->format->palette)
                pal_src = raws[k];
        if (!pal_src && m->nsheets == 0 && bgr && bgr->format->palette)
            pal_src = bgr;
        if (pal_src) {
            g_shared_n = pal_src->format->palette->ncolors > 256 ? 256 : pal_src->format->palette->ncolors;
            memcpy(g_shared, pal_src->format->palette->colors, sizeof(SDL_Color) * (size_t)g_shared_n);
        }
    }
    for (int k = 0; k < m->nsheets; k++) {
        if (!raws[k])
            continue;
        map_shared_palette_fix(raws[k]);
        m->key[k] = sheet_key(raws[k]);
        m->sheets[k] = video_to_argb(raws[k], m->key[k]);
        if (palfx_on && raws[k]->format->palette) {
            m->raw[k] = raws[k];
            palsurf_init(&m->ps[k], raws[k]);
        } else {
            SDL_FreeSurface(raws[k]);
        }
    }
    if (bgr) {
        map_shared_palette_fix(bgr);
        m->bg = video_to_argb(bgr, -1);
        SDL_SetSurfaceBlendMode(m->bg, SDL_BLENDMODE_NONE);
        if (palfx_on && bgr->format->palette) {
            m->bg_raw = bgr;
            palsurf_init(&m->bg_ps, bgr);
        } else {
            SDL_FreeSurface(bgr);
        }
    }
    free(buf);
    return m;

fail:
    fprintf(stderr, "map: bad or missing %s\n", path);
    free(buf);
    map_free(m);
    return NULL;
}

void map_regrade(Map *m)
{
    if (!palfx_on || !m)
        return;
    for (int k = 0; k < m->nsheets; k++)
        if (m->raw[k] && m->sheets[k] && palsurf_apply(&m->ps[k], m->raw[k], &PALSPEC_MAP))
            video_bake_argb(m->sheets[k], m->raw[k], m->key[k]);
    if (m->bg_raw && m->bg && palsurf_apply(&m->bg_ps, m->bg_raw, &PALSPEC_MAP)) {
        video_bake_argb(m->bg, m->bg_raw, -1);
        SDL_SetSurfaceBlendMode(m->bg, SDL_BLENDMODE_NONE);
    }
}

void map_free(Map *m)
{
    if (!m)
        return;
    for (int k = 0; k < MAP_MAX_SHEETS; k++) {
        SDL_FreeSurface(m->sheets[k]);
        SDL_FreeSurface(m->raw[k]);
    }
    SDL_FreeSurface(m->bg);
    SDL_FreeSurface(m->bg_raw);
    if (m->diag)
        for (int t = 0; t < 2 * m->n - 1; t++)
            free(m->diag[t]);
    free(m->diag);
    free(m->cells);
    free(m->part_pool);
    free(m->grid);
    free(m);
}

MapCell *map_cell(const Map *m, int x, int y)
{
    if (x < 0 || y < 0 || x >= m->n || y >= m->n)
        return NULL;
    return m->grid[y * m->n + x];
}

void map_tile_world(const Map *m, int x, int y, int *wx, int *wy)
{
    const MapCell *c = map_cell(m, x, y);
    int h = c ? c->height : 0;
    *wx = 32 * (x - y) + m->ox;
    *wy = 16 * (x + y) + m->oy - 8 * h;
}

void map_clamp_scroll(const Map *m, int *sx, int *sy)
{
    *sx = imin(imax(*sx, 0), m->world_w - SCREEN_W);
    *sy = imin(imax(*sy, 0), m->world_h - SCREEN_H);
}

static void draw_cell_layer(const Map *m, const MapCell *c, int layer, SDL_Surface *dst, int sx, int sy)
{
    int wx, wy;
    map_tile_world(m, c->x, c->y, &wx, &wy);
    for (int p = 0; p < c->nparts; p++) {
        const MapPart *pt = &c->parts[p];
        if ((pt->flag != 0) != (layer != 0))
            continue;
        if (pt->sheet >= m->nsheets || !m->sheets[pt->sheet])
            continue;
        SDL_Rect src = {pt->x0, pt->y0, pt->x1 - pt->x0, pt->y1 - pt->y0};
        SDL_Rect d = {wx + pt->ox - sx, wy + pt->oy - sy, 0, 0};
        if (d.x >= dst->w || d.y >= dst->h || d.x + src.w <= 0 || d.y + src.h <= 0)
            continue;
        SDL_BlitSurface(m->sheets[pt->sheet], &src, dst, &d);
    }
}

/* FS2 "see through obstacles" (option `EnablePermiation` / Shift held, FS.EXE 0x41c86b -> flag 4 of 0x41b51a): the
 * front parts that are redrawn over a sprite lose every other pixel, a checkerboard anchored to the world pixel
 * ((camera x + camera y + screen x + screen y) odd = hole, 0x41b705..0x41b776), so the unit shows through at 50 %. */
static int g_see_through;
void map_set_see_through(int on) { g_see_through = on; }

static void draw_cell_dither(const Map *m, const MapCell *c, int layer, SDL_Surface *dst, int sx, int sy)
{
    int wx, wy;
    map_tile_world(m, c->x, c->y, &wx, &wy);
    for (int p = 0; p < c->nparts; p++) {
        const MapPart *pt = &c->parts[p];
        if ((pt->flag != 0) != (layer != 0) || pt->sheet >= m->nsheets || !m->sheets[pt->sheet])
            continue;
        SDL_Surface *sh = m->sheets[pt->sheet];
        int dx = wx + pt->ox - sx, dy = wy + pt->oy - sy;
        int w = pt->x1 - pt->x0, h = pt->y1 - pt->y0;
        if (sh->format->BytesPerPixel != 4)
            continue;
        for (int j = 0; j < h; j++) {
            int Y = dy + j, sY = pt->y0 + j;
            if (Y < 0 || Y >= dst->h || sY >= sh->h)
                continue;
            const Uint32 *srow = (const Uint32 *)((const Uint8 *)sh->pixels + sY * sh->pitch);
            Uint32 *drow = (Uint32 *)((Uint8 *)dst->pixels + Y * dst->pitch);
            for (int i = 0; i < w; i++) {
                int X = dx + i;
                if (X < 0 || X >= dst->w || pt->x0 + i >= sh->w)
                    continue;
                if (((sx + sy + X + Y) & 1) != 0)
                    continue; /* hole */
                Uint32 px = srow[pt->x0 + i];
                if ((px >> 24) == 0)
                    continue;
                drow[X] = px | 0xFF000000u;
            }
        }
    }
}

/* origin of the parallax background layer (0x420a2a..0x420a30), also the anchor of the animated sea tiles */
void map_bg_origin(const Map *m, int sx, int sy, int *x, int *y)
{
    if (!m->bg) { /* 0x420992: without a background picture the origin stays (0, 0) */
        *x = *y = 0;
        return;
    }
    int dx = m->hdr[0] ? (sx + SCREEN_W / 2) / m->hdr[0] : 0;
    int dy = m->hdr[1] ? (sy + SCREEN_H / 2) / m->hdr[1] : 0;
    *x = 32 * m->hdr[2] + SCREEN_W / 2 - dx;
    *y = 16 * m->hdr[3] + SCREEN_H / 2 - dy;
}

static void (*g_after_bg)(SDL_Surface *);
void map_set_after_bg(void (*fn)(SDL_Surface *dst)) { g_after_bg = fn; }
static void pal_dirty(PalSurf *ps) { ps->serial = ~palfx_serial(); }

/* FS1 palette animation: rotate colours [first, first + n) of every map palette left by one */
void map_pal_cycle(Map *m, int first, int n)
{
    PalSurf *all[MAP_MAX_SHEETS + 1];
    int na = 0;
    for (int k = 0; k < m->nsheets; k++)
        all[na++] = &m->ps[k];
    all[na++] = &m->bg_ps;
    for (int a = 0; a < na; a++) {
        PalSurf *ps = all[a];
        if (ps->n < first + n)
            continue;
        SDL_Color c0 = ps->orig[first];
        for (int i = 0; i + 1 < n; i++)
            ps->orig[first + i] = ps->orig[first + i + 1];
        ps->orig[first + n - 1] = c0;
        pal_dirty(ps);
    }
}

/* colours [dst, dst + n) := colours src[0..n) (indices into the same palette) */
void map_pal_copy(Map *m, int dst, const int *src, int n)
{
    PalSurf *all[MAP_MAX_SHEETS + 1];
    int na = 0;
    for (int k = 0; k < m->nsheets; k++)
        all[na++] = &m->ps[k];
    all[na++] = &m->bg_ps;
    for (int a = 0; a < na; a++) {
        PalSurf *ps = all[a];
        SDL_Color tmp[16];
        int ok = ps->n >= dst + n;
        for (int i = 0; i < n && ok; i++)
            ok = src[i] < ps->n;
        if (!ok)
            continue;
        for (int i = 0; i < n; i++)
            tmp[i] = ps->orig[src[i]];
        for (int i = 0; i < n; i++)
            ps->orig[dst + i] = tmp[i];
        pal_dirty(ps);
    }
}

static int g_bg_shift;
void map_set_bg_shift(int cols) { g_bg_shift = cols; }

void map_draw(const Map *m, SDL_Surface *dst, int sx, int sy, MapSpriteFn fn, void *ud)
{
    if (m->bg) {
        /* parallax background (FS.EXE 0x4195a2) */
        int dx = m->hdr[0] ? (sx + SCREEN_W / 2) / m->hdr[0] : 0;
        int dy = m->hdr[1] ? (sy + SCREEN_H / 2) / m->hdr[1] : 0;
        SDL_Rect d = {32 * m->hdr[2] + SCREEN_W / 2 - dx, 16 * m->hdr[3] + SCREEN_H / 2 - dy, 0, 0};
        if (g_bg_shift > 0 && g_bg_shift < m->bg->w) {
            /* FS2 0x420dc7: the picture's pixel rows are rotated to the left (column i shows old column (i + shift) % w) */
            SDL_Rect s1 = {g_bg_shift, 0, m->bg->w - g_bg_shift, m->bg->h}, s2 = {0, 0, g_bg_shift, m->bg->h};
            SDL_Rect d2 = {d.x + m->bg->w - g_bg_shift, d.y, 0, 0};
            SDL_BlitSurface(m->bg, &s1, dst, &d);
            SDL_BlitSurface(m->bg, &s2, dst, &d2);
        } else {
            SDL_BlitSurface(m->bg, NULL, dst, &d);
        }
        if (g_after_bg)
            g_after_bg(dst);
    }
    if (g_see_through) {
        /* the original draws the whole map first, then the sprites, then the dithered front parts over them */
        for (int t = 0; t < 2 * m->n - 1; t++) {
            MapCell **list = m->diag[t];
            for (int k = 0; list[k]; k++)
                draw_cell_layer(m, list[k], 0, dst, sx, sy);
            for (int k = 0; list[k]; k++)
                draw_cell_layer(m, list[k], 1, dst, sx, sy);
        }
        for (int t = 0; t < 2 * m->n - 1; t++) {
            MapCell **list = m->diag[t];
            /* both part layers of a cell redraw over the sprites of the diagonals in front of it (0x41c6f8 calls 0x41b51a with
             * mode 1 = parts with the front flag and mode 2 = the others, +4 for the dither): the layer-0 parts of this diagonal
             * (walls, pillars) go over the earlier sprites first, then this diagonal's sprites, then its front-flag parts */
            for (int k = 0; list[k]; k++)
                draw_cell_dither(m, list[k], 0, dst, sx, sy);
            if (fn)
                fn(ud, t, dst, sx, sy);
            for (int k = 0; list[k]; k++)
                draw_cell_dither(m, list[k], 1, dst, sx, sy);
        }
        return;
    }
    for (int t = 0; t < 2 * m->n - 1; t++) {
        MapCell **list = m->diag[t];
        for (int k = 0; list[k]; k++)
            draw_cell_layer(m, list[k], 0, dst, sx, sy);
        if (fn)
            fn(ud, t, dst, sx, sy);
        for (int k = 0; list[k]; k++)
            draw_cell_layer(m, list[k], 1, dst, sx, sy);
    }
}
