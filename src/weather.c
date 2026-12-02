/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "weather.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "palfx.h"
#include "video.h"

enum { WX_NONE, WX_SNOW, WX_RAIN, WX_STORM, WX_STAR, WX_WATER };

#define NPART 60 /* 0x45ccb8 = 0x3c */

/* An 8-bit image kept with its source palette so it can be graded like the map sheets (the originals relocate these
 * images to the map range 0x20..0x8f: 0x43dd17 / 0x445ee2(pal, 0x20, 0xa, 0x70)). */
typedef struct {
    SDL_Surface *raw, *img;
    int key;
    PalSurf ps;
} WImg;

static struct {
    int game, off, kind, map;
    WImg a;           /* snow / rain / cloud strips */
    WImg wf[6];       /* water: the six 340 x 170 frames of the animated sea (0x46ec98[0..5]) */
    int water_frame;  /* 0x46f13c */
    int water_fixed;  /* grid origin (0, 0) instead of the background origin */
    SDL_Surface *bolt; /* storm: lightning sheet (5 x 2 cells of 64 x 192), colour key = pixel (0,0) */
    SDL_Color bolt_pal[256];
    int bolt_n;
    Uint32 t_step;
    uint32_t rng;
    /* snow / rain: 0x45c980 x, 0x45c984 y, 0x45c854 state */
    int px[NPART], py[NPART], pst[NPART];
    /* storm: 0x46f13c layer offsets, 0x46f168 strike counter, 0x46ed40 bolt x */
    int off_x[11], strike, bolt_x;
    /* star field (0x41a054 / 0x41a111 / 0x41a308): 0x45ccf8 x, 0x45ccfa y, 0x45ccfe z (words), 0x46d274 speed (SYS 40) */
    int sx[NPART + 20], sy[NPART + 20], sz[NPART + 20];
    int star_speed;
} W;

static int wrand(int n)
{
    W.rng ^= W.rng << 13;
    W.rng ^= W.rng >> 17;
    W.rng ^= W.rng << 5;
    return n > 0 ? (int)(W.rng % (uint32_t)n) : 0;
}

static void wimg_free(WImg *w)
{
    SDL_FreeSurface(w->img);
    SDL_FreeSurface(w->raw);
    memset(w, 0, sizeof(*w));
}

/* key pixel (kx, ky) of the 8-bit image is the transparent colour (0x409053 + 0x40946a at the first use) */
static int wimg_load(WImg *w, const char *path, int kx, int ky)
{
    memset(w, 0, sizeof(*w));
    SDL_Surface *raw = video_load_bmp(path);
    if (!raw)
        return -1;
    int key = -1;
    if (raw->format->BitsPerPixel == 8 && kx < raw->w && ky < raw->h)
        key = ((const uint8_t *)raw->pixels)[ky * raw->pitch + kx];
    w->img = video_to_argb(raw, key);
    w->raw = raw;
    w->key = key;
    palsurf_init(&w->ps, raw);
    return w->img ? 0 : -1;
}

static void wimg_regrade(WImg *w)
{
    if (palfx_on && w->raw && w->img && palsurf_apply(&w->ps, w->raw, &PALSPEC_MAP))
        video_bake_argb(w->img, w->raw, w->key);
}

void weather_set_game(int game_no) { W.game = game_no; }
void weather_set_disabled(int off) { W.off = off; }
void weather_set_star_speed(int v) { W.star_speed = v; }

void weather_clear(void)
{
    wimg_free(&W.a);
    for (int i = 0; i < 6; i++)
        wimg_free(&W.wf[i]);
    W.water_frame = 0;
    SDL_FreeSurface(W.bolt);
    W.bolt = NULL;
    W.kind = WX_NONE;
    W.map = -1;
}

/* ---- FS1 tables ---- */
static const int SNOW_AMP[6] = {2, 8, 4, 10, 8, 16}; /* 0x44d638 words, 4 bytes per type */
static const int SNOW_DY[6] = {1, 1, 1, 1, 2, 2};    /* 0x44d63a */
static const int RAIN_DX[15] = {-5, -4, -3, -2, 0, -9, -7, -5, -4, 0, -12, -9, -7, -5, 0}; /* 0x44d5fc */
static const int RAIN_DY[15] = {32, 32, 32, 32, 32, 48, 48, 48, 48, 48, 64, 64, 64, 64, 64}; /* 0x44d5fe */

/* 0x43e31c(r, deg) = r * sin(deg), integer: r * T[k] >> 16 with T = trunc(65536 sin) (table 0x44efcc) */
static int isin(int r, int deg)
{
    deg %= 360;
    if (deg < 0)
        deg += 360;
    if (deg == 90)
        return r;
    if (deg == 270)
        return -r;
    int sgn = 1, d;
    if (deg <= 180) {
        d = deg > 90 ? deg - 90 : 90 - deg;
    } else {
        sgn = -1;
        d = deg > 270 ? deg - 270 : 270 - deg;
    }
    int t = (int)floor(sin((90 - d) * 3.14159265358979323846 / 180.0) * 65536.0 + 1e-6);
    int v = (r * t) >> 16;
    return sgn * v;
}

void weather_set_map(int map_no)
{
    weather_clear();
    W.map = map_no;
    W.rng = 0x2545F491u ^ (uint32_t)(map_no * 2654435761u);
    if (!W.rng)
        W.rng = 1;
    W.t_step = SDL_GetTicks();
    if (SDL_getenv("FARLAND_TRACE_WX")) /* test aid */
        fprintf(stderr, "weather: map %d game %d t=%u\n", map_no, W.game, (unsigned)W.t_step);
    if (W.game == 1 && (map_no == 25 || map_no == 61 || map_no == 76)) {
        /* 0x419766 case 0x19 / 0x3d / 0x4c: 80 stars of MAP/STAR.BMP (8 cells of 16 x 16, key pixel (0,0)) flying out of the
         * screen centre in perspective; map 76 clears the screen first */
        if (wimg_load(&W.a, "MAP/STAR.BMP", 0, 0) != 0)
            return;
        W.kind = WX_STAR;
        for (int i = 0; i < NPART + 20; i++) {
            W.sx[i] = wrand(0x500) - 0x280;
            W.sy[i] = wrand(0x3c0) - 0x1e0;
            W.sz[i] = wrand(0x12c);
        }
        return;
    }
    if (W.game == 1) {
        static const int snow[] = {8, 12, 13, 14, 28, 78};
        for (size_t k = 0; k < sizeof(snow) / sizeof(snow[0]); k++)
            if (map_no == snow[k])
                W.kind = WX_SNOW;
        if (map_no == 16)
            W.kind = WX_RAIN;
        if (W.kind == WX_NONE)
            return;
        if (wimg_load(&W.a, W.kind == WX_SNOW ? "MAP/SNOW.BMP" : "MAP/RAIN.BMP", 0, 0) != 0) {
            W.kind = WX_NONE;
            return;
        }
        for (int i = 0; i < NPART; i++) {
            if (W.kind == WX_SNOW) { /* 0x41ae36 */
                W.px[i] = wrand(0x2e4) - 100;
                W.py[i] = wrand(480);
                int t = wrand(6);
                W.pst[i] = t + wrand(100) * 8;
            } else { /* 0x41b0ed */
                W.px[i] = wrand(640);
                W.py[i] = wrand(480) - 0x30;
                W.pst[i] = wrand(15);
            }
        }
    } else if (W.game == 2) {
        if (map_no == 33 || map_no == 42 || map_no == 48 || map_no == 57) {
            /* the animated sea: 0x4219a6 (case 5, maps 48 / 57: frames c..h resp. f..k, grid anchored at the parallax background origin) and
             * 0x421065 (case 3, maps 33 / 42: frames c..h, grid fixed at (0, 0)); six St<nn><c>.bmp (340 x 170), loaded by 0x4221c8
             * (palette relocated to the map range, no colour key: opaque) */
            W.water_fixed = map_no == 33 || map_no == 42;
            for (int i = 0; i < 6; i++) {
                char path[32];
                snprintf(path, sizeof(path), "MAP/ST%02d%c.BMP", map_no, 'C' + (map_no == 57 ? 3 : 0) + i);
                if (wimg_load(&W.wf[i], path, 0, 0) != 0) {
                    weather_clear();
                    return;
                }
                W.wf[i].key = -1;
                if (W.wf[i].img) {
                    SDL_SetColorKey(W.wf[i].img, SDL_FALSE, 0);
                    SDL_SetSurfaceBlendMode(W.wf[i].img, SDL_BLENDMODE_NONE);
                }
            }
            W.kind = WX_WATER;
            W.water_frame = 0;
            return;
        }
        if (map_no == 35 || map_no == 36 || map_no == 37 || map_no == 78) {
            if (wimg_load(&W.a, "MAP/ST35B.BMP", 639, 431) != 0) /* key = pixel (0x27f, 0x1af) */
                return;
            W.kind = WX_STORM;
            memset(W.off_x, 0, sizeof(W.off_x));
            W.strike = 0;
            W.bolt_x = 0;
            SDL_Surface *raw = video_load_bmp("MAP/ST35C.BMP");
            if (raw && raw->format->BitsPerPixel == 8) {
                int key = ((const uint8_t *)raw->pixels)[0];
                W.bolt = video_to_argb(raw, key);
                W.bolt_n = raw->format->palette ? raw->format->palette->ncolors : 0;
                if (W.bolt_n > 256)
                    W.bolt_n = 256;
                if (W.bolt_n)
                    memcpy(W.bolt_pal, raw->format->palette->colors, sizeof(SDL_Color) * (size_t)W.bolt_n);
            }
            SDL_FreeSurface(raw);
        }
    }
}

static void storm_flash(Uint32 now)
{
    /* 0x421362: 0x408df0(palette of St35c + 0x80, 0x20, 0x70, speed 0), then 0x408df0(master, 0x20, 0xb0, speed 2) */
    PalOp ops[0x70];
    for (int k = 0; k < 0x70; k++) {
        int i = 0xa + k; /* relocated: entry 0x20 + k holds St35c palette[0xa + k] */
        SDL_Color c = i < W.bolt_n ? W.bolt_pal[i] : (SDL_Color){0, 0, 0, 255};
        ops[k] = palfx_op_rgb(c.r, c.g, c.b);
    }
    if (SDL_getenv("FARLAND_TRACE_WX")) /* test aid */
        fprintf(stderr, "weather: flash t=%u bolt x=%d\n",(unsigned)now, W.bolt_x);
    palfx_set(0x20, 0x70, ops, 0, now);
    palfx_set_all(0x20, 0xb0, palfx_op_master(), 2, now);
}

void weather_update(Uint32 now, int battle)
{
    if (W.kind == WX_NONE)
        return;
    if (W.kind == WX_STAR) { /* 0x41a154: a step every >= 20 ms */
        if (now - W.t_step < 20u)
            return;
        W.t_step = now;
        int speed = W.map == 25 ? 0x114 : W.map == 61 ? 10 : W.star_speed;
        for (int i = 0; i < NPART + 20; i++) {
            W.sz[i] = (int16_t)(W.sz[i] - speed);
            if (W.sz[i] < 100) {
                W.sx[i] = wrand(0x500) - 0x280;
                W.sy[i] = wrand(0x3c0) - 0x1e0;
                W.sz[i] += 300;
            }
        }
        return;
    }
    if (W.kind == WX_WATER) { /* 0x421a3c: the frame advances when more than 200 ms have passed (0x46f20c := now) */
        if (now - W.t_step > 200u) {
            W.t_step = now;
            W.water_frame = (W.water_frame + 1) % 6;
        }
        return;
    }
    if (W.game == 1 && W.off)
        return;
    if (now - W.t_step < 50u)
        return;
    W.t_step = now;
    if (W.kind == WX_SNOW) { /* 0x41afb8 */
        for (int i = 0; i < NPART; i++) {
            int t = W.pst[i] & 7;
            W.py[i] += SNOW_DY[t < 6 ? t : 0];
            W.pst[i] += 8;
            while (W.py[i] >= 0x1e0) {
                W.px[i] = wrand(0x2e4) - 100;
                W.py[i] -= 0x1e8;
                W.pst[i] &= 7;
            }
        }
    } else if (W.kind == WX_RAIN) { /* 0x41b1eb */
        for (int i = 0; i < NPART; i++) {
            int s = W.pst[i];
            W.px[i] += RAIN_DX[s];
            W.py[i] += RAIN_DY[s];
            while (W.px[i] + 0x10 <= 0)
                W.px[i] += 0x290;
            while (W.py[i] >= 0x1e0)
                W.py[i] -= 0x210;
        }
    } else if (W.kind == WX_STORM) { /* 0x4212a1 */
        for (int i = 0; i <= 10; i++) {
            W.off_x[i] += 11 - i;
            while (W.off_x[i] > 0)
                W.off_x[i] -= 0x280 - 32 * i;
        }
        if (W.strike > 0)
            W.strike--;
        if (W.bolt && wrand(W.strike + 1) == 0) {
            W.bolt_x = wrand(0x280);
            W.strike = 10;
            if (battle && W.game == 2)
                storm_flash(now);
        }
    }
}

/* 0x41a308: draw pass of the star field */
static void star_draw(SDL_Surface *dst)
{
    if (!W.a.img)
        return;
    wimg_regrade(&W.a);
    for (int i = 0; i < NPART + 20; i++) {
        int z = W.sz[i];
        int f = (z - 100) / 25;
        if (f > 7)
            f = 7;
        int x = W.sx[i] * 100 / (z + 100) + 0x140, y = W.sy[i] * 100 / (z + 100) + 0xf0;
        if (x < 0 || y < 0 || x > 0x280 || y > 0x1e0)
            W.sz[i] = 0;
        SDL_Rect src = {(7 - (f < 0 ? 0 : f)) * 16, 0, 16, 16};
        SDL_Rect d = {x - 8, y - 8, 0, 0};
        SDL_BlitSurface(W.a.img, &src, dst, &d);
    }
}

void weather_draw_back(SDL_Surface *dst, int bgx, int bgy)
{
    if (W.kind == WX_WATER) {
        /* 0x421a80: the frame tiled over the screen on the background layer, grid 340 x 170 anchored at the parallax
         * background origin (bgx, bgy) = 0x420a74's (x, y); start = (v % 340) - 340 with C remainder semantics */
        WImg *w = &W.wf[W.water_frame];
        if (!w->img)
            return;
        wimg_regrade(w);
        SDL_FillRect(dst, NULL, SDL_MapRGB(dst->format, 0, 0, 0));
        if (W.water_fixed)
            bgx = bgy = 0;
        for (int x = bgx % 340 - 340; x < 0x280; x += 340)
            for (int y = bgy % 170 - 170; y < 0x1e0; y += 170) {
                SDL_Rect d = {x, y, 0, 0};
                SDL_BlitSurface(w->img, NULL, dst, &d);
            }
        return;
    }
    if (W.kind == WX_STAR && W.map == 76) {
        SDL_FillRect(dst, NULL, SDL_MapRGB(dst->format, 0, 0, 0)); /* 0x4195f4: the frame starts with a clear (map 76: 0x41a319) */
        return;
    }
    if (W.kind != WX_STORM || !W.a.img)
        return;
    wimg_regrade(&W.a);
    SDL_FillRect(dst, NULL, SDL_MapRGB(dst->format, 0, 0, 0));
    /* 0x4213a7: the bolt first (St35c, 5 x 2 cells of 64 x 192, cell = strike counter % 10), stamped at y = 0xa0 and
     * 0x160; then the 11 cloud strips from the far one (10) to the near one (0): strip i is the source rows
     * 32 i + 16 min(i, 5) .. + (i < 5 ? 0x30 : 0x20), 640 - 32 i wide, tiled horizontally from off[i] at y = 16 i */
    if (W.bolt && W.strike > 0) {
        int c = W.strike % 10;
        SDL_Rect src = {(c % 5) * 64, (c / 5) * 192, 64, 192};
        for (int y = 0xa0; y < 0x1e0; y += 0xc0) {
            SDL_Rect d = {W.bolt_x, y, 0, 0};
            SDL_BlitSurface(W.bolt, &src, dst, &d);
        }
    }
    for (int i = 10; i >= 0; i--) {
        int w = 0x280 - 32 * i, h = i >= 5 ? 0x20 : 0x30;
        int y0 = 32 * i + 16 * (i < 5 ? i : 5);
        SDL_Rect src = {0, y0, w, h};
        for (int x = W.off_x[i]; x < 0x280; x += w) {
            SDL_Rect d = {x, 16 * i, 0, 0};
            SDL_BlitSurface(W.a.img, &src, dst, &d);
        }
    }
}

/* The star pass runs between the parallax background and the tiles / sprites (FS.EXE 0x4195a2 calls 0x419766 with the
 * draw flag set right after the background blit, 0x41a308 skips the draw for flag 0): stars are behind every unit on
 * all star maps (live check, FS1 EVENT25 maps 76 / 25: no star pixel over a sprite). */
void weather_draw_stars(SDL_Surface *dst)
{
    if (W.kind == WX_STAR)
        star_draw(dst);
}

void weather_draw_front(SDL_Surface *dst)
{
    if ((W.kind != WX_SNOW && W.kind != WX_RAIN) || !W.a.img || W.off)
        return;
    wimg_regrade(&W.a);
    for (int i = 0; i < NPART; i++) {
        if (W.kind == WX_SNOW) {
            int t = W.pst[i] & 7, cnt = W.pst[i] >> 3;
            SDL_Rect src = {0, (t >> 1) * 16, 16, 16};
            int x = W.px[i] + isin(SNOW_AMP[t < 6 ? t : 0], cnt * 10) + cnt;
            SDL_Rect d = {x, W.py[i], 0, 0};
            SDL_BlitSurface(W.a.img, &src, dst, &d);
        } else {
            /* 0x41b189: every drop is the cell (0, 0, 16, 32) of RAIN.BMP; only the step differs */
            SDL_Rect src = {0, 0, 16, 32};
            SDL_Rect d = {W.px[i], W.py[i], 0, 0};
            SDL_BlitSurface(W.a.img, &src, dst, &d);
        }
    }
}
