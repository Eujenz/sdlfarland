/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "palfx.h"
#include "dlog.h"

#include <stdio.h>
#include <string.h>

const PalSpec PALSPEC_NONE = {0, {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}};
const PalSpec PALSPEC_MAP = {1, {{0xa, 0x70, 0x20}, {0, 0, 0}, {0, 0, 0}}};
const PalSpec PALSPEC_CHAR = {1, {{0xa, 0x40, 0x90}, {0, 0, 0}, {0, 0, 0}}};
const PalSpec PALSPEC_UNITD = {1, {{0xa, 0x20, 0xd0}, {0, 0, 0}, {0, 0, 0}}};
const PalSpec PALSPEC_PICTURE = {1, {{0xa, 0xd0, 0x20}, {0, 0, 0}, {0, 0, 0}}};
const PalSpec PALSPEC_SYSTEM = {3, {{0xa, 0x40, 0x90}, {0x4a, 0x10, 0x10}, {0x5a, 0x10, 0xd0}}};

int palfx_on;

static PalOp g_from[256], g_to[256];
static int g_L = 128;       /* 0x45e33c */
static int g_speed;         /* 0x463228 */
static Uint32 g_t0;         /* 0x46374c */
static uint32_t g_serial = 1;

PalOp palfx_op_master(void)
{
    PalOp o = {PO_SCALE, {100, 100, 100}};
    return o;
}

PalOp palfx_op_scale(int r, int g, int b)
{
    PalOp o = {PO_SCALE, {(uint8_t)r, (uint8_t)g, (uint8_t)b}};
    return o;
}

PalOp palfx_op_half(void)
{
    PalOp o = {PO_HALF, {100, 100, 100}};
    return o;
}

PalOp palfx_op_white(void)
{
    PalOp o = {PO_WHITE, {100, 100, 100}};
    return o;
}

PalOp palfx_op_dusk(void)
{
    PalOp o = {PO_DUSK, {100, 100, 100}};
    return o;
}

PalOp palfx_op_rgb(int r, int g, int b)
{
    PalOp o = {PO_RGB, {(uint8_t)r, (uint8_t)g, (uint8_t)b}};
    return o;
}

static void apply(const PalOp *o, const int in[3], int out[3])
{
    switch (o->kind) {
    case PO_HALF: /* 0x414a2b: (c + 255) / 2 */
        for (int k = 0; k < 3; k++)
            out[k] = (in[k] + 255) >> 1;
        break;
    case PO_WHITE:
        out[0] = out[1] = out[2] = 255;
        break;
    case PO_RGB:
        out[0] = o->pct[0];
        out[1] = o->pct[1];
        out[2] = o->pct[2];
        break;
    case PO_DUSK: { /* 0x414615: byte0 (B) x0.6, byte1 (G) x0.8 (clamp), byte2 (R) = R + B'/2 (clamp) */
        int b = in[2] * 60 / 100;
        int g = in[1] * 80 / 100;
        int r = in[0] + (b >> 1);
        out[0] = r > 255 ? 255 : r;
        out[1] = g > 255 ? 255 : g;
        out[2] = b;
        break;
    }
    default:
        for (int k = 0; k < 3; k++) {
            int v = in[k] * o->pct[k] / 100; /* 0x44602e / 0x413d1f: integer percent, clamped at 255 (120 %) */
            out[k] = v > 255 ? 255 : v;
        }
        break;
    }
}

void palfx_reset(int black)
{
    PalOp m = palfx_op_master(), b = palfx_op_scale(0, 0, 0);
    for (int i = 0; i < 256; i++) {
        g_from[i] = g_to[i] = (black && i >= 10 && i < 0xf6) ? b : m;
    }
    g_L = 128;
    g_speed = 0;
    g_serial++;
}

void palfx_tick(Uint32 now)
{
    if (g_L >= 128 || g_speed <= 0)
        return;
    int l = (int)(((now - g_t0) / (Uint32)g_speed) & 0xffff);
    if (l > 128)
        l = 128;
    if (l != g_L) {
        g_L = l;
        g_serial++;
        if (g_L == 128) {
            memcpy(g_from, g_to, sizeof(g_from)); /* 0x408c87: from := target for every entry */
        }
    }
}

int palfx_busy(void)
{
    return g_L != 128;
}

uint32_t palfx_serial(void)
{
    return g_serial;
}

void palfx_set(int start, int count, const PalOp *ops, int speed, Uint32 now)
{
    if (g_dl_on)
        dl_pal(start, count, speed);
    palfx_tick(now);
    if (SDL_getenv("FS2_TRACE_PAL")) /* test aid */
        fprintf(stderr, "PAL 0x%x+0x%x kind %d pct %d,%d,%d speed %d t=%u\n", start, count, count ? ops[0].kind : 0,
                count ? ops[0].pct[0] : 0, count ? ops[0].pct[1] : 0, count ? ops[0].pct[2] : 0, speed, (unsigned)now);
    for (int k = 0; k < count; k++) {
        int i = start + k;
        if (i < 0 || i > 255)
            continue;
        g_from[i] = g_to[i];
        g_to[i] = ops[k];
    }
    if (speed <= 0) {
        for (int k = 0; k < count; k++) {
            int i = start + k;
            if (i >= 0 && i < 256)
                g_from[i] = g_to[i];
        }
        g_L = 128; /* 0x408f1a: immediate, ends every running fade */
        g_speed = 0;
    } else {
        g_speed = speed > 0xffff ? 0xffff : speed;
        g_L = 0;
        g_t0 = now;
    }
    g_serial++;
}

void palfx_set_all(int start, int count, PalOp op, int speed, Uint32 now)
{
    PalOp ops[256];
    if (count > 256)
        count = 256;
    for (int k = 0; k < count; k++)
        ops[k] = op;
    palfx_set(start, count, ops, speed, now);
}

void palfx_rgb(int idx, const int in[3], int out[3])
{
    if (idx < 0 || idx > 255) {
        out[0] = in[0];
        out[1] = in[1];
        out[2] = in[2];
        return;
    }
    int b[3];
    apply(&g_to[idx], in, b);
    if (g_L >= 128 || idx < 10 || idx >= 0xf6) {
        out[0] = b[0];
        out[1] = b[1];
        out[2] = b[2];
        return;
    }
    int a[3];
    apply(&g_from[idx], in, a);
    for (int k = 0; k < 3; k++)
        out[k] = a[k] + (b[k] - a[k]) * g_L / 128; /* 0x408d10..0x408d19: truncating division by 128 */
}

int palfx_ch(int idx, int ch, int c)
{
    int in[3] = {c, c, c}, out[3];
    palfx_rgb(idx, in, out);
    return out[ch];
}

void palfx_grade_palette(const SDL_Color *orig, int n, const PalSpec *sp, SDL_Color *out)
{
    for (int i = 0; i < n; i++) {
        int idx = i;
        for (int r = 0; sp && r < sp->n; r++)
            if (i >= sp->r[r].src && i < sp->r[r].src + sp->r[r].cnt)
                idx = sp->r[r].dst + i - sp->r[r].src;
        int in[3] = {orig[i].r, orig[i].g, orig[i].b}, o[3];
        palfx_rgb(idx, in, o);
        out[i] = orig[i];
        out[i].r = (Uint8)o[0];
        out[i].g = (Uint8)o[1];
        out[i].b = (Uint8)o[2];
    }
}

uint32_t palfx_hash(const SDL_Color *c, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h = (h ^ c[i].r) * 16777619u;
        h = (h ^ c[i].g) * 16777619u;
        h = (h ^ c[i].b) * 16777619u;
    }
    return h;
}

void palsurf_init(PalSurf *ps, const SDL_Surface *s8)
{
    memset(ps, 0, sizeof(*ps));
    if (s8 && s8->format->palette) {
        ps->n = s8->format->palette->ncolors < 256 ? s8->format->palette->ncolors : 256;
        memcpy(ps->orig, s8->format->palette->colors, sizeof(SDL_Color) * (size_t)ps->n);
    }
    ps->hash = palfx_hash(ps->orig, ps->n);
}

int palsurf_apply(PalSurf *ps, SDL_Surface *s8, const PalSpec *sp)
{
    if (!palfx_on || !s8 || !s8->format->palette || ps->n == 0)
        return 0;
    if (ps->serial == palfx_serial() && ps->spec == sp)
        return 0;
    ps->serial = palfx_serial();
    ps->spec = sp;
    SDL_Color out[256];
    palfx_grade_palette(ps->orig, ps->n, sp, out);
    uint32_t h = palfx_hash(out, ps->n);
    if (h == ps->hash)
        return 0;
    ps->hash = h;
    SDL_SetPaletteColors(s8->format->palette, out, 0, ps->n);
    return 1;
}

void palsurf_ungrade(PalSurf *ps, SDL_Surface *s8)
{
    if (!ps->spec || !s8 || !s8->format->palette) /* never graded */
        return;
    ps->spec = NULL; /* the next palsurf_apply grades again */
    ps->hash = palfx_hash(ps->orig, ps->n);
    SDL_SetPaletteColors(s8->format->palette, ps->orig, 0, ps->n);
}
