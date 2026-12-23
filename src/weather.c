/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "weather.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "map.h"
#include "palfx.h"
#include "video.h"

enum { WX_NONE, WX_SNOW, WX_RAIN, WX_STORM, WX_STAR, WX_WATER, WX_CANDLE, WX_ROTBG, WX_CART, WX_SKY, WX_SPARK, WX_TWIN };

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
    /* FS2 0x420aea cases 0 / 2 / 7 / 8 (docs/engine/battle.md "Map background animations") */
    WImg big;                 /* case 7: St54d, the 1024 x 1408 ground */
    int bgx, bgy;             /* last parallax background origin (weather_draw_back), used by the over-background passes */
    int candle;               /* case 0: [0x46f13c] 0..4 */
    int rot;                  /* pixel columns the background picture has been rotated by (0x46f0d0 / 0x45cca0, unwrapped) */
    int rot_ms;               /* rotation period (0 = the picture is static) */
    Uint32 rot_t;
    int pal_case;             /* FS1 0x419766: 0 = colour shimmer (0x82..0x87), 2 = rotating palette (0x88..0x8f), -1 none */
    int pal_phase;
    Uint32 pal_t;
    int ground_x, ground_y;   /* case 7: 0x46ed40 / 0x46ed44 */
    int rail_x, rail_y;       /* case 7: 0x46ed50 / 0x46ed54 */
    int cart_f;               /* case 7: [0x46f13c] & 3 */
    int sky_off[3];           /* case 8: 0x46f13c.. */
    /* FS1 0x419766 cases 3 / 6 / 1 (docs/engine/battle.md "Map background animations") */
    const Map *m;             /* the loaded map (weather_update_map) */
    int scx, scy;             /* camera (weather_set_scroll) */
    int spx[80], spy[80], spc[80], spf[80]; /* case 3: 0x45ccf8 x, 0x45ccfa y, 0x45ccfc column, 0x45ccfe frame (80 sparkles of st23b) */
    Uint32 sp_t;              /* 0x45d01c */
    WImg pic;                 /* case 6: the bg picture as a keyed sprite sheet (key = pixel (0, 0)) */
    int twin_f;               /* case 6: 0x45d014 / 0x45d018 (both step together, 0..6) */
    Uint32 twin_t;
    int l16;                  /* map 16: the lightning pictures St16C..F are loaded (WImg wl[4]) */
    WImg wl[4];
    int l16_show;             /* picture index shown by the current layer build, -1 none */
    int l16_x, l16_y;
    Uint32 l16_until, l16_now;
    int bolt_pending;         /* a flash was started: the palette fade runs in palfx */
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
    map_shared_palette_fix(raw); /* the weather images never write the palette: they show the map's shared colours */
    int key = -1;
    if (raw->format->BitsPerPixel == 8 && kx < raw->w && ky < raw->h)
        key = ((const uint8_t *)raw->pixels)[ky * raw->pitch + kx];
    w->img = video_to_argb(raw, key);
    w->raw = raw;
    w->key = key;
    palsurf_init(&w->ps, raw);
    return w->img ? 0 : -1;
}

/* an image blitted without the colour key (the draw flag 0 of 0x40922a): every pixel is opaque */
static int wimg_load_opaque(WImg *w, const char *path)
{
    if (wimg_load(w, path, 0, 0) != 0)
        return -1;
    SDL_FreeSurface(w->img);
    w->key = -1;
    w->img = video_to_argb(w->raw, -1);
    if (w->img)
        SDL_SetSurfaceBlendMode(w->img, SDL_BLENDMODE_NONE);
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
    wimg_free(&W.big);
    for (int i = 0; i < 6; i++)
        wimg_free(&W.wf[i]);
    W.water_frame = 0;
    W.candle = W.rot = W.cart_f = 0;
    W.rot_ms = 0;
    W.pal_case = -1;
    W.pal_phase = 0;
    memset(W.sky_off, 0, sizeof(W.sky_off));
    wimg_free(&W.pic);
    for (int i = 0; i < 4; i++)
        wimg_free(&W.wl[i]);
    W.l16 = 0;
    W.l16_show = -1;
    W.twin_f = 0;
    W.m = NULL;
    audio_play_loop(NULL, 0); /* the ambience of map 21 ends with the map (0x41bda7 frees the sound slots) */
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

static int s_event;
void weather_set_event(int event_no) { s_event = event_no; }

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
    if (W.game == 1) { /* FS1 0x419766 cases that act on the palette / the bg picture (docs/engine/battle.md "Map background animations") */
        if (map_no == 16 || map_no == 22 || map_no == 64) { /* case 1: the bg picture (clouds) rotates one column per 50 ms */
            W.rot_ms = 50;
            W.rot_t = W.t_step;
        } else if (map_no == 82 || map_no == 99) { /* case 8: the same per 60 ms */
            W.rot_ms = 60;
            W.rot_t = W.t_step;
        } else if (map_no == 1 || map_no == 6 || map_no == 9 || map_no == 81 || map_no == 89 || map_no == 95) {
            W.pal_case = 0;
            W.pal_t = W.t_step;
        } else if (map_no == 19) { /* case 2: the waterfall: palette rotation + the looped "fall" sound, 2000 Hz below its own rate */
            W.pal_case = 2;
            W.pal_t = W.t_step;
            audio_play_loop("WAVE/FALL.WAV", 2000);
        }
    }
    if (W.game == 1 && map_no == 16) { /* case 1 (0x41998b): the lightning pictures St16C..F, loaded with the sound at the first call */
        int ok = 1;
        static const char *nm[4] = {"MAP/ST16C.BMP", "MAP/ST16D.BMP", "MAP/ST16E.BMP", "MAP/ST16F.BMP"};
        for (int i = 0; i < 4; i++)
            ok = ok && wimg_load_opaque(&W.wl[i], nm[i]) == 0;
        W.l16 = ok;
        W.l16_show = -1;
        W.sp_t = W.t_step;
    }
    if (W.game == 1 && map_no == 23) { /* case 3 (0x419da3): 80 sparkles of st23b.bmp (10 x 5 cells of 32 x 32) over a flat fill */
        if (wimg_load_opaque(&W.a, "MAP/ST23B.BMP") != 0)
            return;
        W.kind = WX_SPARK;
        for (int i = 0; i < 80; i++) {
            W.spx[i] = (wrand(0x500) & ~0x1f) - 0x140;
            W.spy[i] = (wrand(0x3c0) & ~0x1f) - 0xf0;
            W.spc[i] = wrand(10);
            W.spf[i] = wrand(20);
        }
        W.sp_t = W.t_step;
        return;
    }
    if (W.game == 1 && (map_no == 30 || map_no == 31 || map_no == 32)) { /* case 6 (0x41a6aa): two animated sprites of the bg sheet */
        W.kind = WX_TWIN;
        W.twin_f = 0;
        W.twin_t = W.t_step;
        return;
    }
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
        if (map_no == 21) { /* case 1 (0x420cb2): the looped crowd noise wave\SPECTATE.wav (DirectSound Play(looping)) while the map is loaded */
            audio_play_loop("WAVE/SPECTATE.WAV", 0);
            return;
        }
        if (map_no == 16) { /* case 0 (0x420b45): St16d / St16e, 240 x 288, key = pixel (0, 0): the candle flames on the altar of the bg picture */
            for (int i = 0; i < 2; i++) {
                char path[32];
                snprintf(path, sizeof(path), "MAP/ST16%c.BMP", 'D' + i);
                if (wimg_load(&W.wf[i], path, 0, 0) != 0) {
                    weather_clear();
                    return;
                }
            }
            W.kind = WX_CANDLE;
            return;
        }
        if (map_no == 23 || map_no == 26 || map_no == 52) { /* case 2 (0x420cf7): the bg picture rotates one pixel column to the left per 100 ms */
            W.rot_ms = 100;
            W.rot_t = W.t_step;
            if (map_no == 52) {
                W.kind = WX_ROTBG; /* St52c / St52d (400 x 480, key = pixel (0, 0)) are drawn on top at the bg origin and + 400 */
                for (int i = 0; i < 2; i++) {
                    char path[32];
                    snprintf(path, sizeof(path), "MAP/ST52%c.BMP", 'C' + i);
                    if (wimg_load(&W.wf[i], path, 0, 0) != 0)
                        wimg_free(&W.wf[i]);
                }
            }
            return;
        }
        if (map_no == 54) { /* case 7 (0x4215ea): the mine-cart ride: scrolling ground (St54d), rails (St54c), cart (St54b), all fixed to the screen */
            if (wimg_load(&W.big, "MAP/ST54D.BMP", 0, 0) != 0 || wimg_load(&W.wf[0], "MAP/ST54C.BMP", 0, 0) != 0 ||
                wimg_load(&W.wf[1], "MAP/ST54B.BMP", 0, 0) != 0) {
                weather_clear();
                return;
            }
            W.big.key = -1; /* opaque */
            if (W.big.img) {
                SDL_SetColorKey(W.big.img, SDL_FALSE, 0);
                SDL_SetSurfaceBlendMode(W.big.img, SDL_BLENDMODE_NONE);
            }
            W.ground_x = 0x180;
            W.ground_y = 0x140;
            W.rail_x = 0;
            W.rail_y = 0x120;
            W.cart_f = 0;
            W.kind = WX_CART;
            return;
        }
        if (map_no == 69) { /* case 8 (0x421b2b): three sky strips St69c..h (480 x 112, key = pixel (0, 0)) scrolling over the lower part of the bg picture */
            for (int i = 0; i < 6; i++) {
                char path[32];
                snprintf(path, sizeof(path), "MAP/ST69%c.BMP", 'C' + i);
                if (wimg_load(&W.wf[i], path, 0, 0) != 0) {
                    weather_clear();
                    return;
                }
            }
            W.kind = WX_SKY;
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

/* FS1 lightning flash (0x41a7f6 / 0x419d45): the map colours 0x20..0x8f take the bg picture's palette at once, the character colours
 * 0x90..0xcf drop to 40 %, then everything fades back to the master colours at 8 ms per step */
static void pic_flash(Uint32 now)
{
    if (!W.m || !W.m->bg_raw || !W.m->bg_raw->format->palette)
        return;
    const SDL_Palette *pal = W.m->bg_raw->format->palette;
    PalOp ops[0x70];
    for (int k = 0; k < 0x70; k++) {
        int i = 0xa + k;
        SDL_Color c = i < pal->ncolors ? pal->colors[i] : (SDL_Color){0, 0, 0, 255};
        ops[k] = palfx_op_rgb(c.r, c.g, c.b);
    }
    if (SDL_getenv("FARLAND_TRACE_WX")) /* test aid */
        fprintf(stderr, "weather: fs1 flash t=%u\n", (unsigned)now);
    palfx_set(0x20, 0x70, ops, 0, now);
    palfx_set_all(0x90, 0x40, palfx_op_scale(40, 40, 40), 0, now);
    palfx_set_all(0x20, 0xb0, palfx_op_master(), 8, now);
}

void weather_set_scroll(int sx, int sy)
{
    W.scx = sx;
    W.scy = sy;
}

void weather_update(Uint32 now, int battle)
{
    if (W.kind == WX_SPARK) { /* 0x419e76: every > 100 ms all 80 frames step; past 20 the sparkle respawns */
        if (now - W.sp_t > 100u) {
            W.sp_t = now;
            for (int i = 0; i < 80; i++) {
                if (++W.spf[i] > 20) {
                    W.spx[i] = (wrand(0x500) & ~0x1f) - 0x140;
                    W.spy[i] = (wrand(0x3c0) & ~0x1f) - 0xf0;
                    W.spc[i] = wrand(10);
                    W.spf[i] = 0;
                }
            }
        }
        return;
    }
    if (W.kind == WX_TWIN) { /* 0x41a6b0: the frame steps when > 50 ms passed; in a battle 1 / 200 per layer build (= per presented frame, see "Spin-rate stepping") a lightning flash (0x41a7c9) */
        if (now - W.twin_t > 50u) {
            W.twin_t = now;
            W.twin_f = (W.twin_f + 1) % 7;
        }
        if (battle && W.m && s_event >= 40 && s_event <= 49 && !palfx_busy() && wrand(200) == 0) { /* 0x41a787: current EVENT 40..49 only */
            audio_play_sfx_att("WAVE/magic04.WAV", 0);
            pic_flash(now);
        }
        return;
    }
    W.l16_now = now;
    if (W.l16 && battle && !palfx_busy()) { /* 0x419c71: 1 / 50 per layer build (= per presented frame): one of four pictures, its sound pitch and (the two big ones) the flash */
        static const int LX[4] = {496, 0, 144, 0}, LY[4] = {48, 48, 192, 16}, LD[4] = {200, 400, 1000, 1400};
        const char *fb = SDL_getenv("FARLAND_FORCE_BOLT"); /* test aid: every layer build strikes with picture i (the live check forces the exe's RNG alike) */
        if (fb || wrand(50) == 0) {
            int i = fb ? atoi(fb) & 3 : wrand(4);
            int pw = W.m && W.m->bg ? W.m->bg->w : 950;
            int x = W.bgx + LX[i] - weather_bg_shift(pw) + pw;
            if (x >= 0x280)
                x -= pw;
            W.l16_show = i;
            W.l16_x = x;
            W.l16_y = W.bgy + LY[i];
            W.l16_until = now + 1u; /* one layer build = this frame only */
            if (SDL_getenv("FARLAND_TRACE_WX")) /* test aid */
                fprintf(stderr, "weather: bolt %d at %d,%d t=%u\n", i, x, W.l16_y, (unsigned)now);
            audio_play_sfx_att("WAVE/magic04.WAV", LD[i]);
            if (i < 2)
                pic_flash(now);
        }
    }
    if (W.rot_ms && now - W.rot_t >= (Uint32)W.rot_ms) { /* FS2 0x420dc7 (>= 100 ms, 0x46f20c := now), FS1 0x419a31 (50 ms) / 0x41a4c4 (60 ms) */
        W.rot_t = now;
        W.rot++;
    }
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
    if (W.kind == WX_CANDLE) { /* 0x420c05: frame 0..4; the 100 ms gate compares with 0x46f20c, which nothing stores for this case, so the
                                  exe steps once per main-loop spin (no Sleep / limiter in the loop): the port steps once per presented frame */
        const char *fc = SDL_getenv("FARLAND_FORCE_CANDLE"); /* test aid: hold the flame frame (the live check holds the exe's word alike) */
        W.candle = fc ? atoi(fc) % 5 : (W.candle + 1) % 5;
        return;
    }
    if (W.kind == WX_CART) { /* 0x42171f: >= 50 ms (0x46f20c := now) */
        if (now - W.t_step >= 50u) {
            W.t_step = now;
            W.ground_x -= 2;
            W.ground_y += 1;
            if (W.ground_x < -0x280) {
                W.ground_x += 0x400;
                W.ground_y -= 0x200;
            }
            W.rail_x += 0x18;
            W.rail_y -= 0xc;
            if (W.rail_x > 0) {
                W.rail_x -= 0xc0;
                W.rail_y += 0x60;
            }
            W.cart_f = (W.cart_f + 1) & 3;
        }
        return;
    }
    if (W.kind == WX_SKY) { /* 0x421c15: the 50 ms gate is never stored (0x46f20c): once per main-loop spin, here once per presented frame */
        for (int i = 0; i < 3; i++) {
            W.sky_off[i] += 3 - i;
            while (W.sky_off[i] > -0x1e0)
                W.sky_off[i] -= 0x3c0;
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
    W.bgx = bgx;
    W.bgy = bgy;
    if (W.kind == WX_CART && W.big.img && W.wf[0].img && W.wf[1].img) {
        /* 0x421810: the layer is cleared, then (1) the 640 x 480 window of St54d at (ground_x, ground_y) -> (0, 0), plus (when ground_x < 0) the window
         * shifted by (+1024, -512) (the ground is periodic with that vector), clipped like 0x409554; (2) the rails St54c from (rail_x, rail_y) in steps
         * of (+192, -96) while x < 640; (3) the cart: cell (frame & 1, frame >> 1) of the 2 x 2 sheet St54b (176 x 112) at (0xe0, 0xb8) */
        wimg_regrade(&W.big);
        wimg_regrade(&W.wf[0]);
        wimg_regrade(&W.wf[1]);
        SDL_FillRect(dst, NULL, SDL_MapRGB(dst->format, 0, 0, 0));
        SDL_Rect s1 = {W.ground_x, W.ground_y, 0x280, 0x1e0}, d1 = {0, 0, 0, 0};
        SDL_BlitSurface(W.big.img, &s1, dst, &d1);
        if (W.ground_x < 0) {
            SDL_Rect s2 = {W.ground_x + 0x400, W.ground_y - 0x200, 0x280, 0x1e0}, d2 = {0, 0, 0, 0};
            SDL_BlitSurface(W.big.img, &s2, dst, &d2);
        }
        for (int x = W.rail_x, y = W.rail_y; x < 0x280; x += 0xc0, y -= 0x60) {
            SDL_Rect d = {x, y, 0, 0};
            SDL_BlitSurface(W.wf[0].img, NULL, dst, &d);
        }
        SDL_Rect cs = {(W.cart_f & 1) * 0xb0, (W.cart_f >> 1) * 0x70, 0xb0, 0x70}, cd = {0xe0, 0xb8, 0, 0};
        SDL_BlitSurface(W.wf[1].img, &cs, dst, &cd);
        return;
    }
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
static void fill_idx(SDL_Surface *dst, int idx, int r, int g, int b)
{
    int in[3] = {r, g, b}, out[3];
    palfx_rgb(idx, in, out);
    SDL_FillRect(dst, NULL, SDL_MapRGB(dst->format, (Uint8)out[0], (Uint8)out[1], (Uint8)out[2]));
}

void weather_draw_stars(SDL_Surface *dst)
{
    if (W.kind == WX_STAR)
        star_draw(dst);
    if (W.kind == WX_SPARK && W.a.img) { /* 0x419f52: the whole layer := colour 0x20 (the 1 x 1 bg picture is gone), then the cells (opaque) at the bg origin + (x, y) */
        static const int ROW[13] = {4, 3, 2, 1, 0, 0, 0, 0, 0, 1, 2, 3, 4}; /* 0x44d5b8 */
        wimg_regrade(&W.a);
        fill_idx(dst, 0x20, 1, 1, 1);
        for (int i = 0; i < 80; i++) {
            if (W.spf[i] < 0 || W.spf[i] >= 13)
                continue;
            SDL_Rect src = {W.spc[i] * 32, ROW[W.spf[i]] * 32, 32, 32}, d = {W.bgx + W.spx[i], W.bgy + W.spy[i], 0, 0};
            SDL_BlitSurface(W.a.img, &src, dst, &d);
        }
    }
    if (W.kind == WX_TWIN && W.m) { /* 0x41a741: the layer := colour 0x20 / 0x3f / 0x31, then two sprites of the sheet (64 x 80 cells, key pixel (0, 0)) at tiles (12, 15), (16, 15) */
        if (!W.pic.img && W.m->bg_raw) {
            W.pic.raw = SDL_ConvertSurface(W.m->bg_raw, W.m->bg_raw->format, 0);
            if (W.pic.raw) {
                W.pic.key = ((const uint8_t *)W.pic.raw->pixels)[0];
                W.pic.img = video_to_argb(W.pic.raw, W.pic.key);
                palsurf_init(&W.pic.ps, W.pic.raw);
            }
        }
        int idx = W.map == 30 ? 0x20 : W.map == 31 ? 0x3f : 0x31;
        if (idx == 0x20)
            fill_idx(dst, idx, 1, 1, 1);
        else
            fill_idx(dst, idx, 0, 0, 0);
        if (W.pic.img) {
            wimg_regrade(&W.pic);
            static const int TX[2] = {12, 16}, DY[2] = {0x70, 0x88};
            for (int k = 0; k < 2; k++) {
                int wx, wy;
                map_tile_world(W.m, TX[k], 15, &wx, &wy);
                SDL_Rect src = {W.twin_f * 64, k * 80, 64, 80}, d = {wx - W.scx - 0x20, wy - W.scy - DY[k], 0, 0};
                if (SDL_getenv("FARLAND_TRACE_WX")) /* test aid */
                    fprintf(stderr, "weather: twin %d at %d,%d frame %d (scroll %d,%d)\n", k, d.x, d.y, W.twin_f, W.scx, W.scy);
                SDL_BlitSurface(W.pic.img, &src, dst, &d);
            }
        }
    }
    if (W.l16_show >= 0 && W.wl[W.l16_show].img && (int)(W.l16_now - W.l16_until) < 0) { /* 0x419ce9: the lightning picture (opaque) */
        wimg_regrade(&W.wl[W.l16_show]);
        SDL_Rect d = {W.l16_x, W.l16_y, 0, 0};
        SDL_BlitSurface(W.wl[W.l16_show].img, NULL, dst, &d);
    }
    /* the animated pieces that 0x420aea draws on the background layer after the bg picture (called only for maps with a picture) */
    if (W.kind == WX_CANDLE) { /* 0x420c45: frames 0 1 (2 = nothing: 0x46ec98[2] is empty) 1 1 at (x + 0x3f0, y + 0x80) */
        int idx = W.candle < 3 ? W.candle : 1;
        if (idx < 2 && W.wf[idx].img) {
            wimg_regrade(&W.wf[idx]);
            SDL_Rect d = {W.bgx + 0x3f0, W.bgy + 0x80, 0, 0};
            SDL_BlitSurface(W.wf[idx].img, NULL, dst, &d);
        }
    } else if (W.kind == WX_ROTBG) { /* 0x420ff6: St52c at (x, y), St52d at (x + 0x190, y) */
        for (int i = 0; i < 2; i++)
            if (W.wf[i].img) {
                wimg_regrade(&W.wf[i]);
                SDL_Rect d = {W.bgx + 0x190 * i, W.bgy, 0, 0};
                SDL_BlitSurface(W.wf[i].img, NULL, dst, &d);
            }
    } else if (W.kind == WX_SKY) { /* 0x421c91: layers 2, 1, 0 (far to near) of 480-wide strips at y = 400 - 64 i, from x + off[i], alternating images 2i / 2i + 1 */
        for (int i = 2; i >= 0; i--) {
            int k = 0;
            for (int x = W.bgx + W.sky_off[i]; x < 0x280; x += 0x1e0, k++) {
                if (x + 0x1e0 < 0)
                    continue;
                WImg *w = &W.wf[2 * i + (k & 1)];
                if (!w->img)
                    continue;
                wimg_regrade(w);
                SDL_Rect s = {0, 0, 0x1e0, 0x70}, d = {x, 0x190 - (i << 6), 0, 0};
                SDL_BlitSurface(w->img, &s, dst, &d);
            }
        }
    }
}

/* FS1 0x419766 cases 0 and 2: colour animation of the map palette (every sheet and the bg picture share it) */
void weather_update_map(Map *m, Uint32 now)
{
    W.m = m;
    /* case 2 (waterfall) has a stored 50 ms gate (0x45d01c, guest steps exactly 50 ms); case 0 (shimmer) has none: one step per main-loop spin
       (here: per presented frame) */
    if (!m || W.pal_case < 0 || palfx_busy() /* 0x40859e: a palette fade is running */ || (W.pal_case == 2 && now - W.pal_t < 50u))
        return;
    W.pal_t = now;
    if (W.pal_case == 2) { /* 0x41991b: palette entries 0x88..0x8f (map sheet colours 114..121) rotate by one */
        map_pal_cycle(m, 114, 8);
    } else { /* 0x4197d1: entries 0x82..0x87 (colours 108..113) := colours T[phase][i] (table 0x44d51c, 5 phases), phase + 1 mod 5 */
        static const int T[5][6] = {{116, 117, 117, 118, 118, 119}, {117, 116, 117, 118, 118, 119}, {117, 116, 118, 117, 118, 119},
                                    {116, 117, 118, 117, 119, 118}, {116, 117, 117, 118, 119, 118}};
        map_pal_copy(m, 108, T[W.pal_phase], 6);
        W.pal_phase = (W.pal_phase + 1) % 5;
    }
}

/* case 2: how far the bg picture (width w) has been rotated to the left (0x46f0d0 modulo the width) */
int weather_bg_shift(int w)
{
    return W.rot_ms && w > 0 ? W.rot % w : 0;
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

/* FS1 whole-map view of maps 30..32 (0x413c00..0x413c2a, 0x413df6..0x413fba): the client filled like the field layer,
 * then the two sheet sprites (frame 0) of tiles (12, 15) / (16, 15) stretched by the view's scale (+2 px each way). */
void weather_sat_backdrop(SDL_Surface *dst, int map_no)
{
    int idx = map_no == 30 ? 0x20 : map_no == 31 ? 0x3f : 0x31;
    if (idx == 0x20)
        fill_idx(dst, idx, 1, 1, 1);
    else
        fill_idx(dst, idx, 0, 0, 0);
}

void weather_sat_sprites(SDL_Surface *dst, const Map *m, int x0, int y0, int cw, int ch)
{
    if (W.kind != WX_TWIN || !W.pic.img || !m)
        return;
    static const int TX[2] = {12, 16}, DY[2] = {0x70, 0x88};
    for (int k = 0; k < 2; k++) {
        int wx, wy;
        map_tile_world(m, TX[k], 15, &wx, &wy);
        wx -= 0x20;
        wy -= DY[k];
        SDL_Rect src = {0, k * 80, 64, 80};
        SDL_Rect d = {x0 + wx * cw / m->world_w, y0 + wy * ch / m->world_h, 64 * cw / m->world_w + 2, 80 * ch / m->world_h + 2};
        SDL_BlitScaled(W.pic.img, &src, dst, &d);
    }
}

/* the background picture at (x, y), its columns rotated like the field's (FS2 maps 23 / 26 / 52 turn the picture itself) */
static void bg_blit(SDL_Surface *bg, SDL_Surface *dst, int x, int y)
{
    int sh = weather_bg_shift(bg->w);
    SDL_Rect s1 = {sh, 0, bg->w - sh, bg->h}, d1 = {x, y, 0, 0};
    SDL_BlitSurface(bg, &s1, dst, &d1);
    if (sh > 0) {
        SDL_Rect s2 = {0, 0, sh, bg->h}, d2 = {x + bg->w - sh, y, 0, 0};
        SDL_BlitSurface(bg, &s2, dst, &d2);
    }
}

void weather_sat_bg(SDL_Surface *dst, const Map *m)
{
    if (m && m->bg)
        bg_blit(m->bg, dst, 0, 0);
}

/* FS2 0x41a37a, cases of table 0x41ae42. The pieces are the field's own images at their first frame: 0x46ec98[] = W.a
 * (maps 35..37), the sea frame c (42) / f (57), St52c / St52d (52), the rails St54c with the ground St54d = 0x46e324 (54),
 * the sky strips St69c..h (69). Most cases build a 640-wide scratch picture and stretch its top 640 x (h * 640 / w) to the
 * client; the sea is tiled 340 x 170 straight onto the client; map 69 stretches the centre of its picture and lays the
 * strips over it at the client's own scale (w / 720). */
int weather_sat_fs2(SDL_Surface *out, const Map *m, int map_no, int cw, int ch)
{
    SDL_Surface *bg = m ? m->bg : NULL;
    SDL_Rect client = {0, 0, cw, ch};
    if (map_no == 42 || map_no == 57) { /* cases 2 / 5 (0x41a59d / 0x41a7dd) */
        WImg *w = &W.wf[0];
        if (W.kind == WX_WATER && w->img) {
            wimg_regrade(w);
            for (int y = 0; y < ch; y += 0xaa)
                for (int x = 0; x < cw; x += 0x154) {
                    SDL_Rect d = {x, y, 0, 0};
                    SDL_BlitSurface(w->img, NULL, out, &d);
                }
        }
        return 0;
    }
    if (map_no == 69) { /* case 6 (0x41a84e) */
        if (bg) {
            SDL_Rect s = {(bg->w - 640) / 2, 0, 640, bg->h}, d = {0, 0, cw, cw * bg->h / 640};
            video_stretch(bg, s, out, d, 0);
        }
        if (W.kind != WX_SKY)
            return 1;
        for (int i = 2; i >= 0; i--) {
            int sh = i ? 0x70 : 0x50, dw = 480 * cw / 720, dh = sh * cw / 720;
            int y = ch - cw * 80 / 720 - i * (dh * 4 / 7);
            WImg *a = &W.wf[2 * i], *b = &W.wf[2 * i + 1];
            if (a->img) {
                wimg_regrade(a);
                SDL_Rect s = {0, 0, 480, sh}, d = {0, y, dw, dh};
                video_stretch(a->img, s, out, d, 1);
            }
            if (b->img) {
                wimg_regrade(b);
                SDL_Rect s = {0, 0, 480 * (cw - dw) / dw, sh}, d = {dw, y, cw - dw, dh};
                video_stretch(b->img, s, out, d, 1);
            }
        }
        return 1;
    }
    if (map_no != 26 && map_no != 52 && map_no != 54 && !(map_no >= 35 && map_no <= 37))
        return 0;
    SDL_Surface *sc = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!sc)
        return map_no != 35 && map_no != 36 && map_no != 37;
    SDL_FillRect(sc, NULL, 0xFF000000u);
    SDL_Rect s = {0, 0, 640, ch * 640 / cw};
    if (map_no == 26) { /* case 0 (0x41a3ee): the picture on the bottom of the stretched rows */
        if (bg)
            bg_blit(bg, sc, 0, s.h - bg->h);
    } else if (map_no == 52) { /* case 3 (0x41a60f): the picture, St52c at 0 and St52d at 400 (keyed) */
        if (bg)
            bg_blit(bg, sc, 0, 0);
        for (int i = 0; i < 2; i++)
            if (W.kind == WX_ROTBG && W.wf[i].img) {
                wimg_regrade(&W.wf[i]);
                SDL_Rect d = {400 * i, 0, 0, 0};
                SDL_BlitSurface(W.wf[i].img, NULL, sc, &d);
            }
    } else if (map_no == 54) { /* case 4 (0x41a6d1): the ground window at its start (0x180, 0x140), the rails from (0, 0x120) */
        s.h = 480;
        if (W.kind == WX_CART && W.big.img && W.wf[0].img) {
            wimg_regrade(&W.big);
            wimg_regrade(&W.wf[0]);
            SDL_Rect gs = {0x180, 0x140, 0x280, 0x1e0}, gd = {0, 0, 0, 0};
            SDL_BlitSurface(W.big.img, &gs, sc, &gd);
            for (int x = 0, y = 0x120; x < 0x280; x += 0xc0, y -= 0x60) {
                SDL_Rect d = {x, y, 0, 0};
                SDL_BlitSurface(W.wf[0].img, NULL, sc, &d);
            }
        } else {
            SDL_FreeSurface(sc);
            return 1;
        }
    } else { /* case 1 (0x41a46a), maps 35..37: colour 0x8f, then the 11 cloud strips without their drift */
        SDL_Color pal[256];
        memset(pal, 0, sizeof(pal));
        map_shared_palette_apply(pal, 256);
        fill_idx(sc, 0x8f, pal[0x8f].r, pal[0x8f].g, pal[0x8f].b);
        if (W.kind == WX_STORM && W.a.img) {
            wimg_regrade(&W.a);
            for (int i = 10; i >= 0; i--) {
                int w = 0x280 - 32 * i, h = i >= 5 ? 0x20 : 0x30;
                SDL_Rect src = {0, 32 * i + 16 * (i < 5 ? i : 5), w, h};
                for (int x = 0; x < 0x280; x += w) {
                    SDL_Rect d = {x, 16 * i, 0, 0};
                    SDL_BlitSurface(W.a.img, &src, sc, &d);
                }
            }
        }
    }
    video_stretch(sc, s, out, client, 0);
    SDL_FreeSurface(sc);
    return map_no == 26 || map_no == 52 || map_no == 54;
}
