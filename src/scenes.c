/* Story picture sequences of FS.EXE (script op 0x34 STAFF_ROLL n). See docs/scenes.md.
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
    Frame f[MAXFRAMES];
} Spr;

typedef struct {
    int x, y, type, delay, active;
    ApdPlayer pl;
} Part;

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
    if (el >= 33000u && el < 180000u) {
        int ce = (int)el - 33000;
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

Scene *scene_open(int n)
{
    Scene *s;
    uint8_t *raw;
    size_t sz = 0;
    int i;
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
    if (s->fs2end) {
        for (i = 0; i < 12; i++) if (s->f2pic[i]) SDL_FreeSurface(s->f2pic[i]);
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
