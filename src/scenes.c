/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Story picture sequences of FS.EXE (script op 0x34 STAFF_ROLL n). See docs/engine/scenes.md.
 *
 * The original is a tiny palettised "layer engine" (4 layers of 640x480x8, 8 flip-book sprites, a 256-entry
 * hardware palette with fades, one scrolling text layer) driven by hard-coded per-group state machines
 * (0x44338c g0, 0x443787 g1, 0x444211 g2, 0x444745 g3, 0x444c9c g4, 0x44508b g5, 0x444f7a g6, 0x445e03 g7).
 * This file re-implements that engine in software and replays the state machines on a 10 ms clock, so a
 * frame for any elapsed time can be rendered without real-time stepping. */
#include "scenes.h"

#include "apd.h"
#include "audio.h"
#include "credits.h"
#include "res.h"
#include "text.h"
#include "video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SW 640
#define SH 480
#define STEP_MS 10      /* simulation quantum */
#define FX_FRAME_NUM 50 /* frame k ends at t0 + k*50/3 ms (60 Hz) */
#define FX_FRAME_DEN 3
/* particle update period: one main-loop frame = one DDraw Flip(DDFLIP_WAIT) = one 60 Hz vsync (0x40934e) */
#define NLAYER 4
#define NSPR 8
#define MAXFRAMES 40
#define MAXPART 32
#define KEY_NONE (-1)
#define F2O_CACHE 48     /* FS2 opening: pictures cached per sub-scene */
#define KEY_F9 249       /* colour key 0xf9 used by every overlay layer */

typedef struct { int g, s, id; char name[17]; int ps, pb, pc; } Rec;

typedef struct {
    int ok, w, h;
    uint8_t *px;
    uint8_t pal[256][3];
} Pic;

typedef struct {
    int pic;                 /* picture id, -1 = move the layer itself */
    int x0, y0, dx, dy;      /* start position, total delta (already sign-adjusted) */
    int cx, cy;              /* current position */
    int flags, dur;
    Uint32 start;
    int active;              /* flag 2: running */
    int ox, oy;              /* screen offset of the layer surface (+0x2c/+0x2e) */
    int key;                 /* colour key, -1 none */
    uint8_t *surf;           /* SW*SH indices */
} Layer;

typedef struct { int pic, sx, sy, w, h, delay; } Frame;
typedef struct {
    int used, finite, run;   /* flags 1, 2, 4 */
    int layer, x, y, nframes, idx, loops;
    Uint32 start;
    int drift10;             /* per-flip drift, 1/10 ms */
    Uint32 due10;            /* V18: next flip due time in 1/10 ms (the exe adds one frame period to every step) */
    Frame f[MAXFRAMES];
} Spr;
#define SPR_STEP_DRIFT10 25  /* 2.5 ms per flip. Original FS1 STAFF_ROLL n8: 60 + 8 flips of 100 ms run 157 ms long: the sprite engine (0x4423de) handles a step one engine frame after it is due and restarts the delay from that moment, and n8 (a scroll motion + two 440x290 flip-books per frame) has the slowest frames. Every other scene measured within 35 ms without it, so only n8 sets it. */

typedef struct {
    int x, y, type, delay, active;
    ApdPlayer pl;
} Part;

typedef struct { int type, sub, tick; short x[80], y[80], z[80]; unsigned rng; } F2Stars;

struct Scene {
    int n, g, sub0;            /* n and its group/first sub */
    int sub;                   /* current sub */
    int state;                 /* 0x4635f4 */
    int cur_sub;               /* sub whose pictures are loaded */
    Uint32 sub_t0;
    Uint32 simt;               /* last simulated time */
    int started;
    int done, skipped;
    int audio_on, bgm_started;
    Uint32 bgm_t0, bgm_assumed;

    Rec *recs;
    int nrecs;
    Pic pics[256];

    Layer L[NLAYER];
    int order[NLAYER + 1], norder;
    int clip[4];
    Spr spr[NSPR];

    /* palette (0x450ad0 A, 0x4512d4 B, staged 0x450ed0 P) */
    uint8_t A[256][3], B[256][3], P[256][3];
    int fading, fc;
    Uint32 fstart;

    /* text crawl */
    Credits *cr;
    int cr_on;
    Uint32 cr_t0;
    int text_layer;            /* layer index the crawl lives on (not composited as pixels) */
    struct { int x, y, size; const char *s; int len; } stext[2];
    int nstext;

    /* particles */
    Part part[MAXPART];
    int npart, ptypes, fx_on, fx_respawn;
    float fx_speed;
    int fx_rect[4], fx_bounds[4];
    Uint32 fx_last, fx_t0, fx_n;
    const Apd *apd;
    unsigned rng;

    /* FS2 ending (STAFF_ROLL 32, group 12 of FS2.EXE 0x454e38) */
    int fs2end;
    SDL_Surface *f2pic[12];    /* VED00A..C, VED01A..I as ARGB */

    /* FS2 STAFF_ROLL 23..31 / 33 (groups 3..11 / 13 of FS2.EXE, pictures listed in DATA/VSLLST.DAT) */
    int f2g;                   /* group = n - 20, 0 when not one of them */
    int snd_done;              /* bit per one-shot wave already played */
    struct { char name[16]; SDL_Surface *s; } f2c[48];
    struct { char name[16]; SDL_Surface *s; } f2r[4];   /* 8-bit originals (palette cycling) */
    SDL_Surface *f2star;       /* STAR.BMP as ARGB (8 cells of 16 x 16) */
    F2Stars f2sf;              /* the live star layer (rebuilt when the sub-scene changes or time runs backwards) */

    /* FS2 opening (STAFF_ROLL 0 of FS2.EXE): pictures of the running sub-scene */
    int f2op, f2o_sub;
    struct { char name[16], pal[16]; int key, blk; SDL_Surface *s; } f2o[F2O_CACHE];

    /* misc per-handler flags */
    int flag_a, flag_b;

    SDL_Surface *ovl;          /* text overlay */
    SDL_Surface *fxs;          /* particle overlay */
    uint8_t scr[SW * SH];
};

/* ------------------------------------------------------------------------------------------------------ */
/* helpers                                                                                                */
/* ------------------------------------------------------------------------------------------------------ */

static const uint8_t sysp[20][3] = {
    {0, 0, 0}, {128, 0, 0}, {0, 128, 0}, {128, 128, 0}, {0, 0, 128}, {128, 0, 128}, {0, 128, 128},
    {192, 192, 192}, {192, 220, 192}, {166, 202, 240},
    {255, 251, 240}, {160, 160, 164}, {128, 128, 128}, {255, 0, 0}, {0, 255, 0}, {255, 255, 0},
    {0, 0, 255}, {255, 0, 255}, {0, 255, 255}, {255, 255, 255}};

static int rnd(Scene *s, int n)  /* 0x43d0c8: value % n */
{
    s->rng = s->rng * 1103515245u + 12345u;
    if (n <= 0) return (int)((s->rng >> 16) & 0x7fff);
    return (int)((s->rng >> 16) & 0x7fff) % n;
}

static const uint8_t *pal_static(int i)
{
    if (i < 10) return sysp[i];
    return sysp[10 + (i - 246)];
}

/* n -> (group, sub) FS.EXE 0x44f6d8 */
static const signed char nmap[12][2] = {{0, 0}, {1, 0}, {1, 1}, {2, 1}, {2, 2}, {3, 0}, {3, 1}, {3, 2},
                                        {4, 0}, {5, 0}, {6, 0}, {7, 0}};

/* ------------------------------------------------------------------------------------------------------ */
/* pictures                                                                                               */
/* ------------------------------------------------------------------------------------------------------ */

static void pics_free(Scene *s)
{
    int i;
    for (i = 0; i < 256; i++) {
        free(s->pics[i].px);
        memset(&s->pics[i], 0, sizeof s->pics[i]);
    }
}

static Pic *pic_get(Scene *s, int id)
{
    Pic *p;
    const Rec *r = NULL;
    int i;
    char path[64];
    SDL_Surface *bmp;
    if (id < 0 || id > 255) return NULL;
    p = &s->pics[id];
    if (p->ok) return p;
    for (i = 0; i < s->nrecs; i++)
        if (s->recs[i].g == s->g && s->recs[i].s == s->cur_sub && s->recs[i].id == id) { r = &s->recs[i]; break; }
    if (!r) return NULL;
    snprintf(path, sizeof path, "BMP/%s.BMP", r->name);
    bmp = video_load_bmp(path);
    if (!bmp || bmp->format->BitsPerPixel != 8 || !bmp->format->palette) {
        if (bmp) SDL_FreeSurface(bmp);
        return NULL;
    }
    p->w = bmp->w;
    p->h = bmp->h;
    p->px = (uint8_t *)malloc((size_t)p->w * p->h);
    if (!p->px) { SDL_FreeSurface(bmp); return NULL; }
    for (i = 0; i < p->h; i++) memcpy(p->px + (size_t)i * p->w, (uint8_t *)bmp->pixels + (size_t)i * bmp->pitch, (size_t)p->w);
    for (i = 0; i < 256; i++) {
        SDL_Palette *pl = bmp->format->palette;
        if (i < pl->ncolors) { p->pal[i][0] = pl->colors[i].r; p->pal[i][1] = pl->colors[i].g; p->pal[i][2] = pl->colors[i].b; }
    }
    SDL_FreeSurface(bmp);
    /* 0x43f49f / 0x43dd17: pixels and palette entries [pb, pb+pc) move to ps */
    if (r->pc > 0 && r->ps != r->pb) {
        int d = r->ps - r->pb;
        size_t k, n = (size_t)p->w * p->h;
        uint8_t tmp[256][3];
        memcpy(tmp, p->pal, sizeof tmp);
        for (i = 0; i < r->pc && r->ps + i < 256; i++) memcpy(p->pal[r->ps + i], tmp[r->pb + i], 3);
        for (k = 0; k < n; k++)
            if (p->px[k] >= r->pb && p->px[k] < r->pb + r->pc) p->px[k] = (uint8_t)(p->px[k] + d);
    }
    p->ok = 1;
    return p;
}

static void sub_load(Scene *s, int sub, Uint32 now)  /* 0x443658: load (group, sub) pictures, reset elapsed */
{
    pics_free(s);
    s->cur_sub = sub;
    s->sub_t0 = now;
}

/* ------------------------------------------------------------------------------------------------------ */
/* palette (0x4087e6, 0x43f583, 0x43f616, 0x43f3fa ...)                                                    */
/* ------------------------------------------------------------------------------------------------------ */

enum { SRC_P = 0, SRC_BLACK = 1, SRC_WHITE = 2 };

static void pal_apply(Scene *s, int src, int first, int count, int c, Uint32 now)
{
    int i, k;
    for (i = first; i < first + count && i < 256; i++) {
        memcpy(s->A[i], s->B[i], 3);
        for (k = 0; k < 3; k++)
            s->B[i][k] = src == SRC_P ? s->P[i][k] : src == SRC_BLACK ? 0 : 255;
    }
    if (c == 0) {
        s->fading = 0;
        for (i = first; i < first + count && i < 256; i++) memcpy(s->A[i], s->B[i], 3);
    } else {
        s->fading = 1;
        s->fc = c;
        s->fstart = now;
    }
}

static int pal_level(Scene *s, Uint32 now)
{
    int l;
    if (!s->fading) return 128;
    l = (int)((now - s->fstart) / (Uint32)s->fc);
    if (l >= 128) {
        l = 128;
        s->fading = 0;
        memcpy(s->A, s->B, sizeof s->A);
    }
    return l;
}
static int pal_busy(Scene *s, Uint32 now) { return pal_level(s, now) < 128; }

static void pal_display(Scene *s, Uint32 now, uint8_t out[256][3])
{
    int i, k, l = pal_level(s, now);
    for (i = 0; i < 256; i++) {
        if (i < 10 || i >= 246) { memcpy(out[i], pal_static(i), 3); continue; }
        for (k = 0; k < 3; k++) {
            if (l >= 128) out[i][k] = s->B[i][k];
            else {
                int a = s->A[i][k], b = s->B[i][k];
                out[i][k] = (uint8_t)(a + ((b - a) * l) / 128);
            }
        }
    }
}

static void pal_stage_color(Scene *s, int first, int count, int r, int g, int b, Uint32 now)  /* 0x43f44c/0x43f3fa */
{
    int i;
    for (i = first; i < first + count && i < 256; i++) { s->P[i][0] = (uint8_t)r; s->P[i][1] = (uint8_t)g; s->P[i][2] = (uint8_t)b; }
    pal_apply(s, SRC_P, 10, 236, 0, now);
}
static void pal_stage_pic(Scene *s, int id, int first, int count)  /* 0x43f516 */
{
    Pic *p = pic_get(s, id);
    int i;
    if (!p) return;
    for (i = first; i < first + count && i < 256; i++)
        if (i >= 10 && i < 246) memcpy(s->P[i], p->pal[i], 3);
}
static void pal_text_color(Scene *s, int r, int g, int b)  /* 0x4408b2 */
{
    s->P[244][0] = (uint8_t)r; s->P[244][1] = (uint8_t)g; s->P[244][2] = (uint8_t)b;
    s->P[245][0] = 5; s->P[245][1] = 6; s->P[245][2] = 6;
}

/* ------------------------------------------------------------------------------------------------------ */
/* layers                                                                                                 */
/* ------------------------------------------------------------------------------------------------------ */

static void layer_clear(Scene *s, int l)  /* 0x43fa7a: fill with the colour key (0 if none) */
{
    Layer *y = &s->L[l];
    memset(y->surf, y->key < 0 ? 0 : y->key, SW * SH);
}

/* 0x43f6b0 / 0x408ab6: blit src rect (sx,sy,w,h) of pic to (dx,dy); the source rect is clipped to the picture
 * WITHOUT moving the destination, then the destination is clipped to the layer. */
static void layer_blit(Scene *s, int l, int dx, int dy, int id, int sx, int sy, int w, int h)
{
    Pic *p = pic_get(s, id);
    int x0, y0, x1, y1, y, cut;
    uint8_t *d = s->L[l].surf;
    if (!p) return;
    x0 = sx; y0 = sy; x1 = sx + w; y1 = sy + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > p->w) x1 = p->w;
    if (y1 > p->h) y1 = p->h;
    if (x1 <= x0 || y1 <= y0) return;
    if (dx < 0) { cut = -dx; x0 += cut; dx = 0; }
    if (dy < 0) { cut = -dy; y0 += cut; dy = 0; }
    if (dx + (x1 - x0) > SW) x1 = x0 + (SW - dx);
    if (dy + (y1 - y0) > SH) y1 = y0 + (SH - dy);
    if (x1 <= x0 || y1 <= y0) return;
    for (y = y0; y < y1; y++)
        memcpy(d + (size_t)(dy + y - y0) * SW + dx, p->px + (size_t)y * p->w + x0, (size_t)(x1 - x0));
}

static void layer_fill(Scene *s, int l, int v) { memset(s->L[l].surf, v, SW * SH); }

static void layer_offset(Scene *s, int l, int x, int y) { s->L[l].ox = x; s->L[l].oy = y; }  /* 0x43f897 */

static void set_order(Scene *s, int a, int b, int c, int d)  /* 0x43f81e, -2 = unused */
{
    int v[4], i;
    v[0] = a; v[1] = b; v[2] = c; v[3] = d;
    s->norder = 0;
    for (i = 0; i < 4; i++) if (v[i] >= 0) s->order[s->norder++] = v[i];
}

static void set_clip(Scene *s, int x0, int y0, int x1, int y1)  /* 0x442935 */
{
    s->clip[0] = x0 < 0 ? 0 : x0; s->clip[1] = y0 < 0 ? 0 : y0;
    s->clip[2] = x1 > SW ? SW : x1; s->clip[3] = y1 > SH ? SH : y1;
}

/* 0x43fb36: set a layer motion; flags bit 1 = start now (otherwise 0x43fc78 starts it) */
static void motion_set(Scene *s, int l, int pic, int x0, int y0, int dx, int dy, int dur, int flags, Uint32 now)
{
    Layer *y = &s->L[l];
    y->pic = pic;
    y->x0 = x0; y->y0 = y0;
    if (pic == -1 || (flags & 0x10)) { y->dx = -dx; y->dy = -dy; }
    else { y->dx = dx; y->dy = dy; }
    y->cx = x0; y->cy = y0;
    y->flags = flags;
    y->start = (flags & 2) ? now : 0;
    y->dur = dur;
    y->active = (flags & 2) != 0;
}
static void motion_start(Scene *s, int l, Uint32 now) { s->L[l].active = 1; s->L[l].flags |= 2; s->L[l].start = now; }  /* 0x43fc78 */
static void motions_clear(Scene *s)  /* 0x43fc3b */
{
    int i;
    for (i = 0; i < NLAYER; i++) {
        Layer *y = &s->L[i];
        y->pic = 0; y->x0 = y->y0 = y->dx = y->dy = y->cx = y->cy = 0; y->flags = 0; y->dur = 0; y->start = 0; y->active = 0;
    }
}

static void layer_redraw(Scene *s, int l)  /* 0x442035 */
{
    Layer *y = &s->L[l];
    int x = y->cx, yy = y->cy;
    if (y->pic == -1) { y->ox = x; y->oy = yy; return; }
    if (y->flags & 0x10) return;
    if (y->flags & 0x20) { y->ox = x; x = 0; }
    if (y->flags & 0x40) { y->oy = yy; yy = 0; }
    {
        Pic *p = pic_get(s, y->pic);
        if (p) layer_blit(s, l, 0, 0, y->pic, x, yy, p->w, p->h);
    }
}

static void motion_tick(Scene *s, int l, Uint32 now)  /* 0x441f0a */
{
    Layer *y = &s->L[l];
    if (!y->active) return;
    if (now >= y->start + (Uint32)y->dur) {
        y->cx = y->x0 + y->dx;
        y->cy = y->y0 + y->dy;
        y->start = 0;
        y->active = 0;
        y->flags &= ~2;
        layer_redraw(s, l);
    } else {
        float t = (float)(int)(now - y->start) / (float)y->dur;
        int nx = y->x0 + (int)((float)y->dx * t);
        int ny = y->y0 + (int)((float)y->dy * t);
        if (nx == y->cx && ny == y->cy) return;
        y->cx = nx; y->cy = ny;
        layer_redraw(s, l);
    }
}

/* ------------------------------------------------------------------------------------------------------ */
/* flip-book sprites (0x43febc, 0x43fd1c, 0x4424b8)                                                         */
/* ------------------------------------------------------------------------------------------------------ */

static void spr_create(Scene *s, int i, int layer, int x, int y, int w, int h, int delay, int loops, const int *list)
{
    Spr *p = &s->spr[i];
    int n = 0;
    memset(p, 0, sizeof *p);
    while (list[n] >= 0 && n < MAXFRAMES) {
        p->f[n].pic = list[n]; p->f[n].sx = 0; p->f[n].sy = 0; p->f[n].w = w; p->f[n].h = h; p->f[n].delay = delay;
        n++;
    }
    p->used = 1; p->finite = loops >= 0; p->layer = layer; p->x = x; p->y = y; p->nframes = n; p->loops = loops;
}
static void spr_run(Scene *s, int i, int on)  /* 0x43fd1c */
{
    Spr *p = &s->spr[i];
    if (!p->used) return;
    p->run = on;
    p->start = 0;
}
static int spr_running(Scene *s, int i) { return s->spr[i].used && s->spr[i].run; }  /* 0x43fdec */
static void spr_free_all(Scene *s) { memset(s->spr, 0, sizeof s->spr); }              /* 0x43fe3f */

static int spr_tick(Scene *s, int i, Uint32 now)  /* returns 1 when the frame must be redrawn */
{
    Spr *p = &s->spr[i];
    if (!p->used || !p->run) return 0;
    if (p->drift10) {   /* V18: the delay is restarted from the due time, plus the engine's frame lateness (SPR_STEP_DRIFT10) */
        Uint32 base;
        if (p->start == 0) { p->start = now ? now : 1; p->due10 = now * 10 + (Uint32)p->f[p->idx].delay * 10 + (Uint32)p->drift10; return 1; }
        if (now * 10 < p->due10) return 0;
        base = now * 10 - p->due10 > 150 ? now * 10 : p->due10;
        p->idx++;
        if (p->idx >= p->nframes) {
            if (p->loops > 0 && --p->loops == 0) { memset(p, 0, sizeof *p); return 0; }
            p->idx = 0;
        }
        p->due10 = base + (Uint32)p->f[p->idx].delay * 10 + (Uint32)p->drift10;
        return 1;
    }
    if (p->start == 0) { p->start = now ? now : 1; return 1; }
    if (now < p->start + (Uint32)p->f[p->idx].delay) return 0;
    p->idx++;
    p->start = now;
    if (p->idx < p->nframes) return 1;
    if (p->loops == 0) { p->idx = 0; return 1; }
    if (p->loops > 0) p->loops--;
    if (p->loops > 0) { p->idx = 0; return 1; }
    memset(p, 0, sizeof *p);
    return 0;
}

static void spr_frame_tick(Scene *s, Uint32 now)  /* 0x4423de */
{
    int i;
    for (i = 0; i < NSPR; i++) {
        Spr *p = &s->spr[i];
        if (spr_tick(s, i, now)) {
            const Frame *f = &p->f[p->idx];
            layer_clear(s, p->layer);
            layer_blit(s, p->layer, p->x, p->y, f->pic, f->sx, f->sy, f->w, f->h);
        }
    }
}

/* ------------------------------------------------------------------------------------------------------ */
/* particle effect (0x44391f spawn, 0x443b3d update; sprite pack SPRITE/V_16_FF.APD)                       */
/* ------------------------------------------------------------------------------------------------------ */

static void part_pick_anim(Scene *s, Part *p, Uint32 now)  /* 0x443a1e: "ACTION" + {B,P,""} + n */
{
    int cnt = s->ptypes < 5 ? s->ptypes : 5, r = rnd(s, 3), n, a;
    char name[32];
    static const char *pre[3] = {"B", "P", ""};
    if (cnt < 1) cnt = 1;
    n = r == 2 ? rnd(s, cnt - 1) + 1 : rnd(s, cnt) + 1;
    p->type = n;
    snprintf(name, sizeof name, "ACTION%s%d", pre[r], n);
    a = s->apd ? apd_find_anim(s->apd, name) : -1;
    apd_play(&p->pl, s->apd, a, APD_RUN | APD_LOOP | APD_KEEP_OFFSET, now);
}

static void fx_spawn(Scene *s, int l, int t, int r, int b, int types, int count, float speed, Uint32 now)
{
    int i;
    s->apd = apd_get("V_16_FF");
    /* 0x4401b5(.., "v_16_ff", 0xe0, 0x10): the sheet's palette entries 0xa..0x19 are relocated to the managed entries
     * 0xe0..0xef (0x4402a7: 0x43dd17 + 0x408264); they join the staged palette and fade / grade with the rest */
    if (s->apd && s->apd->nsheets > 0 && s->apd->sheets[0] && s->apd->sheets[0]->format->palette) {
        const SDL_Color *c = s->apd->sheets[0]->format->palette->colors;
        int q;
        for (q = 0; q < 16; q++) {
            uint8_t rgb[3] = {c[0xa + q].r, c[0xa + q].g, c[0xa + q].b};
            memcpy(s->P[0xe0 + q], rgb, 3);
            memcpy(s->B[0xe0 + q], rgb, 3);
            if (!s->fading) memcpy(s->A[0xe0 + q], rgb, 3);
        }
    }
    s->fx_rect[0] = l; s->fx_rect[1] = t; s->fx_rect[2] = r; s->fx_rect[3] = b;
    s->ptypes = types;
    s->npart = count > MAXPART ? MAXPART : count;
    s->fx_speed = speed;
    s->fx_on = 1;
    s->fx_last = s->fx_t0 = now;
    s->fx_n = 0;
    for (i = 0; i < s->npart; i++) {
        Part *p = &s->part[i];
        memset(p, 0, sizeof *p);
        p->x = l + rnd(s, r - l);
        p->y = t + rnd(s, b - t);
        p->type = rnd(s, 1) + 1;
        p->delay = rnd(s, 200);
        p->active = 0;
    }
}

static void fx_update(Scene *s, Uint32 now)
{
    int i;
    while (s->fx_on && now >= s->fx_t0 + (s->fx_n + 1) * FX_FRAME_NUM / FX_FRAME_DEN) {
        s->fx_n++;
        s->fx_last = s->fx_t0 + s->fx_n * FX_FRAME_NUM / FX_FRAME_DEN;
        for (i = 0; i < s->npart; i++) {
            Part *p = &s->part[i];
            int inside;
            if (!p->active) {
                if (p->delay > 0) { p->delay -= 30; continue; }
                p->active = 1;
                part_pick_anim(s, p, s->fx_last);
            }
            inside = p->x >= s->fx_bounds[0] && p->x < s->fx_bounds[2] && p->y >= s->fx_bounds[1] && p->y < s->fx_bounds[3];
            if (!inside && s->fx_respawn) {
                p->x = s->fx_rect[0] + rnd(s, s->fx_rect[2] - s->fx_rect[0]);
                p->y = s->fx_rect[1] + rnd(s, s->fx_rect[3] - s->fx_rect[1]);
                part_pick_anim(s, p, s->fx_last);
            } else {
                int mag = 6 - p->type, dx, q;
                dx = (int)(0.5 * 10.0 * (double)mag * (double)s->fx_speed);
                p->x += dx;
                q = dx / 4;
                p->y += q - rnd(s, q);
            }
            apd_update(&p->pl, s->fx_last);
        }
    }
}

static void fx_stop(Scene *s) { s->fx_on = 0; s->npart = 0; }

/* ------------------------------------------------------------------------------------------------------ */
/* text crawl                                                                                              */
/* ------------------------------------------------------------------------------------------------------ */

static void text_begin(Scene *s, const char *file, Uint32 now, int dist_adjust)
{
    if (s->cr) credits_free(s->cr);
    s->cr = credits_load(file);
    s->cr_on = s->cr != NULL;
    s->cr_t0 = now;
    if (s->cr && dist_adjust) credits_set_distance(s->cr, credits_scroll_distance(s->cr) + dist_adjust);
}

/* ------------------------------------------------------------------------------------------------------ */
/* audio                                                                                                   */
/* ------------------------------------------------------------------------------------------------------ */

static int bgm_busy(Scene *s, Uint32 now)
{
    if (audio_bgm_playing()) return 1;
    return s->bgm_assumed && s->bgm_started && now < s->bgm_t0 + s->bgm_assumed;
}

static void bgm_start(Scene *s, int no, Uint32 now)
{
    if (s->bgm_started) return;
    s->bgm_started = 1;
    s->bgm_t0 = now;
    if (s->audio_on) audio_play_bgm(no, 0);
}

/* ------------------------------------------------------------------------------------------------------ */
/* scene setup                                                                                             */
/* ------------------------------------------------------------------------------------------------------ */

static void reset_engine(Scene *s)
{
    int i;
    for (i = 0; i < NLAYER; i++) {
        memset(s->L[i].surf, 0, SW * SH);
        s->L[i].ox = s->L[i].oy = 0;
        s->L[i].key = KEY_NONE;
    }
    motions_clear(s);
    spr_free_all(s);
    set_order(s, 0, 1, 2, 3);
    set_clip(s, 0, 0, SW, SH);
    memset(s->A, 0, sizeof s->A);
    memset(s->B, 0, sizeof s->B);
    memset(s->P, 0, sizeof s->P);
    s->fading = 0;
    if (s->cr) { credits_free(s->cr); s->cr = NULL; }
    s->cr_on = 0;
    s->nstext = 0;
    fx_stop(s);
    s->fx_respawn = 1;
    s->fx_bounds[0] = -330; s->fx_bounds[1] = -50; s->fx_bounds[2] = 500; s->fx_bounds[3] = 350;
    s->state = 0;
    s->flag_a = s->flag_b = 0;
    s->sub = s->sub0;
    s->done = 0;
    s->rng = 12345u;
    s->text_layer = -1;
    pics_free(s);
}

static void keys(Scene *s, int a, int b, int c, int d)  /* set key 0xf9 on the listed layers (-1 = skip) */
{
    int v[4], i;
    v[0] = a; v[1] = b; v[2] = c; v[3] = d;
    for (i = 0; i < 4; i++) if (v[i] >= 0) s->L[v[i]].key = KEY_F9;
}

#define REACHED(ms) ((now - s->sub_t0) >= (Uint32)(ms))
#define TOTAL_ALIVE(ms) ((Uint32)(ms) >= now)   /* 0x4428a2: total timer has not passed ms */
#define FADE_ALL(c, src) pal_apply(s, (src), 10, 236, (c), now)

/* ------------------------------------------------------------------------------------------------------ */
/* g0: opening crawl (n = 0)                                                                              */
/* ------------------------------------------------------------------------------------------------------ */

static int h_g0(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0: {
        sub_load(s, 0, now);
        set_order(s, 0, 1, 3, -1);
        keys(s, 3, 1, 0, -1);
        layer_clear(s, 1);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 0, 0x10, 0x70);
        pal_stage_pic(s, 1, 0x80, 0x70);
        pal_text_color(s, 253, 253, 253);
        layer_blit(s, 0, 0, 0, 0, 0, 0, SW, SH);
        text_begin(s, "DATA/OPENING.TXT", now, 0);
        s->text_layer = 3;
        pal_apply(s, SRC_P, 0xf4, 2, 0, now);
        bgm_start(s, 0, now);
        s->state = 1;
        break;
    }
    case 1: {   /* scroll reached the first "/M" mark: background 1 fades in */
        Uint32 mk[4];
        int nm = s->cr ? credits_marks(s->cr, mk, 4) : 0;
        if (nm < 1 || !s->cr_on || (now - s->cr_t0) >= mk[0]) {
            pal_apply(s, SRC_P, 0x10, 0x70, 16, now);
            s->flag_a = 1;     /* mark index */
            s->state = 2;
        }
        break;
    }
    case 2: {
        Uint32 mk[4];
        int nm = s->cr ? credits_marks(s->cr, mk, 4) : 0;
        if (!pal_busy(s, now) && (s->flag_a >= nm || (now - s->cr_t0) >= mk[s->flag_a])) {
            layer_blit(s, 1, 0, 51, 1, 0, 0, SW, SH);
            pal_apply(s, SRC_P, 0x80, 0x70, 16, now);
            s->flag_a++;
            s->state = 3;
        }
        break;
    }
    default: break;
    }
    if (!s->flag_b && !TOTAL_ALIVE(118000)) { FADE_ALL(16, SRC_BLACK); s->flag_b = 1; }
    if (bgm_busy(s, now) || TOTAL_ALIVE(120000)) return 1;
    motions_clear(s);
    return 0;
}

/* ------------------------------------------------------------------------------------------------------ */
/* g1: n = 1 (V_010_*), n = 2 (V_011_*)                                                                    */
/* ------------------------------------------------------------------------------------------------------ */

static const int L_010_A[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, -1};
static const int L_010_B[] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, -1};
static const int L_011_A[] = {41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, -1};
static const int L_011_B[] = {41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, -1};

static int h_g1(Scene *s, Uint32 now)
{
    if (s->sub == 0) {
        switch (s->state) {
        case 0:
            sub_load(s, 0, now);
            set_clip(s, 100, 55, 540, 345);
            set_order(s, 0, 1, 3, 2);
            keys(s, 3, 1, 2, -1);
            layer_clear(s, 3); layer_clear(s, 1); layer_clear(s, 0); layer_clear(s, 2);
            pal_stage_color(s, 10, 236, 0, 0, 0, now);
            pal_stage_pic(s, 0, 10, 236);
            layer_blit(s, 0, 100, 55, 0, 0, 0, 440, 290);
            spr_create(s, 0, 3, 100, 175, 440, 170, 100, 0, L_010_A);
            spr_create(s, 1, 1, 290, 55, 240, 290, 80, 0, L_010_B);
            spr_run(s, 0, 1);
            spr_run(s, 1, 1);
            FADE_ALL(16, SRC_P);
            s->state = 1;
            break;
        case 1:
            layer_offset(s, 2, 0, 0);
            s->fx_bounds[0] = -330; s->fx_bounds[1] = -50; s->fx_bounds[2] = 500; s->fx_bounds[3] = 350;
            s->fx_respawn = 1;
            fx_spawn(s, -320, 50, 50, 300, 5, 30, 1.2f, now);
            s->state = 2;
            break;
        case 2:
            if (REACHED(6000)) { FADE_ALL(6, SRC_BLACK); s->state = 3; }
            break;
        default: break;
        }
        if (TOTAL_ALIVE(9000) || pal_busy(s, now)) return 1;
        fx_stop(s);
        motions_clear(s);
        spr_free_all(s);
        return 0;
    }
    /* n = 2 */
    switch (s->state) {
    case 0:
        sub_load(s, 1, now);
        set_clip(s, 100, 55, 540, 345);
        set_order(s, 0, 1, -1, -1);
        keys(s, 1, -1, -1, -1);
        layer_clear(s, 3); layer_clear(s, 1); layer_clear(s, 0);
        pal_stage_color(s, 10, 6, 2, 2, 2, now);
        pal_stage_color(s, 32, 214, 2, 2, 2, now);
        pal_stage_pic(s, 40, 32, 208);
        layer_blit(s, 0, 100, 55, 40, 0, 0, 440, 290);
        spr_create(s, 0, 1, 100, 55, 440, 290, 100, 2, L_011_A);
        spr_create(s, 1, 1, 100, 55, 440, 290, 100, 1, L_011_B);
        spr_run(s, 0, 1);
        FADE_ALL(16, SRC_P);
        s->state = 1;
        break;
    case 1:
        if (!spr_running(s, 0)) {
            spr_run(s, 0, 0);
            spr_run(s, 1, 1);
            s->state = 2;
            s->flag_a = 1;
        }
        break;
    default: break;
    }
    if (s->flag_a && !spr_running(s, 1)) {
        s->flag_a = 0;
        spr_free_all(s);
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------------ */
/* g2: n = 3 (V_021_*), n = 4 (V_022_*)                                                                    */
/* ------------------------------------------------------------------------------------------------------ */

static const int L_021_A[] = {21, 22, 23, 24, 25, 26, 27, 28, -1};
static const int L_021_B[] = {11, 12, -1};
static const int L_022_A[] = {31, 32, 33, 34, 35, -1};

static int h_g2(Scene *s, Uint32 now)
{
    if (s->sub == 1) {   /* n = 3 */
        switch (s->state) {
        case 0:
            sub_load(s, 1, now);
            set_clip(s, 0, 0, SW, SH);
            set_order(s, 0, 1, 3, -1);
            keys(s, 1, 3, -1, -1);
            layer_clear(s, 0); layer_clear(s, 1); layer_clear(s, 3);
            pal_stage_color(s, 10, 236, 0, 0, 0, now);
            pal_stage_pic(s, 10, 10, 236);
            layer_blit(s, 0, 0, 0, 10, 0, 0, SW, SH);
            layer_blit(s, 3, 220, 0, 21, 0, 0, 200, 480);
            spr_create(s, 0, 3, 220, 0, 200, 480, 200, 1, L_021_A);
            spr_create(s, 1, 1, 0, 217, 640, 263, 300, 0, L_021_B);
            spr_run(s, 1, 1);
            FADE_ALL(16, SRC_P);
            s->state = 1;
            break;
        case 1:
            if (REACHED(3000)) { spr_run(s, 0, 1); s->state = 2; }
            break;
        case 2:
            if (!spr_running(s, 0)) { spr_free_all(s); return 0; }
            break;
        default: break;
        }
        return 1;
    }
    /* n = 4 */
    switch (s->state) {
    case 0:
        sub_load(s, 2, now);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 0, 1, 3, -1);
        keys(s, 1, 3, -1, -1);
        layer_clear(s, 0); layer_clear(s, 1); layer_clear(s, 3);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 30, 10, 236);
        layer_blit(s, 0, 0, 0, 30, 510, 0, SW, SH);
        layer_offset(s, 0, 0, 0); layer_offset(s, 1, 0, 0); layer_offset(s, 3, 0, 0);
        layer_blit(s, 1, 190, 0, 31, 0, 0, 450, 480);
        spr_create(s, 0, 1, 190, 0, 450, 480, 150, 1, L_022_A);
        FADE_ALL(16, SRC_P);
        s->state = 1;
        break;
    case 1:
        if (REACHED(3000)) { spr_run(s, 0, 1); layer_clear(s, 3); s->state = 2; }
        break;
    case 2:
        if (!spr_running(s, 0)) {
            motion_set(s, 0, 30, 510, 0, -510, 0, 5000, 0, now);
            motion_set(s, 1, -1, 0, 0, -510, 0, 5000, 0, now);
            motion_set(s, 3, -1, 0, 0, -510, 0, 5000, 0, now);
            motion_start(s, 0, now); motion_start(s, 1, now); motion_start(s, 3, now);
            s->state = 3;
        }
        break;
    case 3:
        if (!s->L[0].active) { motions_clear(s); spr_free_all(s); return 0; }
        break;
    default: break;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------------ */
/* g3: n = 5 (V_030_BG scroll), n = 6 (V_031_*), n = 7 (V_032_*)                                           */
/* ------------------------------------------------------------------------------------------------------ */

static const int L_031_A[] = {1, 2, 3, 4, 5, 6, -1};
static const int L_031_B[] = {11, 12, -1};
static const int L_031_C[] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, -1};
static const int L_032_A[] = {41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, -1};

static int h_g3(Scene *s, Uint32 now)
{
    if (s->sub == 0) {   /* n = 5 */
        switch (s->state) {
        case 0:
            sub_load(s, 0, now);
            set_clip(s, 0, 0, SW, SH);
            set_order(s, 1, -1, -1, -1);
            layer_clear(s, 1);
            pal_stage_color(s, 10, 236, 0, 0, 0, now);
            pal_stage_pic(s, 0, 10, 236);
            layer_blit(s, 1, 0, 0, 0, 0, 0, SW, SH);
            motion_set(s, 1, 0, 0, 0, 0, 209, 5000, 0, now);
            motion_start(s, 1, now);
            FADE_ALL(16, SRC_P);
            s->state = 1;
            break;
        default:
            if (!s->L[1].active) { spr_free_all(s); return 0; }
            break;
        }
        return 1;
    }
    if (s->sub == 1) {   /* n = 6 */
        switch (s->state) {
        case 0:
            sub_load(s, 1, now);
            set_clip(s, 100, 95, 540, 385);
            set_order(s, 0, 1, 3, -1);
            keys(s, 1, 3, -1, -1);
            layer_clear(s, 1); layer_clear(s, 3);
            pal_stage_color(s, 10, 236, 0, 0, 0, now);
            pal_stage_pic(s, 1, 10, 236);
            spr_create(s, 0, 0, 100, 95, 440, 290, 150, 1, L_031_A);
            spr_create(s, 1, 1, 228, 191, 175, 63, 100, 0, L_031_B);
            spr_create(s, 2, 3, 244, 214, 159, 172, 200, 1, L_031_C);
            spr_run(s, 0, 1);
            FADE_ALL(10, SRC_P);
            s->state = 1;
            break;
        case 1:
            if (!spr_running(s, 0)) {
                layer_blit(s, 0, 100, 95, 10, 0, 0, 440, 290);
                spr_run(s, 1, 1);
                spr_run(s, 2, 1);
                s->state = 2;
            }
            break;
        case 2:
            if (!spr_running(s, 2)) { spr_free_all(s); return 0; }
            break;
        default: break;
        }
        return 1;
    }
    /* n = 7 */
    switch (s->state) {
    case 0:
        sub_load(s, 2, now);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 0, -1, -1, -1);
        layer_clear(s, 0);
        pal_stage_pic(s, 41, 32, 208);
        spr_create(s, 0, 0, 218, 104, 204, 272, 100, 1, L_032_A);
        spr_run(s, 0, 1);
        FADE_ALL(0, SRC_P);
        s->state = 1;
        break;
    default:
        if (!spr_running(s, 0)) {
            spr_free_all(s);
            layer_fill(s, 0, 0x4d);     /* 0x43fa0d + 0x43f918: whole screen = palette index 0x4d */
            s->flag_a = 1;
            return 0;
        }
        break;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------------ */
/* g4: n = 8 (V_040_*)                                                                                     */
/* ------------------------------------------------------------------------------------------------------ */

static const int L_040_A[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, -1};
static const int L_040_B[] = {13, 14, 15, 16, 17, 18, 19, 20, -1};

static int h_g4(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 0, now);
        set_clip(s, 100, 95, 540, 385);
        set_order(s, 0, 1, -1, -1);
        keys(s, 1, 0, -1, -1);
        layer_clear(s, 1); layer_clear(s, 0);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 0, 10, 236);
        layer_offset(s, 0, 100, 95);
        layer_blit(s, 0, 0, 0, 0, 0, 0, 440, 290);
        motion_set(s, 0, 0, 0, 0, 200, 0, 10000, 0, now);
        motion_start(s, 0, now);
        layer_blit(s, 0, 100, 95, 1, 0, 0, 440, 290);   /* (sic) drawn on layer 0, overdrawn by the first scroll step */
        spr_create(s, 0, 1, 100, 95, 440, 290, 100, 5, L_040_A);
        spr_create(s, 1, 1, 100, 95, 440, 290, 100, 1, L_040_B);
        s->spr[0].drift10 = s->spr[1].drift10 = SPR_STEP_DRIFT10; /* the only scene measured with a frame period that adds up (V18) */
        spr_run(s, 0, 1);
        FADE_ALL(10, SRC_P);
        s->state = 1;
        break;
    case 1:
        if (!spr_running(s, 0)) {
            spr_run(s, 0, 0);
            spr_run(s, 1, 1);
            s->state = 2;
            s->flag_a = 1;
        }
        break;
    default: break;
    }
    if (s->flag_a && !spr_running(s, 1)) {
        s->flag_a = 0;
        motions_clear(s);
        spr_free_all(s);
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------------ */
/* g5: n = 9 ending, three chained subs (picture roll + ENDING.TXT, V_ED1 story, V_ED2.. end pictures)      */
/* ------------------------------------------------------------------------------------------------------ */

static const int L_ED0_A[] = {11, 12, 13, 14, 15, 16, 17, 18, -1};
static const int L_ED1_A[] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, -1};
static const int L_ED1_B[] = {33, 34, 35, 36, 37, 38, 39, 40, -1};

/* Big5 strings at 0x44f7f4 / 0x44f7fc */
static const char ED_TXT1[] = "\xb3\x63\xbd\xe6";
static const char ED_TXT2[] = "\xa4\xe9\xb0\xd3\xab\xd2\xa7\xde\xb7\xdd\xa6\x70\xaa\xd1\xa5\xf7\xa6\xb3\xad\xad\xa4\xbd\xa5\x71    \xa5\x78\xa5\x5f\xa4\xc0\xa4\xbd\xa5\x71";

static void ed_fadeout_next(Scene *s, Uint32 now, int ms, int next)
{
    if (REACHED(ms)) { FADE_ALL(16, SRC_BLACK); s->state = next; }
}

static void ed_black_slate(Scene *s, Uint32 now)   /* clear layer 0, black, immediate */
{
    layer_clear(s, 0);
    pal_stage_color(s, 10, 236, 0, 0, 0, now);
    pal_apply(s, SRC_P, 10, 236, 0, now);
}

static int h_g5_sub0(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 0, now);
        layer_offset(s, 2, 0, 0); layer_offset(s, 0, 0, 0);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 0, 1, 3, 2);
        keys(s, 1, 3, 2, -1);
        layer_clear(s, 0); layer_clear(s, 1); layer_clear(s, 3); layer_clear(s, 2);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 1, 10, 236);
        pal_text_color(s, 253, 253, 253);
        spr_create(s, 0, 3, 130, 0, 340, 460, 150, 0, L_ED0_A);
        layer_offset(s, 3, 160, 0);
        layer_offset(s, 1, 0, 191);
        motion_set(s, 3, -1, 160, 0, 0, -200, 25000, 0, now);
        motion_set(s, 1, 2, 50, 191, 0, 200, 25000, 0x40, now);
        motion_set(s, 0, 1, 0, 478, 0, -280, 25000, 0, now);
        s->text_layer = 2;
        bgm_start(s, 22, now);
        s->state = 1;
        break;
    case 1:
        if (REACHED(1000)) {
            spr_run(s, 0, 1);
            motion_start(s, 3, now); motion_start(s, 1, now); motion_start(s, 0, now);
            text_begin(s, "DATA/ENDING.TXT", now, 0);
            pal_apply(s, SRC_P, 0xf4, 2, 0, now);
            s->state = 11;
        }
        break;
    case 11:
        if (REACHED(3000)) { pal_apply(s, SRC_P, 0xa, 0xea, 20, now); s->state = 2; }
        break;
    case 2:
        if (REACHED(69000)) { FADE_ALL(16, SRC_BLACK); s->state = 3; }
        break;
    default: break;
    }
    if (TOTAL_ALIVE(70000)) return 1;
    s->cr_on = 0;
    motions_clear(s);
    spr_free_all(s);
    layer_clear(s, 2);
    pal_stage_color(s, 10, 236, 0, 0, 0, now);
    pal_apply(s, SRC_BLACK, 10, 236, 0, now);
    return 0;
}

static int h_g5_sub1(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 1, now);
        set_clip(s, 100, 95, 540, 385);
        set_order(s, 0, 1, 2, -1);
        keys(s, 1, 2, -1, -1);
        layer_clear(s, 0); layer_clear(s, 1); layer_clear(s, 3); layer_clear(s, 2);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 21, 10, 236);
        spr_create(s, 0, 1, 100, 95, 440, 290, 100, 0, L_ED1_A);
        spr_create(s, 1, 1, 100, 95, 440, 290, 100, 1, L_ED1_B);
        spr_run(s, 0, 1);
        layer_offset(s, 0, 100, 95); layer_offset(s, 1, 0, 0); layer_offset(s, 2, 0, 0);
        layer_blit(s, 0, 0, 0, 20, 0, 0, 440, 290);
        motion_set(s, 0, 20, 0, 0, 200, 0, 30000, 0, now);
        motion_start(s, 0, now);
        FADE_ALL(16, SRC_P);
        s->state = 11;
        break;
    case 11:
        if (REACHED(14000)) {
            s->fx_bounds[0] = 0; s->fx_bounds[1] = 0; s->fx_bounds[2] = 500; s->fx_bounds[3] = 400;
            s->fx_respawn = 1;
            fx_spawn(s, -320, 42, 120, 350, 2, 6, 0.8f, now);
            s->state = 1;
        }
        break;
    case 1:
        if (REACHED(15000) && !(s->spr[0].used && s->spr[0].finite && s->spr[0].idx != 0)) {
            s->fx_respawn = 0;
            spr_run(s, 0, 0);
            spr_run(s, 1, 1);
            FADE_ALL(10, SRC_BLACK);
            s->state = 2;
        }
        break;
    default: break;
    }
    if (TOTAL_ALIVE(90000) || s->state != 2 || pal_busy(s, now)) return 1;
    fx_stop(s);
    s->fx_respawn = 1;
    motions_clear(s);
    spr_free_all(s);
    return 0;
}

static int h_g5_sub2(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 2, now);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 0, 1, -1, -1);
        s->L[0].key = KEY_NONE;
        keys(s, 1, -1, -1, -1);
        layer_clear(s, 0); layer_clear(s, 1);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 51, 10, 236);
        layer_offset(s, 0, 0, 0); layer_offset(s, 1, 0, 0);
        layer_blit(s, 0, 0, 0, 51, 0, 0, SW, SH);
        motion_set(s, 0, 51, 0, 0, 0, 250, 22998, 0, now);
        motion_start(s, 0, now);
        FADE_ALL(16, SRC_P);
        s->state = 11;
        break;
    case 11: ed_fadeout_next(s, now, 22000, 1); break;
    case 1:
        if (!pal_busy(s, now)) {
            motions_clear(s);
            ed_black_slate(s, now);
            layer_offset(s, 0, 0, 0);
            layer_blit(s, 0, 0, 0, 52, 0, 0, SW, SH);
            pal_stage_pic(s, 52, 10, 236);
            FADE_ALL(16, SRC_P);
            s->state = 21;
        }
        break;
    case 21: ed_fadeout_next(s, now, 34500, 2); break;
    case 2:
        if (!pal_busy(s, now)) {
            ed_black_slate(s, now);
            layer_offset(s, 0, 0, 0);
            layer_blit(s, 0, 0, 0, 53, 0, 0, SW, SH);
            motion_set(s, 0, 53, 0, 0, 160, 0, 7000, 0, now);
            motion_start(s, 0, now);
            pal_stage_pic(s, 53, 10, 236);
            FADE_ALL(16, SRC_P);
            s->state = 31;
        }
        break;
    case 31: ed_fadeout_next(s, now, 41000, 3); break;
    case 3:
        if (!pal_busy(s, now)) {
            motions_clear(s);
            ed_black_slate(s, now);
            layer_offset(s, 0, 0, 0);
            layer_blit(s, 0, 0, 0, 55, 0, 0, SW, SH);
            pal_stage_pic(s, 55, 10, 236);
            FADE_ALL(16, SRC_P);
            s->state = 41;
        }
        break;
    case 41: ed_fadeout_next(s, now, 46000, 4); break;
    case 4:
        if (!pal_busy(s, now)) {
            motions_clear(s);
            ed_black_slate(s, now);
            layer_blit(s, 0, 185, 190, 56, 0, 0, 97, 32);
            pal_stage_pic(s, 56, 10, 236);
            pal_text_color(s, 253, 253, 253);
            layer_offset(s, 0, 0, 0);
            s->stext[0].x = 305; s->stext[0].y = 200; s->stext[0].size = 18;
            s->stext[0].s = ED_TXT1; s->stext[0].len = (int)sizeof ED_TXT1 - 1;
            s->stext[1].x = 140; s->stext[1].y = 250; s->stext[1].size = 28;
            s->stext[1].s = ED_TXT2; s->stext[1].len = (int)sizeof ED_TXT2 - 1;
            s->nstext = 2;
            s->text_layer = -1;
            FADE_ALL(16, SRC_P);
            s->state = 5;
        }
        break;
    case 5:
        if (!bgm_busy(s, now)) { FADE_ALL(16, SRC_BLACK); s->state = 6; }
        break;
    default: break;
    }
    if (TOTAL_ALIVE(150000)) return 1;
    motions_clear(s);
    spr_free_all(s);
    return 0;
}

static int h_g5(Scene *s, Uint32 now)
{
    int r;
    switch (s->sub) {
    case 0: r = h_g5_sub0(s, now); if (!r) { s->sub = 1; s->state = 0; return 1; } return 1;
    case 1: r = h_g5_sub1(s, now); if (!r) { s->sub = 2; s->state = 0; return 1; } return 1;
    default: r = h_g5_sub2(s, now); return r;
    }
}

/* ------------------------------------------------------------------------------------------------------ */
/* g6: n = 10 (V_050_BG scroll); g7: n = 11 (STAFFLST.TXT)                                                 */
/* ------------------------------------------------------------------------------------------------------ */

static int h_g6(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 0, now);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 0, -1, -1, -1);
        layer_clear(s, 0);
        pal_stage_color(s, 10, 236, 0, 0, 0, now);
        pal_stage_pic(s, 0, 32, 208);
        motion_set(s, 0, 0, 0, 248, 0, -200, 8000, 0, now);
        motion_start(s, 0, now);
        FADE_ALL(16, SRC_P);
        s->state = 1;
        break;
    default:
        if (!s->L[0].active) { motions_clear(s); return 0; }
        break;
    }
    return 1;
}

static int h_g7(Scene *s, Uint32 now)
{
    switch (s->state) {
    case 0:
        sub_load(s, 0, now);
        set_clip(s, 0, 0, SW, SH);
        set_order(s, 1, -1, -1, -1);
        keys(s, 1, -1, -1, -1);
        layer_offset(s, 1, 0, 0);
        layer_clear(s, 1);
        pal_text_color(s, 253, 253, 253);
        text_begin(s, "DATA/STAFFLST.TXT", now, -360);
        s->text_layer = 1;
        pal_apply(s, SRC_P, 0xf4, 2, 10, now);
        s->state = 1;
        break;
    case 1:
        if (!s->cr_on) { s->flag_a = (int)now; s->state = 2; }
        break;
    case 2:
        if (now - (Uint32)s->flag_a >= 2000) { s->state = 0; return 0; }
        break;
    default: break;
    }
    return 1;
}

/* ------------------------------------------------------------------------------------------------------ */
/* simulation + rendering                                                                                  */
/* ------------------------------------------------------------------------------------------------------ */

static void tick(Scene *s, Uint32 now)
{
    int i, r = 1;
    switch (s->g) {
    case 0: r = h_g0(s, now); break;
    case 1: r = h_g1(s, now); break;
    case 2: r = h_g2(s, now); break;
    case 3: r = h_g3(s, now); break;
    case 4: r = h_g4(s, now); break;
    case 5: r = h_g5(s, now); break;
    case 6: r = h_g6(s, now); break;
    default: r = h_g7(s, now); break;
    }
    for (i = 0; i < NLAYER; i++) motion_tick(s, i, now);
    spr_frame_tick(s, now);
    if (s->cr_on && s->cr && (now - s->cr_t0) >= credits_duration(s->cr)) s->cr_on = 0;   /* 0x441c17 */
    fx_update(s, now);
    if (!r) s->done = 1;
}

static void sim_to(Scene *s, Uint32 target)
{
    if (!s->started) { s->started = 1; s->simt = 0; tick(s, 0); }
    while (!s->done && s->simt + STEP_MS <= target) {
        s->simt += STEP_MS;
        tick(s, s->simt);
    }
}

static void render(Scene *s, SDL_Surface *dst, Uint32 now)
{
    uint8_t disp[256][3];
    int i, y;
    int cx0 = s->clip[0], cy0 = s->clip[1], cx1 = s->clip[2], cy1 = s->clip[3];
    uint8_t *scr = s->scr;
    memset(scr, 0, SW * SH);
    for (i = 0; i < s->norder; i++) {
        int li = s->order[i];
        const Layer *L = &s->L[li];
        int x0, x1;
        if (li == s->text_layer) continue;
        x0 = L->ox; x1 = L->ox + SW;
        if (x0 < cx0) x0 = cx0;
        if (x1 > cx1) x1 = cx1;
        if (x1 <= x0) continue;
        for (y = 0; y < SH; y++) {
            int sy = y + L->oy, x;
            const uint8_t *src;
            if (sy < cy0 || sy >= cy1) continue;
            src = L->surf + (size_t)y * SW + (x0 - L->ox);
            if (L->key < 0) memcpy(scr + (size_t)sy * SW + x0, src, (size_t)(x1 - x0));
            else for (x = x0; x < x1; x++, src++) if (*src != (uint8_t)L->key) scr[(size_t)sy * SW + x] = *src;
        }
    }
    pal_display(s, now, disp);
    if (dst && dst->format->BytesPerPixel == 4) {
        int h = dst->h < SH ? dst->h : SH, w = dst->w < SW ? dst->w : SW;
        SDL_LockSurface(dst);
        for (y = 0; y < h; y++) {
            uint32_t *row = (uint32_t *)((uint8_t *)dst->pixels + (size_t)y * dst->pitch);
            const uint8_t *src = scr + (size_t)y * SW;
            int x;
            for (x = 0; x < w; x++) {
                const uint8_t *c = disp[src[x]];
                row[x] = 0xFF000000u | ((uint32_t)c[0] << 16) | ((uint32_t)c[1] << 8) | c[2];
            }
        }
        SDL_UnlockSurface(dst);
    }
    /* text (palette entries 244/245 drive its brightness) */
    if (dst && (s->cr_on || s->nstext)) {
        int a = disp[244][0];
        if (disp[244][1] > a) a = disp[244][1];
        if (disp[244][2] > a) a = disp[244][2];
        a = a * 255 / 253;
        if (a > 255) a = 255;
        if (a > 0) {
            SDL_FillRect(s->ovl, NULL, 0);
            if (s->cr_on && s->cr) credits_draw(s->cr, s->ovl, now - s->cr_t0);
            for (i = 0; i < s->nstext; i++) {
                TextStyle st = text_style_default();
                st.size = s->stext[i].size;
                st.color = 0xFDFDFD;
                st.effect = TEXT_SHADOW;
                st.effect_color = 0x050606;
                text_draw(s->ovl, s->stext[i].x, s->stext[i].y, (const uint8_t *)s->stext[i].s, s->stext[i].len, &st);
            }
            SDL_SetSurfaceAlphaMod(s->ovl, (Uint8)a);
            SDL_SetSurfaceBlendMode(s->ovl, SDL_BLENDMODE_BLEND);
            SDL_BlitSurface(s->ovl, NULL, dst, NULL);
        }
    }
    /* particles: the sheet's palette entries 0xa..0x19 are the displayed colours of palette entries 0xe0..0xef, so the
     * fades / grades of the scene palette (disp) apply to them exactly (0x4402a7) */
    if (dst && s->fx_on && s->npart > 0 && s->apd && s->apd->nsheets > 0 && s->apd->sheets[0] && s->apd->sheets[0]->format->palette) {
        SDL_Palette *pal = s->apd->sheets[0]->format->palette;
        SDL_Color keep[16], cur[16];
        SDL_Rect cr;
        int q, any = 0;
        for (q = 0; q < 16; q++) {
            keep[q] = pal->colors[0xa + q];
            cur[q] = keep[q];
            cur[q].r = disp[0xe0 + q][0]; cur[q].g = disp[0xe0 + q][1]; cur[q].b = disp[0xe0 + q][2];
            if (cur[q].r || cur[q].g || cur[q].b) any = 1;
        }
        if (any) {
            SDL_SetPaletteColors(pal, cur, 0xa, 16);
            SDL_FillRect(s->fxs, NULL, 0);
            cr.x = cx0; cr.y = cy0; cr.w = cx1 - cx0; cr.h = cy1 - cy0;
            SDL_SetClipRect(s->fxs, &cr);
            for (i = 0; i < s->npart; i++) {
                const Part *p = &s->part[i];
                if (p->active) apd_player_draw(&p->pl, s->fx_last, s->fxs, p->x, p->y);
            }
            SDL_SetClipRect(s->fxs, NULL);
            SDL_SetPaletteColors(pal, keep, 0xa, 16);
            SDL_SetSurfaceAlphaMod(s->fxs, 255);
            SDL_SetSurfaceBlendMode(s->fxs, SDL_BLENDMODE_BLEND);
            SDL_BlitSurface(s->fxs, NULL, dst, NULL);
        }
    }
}

/* ------------------------------------------------------------------------------------------------------ */
/* API                                                                                                     */
/* ------------------------------------------------------------------------------------------------------ */

/* ------------------------------------------------------------------------------------------------------ */
/* FS2 ending: n = 32 (state machine 0x454e38, 200 s; traced in the original: scene mode 200.6 s)           */
/*   2..10 s VED00A (24,216), 14..20 s VED00B (96,192), 24..31 s VED00C (120,200): fades in / out;           */
/*   33 s STAFF.LST crawl (145 s) over seven pictures VED01A..G that pan across the screen (table 0x461428:   */
/*   start 5, 25 .. 125 s after the crawl began, centre from (320+x, 240+y) to (320-x, 240-y) in 17 s, 4 s    */
/*   fade-in); 180 s VED01H (0,60) + VED01I (0,420); the scene ends at 200 s. No BGM (the script stopped it). */
/* ------------------------------------------------------------------------------------------------------ */

static const struct { int t, x, y; } f2end_pan[7] = {{5, -120, -60}, {25, -45, -90}, {45, 45, -90}, {65, 120, -60},
                                                       {85, 120, 60}, {105, 45, 90}, {125, -45, 90}};

static SDL_Surface *f2end_pic(Scene *s, int i)
{
    static const char *nm[12] = {"VED00A", "VED00B", "VED00C", "VED01A", "VED01B", "VED01C",
                                 "VED01D", "VED01E", "VED01F", "VED01G", "VED01H", "VED01I"};
    if (!s->f2pic[i]) {
        char path[48];
        SDL_Surface *raw;
        snprintf(path, sizeof path, "BMP/%s.BMP", nm[i]);
        raw = video_load_bmp(path);
        if (raw) {
            s->f2pic[i] = video_to_argb(raw, -1);
            SDL_FreeSurface(raw);
            if (s->f2pic[i]) SDL_SetSurfaceBlendMode(s->f2pic[i], SDL_BLENDMODE_BLEND);
        }
    }
    return s->f2pic[i];
}

static void f2end_blit(Scene *s, SDL_Surface *dst, int pi, int x, int y, int alpha)
{
    SDL_Surface *p;
    SDL_Rect dr;
    if (alpha <= 0) return;
    p = f2end_pic(s, pi);
    if (!p) return;
    if (alpha > 255) alpha = 255;
    dr.x = x; dr.y = y; dr.w = p->w; dr.h = p->h;
    SDL_SetSurfaceAlphaMod(p, (Uint8)alpha);
    SDL_BlitSurface(p, NULL, dst, &dr);
}

/* a fade-in of `fin` ms from t0, a fade-out of `fout` ms ending at t1 (negative t1 = stays) */
static int f2end_alpha(int el, int t0, int fin, int t1, int fout)
{
    int a;
    if (el < t0) return 0;
    a = fin > 0 ? (el - t0) * 255 / fin : 255;
    if (a > 255) a = 255;
    if (t1 >= 0 && el >= t1 - fout) {
        int b = el >= t1 ? 0 : (t1 - el) * 255 / fout;
        if (b < a) a = b;
    }
    return a;
}

static int f2end_draw(Scene *s, SDL_Surface *dst, Uint32 el)
{
    int i;
    if (el >= 200000u) s->done = 1;
    if (!dst) return s->done;
    SDL_FillRect(dst, NULL, 0xFF000000u);
    f2end_blit(s, dst, 0, 24, 216, f2end_alpha((int)el, 2000, 1000, 10000, 1000));
    f2end_blit(s, dst, 1, 96, 192, f2end_alpha((int)el, 14000, 1000, 20000, 1000));
    f2end_blit(s, dst, 2, 120, 200, f2end_alpha((int)el, 24000, 1000, 31000, 1000));
    if (el >= 33050u && el < 180000u) { /* state 11 (the crawl object and the pan table clock) is first seen at 33054 ms in the original (V17: 33054, 38053, 58049 ... 158049, 175061) */
        int ce = (int)el - 33050;
        for (i = 0; i < 7; i++) {
            int t0 = f2end_pan[i].t * 1000, dt = ce - t0;
            if (dt >= 0 && dt < 17000) {
                SDL_Surface *p = f2end_pic(s, 3 + i);
                int cx = 320 + f2end_pan[i].x - (int)((long long)2 * f2end_pan[i].x * dt / 17000);
                int cy = 240 + f2end_pan[i].y - (int)((long long)2 * f2end_pan[i].y * dt / 17000);
                if (p) f2end_blit(s, dst, 3 + i, cx - p->w / 2, cy - p->h / 2, f2end_alpha(dt, 0, 4000, 17000, 4000));
            }
        }
        if (!s->cr) {
            s->cr = credits_load("DATA/STAFF.LST");
            if (s->cr) credits_set_duration(s->cr, 145000);
        }
        if (s->cr) credits_draw(s->cr, dst, (Uint32)ce);
    }
    if (el >= 180000u) {
        f2end_blit(s, dst, 10, 0, 60, f2end_alpha((int)el, 180000, 1000, -1, 0));
        f2end_blit(s, dst, 11, 0, 420, f2end_alpha((int)el, 180000, 1000, -1, 0));
    }
    return s->done;
}

/* ------------------------------------------------------------------------------------------------------ */
/* FS2 STAFF_ROLL 23..31 / 33: groups 3..11 / 13 of FS2.EXE (handlers 0x4539f8 .. 0x454aae, 0x455474).      */
/* Same layer engine as FS1 (FS2 0x4482cb = layer rect + picture window, 0x448b60 = layer motion, 0x44981c / */
/* 0x4498d4 = sprite from a picture list / a sprite sheet, 0x447b13 = fade, 0x44e317 = "ms since the scene     */
/* engine init" (0x44f86c resets it at every STAFF_ROLL); each handler is a short state machine, replayed here  */
/* as a closed-form function of the elapsed time.  Overlay pictures use colour key 249.  Layer order: 0x44851b. */
/* ------------------------------------------------------------------------------------------------------ */

static SDL_Surface *f2g_pic(Scene *s, const char *name)
{
    int i;
    for (i = 0; i < 48 && s->f2c[i].name[0]; i++)
        if (!strcmp(s->f2c[i].name, name)) return s->f2c[i].s;
    if (i >= 48) return NULL;
    {
        char path[48];
        SDL_Surface *raw;
        snprintf(path, sizeof path, "BMP/%s.BMP", name);
        raw = video_load_bmp(path);
        snprintf(s->f2c[i].name, sizeof s->f2c[i].name, "%s", name);
        if (raw) {
            s->f2c[i].s = video_to_argb(raw, KEY_F9);
            SDL_FreeSurface(raw);
            if (s->f2c[i].s) SDL_SetSurfaceBlendMode(s->f2c[i].s, SDL_BLENDMODE_BLEND);
        }
        return s->f2c[i].s;
    }
}

/* layer rect (lx,ly,lw,lh) showing the picture from source pixel (sx,sy) at the rect origin (0x4482cb / 0x448b60) */
static void f2g_layer(SDL_Surface *dst, SDL_Surface *p, int lx, int ly, int lw, int lh, int sx, int sy)
{
    SDL_Rect clip, dr;
    if (!p) return;
    clip.x = lx; clip.y = ly; clip.w = lw; clip.h = lh;
    dr.x = lx - sx; dr.y = ly - sy; dr.w = p->w; dr.h = p->h;
    SDL_SetClipRect(dst, &clip);
    SDL_BlitSurface(p, NULL, dst, &dr);
    SDL_SetClipRect(dst, NULL);
}

/* tile (w x h) number k of a sprite sheet (row-major, 0x4498d4) at screen (x,y) */
static void f2g_tile(SDL_Surface *dst, SDL_Surface *p, int k, int w, int h, int x, int y)
{
    SDL_Rect sr, dr;
    int cols;
    if (!p || w <= 0 || h <= 0) return;
    cols = (p->w + w - 1) / w;
    sr.x = (k % cols) * w; sr.y = (k / cols) * h; sr.w = w; sr.h = h;
    dr.x = x; dr.y = y; dr.w = w; dr.h = h;
    SDL_BlitSurface(p, &sr, dst, &dr);
}

/* frame index of a sprite that started at t0 (-1 = not started); loops 0 = forever.  *done = finished (last frame stays) */
static int f2g_spr(int el, int t0, int frames, int delay, int loops, int *done)
{
    int k;
    if (done) *done = 0;
    if (t0 < 0 || el < t0) return -1;
    k = (el - t0) / delay;
    if (loops > 0 && k >= frames * loops) {
        if (done) *done = 1;
        return frames - 1;
    }
    return k % frames;
}

static void f2g_dim(SDL_Surface *dst, int lvl) /* brightness lvl 0..256 */
{
    int x, y;
    if (lvl >= 256) return;
    if (lvl < 0) lvl = 0;
    for (y = 0; y < dst->h; y++) {
        Uint32 *p = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
        for (x = 0; x < dst->w; x++) {
            Uint32 v = p[x];
            p[x] = 0xFF000000u | ((((v >> 16) & 255) * lvl >> 8) << 16) | ((((v >> 8) & 255) * lvl >> 8) << 8) | ((v & 255) * lvl >> 8);
        }
    }
}

static int f2g_in(int el, int v) { return v <= 0 || el >= 128 * v ? 256 : (int)((long long)el * 256 / (128 * v)); }
static int f2g_out(int el, int t0, int v) { return el <= t0 ? 256 : (el - t0 >= 128 * v ? 0 : 256 - (int)((long long)(el - t0) * 256 / (128 * v))); }
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

static void f2g_sfx(Scene *s, int bit, const char *rel)
{
    if (s->snd_done & bit) return;
    s->snd_done |= bit;
    if (s->audio_on) audio_play_sfx(rel);
}


/* the 8-bit picture itself (palette cycling, FS2 0x447fed: entries first .. first+count-1 rotate) */
static SDL_Surface *f2g_raw(Scene *s, const char *name)
{
    int i;
    for (i = 0; i < 4 && s->f2r[i].name[0]; i++)
        if (!strcmp(s->f2r[i].name, name)) return s->f2r[i].s;
    if (i >= 4) return NULL;
    {
        char path[48];
        snprintf(path, sizeof path, "BMP/%s.BMP", name);
        snprintf(s->f2r[i].name, sizeof s->f2r[i].name, "%s", name);
        s->f2r[i].s = video_load_bmp(path);
        return s->f2r[i].s;
    }
}

/* the picture shown with its palette entries [first, first+count) rotated down by `shift` (entry i takes the colour of i + shift) */
static void f2g_cycle(Scene *s, SDL_Surface *dst, const char *name, int first, int count, int shift)
{
    SDL_Surface *raw = f2g_raw(s, name);
    SDL_Color orig[256], cur[256];
    int i;
    if (!raw || !raw->format->palette || count <= 0) return;
    memcpy(orig, raw->format->palette->colors, sizeof orig);
    memcpy(cur, orig, sizeof cur);
    for (i = 0; i < count; i++) cur[first + i] = orig[first + (i + shift) % count];
    SDL_SetColorKey(raw, SDL_FALSE, 0);
    SDL_SetSurfaceBlendMode(raw, SDL_BLENDMODE_NONE);
    SDL_SetPaletteColors(raw->format->palette, cur, 0, 256);
    SDL_BlitSurface(raw, NULL, dst, NULL);
    SDL_SetPaletteColors(raw->format->palette, orig, 0, 256);
}

/* FS2 star layers (effect table 0x4613b8: init / update / draw per type, STAR.BMP = 8 cells of 16 x 16, key 252).  80 stars (x, y, z), z in 0..400:
 *   type 0 (0x44efd1 / 0x44ed8b / 0x44ee70)  every 20 ms z += 50, z > 400: new x (-960..959) y (-720..719), z -= 300;  screen = (x*100/(z+50) + 300, y*100/(z+50) + 300)
 *   type 1 (0x44f28f / 0x44f04b / 0x44f130)  z += 20 per tick, same respawn;                                           screen = (+10, +400)
 *   type 2 (0x44f543 / 0x44f309 / 0x44f3eb)  z -= 50 per tick, z < 100: x as above, y (-1520..-81), z += 300;           screen = (+320, +800)
 * init: x -640..639, y -480..479, z 0..299.  The draw loop kills a star whose screen position leaves 0..640 x 0..480 (type 2: no lower bound on y) by setting z = 400 (it
 * respawns at the next tick) and blits the 16 x 16 cell 7 - min((z - 100) / 25, 7) with its TOP-LEFT corner at the screen position (cell >= 8 is outside the sheet: nothing).
 * The tick runs when >= 20 ms have passed since the last one (original frames take 3 ms here), the random values come from the exe's own generator (unknown seed): own xorshift. */
static const int f2s_cx[3] = {300, 10, 320}, f2s_cy[3] = {300, 400, 800};

static unsigned f2s_rand(F2Stars *f, unsigned n)
{
    unsigned r = f->rng;
    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
    f->rng = r;
    return (r >> 4) % n;
}

static void f2s_kill(F2Stars *f)
{
    int i;
    for (i = 0; i < 80; i++) {
        int d = f->z[i] + 50, px = f->x[i] * 100 / d + f2s_cx[f->type], py = f->y[i] * 100 / d + f2s_cy[f->type];
        if (px < 0 || py < 0 || px > 640 || (f->type != 2 && py > 480)) f->z[i] = 400;
    }
}

static void f2s_init(F2Stars *f, int type, int sub)
{
    int i;
    memset(f, 0, sizeof *f);
    f->type = type; f->sub = sub + 1;
    f->rng = 0x9e3779b9u * (unsigned)(sub + 1) + 0x7f4a7c15u * (unsigned)(type + 1);
    for (i = 0; i < 80; i++) {
        f->x[i] = (short)((int)f2s_rand(f, 0x500) - 0x280);
        f->y[i] = (short)((int)f2s_rand(f, 0x3c0) - 0x1e0);
        f->z[i] = (short)f2s_rand(f, 0x12c);
    }
    f2s_kill(f);
}

static void f2s_tick(F2Stars *f)
{
    int i;
    for (i = 0; i < 80; i++) {
        if (f->type == 2) {
            f->z[i] -= 50;
            if (f->z[i] < 100) {
                f->x[i] = (short)((int)f2s_rand(f, 0x780) - 0x3c0);
                f->y[i] = (short)((int)f2s_rand(f, 0x5a0) - 0x5f0);
                f->z[i] += 300;
            }
        } else {
            f->z[i] += f->type ? 20 : 50;
            if (f->z[i] > 400) {
                f->x[i] = (short)((int)f2s_rand(f, 0x780) - 0x3c0);
                f->y[i] = (short)((int)f2s_rand(f, 0x5a0) - 0x2d0);
                f->z[i] -= 300;
            }
        }
    }
    f2s_kill(f);
    f->tick++;
}

/* draws the star layer of `type` for a sub-scene that started at `t0` (ms); `sub` seeds the generator */
static void f2g_stars(Scene *s, SDL_Surface *dst, int el, int t0, int type, int sub)
{
    int i, want = el < t0 ? 0 : 1 + (el - t0) / 20;
    F2Stars *f = &s->f2sf;
    if (!s->f2star) {
        SDL_Surface *raw = video_load_bmp("BMP/STAR.BMP");
        if (raw) {
            s->f2star = video_to_argb(raw, raw->format->palette ? ((Uint8 *)raw->pixels)[0] : -1);
            SDL_FreeSurface(raw);
            if (s->f2star) SDL_SetSurfaceBlendMode(s->f2star, SDL_BLENDMODE_BLEND);
        }
    }
    if (!s->f2star || want == 0) return;
    if (f->sub != sub + 1 || f->type != type || f->tick > want - 1) f2s_init(f, type, sub);   /* new layer or a rewind: start over */
    while (f->tick < want - 1) f2s_tick(f);
    for (i = 0; i < 80; i++) {
        int d = f->z[i] + 50, fr = (f->z[i] - 100) / 25;
        SDL_Rect src, dr;
        if (fr > 7) fr = 7;
        if (7 - fr > 7) continue;
        src.x = (7 - fr) * 16; src.y = 0; src.w = 16; src.h = 16;
        dr.x = f->x[i] * 100 / d + f2s_cx[type]; dr.y = f->y[i] * 100 / d + f2s_cy[type]; dr.w = 16; dr.h = 16;
        SDL_BlitSurface(s->f2star, &src, dst, &dr);
    }
}

static void f2g_to_white(SDL_Surface *dst, int w) /* blend towards white, w 0..256 */
{
    int x, y;
    if (w <= 0) return;
    for (y = 0; y < dst->h; y++) {
        Uint32 *p = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
        for (x = 0; x < dst->w; x++) {
            Uint32 v = p[x];
            int r = (int)((v >> 16) & 255), g = (int)((v >> 8) & 255), b = (int)(v & 255);
            r += (255 - r) * w >> 8; g += (255 - g) * w >> 8; b += (255 - b) * w >> 8;
            p[x] = 0xFF000000u | ((Uint32)r << 16) | ((Uint32)g << 8) | (Uint32)b;
        }
    }
}

/* n = 33 (group 13, state machine 0x455474): six sub-scenes on the engine timer E (ms since STAFF_ROLL), each ending at
 * 10 / 23 / 29 / 45 / 53 / 60 s with a 256 ms fade to black (0x447b13(2, 2)) and starting with a fade-in (S0: 8, others 2):
 *  S0 stars (type 0) only; S1 / S4 the V05 collage (V05A hero, V05B girls + thief, V05E fairy, V05D wings) drifting upwards for 15 s over a
 *  star layer (type 2, drawn between the black fill and the keyed collage layers); S2 / S5 V08A, a star layer (type 1) and the keyed V08B
 *  (eye with a tear); S3 white glow by palette cycling of V02B / V02A (4 s each: the ring rotates by count / 2 entries per cycle, and
 *  the ring includes the entries below the call's `first`, measured on original frames: docs/archive/verify/v14-staffroll-seethrough.md), stars (type 0)
 *  over it, then the boy V02C / V02D (frames from E = 40 s, 50 ms); the end: wave MAGIC20 and 16-speed fades to white and to black. */
static int f2g_g13(Scene *s, SDL_Surface *dst, int el)
{
    static const int T[6] = {10000, 23000, 29000, 45000, 53000, 60000};
    int end = T[5] + 2 * 2048, sub = 0, lvl, st, u, k;
    for (k = 0; k < 5; k++)
        if (el >= T[k] + 256) sub = k + 1;
    st = sub == 0 ? 0 : T[sub - 1] + 256;      /* sub-scene start */
    u = el - st;
    if (el >= T[5]) {                          /* the end: last frame of S5, wave, fades */
        f2g_sfx(s, 1, "WAVE/MAGIC20.WAV");
        u = T[5] - (T[4] + 256);
    }
    lvl = imin(f2g_in(u, sub == 0 ? 8 : 2), f2g_out(el, T[sub], 2));
    if (!dst) return end;
    SDL_FillRect(dst, NULL, 0xFF000000u);
    switch (sub) {
    case 0:
        f2g_stars(s, dst, el, 0, 0, 0);
        break;
    case 1:
    case 4: {
        int t = u > 15000 ? 15000 : u;
        f2g_stars(s, dst, el, st, 2, sub);                  /* layer 2 (type 2) lies between the black fill and the keyed collage layers */
        f2g_layer(dst, f2g_pic(s, "V05D"), 200, -20 - 40 * t / 15000, 224, 296, 0, 0);
        f2g_layer(dst, f2g_pic(s, "V05E"), 400, 0 - 60 * t / 15000, 250, 296, 0, 0);
        f2g_layer(dst, f2g_pic(s, "V05B"), 0, 40 - 80 * t / 15000, 640, 547, 0, 0);
        f2g_layer(dst, f2g_pic(s, "V05A"), 0, 100 - 150 * t / 15000, 640, 536, 0, 0);
        break;
    }
    case 2:
    case 5:
        f2g_layer(dst, f2g_pic(s, "V08A"), 176, 104, 328, 232, 0, 0);
        f2g_stars(s, dst, el, st, 1, sub);                  /* layer 3 (type 1) between V08A (layer 0) and the keyed V08B (layer 4) */
        f2g_layer(dst, f2g_pic(s, "V08B"), 0, 0, 640, 480, 0, 0);
        break;
    case 3: {
        const int c1 = 256, c2 = 256 + 8000;               /* glow cycles: 0.256 .. 4.256 s and .. 8.256 s of the sub-scene */
        if (u < c1) f2g_cycle(s, dst, "V02B", 0, 0xb4, 0);
        else if (u < c1 + 4000) f2g_cycle(s, dst, "V02B", 0, 0xb4, 0xb4 / 2 * (u - c1) / 4000);      /* 0x44d1ca: count / 2 steps per 4 s cycle */
        else if (u < c2) f2g_cycle(s, dst, "V02A", 0, 0x96, 0x96 / 2 * (u - c1 - 4000) / 4000);
        if (u < c2) f2g_stars(s, dst, el, st, 0, sub);
        else {
            char nm[16];
            int frame = el < 40000 ? 0 : (el - 40000) / 50 > 11 ? 11 : (el - 40000) / 50;
            int ru = u - c2;                               /* layer 4 reveal over 1 s (0x448876) */
            SDL_Surface *boy;
            snprintf(nm, sizeof nm, "V02C%02d", frame);
            f2g_layer(dst, f2g_pic(s, nm), 128, 0, 384, 480, 0, 0);
            f2g_stars(s, dst, el, st, 0, sub);
            snprintf(nm, sizeof nm, "V02D%02d", frame);
            boy = f2g_pic(s, nm);
            if (boy) {
                SDL_Rect clip;
                clip.x = 160; clip.y = 32; clip.w = 320; clip.h = ru >= 1000 ? 448 : 448 * ru / 1000;
                SDL_SetClipRect(dst, &clip);
                f2g_layer(dst, boy, 160, 32, 320, 448, 0, 0);
                SDL_SetClipRect(dst, NULL);
            }
        }
        break;
    }
    }
    if (el >= T[5]) {                                      /* 16-speed fade to white, then to black */
        int a = el - T[5];
        f2g_to_white(dst, a >= 2048 ? 256 : a * 256 / 2048);
        if (a >= 2048) f2g_dim(dst, f2g_out(a, 2048, 16));
        return end;
    }
    f2g_dim(dst, lvl);
    return end;
}

/* draws frame `el` into dst (NULL: only the one-shot waves) and returns the scene end time (ms) */
static int f2g_run(Scene *s, SDL_Surface *dst, int el)
{
    int end = 0, lvl = 256, done, k;
    if (s->f2g == 13) return f2g_g13(s, dst, el);
    if (dst) SDL_FillRect(dst, NULL, 0xFF000000u);
    switch (s->f2g) {
    case 3: { /* n = 23: rocket (V03B sheet 5x2 of 80x176 at (288,160), 200 ms), burst (V03C00..04 full screen, 200 ms), 1.5 s, fade 16 */
        int T1 = 1024, T2 = T1 + 2000, T3 = T2 + 1000, T4 = T3 + 1500;
        end = T4 + 2048;
        lvl = imin(f2g_in(el, 8), f2g_out(el, T4, 16));
        if (el >= T1) f2g_sfx(s, 1, "WAVE/ROCKET1.WAV");
        if (el >= T2) f2g_sfx(s, 2, "WAVE/ROCKET2.WAV");
        if (dst) {
            if (el < T2) {
                f2g_layer(dst, f2g_pic(s, "V03A"), 0, 0, 640, 480, 0, 0);
                k = f2g_spr(el, T1, 10, 200, 1, &done);
                if (k >= 0) f2g_tile(dst, f2g_pic(s, "V03B"), k, 80, 176, 288, 160);
            } else {
                char nm[16];
                k = f2g_spr(el, T2, 5, 200, 1, &done);
                snprintf(nm, sizeof nm, "V03C%02d", k < 0 ? 0 : k);
                f2g_layer(dst, f2g_pic(s, nm), 0, 0, 640, 480, 0, 0);
            }
        }
        break;
    }
    case 4: { /* n = 24: V04A, V04B (448x464, colour key) drifting from (416,16) by (-640,+128) per 15 s; 10 s, fade 8 */
        int T4 = 10000;
        end = T4 + 1024;
        lvl = imin(f2g_in(el, 8), f2g_out(el, T4, 8));
        if (dst) {
            int ex = el > 15000 ? 15000 : el;
            f2g_layer(dst, f2g_pic(s, "V04A"), 0, 0, 640, 480, 0, 0);
            f2g_layer(dst, f2g_pic(s, "V04B"), 416 - 640 * ex / 15000, 16 + 128 * ex / 15000, 448, 464, 0, 0);
        }
        break;
    }
    case 6: { /* n = 26: V01A; at 2 s V01B burst (sheet 7x2 of 144x176 at (336,48), 100 ms); small figure (V06C/V06D/V06E 80x112 at (144,224)) */
        int T1 = 2000, T2 = T1 + 1400, T3 = T2 + 150;
        end = imax(T3 + 17, 6000);
        lvl = f2g_in(el, 3);
        if (el >= T1) f2g_sfx(s, 1, "WAVE/BURST.WAV");
        if (dst) {
            f2g_layer(dst, f2g_pic(s, "V01A"), 0, 0, 640, 480, 0, 0);
            k = f2g_spr(el, T1, 14, 100, 1, &done);
            if (k >= 0) f2g_tile(dst, f2g_pic(s, "V01B"), k, 144, 176, 336, 48);
            if (el < T2) f2g_tile(dst, f2g_pic(s, "V06C"), (el / 150) % 3, 80, 112, 144, 224);
            else if (el < T3) f2g_tile(dst, f2g_pic(s, "V06D"), 0, 80, 112, 144, 224);
            else f2g_tile(dst, f2g_pic(s, "V06E"), ((el - T3) / 150) % 3, 80, 112, 144, 224);
        }
        break;
    }
    case 7: { /* n = 27: V07B00..06 full screen, 150 ms each, once; ends when the BGM timer passed 3 s */
        end = imax(7 * 150, 3000);
        if (dst) {
            char nm[16];
            k = f2g_spr(el, 0, 7, 150, 1, &done);
            snprintf(nm, sizeof nm, "V07B%02d", k < 0 ? 0 : k);
            f2g_layer(dst, f2g_pic(s, nm), 0, 0, 640, 480, 0, 0);
        }
        break;
    }
    case 9: { /* n = 29: V09A + V09B00..02 (640x185 at (0,27)) cycling 1,2,3,2 every 200 ms; until the BGM timer is 8 s, fade 8 */
        int T4 = 8000;
        static const int seq[4] = {0, 1, 2, 1};
        end = T4 + 1024;
        lvl = imin(f2g_in(el, 8), f2g_out(el, T4, 8));
        if (dst) {
            char nm[16];
            snprintf(nm, sizeof nm, "V09B%02d", seq[(el / 200) % 4]);
            f2g_layer(dst, f2g_pic(s, "V09A"), 0, 0, 640, 480, 0, 0);
            f2g_layer(dst, f2g_pic(s, nm), 0, 27, 640, 185, 0, 0);
        }
        break;
    }
    case 10: { /* n = 30: three layers whose screen offset moves right over 4 s (motion flag 0x20 = x is the layer origin, the picture
                * is not scrolled): V10A -128 -> -96, V10B (couple, colour key, y 72: SYS-style 0x4485e7(3,0,0x48)) -192 -> -144, V10C (girl) 80 -> 224; fade-in 8 */
        end = 4000;
        lvl = f2g_in(el, 8);
        if (dst) {
            int ex = el > 4000 ? 4000 : el;
            f2g_layer(dst, f2g_pic(s, "V10A"), -128 + 32 * ex / 4000, 0, 400, 480, 0, 0);
            f2g_layer(dst, f2g_pic(s, "V10B"), -192 + 48 * ex / 4000, 72, 400, 408, 0, 0);
            f2g_layer(dst, f2g_pic(s, "V10C"), 80 + 144 * ex / 4000, 0, 592, 480, 0, 0);
        }
        break;
    }
    case 11: { /* n = 31: V10A / V11B / V11C (128x120 at (104,0), 150 ms from 3 s) / V11D00..10 (416x480 at (224,0), 100 ms from 2 s); fade 16 at +1 s.
                * Original state machine 0x454aae: the timer 0x477134 restarts after the picture load, 2000 -> V11D, 3000 -> V11C, V11C done (3450) ->
                * the timer is restarted and 1000 ms later the 2048 ms fade; every state change costs one guest frame (traced: 13 ms at 3 ms / frame). */
        int T5 = 3000 + 450 + 1000;
        end = T5 + 2048;
        lvl = f2g_out(el, T5, 16);
        if (dst) {
            char nm[16];
            int d2;
            f2g_layer(dst, f2g_pic(s, "V10A"), -96, 0, 400, 480, 0, 0);
            f2g_layer(dst, f2g_pic(s, "V11B"), -144, 72, 400, 408, 0, 0);
            k = f2g_spr(el, 3000, 3, 150, 1, &d2);
            snprintf(nm, sizeof nm, "V11C%02d", k < 0 ? 0 : k);
            f2g_layer(dst, f2g_pic(s, nm), 104, 88, 128, 120, 0, 0);
            k = f2g_spr(el, 2000, 11, 100, 1, &d2);
            snprintf(nm, sizeof nm, "V11D%02d", k < 0 ? 0 : k);
            f2g_layer(dst, f2g_pic(s, nm), 224, 0, 416, 480, 0, 0);
        }
        break;
    }
    default:
        end = 0;
        break;
    }
    if (dst) f2g_dim(dst, lvl);
    return end;
}

static int f2g_draw(Scene *s, SDL_Surface *dst, Uint32 el)
{
    int end = f2g_run(s, dst, (int)el);
    if ((int)el >= end) s->done = 1;
    return s->done;
}

/* ------------------------------------------------------------------------------------------------------ */
/* FS2 opening: STAFF_ROLL 0 = group 0 of FS2.EXE (0x44fdb9), 18 sub-scenes (0x44ffe7 .. 0x452a72) on the      */
/* VOP* pictures, CD track 2 started by the sub-0 init (0x44e4cc(0, 0), which also sets the origin of the timer */
/* 0x44e317).  Sub k runs while that timer is <= table 0x460da8[k] (9000 .. 139000 ms), then a blocking fade   */
/* (0x447b13(v, 2) = 128 * v ms to black, mode 4 to white, sub 4: mode 3 = none) and the next sub's init, so   */
/* sub k + 1 starts at end[k] + fade[k]; sub 17 has its own timeline (25712 ms).  Any key or click ends the     */
/* opening at once (window proc 0x4563a0 sets 0x477114 = 2).  Replayed as a closed form of the elapsed time.   */
/* Layer 0 pictures are opaque, the others keyed (249, VOP03B / VOP18G 253).  APD objects ("OP_EVENTn" anims   */
/* of SPRITE/VOPxx.APD, 0x44bcf9 / 0x44be78 / 0x44c0b8) are drawn by object layer 9.                          */
/* ------------------------------------------------------------------------------------------------------ */

/* sin(i deg) * 65536, truncated, i = 0..89: table 0x46060c (entry 30 is 32768) */
static const unsigned short f2o_sin[90] = {
    0,1143,2287,3429,4571,5711,6850,7986,9120,10252,11380,12504,13625,14742,15854,16961,18064,19160,20251,21336,
    22414,23486,24550,25606,26655,27696,28729,29752,30767,31772,32768,33753,34728,35693,36647,37589,38521,39440,40347,41243,
    42125,42995,43852,44695,45525,46340,47142,47929,48702,49460,50203,50931,51643,52339,53019,53683,54331,54963,55577,56175,
    56755,57319,57864,58393,58903,59395,59870,60326,60763,61183,61583,61965,62328,62672,62997,63302,63589,63856,64103,64331,
    64540,64729,64898,65047,65176,65286,65376,65446,65496,65526};

static int f2o_sar16(long long v) { return (int)(v >= 0 ? v >> 16 : -((-v + 65535) >> 16)); }   /* x86 sar 16 */

/* 0x4466f7(r, deg): r * cos(deg), integer degrees */
static int f2o_cos(int r, int deg)
{
    int a;
    while (deg < -90) deg += 360;
    while (deg >= 270) deg -= 360;
    if (deg == 0) return r;
    if (deg <= 90) {
        a = deg < 0 ? -deg : deg;
        return f2o_sar16((long long)r * f2o_sin[90 - a]);
    }
    if (deg == 180) return -r;
    a = deg - 180 < 0 ? 180 - deg : deg - 180;
    return -f2o_sar16((long long)r * f2o_sin[90 - a]);
}

/* 0x4490a2: cosine sweep base -> base - amp in `dur` ms and back in the next `dur` (motion flags 0x100 / 0x200) */
static int f2o_osc(int base, int amp, int el, int dur)
{
    int h = amp / 2;
    if (el < 0) el = 0;
    return base + f2o_cos(h, (int)((long long)el * 180 / dur)) - h;
}

/* the same with a8 half-cycles (0 = forever) */
static int f2o_oscn(int base, int amp, int el, int dur, int a8)
{
    if (el < 0) el = 0;
    if (a8 > 0 && el / dur >= a8) return base - amp * (a8 % 2);
    return f2o_osc(base, amp, el, dur);
}

/* linear motion (0x44d6b3): x0 + chop(dx * (float)(el / dur)), exactly x0 + dx at the end; el <= 0: x0 */
static int f2o_lin(int x0, int dx, int el, int dur)
{
    float t;
    if (el <= 0) return x0;
    if (el >= dur) return x0 + dx;
    t = (float)el / (float)dur;
    return x0 + (int)((double)dx * (double)t);
}

/* 9-step 4 x 4 dissolve (0x448876 / 0x44d53f, masks 0x46091e): type 0 = out, 1 = in; a set bit hides the pixel */
static const Uint16 f2o_dis[2][9] = {
    {0x0000, 0x0104, 0x0505, 0x8525, 0xa5a5, 0xb5e5, 0xf5f5, 0xfdf7, 0xffff},
    {0xffff, 0xfdf7, 0xf5f5, 0xb5e5, 0xa5a5, 0x8525, 0x0505, 0x0104, 0x0000},
};

static int f2o_mask(int t, int ms, int type)
{
    int k;
    if (t < 0) return f2o_dis[type][0];
    k = t >= ms ? 8 : 9 * t / ms;
    return f2o_dis[type][k > 8 ? 8 : k];
}

/* f2g_layer through a dissolve mask (0x40b4b4: bit (col & 3) + 4 * (row & 3) counted from the rect's top-left) */
static void f2o_layer_mask(SDL_Surface *dst, SDL_Surface *p, int lx, int ly, int lw, int lh, int sx, int sy, int mask)
{
    int x0, y0, x1, y1, x, y;
    if (!p || mask == 0xffff) return;
    if (mask == 0) { f2g_layer(dst, p, lx, ly, lw, lh, sx, sy); return; }
    x0 = imax(lx, imax(0, lx - sx));
    y0 = imax(ly, imax(0, ly - sy));
    x1 = imin(imin(lx + lw, dst->w), lx - sx + p->w);
    y1 = imin(imin(ly + lh, dst->h), ly - sy + p->h);
    if (x0 >= x1 || y0 >= y1) return;
    SDL_LockSurface(dst);
    SDL_LockSurface(p);
    for (y = y0; y < y1; y++) {
        Uint32 *d = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
        const Uint32 *sp = (const Uint32 *)((const Uint8 *)p->pixels + (size_t)(y - ly + sy) * p->pitch);
        int row = 4 * ((y - ly) & 3);
        for (x = x0; x < x1; x++) {
            Uint32 v;
            if ((mask >> (((x - lx) & 3) + row)) & 1) continue;
            v = sp[x - lx + sx];
            if (v >> 24) d[x] = v | 0xFF000000u;
        }
    }
    SDL_UnlockSurface(p);
    SDL_UnlockSurface(dst);
}

static void f2o_black(SDL_Surface *dst, int x, int y, int w, int h)   /* layer without a picture, filled with colour 0 (0x44866d) */
{
    SDL_Rect r;
    r.x = x; r.y = y; r.w = w; r.h = h;
    SDL_FillRect(dst, &r, 0xFF000000u);
}

static void f2o_flush(Scene *s)
{
    int i;
    for (i = 0; i < F2O_CACHE; i++) {
        if (s->f2o[i].s) SDL_FreeSurface(s->f2o[i].s);
        s->f2o[i].s = NULL;
        s->f2o[i].name[0] = 0;
    }
}

/* picture as ARGB with colour key `key` (-1 = opaque); blk: palette entries 218..233 black (sub 17 never loads them);
 * pal: another picture whose entries 10..233 replace the picture's own (the hardware palette of sub 3 still holds VOP04A's) */
static SDL_Surface *f2o_pic_x(Scene *s, const char *name, int key, int blk, const char *pal)
{
    int i;
    const char *pn = pal ? pal : "";
    for (i = 0; i < F2O_CACHE && s->f2o[i].name[0]; i++)
        if (!strcmp(s->f2o[i].name, name) && s->f2o[i].key == key && s->f2o[i].blk == blk && !strcmp(s->f2o[i].pal, pn))
            return s->f2o[i].s;
    if (i >= F2O_CACHE) return NULL;
    {
        char path[48];
        SDL_Surface *raw;
        snprintf(path, sizeof path, "BMP/%s.BMP", name);
        raw = video_load_bmp(path);
        snprintf(s->f2o[i].name, sizeof s->f2o[i].name, "%s", name);
        snprintf(s->f2o[i].pal, sizeof s->f2o[i].pal, "%s", pn);
        s->f2o[i].key = key;
        s->f2o[i].blk = blk;
        s->f2o[i].s = NULL;
        if (raw) {
            if (raw->format->palette && raw->format->palette->ncolors >= 234) {
                if (blk) {
                    SDL_Color k[16];
                    int j;
                    for (j = 0; j < 16; j++) { k[j].r = k[j].g = k[j].b = 0; k[j].a = 255; }
                    SDL_SetPaletteColors(raw->format->palette, k, 218, 16);
                }
                if (pal) {
                    SDL_Surface *pr;
                    snprintf(path, sizeof path, "BMP/%s.BMP", pal);
                    pr = video_load_bmp(path);
                    if (pr && pr->format->palette && pr->format->palette->ncolors >= 234)
                        SDL_SetPaletteColors(raw->format->palette, pr->format->palette->colors + 10, 10, 224);
                    if (pr) SDL_FreeSurface(pr);
                }
            }
            s->f2o[i].s = video_to_argb(raw, key);
            SDL_FreeSurface(raw);
            if (s->f2o[i].s) SDL_SetSurfaceBlendMode(s->f2o[i].s, SDL_BLENDMODE_BLEND);
        }
        return s->f2o[i].s;
    }
}

static SDL_Surface *f2o_bg(Scene *s, const char *name) { return f2o_pic_x(s, name, -1, 0, NULL); }      /* layer 0 */
static SDL_Surface *f2o_ov(Scene *s, const char *name) { return f2o_pic_x(s, name, KEY_F9, 0, NULL); }  /* keyed layer */

/* APD objects of the opening (object layer 9): 0x44be78(slot, set, x, y, z = 4) puts the pattern origin at (x, y),
 * 0x44c0b8 flags 1 = run once, 3 = run + loop (no object mirror: only the scripts' H / V letters mirror).  Draw list 0x43be77:
 * creation order, then an exchange sort by z, then by y + the anim's move offset (not stable), back to front. */
typedef struct {
    const char *apd, *anim;
    int flags; /* APD_RUN (exe 1) | APD_LOOP (exe 3) */
    short x, y;
} F2oObj;

/* the objects of one sub, all z 4, in creation order; anims started at sub time 0 */
static void f2o_objs(SDL_Surface *dst, const F2oObj *o, int n, int u)
{
    ApdPlayer pl[4];
    int ord[4], y[4], i, j;
    if (u < 0) return;
    if (n > 4) n = 4;
    for (i = 0; i < n; i++) {
        Apd *a = apd_get(o[i].apd);
        int ox, oy;
        apd_play(&pl[i], a, a ? apd_find_anim(a, o[i].anim) : -1, o[i].flags | APD_MUTE, 0);
        apd_update(&pl[i], (Uint32)u);
        apd_player_offset(&pl[i], (Uint32)u, &ox, &oy);
        ord[i] = i;
        y[i] = o[i].y + oy;
    }
    for (i = 0; i < n - 1; i++)       /* 0x43bf13: exchange sort by y (z all equal) */
        for (j = i + 1; j < n; j++)
            if (y[ord[i]] > y[ord[j]]) { int t = ord[i]; ord[i] = ord[j]; ord[j] = t; }
    for (i = 0; i < n; i++)
        if (pl[ord[i]].apd) apd_player_draw(&pl[ord[i]], (Uint32)u, dst, o[ord[i]].x, o[ord[i]].y);
}

/* sub-scene table 0x460da8, fade-in speed of each init, fade at the end (ms; 0 = cut), white: the end fade goes to white */
static const int f2o_end[17] = {9000, 24000, 32000, 45000, 53000, 57000, 62000, 66000, 71000,
                                76000, 85000, 93000, 97000, 103000, 108000, 128000, 139000};
static const int f2o_vin[18] = {16, 8, 2, 16, 3, 4, 4, 4, 4, 4, 16, 8, 4, 4, 4, 4, 6, 8};
static const int f2o_fo[17] = {2048, 256, 2048, 256, 0, 256, 1024, 256, 1024, 256, 512, 1024, 256, 512, 256, 512, 512};

/* sub 17 local key times (0x452a72, jump table 0x452eb0) */
enum {
    F17_A = 1024,                 /* fade-in (8) done: sprites 0 / 1 start */
    F17_B = F17_A + 7 * 150,      /* sprite 1 (7 x 150) done: VOP18D */
    F17_C = 4000,                 /* pan up, 9000 ms */
    F17_D = 16000,                /* panel in, picture right 100 (500) */
    F17_E = F17_D + 500,          /* card VOP18Z in (500) */
    F17_F = 22000,                /* card out, VOP18F + VOP18D at 156, panel out (1000) */
    F17_G = 24000,                /* VOP18G00..11, 100 ms each */
    F17_H = F17_G + 12 * 100,     /* fade-out 4 */
    F17_END = F17_H + 4 * 128
};

/* The picture loading of each init (0x45007f, before 0x4502c0 restarts the sub timer): measured in the original's own clock
 * (sub starts 0x47712c - 0x476034, docs/engine/scenes.md section 8); the screen stays faded meanwhile. */
static const short f2o_load[18] = {0, 1, 1, 2, 257, 451, 55, 72, 56, 73, 275, 53, 74, 56, 99, 100, 222, 16};

/* start of sub k (k = 0..17); returns the opening's end time */
static int f2o_starts(int st[18])
{
    int k;
    st[0] = 0;
    for (k = 0; k < 17; k++) st[k + 1] = f2o_end[k] + f2o_fo[k] + f2o_load[k + 1];
    return st[17] + F17_END;
}

static void f2o_sub0_8(Scene *s, SDL_Surface *dst, int sub, int u, int el)
{
    char nm[16];
    int k;
    switch (sub) {
    case 0: /* VOP01 (title, 288 x 96) at (176,192) */
        f2g_layer(dst, f2o_bg(s, "VOP01"), 176, 192, 288, 96, 0, 0);
        break;
    case 1: { /* the girl at the rail: bobbing layers (half period 2000 ms); VOP02D sprite 8 frames x 150 ms */
        int y0 = f2o_osc(0, 16, u, 2000), y3 = f2o_osc(96, -24, u, 2000), y4 = f2o_osc(208, -40, u, 2000), y5 = f2o_osc(0, -40, u, 2000);
        f2g_layer(dst, f2o_bg(s, "VOP02A"), 0, y0, 640, 480, 0, 0);
        f2g_layer(dst, f2o_ov(s, "VOP02B"), 0, y3, 640, 384, 0, 0);
        f2g_layer(dst, f2o_ov(s, "VOP02C"), 0, y4, 640, 272, 0, 0);
        snprintf(nm, sizeof nm, "VOP02D%02d", (u / 150) % 8);
        f2g_layer(dst, f2o_ov(s, nm), 344, 96 + y5, 144, 272, 0, 0);
        break;
    }
    case 2: /* VOP03A; VOP03B00..11 (key 253) 100 ms; from 5 s VOP03C00..04 (40 x 56) at (360,0), 200 ms, once */
        f2g_layer(dst, f2o_bg(s, "VOP03A"), 0, 0, 640, 480, 0, 0);
        snprintf(nm, sizeof nm, "VOP03B%02d", (u / 100) % 12);
        f2g_layer(dst, f2o_pic_x(s, nm, 253, 0, NULL), 0, 0, 568, 368, 0, 0);
        if (u >= 5000) {
            k = (u - 5000) / 200;
            snprintf(nm, sizeof nm, "VOP03C%02d", k > 4 ? 4 : k);
            f2g_layer(dst, f2o_ov(s, nm), 360, 0, 40, 56, 0, 0);
        }
        break;
    case 3: { /* the town at night (VOP04A); global 42000 + 512: VOP04B, its palette fading from VOP04A's over 128 steps of 3 ms */
        const int tb = 42000 + 512;
        if (el < tb) f2g_layer(dst, f2o_bg(s, "VOP04A"), 0, 0, 640, 480, 0, 0);
        else {
            int lv = imin((el - tb) / 3, 128);
            SDL_Surface *b = f2o_bg(s, "VOP04B");
            f2g_layer(dst, f2o_pic_x(s, "VOP04B", -1, 0, "VOP04A"), 0, 0, 640, 480, 0, 0);
            if (b && lv > 0) {
                SDL_SetSurfaceAlphaMod(b, (Uint8)(lv * 255 / 128));
                f2g_layer(dst, b, 0, 0, 640, 480, 0, 0);
                SDL_SetSurfaceAlphaMod(b, 255);
            }
        }
        break;
    }
    case 4: { /* the logo: VOP05A scrolled from (1160,400) to (0,0) in 7.5 s; the VOP05B sprite chain on layer 3 */
        static const short d0[7] = {100, 100, 100, 100, 120, 120, 150};
        static const short l1[14] = {35, 36, 37, 38, 39, 39, 39, 39, 39, 39, 38, 37, 36, 35};
        static const short f0x[7] = {160, 200, 232, 172, 104, 64, 40}, f0y[7] = {386, 312, 160, 64, 24, 16, 16};
        static const short f0w[7] = {480, 440, 400, 288, 216, 168, 144}, f0h[7] = {96, 144, 176, 208, 232, 224, 224};
        const int T0 = 2000, T1 = T0 + 790, T2 = T1 + 1000, T3 = T2 + 600, T4 = 6000;
        int ox = 0, oy = 0, pic;
        f2g_layer(dst, f2o_bg(s, "VOP05A"), 0, 0, 640, 480, f2o_lin(1160, -1160, u, 7500), f2o_lin(400, -400, u, 7500));
        if (u >= T1 && u < T4) {                                  /* layer 3 offset: motion A (flags 0x310, one half-cycle) */
            ox = f2o_oscn(0, -216, u - T1, 1000, 1);
            oy = f2o_oscn(0, -100, u - T1, 1000, 1);
        } else if (u >= T4) {                                     /* motion B (flags 0x110): x cosine, y linear */
            ox = f2o_oscn(216, 500, u - T4, 1500, 1);
            oy = f2o_lin(100, -50, u - T4, 1500);
        }
        if (u >= T0 && u < T1) {                                  /* slot 0: VOP05B00..06, a rect per frame */
            int t = T0;
            for (k = 0; k < 6 && u >= t + d0[k]; k++) t += d0[k];
            snprintf(nm, sizeof nm, "VOP05B%02d", k);
            f2g_layer(dst, f2o_ov(s, nm), f0x[k], f0y[k], f0w[k], f0h[k], 0, 0);
        } else if (u >= T1) {
            if (u < T2) { k = (u - T1) / 70; pic = l1[k > 13 ? 13 : k]; }       /* slot 1: 70 ms, once */
            else if (u < T3) pic = 40 + (u - T2) / 100;                          /* slot 2: 40..45, 100 ms, once */
            else if (u < T4) pic = 41 + ((u - T3) / 100) % 5;                    /* slot 3: 41..45 until T4 */
            else { k = (u - T4) / 70; pic = k >= 10 ? 45 : 41 + k % 5; }         /* slot 4: 41..45, 70 ms, twice; 45 stays */
            snprintf(nm, sizeof nm, "VOP05B%02d", pic - 28);
            f2g_layer(dst, f2o_ov(s, nm), 16 + ox, oy, 160, 240, 0, 0);
        }
        break;
    }
    case 5: { /* the town from above: VOP06A + APD objects VOP06A, VOP06B; VOP06B.BMP (64,0) on top */
        static const F2oObj ob[2] = {{"VOP06A", "OP_EVENT1", APD_RUN, 128, 120}, {"VOP06B", "OP_EVENT1", APD_RUN, 320, 288}};
        f2g_layer(dst, f2o_bg(s, "VOP06A"), 0, 0, 640, 480, 0, 0);
        f2o_objs(dst, ob, 2, u);
        f2g_layer(dst, f2o_ov(s, "VOP06B"), 64, 0, 320, 176, 0, 0);
        break;
    }
    case 6: /* VOP07A; at 1 s a black 320 x 480 panel slides in from the left (300 ms), VOP07A 40 px right; then the card VOP07Z */
        f2g_layer(dst, f2o_bg(s, "VOP07A"), f2o_lin(0, 40, u - 1000, 300), 0, 640, 480, 0, 0);
        if (u >= 1000) f2o_black(dst, f2o_lin(-320, 320, u - 1000, 300), 0, 320, 480);
        f2o_layer_mask(dst, f2o_ov(s, "VOP07Z"), 0, 0, 640, 480, 0, 0, f2o_mask(u - 1300, 500, 1));
        break;
    case 7: { /* VOP08A + APD object VOP08A */
        static const F2oObj ob[1] = {{"VOP08A", "OP_EVENT1", APD_RUN, 320, 224}};
        f2g_layer(dst, f2o_bg(s, "VOP08A"), 0, 0, 640, 480, 0, 0);
        f2o_objs(dst, ob, 1, u);
        break;
    }
    default: /* 8: VOP09A; at 1 s a black 640 x 240 panel slides down (300 ms), VOP09A 16 px down; then the card VOP09Z */
        f2g_layer(dst, f2o_bg(s, "VOP09A"), 0, f2o_lin(0, 16, u - 1000, 300), 640, 480, 0, 0);
        if (u >= 1000) f2o_black(dst, 0, f2o_lin(-240, 240, u - 1000, 300), 640, 240);
        f2o_layer_mask(dst, f2o_ov(s, "VOP09Z"), 0, 0, 640, 480, 0, 0, f2o_mask(u - 1300, 500, 1));
        break;
    }
}

static void f2o_sub9_17(Scene *s, SDL_Surface *dst, int sub, int u, int el)
{
    static const short g17p[12][2] = {{224, 8}, {216, 8}, {192, 16}, {160, 0}, {48, 0}, {32, 0},
                                      {0, 64}, {0, 80}, {0, 32}, {0, 72}, {0, 96}, {0, 208}};
    static const short c17w[7][2] = {{280, 344}, {480, 344}, {440, 344}, {440, 344}, {408, 344}, {376, 360}, {360, 384}};
    char nm[16];
    int k;
    switch (sub) {
    case 9: { /* VOP10A + APD VOP10A */
        static const F2oObj ob[2] = {{"VOP10A", "OP_EVENT1", APD_RUN, 288, 208}, {"VOP10A", "OP_EVENT2", APD_RUN | APD_LOOP, 320, 224}};
        f2g_layer(dst, f2o_bg(s, "VOP10A"), 0, 0, 640, 480, 0, 0);
        f2o_objs(dst, ob, 2, u);
        break;
    }
    case 10: { /* the sea: VOP11A sky, VOP11B waves (6 x 200 ms), VOP11C, the figure VOP11D */
        static const int l1[5] = {0, 1, 2, 3, 1}, l2[4] = {0, 4, 5, 6}, l3[4] = {7, 8, 7, 9};
        const int ts = 5000;
        f2g_layer(dst, f2o_bg(s, "VOP11A"), 0, 0, 640, 224, 0, 0);
        snprintf(nm, sizeof nm, "VOP11B%02d", (u / 200) % 6);
        f2g_layer(dst, f2o_ov(s, nm), 0, 224, 640, 208, 0, 0);
        f2g_layer(dst, f2o_ov(s, "VOP11C"), 0, 432, 640, 48, 0, 0);
        if (u < ts) k = l1[(u / 200) % 5];
        else if (u < ts + 800) k = l2[(u - ts) / 200];
        else k = l3[((u - ts - 800) / 200) % 4];
        snprintf(nm, sizeof nm, "VOP11D%02d", k);
        f2g_layer(dst, f2o_ov(s, nm), 208, 240, 336, 240, 0, 0);
        break;
    }
    case 11: { /* VOP12A; at 3 s the picture moves right 160 while a black panel slides in from the left (300); then the card */
        const int t1 = 3000, t2 = t1 + 300;
        f2g_layer(dst, f2o_bg(s, "VOP12A"), f2o_lin(0, 160, u - t1, 300), 0, 640, 480, 0, 0);
        if (u >= t1) f2o_black(dst, f2o_lin(-320, 320, u - t1, 300), 0, 320, 480);
        f2o_layer_mask(dst, f2o_ov(s, "VOP12Z"), 0, 0, 320, 480, 0, 0, f2o_mask(u - t2, 500, 1));
        break;
    }
    case 12: { /* VOP13A + APD VOP13A (four objects) */
        static const F2oObj ob[4] = {{"VOP13A", "OP_EVENT1", APD_RUN | APD_LOOP, 288, 272}, {"VOP13A", "OP_EVENT2", APD_RUN, 352, 240},
                                     {"VOP13A", "OP_EVENT3", APD_RUN, 224, 304}, {"VOP13A", "OP_EVENT4", APD_RUN, 224, 240}};
        f2g_layer(dst, f2o_bg(s, "VOP13A"), 0, 0, 640, 480, 0, 0);
        f2o_objs(dst, ob, 4, u);
        break;
    }
    case 13: { /* VOP14A; at 1 s the picture moves left 200 while a panel slides in from the right (300); then the card at (320,0) */
        const int t1 = 1000, t2 = t1 + 300;
        f2g_layer(dst, f2o_bg(s, "VOP14A"), f2o_lin(0, -200, u - t1, 300), 0, 640, 480, 0, 0);
        if (u >= t1) f2o_black(dst, f2o_lin(640, -320, u - t1, 300), 0, 320, 480);
        f2o_layer_mask(dst, f2o_ov(s, "VOP14Z"), 320, 0, 320, 480, 0, 0, f2o_mask(u - t2, 500, 1));
        break;
    }
    case 14: { /* VOP15B (y 280, window x 0 -> 640 per 30 s) under the keyed VOP15A; APD VOP15A */
        static const F2oObj ob[2] = {{"VOP15A", "OP_EVENT1", APD_RUN, 304, 248}, {"VOP15A", "OP_EVENT2", APD_RUN, 240, 248}};
        f2g_layer(dst, f2o_bg(s, "VOP15B"), 0, 280, 640, 204, f2o_lin(0, 640, u % 30000, 30000), 0);
        f2g_layer(dst, f2o_ov(s, "VOP15A"), 0, 0, 640, 480, 0, 0);
        f2o_objs(dst, ob, 2, u);
        break;
    }
    case 15: { /* global waits: VOP16B dissolves in at 111 s; panels and the two cards VOP16Z00 / VOP16Z01 */
        const int g1 = 111000, g2 = 119000, g3 = g2 + 300, g4 = 123500, g5 = g4 + 300;
        if (el < g2) f2g_layer(dst, f2o_bg(s, "VOP16A"), 0, 0, 640, 480, 0, 0);
        f2o_layer_mask(dst, f2o_ov(s, "VOP16B"), 0, 0, 640, 480, 0, 0, f2o_mask(el - g1, 1000, 1));
        if (el >= g2 && el < g4) f2o_black(dst, f2o_lin(-320, 320, el - g2, 300), 0, 320, 480);
        if (el >= g4) {
            f2o_black(dst, f2o_lin(640, -320, el - g4, 300), 0, 320, 480);
            f2o_black(dst, f2o_lin(0, -320, el - g4, 300), 0, 320, 480);
        }
        if (el >= g3)
            f2o_layer_mask(dst, f2o_ov(s, "VOP16Z00"), 0, 0, 320, 480, 0, 0,
                           el < g4 ? f2o_mask(el - g3, 500, 1) : f2o_mask(el - g4, 500, 0));
        f2o_layer_mask(dst, f2o_ov(s, "VOP16Z01"), 320, 0, 320, 480, 0, 0, f2o_mask(el - g5, 500, 1));
        break;
    }
    case 16: /* the harbour: three picture windows scrolling */
        f2g_layer(dst, f2o_bg(s, "VOP17A"), 0, 0, 640, 272, f2o_lin(640, -640, u, 30000), 0);
        f2g_layer(dst, f2o_ov(s, "VOP17B"), 0, 0, 640, 480, f2o_lin(968, -968, u, 30000), 0);
        f2g_layer(dst, f2o_ov(s, "VOP17C"), 0, 0, 640, 480, f2o_lin(464, -500, u, 20000), 0);
        break;
    default: { /* 17: the heroine from the boots up; palette entries 218..233 black */
        SDL_Surface *p;
        if (u < F17_B) f2g_layer(dst, f2o_pic_x(s, "VOP18A", -1, 1, NULL), 0, 0, 640, 480, 0, 0);
        else if (u < F17_D) f2g_layer(dst, f2o_pic_x(s, "VOP18D", -1, 1, NULL), 0, 0, 640, 480, 0, f2o_lin(1440, -1440, u - F17_C, 9000));
        else if (u < F17_F) f2g_layer(dst, f2o_pic_x(s, "VOP18D", -1, 1, NULL), 0, 0, 640, 480, f2o_lin(0, -100, u - F17_D, 500), 0);
        else f2g_layer(dst, f2o_pic_x(s, "VOP18F", -1, 1, NULL), 0, 0, 640, 480, 0, 0);
        if (u >= F17_A && u < F17_B) {
            snprintf(nm, sizeof nm, "VOP18B%02d", imin((u - F17_A) / 200, 6));
            p = f2o_pic_x(s, nm, KEY_F9, 1, NULL);
            if (p) f2g_layer(dst, p, 88, 0, p->w, p->h, 0, 0);
        } else if (u >= F17_F && u < F17_G) {
            f2g_layer(dst, f2o_pic_x(s, "VOP18D", KEY_F9, 1, NULL), 156, 0, 640, 480, 0, 0);
        } else if (u >= F17_G && u < F17_H) {
            k = imin((u - F17_G) / 100, 11);
            snprintf(nm, sizeof nm, "VOP18G%02d", k);
            f2g_layer(dst, f2o_pic_x(s, nm, 253, 1, NULL), g17p[k][0], g17p[k][1], 640, 480, 0, 0);
        }
        if (u < F17_A) {
            f2g_layer(dst, f2o_pic_x(s, "VOP18C01", KEY_F9, 1, NULL), 160, 0, 280, 344, 0, 0);
        } else if (u < F17_B) {
            k = imin((u - F17_A) / 150, 6);
            snprintf(nm, sizeof nm, "VOP18C%02d", k);
            f2g_layer(dst, f2o_pic_x(s, nm, KEY_F9, 1, NULL), 160, 0, c17w[k][0], c17w[k][1], 0, 0);
        }
        if (u >= F17_D && u < F17_F) f2o_black(dst, f2o_lin(-320, 320, u - F17_D, 500), 0, 320, 480);
        else if (u >= F17_F && u < F17_F + 1000) f2o_black(dst, f2o_lin(0, -320, u - F17_F, 1000), 0, 320, 480);
        if (u >= F17_E)
            f2o_layer_mask(dst, f2o_pic_x(s, "VOP18Z", KEY_F9, 1, NULL), 0, 0, 320, 480, 0, 0,
                           u < F17_F ? f2o_mask(u - F17_E, 500, 1) : f2o_mask(u - F17_F, 500, 0));
        break;
    }
    }
}

static int f2o_draw(Scene *s, SDL_Surface *dst, Uint32 elapsed)
{
    int st[18], end = f2o_starts(st), el = (int)elapsed, sub, u, lvl, white = 0;
    if (s->audio_on && !s->bgm_started) { s->bgm_started = 1; audio_play_bgm(0, 0); }   /* CD track 2, once */
    if (el >= end) s->done = 1;
    if (!dst) return s->done;
    for (sub = 0; sub < 17 && el >= st[sub + 1]; sub++) {}
    u = el - st[sub];
    if (s->f2o_sub != sub + 1) { f2o_flush(s); s->f2o_sub = sub + 1; }
    lvl = f2g_in(u, f2o_vin[sub]);
    if (sub == 13) { white = 256 - lvl; lvl = 256; }                       /* sub 13 fades in from the white of sub 12 */
    if (sub < 17 && el > f2o_end[sub] && f2o_fo[sub] > 0) {
        if (sub == 3 || sub == 12) white = imin(256, (el - f2o_end[sub]) * 256 / f2o_fo[sub]);   /* 0x447b13(2, 4): to white */
        else lvl = imin(lvl, f2g_out(el, f2o_end[sub], f2o_fo[sub] / 128));
    }
    if (sub == 17) lvl = imin(lvl, f2g_out(u, F17_H, 4));
    SDL_FillRect(dst, NULL, 0xFF000000u);
    if (sub < 9) f2o_sub0_8(s, dst, sub, u, el);
    else f2o_sub9_17(s, dst, sub, u, el);
    f2g_dim(dst, lvl);
    if (white > 0) f2g_to_white(dst, white);
    return s->done;
}

Scene *scene_open(int game, int n)
{
    Scene *s;
    uint8_t *raw;
    size_t sz = 0;
    int i;
    if (game == 2 && n == 0) { /* FS2 opening (f2o_draw) */
        s = (Scene *)calloc(1, sizeof *s);
        if (!s) return NULL;
        s->n = 0;
        s->f2op = 1;
        s->audio_on = 1;
        return s;
    }
    if (n == 23 || n == 24 || n == 26 || n == 27 || n == 29 || n == 30 || n == 31 || n == 33) { /* FS2 story pictures (f2g_run) */
        s = (Scene *)calloc(1, sizeof *s);
        if (!s) return NULL;
        s->n = n;
        s->g = n - 20;
        s->f2g = n - 20;
        s->audio_on = 1;
        return s;
    }
    if (n == 32) { /* FS2 ending: its own sequence, no GRPLIST pictures */
        s = (Scene *)calloc(1, sizeof *s);
        if (!s) return NULL;
        s->n = 32;
        s->g = 12;
        s->fs2end = 1;
        return s;
    }
    if (n < 0 || n > 11) return NULL;
    raw = res_load("DATA/GRPLIST.DAT", &sz);
    if (!raw) return NULL;
    s = (Scene *)calloc(1, sizeof *s);
    if (!s) { free(raw); return NULL; }
    s->nrecs = (int)(sz / 30);
    s->recs = (Rec *)calloc((size_t)s->nrecs + 1, sizeof(Rec));
    for (i = 0; s->recs && i < s->nrecs; i++) {
        const uint8_t *r = raw + (size_t)i * 30;
        Rec *d = &s->recs[i];
        d->g = r[0] | (r[1] << 8);
        d->s = r[2] | (r[3] << 8);
        d->id = r[4] | (r[5] << 8);
        memcpy(d->name, r + 6, 16);
        d->name[16] = 0;
        d->ps = r[0x18] | (r[0x19] << 8);
        d->pb = r[0x1a] | (r[0x1b] << 8);
        d->pc = r[0x1c] | (r[0x1d] << 8);
    }
    free(raw);
    s->ovl = SDL_CreateRGBSurfaceWithFormat(0, SW, SH, 32, SDL_PIXELFORMAT_ARGB8888);
    s->fxs = SDL_CreateRGBSurfaceWithFormat(0, SW, SH, 32, SDL_PIXELFORMAT_ARGB8888);
    for (i = 0; i < NLAYER; i++) s->L[i].surf = (uint8_t *)calloc(1, SW * SH);
    if (!s->recs || !s->ovl || !s->fxs || !s->L[0].surf || !s->L[1].surf || !s->L[2].surf || !s->L[3].surf) {
        scene_free(s);
        return NULL;
    }
    s->n = n;
    s->g = nmap[n][0];
    s->sub0 = nmap[n][1];
    s->audio_on = 1;
    reset_engine(s);
    return s;
}

int scene_draw(Scene *s, SDL_Surface *dst, Uint32 elapsed_ms)
{
    if (!s) return 1;
    if (s->skipped) { if (dst) { SDL_FillRect(dst, NULL, 0xFF000000u); } return 1; }
    if (s->fs2end) return f2end_draw(s, dst, elapsed_ms);
    if (s->f2op) return f2o_draw(s, dst, elapsed_ms);
    if (s->f2g) return f2g_draw(s, dst, elapsed_ms);
    if (s->started && elapsed_ms < s->simt) {   /* rewind: replay from 0 (BGM not restarted) */
        reset_engine(s);
        s->started = 0;
    }
    sim_to(s, elapsed_ms);
    render(s, dst, s->simt);
    return s->done;
}

void scene_skip_to_end(Scene *s)
{
    if (!s) return;
    s->skipped = 1;
    s->done = 1;
    if (s->bgm_started && s->audio_on) audio_stop_bgm();
}

void scene_set_assumed_bgm_length(Scene *s, Uint32 ms) { if (s) s->bgm_assumed = ms; }

int scene_number(const Scene *s)
{
    return s ? s->n : -1;
}

void scene_free(Scene *s)
{
    int i;
    if (!s) return;
    if (s->cr) credits_free(s->cr);
    if (s->f2op) {
        f2o_flush(s);
        free(s);
        return;
    }
    if (s->fs2end) {
        for (i = 0; i < 12; i++) if (s->f2pic[i]) SDL_FreeSurface(s->f2pic[i]);
        free(s);
        return;
    }
    if (s->f2g) {
        for (i = 0; i < 48; i++) if (s->f2c[i].s) SDL_FreeSurface(s->f2c[i].s);
        for (i = 0; i < 4; i++) if (s->f2r[i].s) SDL_FreeSurface(s->f2r[i].s);
        if (s->f2star) SDL_FreeSurface(s->f2star);
        free(s);
        return;
    }
    pics_free(s);
    for (i = 0; i < NLAYER; i++) free(s->L[i].surf);
    free(s->recs);
    if (s->ovl) SDL_FreeSurface(s->ovl);
    if (s->fxs) SDL_FreeSurface(s->fxs);
    free(s);
}
