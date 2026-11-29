#include "apd.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "video.h"

int g_apd_ms_per_tick = 1;

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void apd_free(Apd *a)
{
    if (!a)
        return;
    for (int k = 0; k < 2; k++)
        SDL_FreeSurface(a->sheets[k]);
    free(a->frames);
    free(a->patterns);
    free(a->anims);
    free(a->pattern_pool);
    free(a->op_pool);
    free(a);
}

/* Parse one anim's script text into ops. Lines: Sn | Pa[-b][,c[-d]...] | Mx,y */
static int parse_script(const char *txt, int len, ApdOp *out, int cap)
{
    int n = 0;
    int i = 0;
    while (i < len) {
        int e = i;
        while (e < len && txt[e] != '\r' && txt[e] != '\n' && txt[e] != '\0')
            e++;
        char line[256];
        int L = e - i < 255 ? e - i : 255;
        memcpy(line, txt + i, (size_t)L);
        line[L] = '\0';
        i = e + 1;
        if (L == 0)
            continue;
        char c = (char)toupper((unsigned char)line[0]);
        if (c == 'S') {
            if (n < cap)
                out[n++] = (ApdOp){APD_OP_DELAY, (int16_t)atoi(line + 1), 0};
        } else if (c == 'M') {
            int dx = 0, dy = 0;
            sscanf(line + 1, "%d,%d", &dx, &dy);
            if (n < cap)
                out[n++] = (ApdOp){APD_OP_MOVE, (int16_t)dx, (int16_t)dy};
        } else if (c == 'P') {
            char *p = line + 1;
            while (*p) {
                char *end;
                long a0 = strtol(p, &end, 10);
                if (end == p)
                    break;
                long a1 = a0;
                p = end;
                if (*p == '-') {
                    a1 = strtol(p + 1, &end, 10);
                    p = end;
                }
                for (long k = a0; a0 <= a1 ? k <= a1 : k >= a1; k += (a0 <= a1 ? 1 : -1))
                    if (n < cap)
                        out[n++] = (ApdOp){APD_OP_PATTERN, (int16_t)k, 0};
                if (*p == ',')
                    p++;
                else
                    break;
            }
        }
    }
    return n;
}

static Apd *apd_load(const char *name)
{
    char path[96];
    snprintf(path, sizeof(path), "SPRITE/%s.APD", name);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    if (!buf)
        return NULL;
    Apd *a = calloc(1, sizeof(*a));
    if (!a || sz < 16 || memcmp(buf + 1, "DPA", 3) != 0 || buf[0] < '0' || buf[0] > '3')
        goto fail;
    snprintf(a->name, sizeof(a->name), "%s", name);
    int slots = buf[0] == '3' ? 256 : 32; /* 2DPA: 32; 0/1DPA unseen, assume 32 */
    int psize = 8 + 2 * slots;
    a->nsheets = rd16(buf + 8);
    a->nframes = rd16(buf + 0xA);
    a->npatterns = rd16(buf + 0xC);
    a->nanims = rd16(buf + 0xE);
    if (a->nsheets < 0 || a->nsheets > 2)
        goto fail;
    size_t off = 0x10;
    char sheet_names[2][257];
    for (int k = 0; k < a->nsheets; k++) {
        if (off + 256 > sz)
            goto fail;
        memcpy(sheet_names[k], buf + off, 256);
        sheet_names[k][256] = '\0';
        off += 256;
    }
    size_t need = off + 20u * a->nframes + (size_t)psize * a->npatterns + 36u * a->nanims;
    if (need > sz)
        goto fail;
    a->frames = calloc((size_t)a->nframes + 1, sizeof(ApdFrame));
    a->patterns = calloc((size_t)a->npatterns + 1, sizeof(ApdPattern));
    a->anims = calloc((size_t)a->nanims + 1, sizeof(ApdAnim));
    a->pattern_pool = calloc((size_t)a->npatterns * slots + 1, sizeof(uint16_t));
    if (!a->frames || !a->patterns || !a->anims || !a->pattern_pool)
        goto fail;
    for (int f = 0; f < a->nframes; f++, off += 20) {
        const uint8_t *q = buf + off;
        ApdFrame *fr = &a->frames[f];
        fr->sheet = q[0];
        fr->key = q[1];
        fr->x = rd16(q + 2);
        fr->y = rd16(q + 4);
        fr->w = rd16(q + 6);
        fr->h = rd16(q + 8);
        fr->ox = (int16_t)rd16(q + 10);
        fr->oy = (int16_t)rd16(q + 12);
    }
    for (int p = 0; p < a->npatterns; p++, off += (size_t)psize) {
        const uint8_t *q = buf + off;
        ApdPattern *pt = &a->patterns[p];
        pt->h1 = (int16_t)rd16(q + 2);
        pt->h2 = rd16(q + 4);
        pt->count = rd16(q + 6);
        if (pt->count > slots)
            pt->count = (uint16_t)slots;
        pt->frames = a->pattern_pool + (size_t)p * slots;
        for (int k = 0; k < pt->count; k++)
            pt->frames[k] = rd16(q + 8 + 2 * k);
    }
    size_t anim_off = off;
    size_t text_off = anim_off + 36u * a->nanims;
    int total_ops_cap = 0;
    for (int k = 0; k < a->nanims; k++)
        total_ops_cap += rd16(buf + anim_off + 36 * k + 34) + 1; /* ops <= bytes */
    a->op_pool = calloc((size_t)total_ops_cap * 4 + 1, sizeof(ApdOp));
    if (!a->op_pool)
        goto fail;
    ApdOp *op = a->op_pool;
    int op_left = total_ops_cap * 4;
    for (int k = 0; k < a->nanims; k++) {
        const uint8_t *q = buf + anim_off + 36 * k;
        ApdAnim *an = &a->anims[k];
        memcpy(an->name, q, 32);
        an->name[32] = '\0';
        an->name[strnlen(an->name, 32)] = '\0';
        int start = rd16(q + 32), len = rd16(q + 34);
        if (text_off + (size_t)start + (size_t)len > sz)
            len = 0;
        an->ops = op;
        an->nops = parse_script((const char *)buf + text_off + start, len, op, op_left);
        op += an->nops;
        op_left -= an->nops;
    }
    for (int k = 0; k < a->nsheets; k++) {
        char *nm = sheet_names[k];
        size_t n = strlen(nm);
        while (n > 0 && nm[n - 1] == '.')
            nm[--n] = '\0';
        char bp[300];
        snprintf(bp, sizeof(bp), "SPRITE/%s", nm);
        a->sheets[k] = video_load_bmp(bp);
        if (!a->sheets[k])
            fprintf(stderr, "apd %s: missing sheet %s\n", name, bp);
    }
    free(buf);
    return a;
fail:
    fprintf(stderr, "apd: bad or missing %s\n", path);
    free(buf);
    apd_free(a);
    return NULL;
}

/* --- tiny name cache --------------------------------------------------- */
#define APD_CACHE_MAX 256
static Apd *g_cache[APD_CACHE_MAX];
static int g_ncache;

Apd *apd_get(const char *name)
{
    for (int k = 0; k < g_ncache; k++)
        if (SDL_strcasecmp(g_cache[k]->name, name) == 0)
            return g_cache[k];
    Apd *a = apd_load(name);
    if (a && g_ncache < APD_CACHE_MAX)
        g_cache[g_ncache++] = a;
    return a;
}

void apd_cache_clear(void)
{
    for (int k = 0; k < g_ncache; k++)
        apd_free(g_cache[k]);
    g_ncache = 0;
}

int apd_find_anim(const Apd *a, const char *anim_name)
{
    for (int k = 0; k < a->nanims; k++)
        if (SDL_strcasecmp(a->anims[k].name, anim_name) == 0)
            return k;
    return -1;
}

void apd_draw_pattern(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip)
{
    if (!a || p < 0 || p >= a->npatterns)
        return;
    const ApdPattern *pt = &a->patterns[p];
    for (int k = 0; k < pt->count; k++) {
        int fi = pt->frames[k];
        if (fi < 0 || fi >= a->nframes)
            continue;
        const ApdFrame *fr = &a->frames[fi];
        if (fr->sheet >= a->nsheets || !a->sheets[fr->sheet])
            continue;
        SDL_Surface *s = a->sheets[fr->sheet];
        SDL_SetColorKey(s, SDL_TRUE, fr->key);
        SDL_Rect src = {fr->x, fr->y, fr->w, fr->h};
        if (!flip) {
            SDL_Rect d = {x + fr->ox, y + fr->oy, 0, 0};
            SDL_BlitSurface(s, &src, dst, &d);
        } else {
            /* mirror: blit column by column (sprites are small) */
            int left = x - fr->ox - fr->w;
            for (int c = 0; c < fr->w; c++) {
                SDL_Rect sc = {fr->x + c, fr->y, 1, fr->h};
                SDL_Rect d = {left + (fr->w - 1 - c), y + fr->oy, 0, 0};
                SDL_BlitSurface(s, &sc, dst, &d);
            }
        }
    }
}

/* --- playback ---------------------------------------------------------- */

static void step(ApdPlayer *pl, Uint32 now, int loop)
{
    const ApdAnim *an = &pl->apd->anims[pl->anim];
    int guard = 0;
    while (guard++ < 1024) {
        if (pl->pc >= an->nops) {
            if (!loop || an->nops == 0) {
                pl->finished = 1;
                pl->next_tick = 0xFFFFFFFFu;
                return;
            }
            pl->pc = 0;
            pl->dx = pl->dy = 0;
        }
        const ApdOp *o = &an->ops[pl->pc++];
        if (o->op == APD_OP_DELAY) {
            pl->delay = o->a;
        } else if (o->op == APD_OP_MOVE) {
            pl->dx += o->a;
            pl->dy += o->b;
        } else {
            pl->pattern = o->a;
            int d = pl->delay > 0 ? pl->delay : 100;
            pl->next_tick = now + (Uint32)(d * g_apd_ms_per_tick);
            return;
        }
    }
}

void apd_play(ApdPlayer *pl, const Apd *a, int anim, Uint32 now)
{
    memset(pl, 0, sizeof(*pl));
    pl->apd = a;
    pl->pattern = -1;
    pl->delay = 100;
    if (!a || anim < 0 || anim >= a->nanims) {
        pl->finished = 1;
        return;
    }
    pl->anim = anim;
    step(pl, now, 1);
}

void apd_update(ApdPlayer *pl, Uint32 now, int loop)
{
    if (!pl->apd || pl->finished)
        return;
    int guard = 0;
    while (!pl->finished && (Sint32)(now - pl->next_tick) >= 0 && guard++ < 64)
        step(pl, pl->next_tick, loop);
}

void apd_player_draw(const ApdPlayer *pl, SDL_Surface *dst, int x, int y, int flip)
{
    if (pl->apd && pl->pattern >= 0)
        apd_draw_pattern(pl->apd, pl->pattern, dst, x + (flip ? -pl->dx : pl->dx), y + pl->dy, flip);
}
