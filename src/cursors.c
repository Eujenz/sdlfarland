/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "cursors.h"

#include <SDL.h>
#include <stdio.h>

#include "exe.h"

#define MAX_CUR 8

static struct {
    int id;
    SDL_Cursor *cur;
} g_cur[MAX_CUR];
static int g_ncur;
static int g_now = -1;
static int g_scale = 1; /* cursor_set_scale: 1..10 */

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Cursor group `group` -> its 1-bpp 32x32 image -> an SDL cursor. The Windows AND / XOR planes map to SDL's data /
 * mask: AND 1 XOR 0 transparent (data 0 mask 0), AND 0 XOR 0 black (1, 1), AND 0 XOR 1 white (0, 1),
 * AND 1 XOR 1 invert (1, 0); i.e. data = ~(AND ^ XOR), mask = ~AND. */
static SDL_Cursor *build(int group)
{
    size_t gn, cn;
    const uint8_t *g = exe_resource(12, group, &gn);
    if (!g || gn < 6 + 14 || rd16(g + 2) != 2 || rd16(g + 4) < 1)
        return NULL;
    const uint8_t *c = exe_resource(1, rd16(g + 6 + 12), &cn);
    if (!c || cn < 4 + 40 + 8)
        return NULL;
    int hx = rd16(c), hy = rd16(c + 2);
    const uint8_t *bi = c + 4;
    int w = (int)rd32(bi + 4), h2 = (int)rd32(bi + 8), bpp = rd16(bi + 14);
    int h = h2 / 2;
    if (w != 32 || h != 32 || bpp != 1)
        return NULL;
    const uint8_t *pal = bi + 40; /* two BGRX entries; index 1 is the colour of a set XOR bit */
    int flip = (pal[0] + pal[1] + pal[2]) > (pal[4] + pal[5] + pal[6]);
    const uint8_t *xr = pal + 8, *an = xr + 4 * h;
    if ((size_t)(an + 4 * h - c) > cn)
        return NULL;
    if (g_scale > 1) {
        /* Enlarged: an ARGB colour cursor, each pixel a g_scale x g_scale block. The colour cursor has no
         * "invert" pixel; those (AND 1 XOR 1) are drawn black. */
        int n = 32 * g_scale;
        SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormat(0, n, n, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!sf)
            return NULL;
        for (int y = 0; y < n; y++) {
            int src = h - 1 - y / g_scale;
            Uint32 *row = (Uint32 *)((Uint8 *)sf->pixels + (size_t)y * sf->pitch);
            for (int x = 0; x < n; x++) {
                int sx = x / g_scale, bit = 0x80 >> (sx & 7);
                int a = an[src * 4 + sx / 8] & bit, xo = (xr[src * 4 + sx / 8] ^ (flip ? 0xFF : 0)) & bit;
                row[x] = a ? (xo ? 0xFF000000u : 0u) : (xo ? 0xFFFFFFFFu : 0xFF000000u);
            }
        }
        SDL_Cursor *cc = SDL_CreateColorCursor(sf, hx * g_scale, hy * g_scale);
        SDL_FreeSurface(sf);
        return cc;
    }
    Uint8 data[128], mask[128];
    for (int y = 0; y < h; y++) {
        int src = h - 1 - y; /* DIB rows run bottom to top */
        for (int bx = 0; bx < 4; bx++) {
            int a = an[src * 4 + bx], x = xr[src * 4 + bx] ^ (flip ? 0xFF : 0);
            data[y * 4 + bx] = (Uint8)~(a ^ x);
            mask[y * 4 + bx] = (Uint8)~a;
        }
    }
    return SDL_CreateCursor(data, mask, 32, 32, hx, hy);
}

int cursor_current(void) { return g_now; }

void cursor_set_scale(int scale)
{
    scale = scale < 1 ? 1 : scale > 10 ? 10 : scale;
    if (scale == g_scale)
        return;
    g_scale = scale;
    int now = g_now;
    SDL_SetCursor(SDL_GetDefaultCursor());
    for (int i = 0; i < g_ncur; i++)
        if (g_cur[i].cur)
            SDL_FreeCursor(g_cur[i].cur);
    g_ncur = 0;
    g_now = -1;
    if (now != -1)
        cursor_set(now);
}

/* Cached cursor of resource group `id` at the current scale (NULL when it cannot be built). */
static SDL_Cursor *get(int id)
{
    for (int i = 0; i < g_ncur; i++)
        if (g_cur[i].id == id)
            return g_cur[i].cur;
    if (g_ncur >= MAX_CUR)
        return NULL;
    SDL_Cursor *c = build(id);
    g_cur[g_ncur].id = id;
    g_cur[g_ncur++].cur = c; /* NULL is cached too: no second attempt */
    return c;
}

void cursor_set(int id)
{
    if (id == g_now)
        return;
    g_now = id;
    SDL_Cursor *c = NULL; /* (FARLAND_CURSOR=1 logs every change: the cursor is not part of a captured frame) */
    /* CUR_BUSY: the original shows the system "arrow + busy" cursor in script mode; the port shows the plain arrow
     * instead (owner's choice, 2026-12-04: the spinning busy mark looked like a hang). The id stays CUR_BUSY for the
     * probes. The system arrow cannot be enlarged, so above scale 1 the game's own arrow (102) stands in for it. */
    if (id == CUR_SYSTEM || id == CUR_BUSY)
        c = g_scale > 1 ? get(CUR_ARROW) : NULL;
    else
        c = get(id);
    if (SDL_getenv("FARLAND_CURSOR"))
        fprintf(stderr, "cursor %d %s\n", id, c ? "built" : "default");
    SDL_SetCursor(c ? c : SDL_GetDefaultCursor());
}
