/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "apd.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dlog.h"
#include "map.h"
#include "res.h"
#include "video.h"

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static void apd_free(Apd *a)
{
    if (!a)
        return;
    for (int k = 0; k < APD_MAX_SHEETS; k++)
        SDL_FreeSurface(a->sheets[k]);
    for (int k = 0; k < APD_MAX_SHEETS; k++)
        free(a->own[k]);
    free(a->frames);
    free(a->patterns);
    free(a->pattern_pool);
    if (a->anims)
        for (int k = 0; k < a->nanims; k++) {
            free(a->anims[k].entries);
            free(a->anims[k].steps);
        }
    free(a->anims);
    free(a);
}

/* Anim directory of the file being loaded (for '@name' includes, FS.EXE 0x42eb58: the included anim's script is
 * compiled in place; the lookup only finds anims that come later in the file). */
typedef struct {
    const uint8_t *buf;
    size_t text_off, anim_off;
    int nanims;
} ApdSrc;

static int src_find(const ApdSrc *sc, const char *nm, int nlen, const char **txt, int *len)
{
    for (int k = 0; k < sc->nanims; k++) {
        const uint8_t *q = sc->buf + sc->anim_off + 36 * (size_t)k;
        if (strncmp((const char *)q, nm, 32) == 0 && strlen(nm) == (size_t)nlen && q[nlen] == 0) {
            *txt = (const char *)sc->buf + sc->text_off + rd16(q + 32);
            *len = (int)rd16(q + 34);
            return k;
        }
    }
    return -1;
}

/* Mirror letters (FS2 0x435c28 / FS1 0x42e28a): the compiler looks at the two characters in front of a P, M or @ command and in
 * front of every number. 'H' sets bit 0 (mirror left-right), 'V' bit 1 (mirror up-down); a first character that is neither
 * clears the slot, otherwise the bits are or-ed into it. Three slots: 0 = in front of the number (cleared by ' ' and ','),
 * 1 = in front of the last P / M (kept across lines until the next P / M), 2 = in front of '@'. An entry / move number uses
 * slot0 ^ slot1 ^ slot2. FS1's scripts never use the letters (FS2: the opening's VOP*.APD and CHAR_00V B.PAUSE). */
static int apd_hv(const char *q, const char *lo, int old)
{
    int b1 = q - 1 >= lo ? q[-1] : 0, b2 = q - 2 >= lo ? q[-2] : 0;
    if (b1 != 'H' && b1 != 'V')
        return 0;
    old |= b1 == 'H' ? 1 : 2;
    if (b2 == 'H' || b2 == 'V')
        old |= b2 == 'H' ? 1 : 2;
    return old;
}

/* A pattern list (the text after "P", or a continuation line): numbers, ranges "a-b", commas, modifiers in front of a number
 * (A(n) B(n) C D H V, "(n)": tags and second parameters, 0x42dd21) which do not change the pattern list.
 * raw: where p starts in the script text lo (for the H / V look-back), s1: the mirror slot of the P command. */
static int parse_plist(const char *p, const char *raw, const char *lo, int s1, ApdOp *out, int cap, int n, int *pending)
{
    const char *p0 = p;
    long prev = -1;
    int range = 0, snd = 0; /* snd: the "(n)" sound that goes with the next number (0x42f453 / 0x42e854) */
    int s0 = 0;
    while (*p) {
        if (*p == ',') {
            range = 0;
            s0 = 0;
            p++;
        } else if (*p == '-') {
            range = 1;
            p++;
        } else if ((*p >= '0' && *p <= '9')) {
            char *end;
            s0 = apd_hv(raw + (p - p0), lo, s0);
            long v = strtol(p, &end, 10);
            p = end;
            long from = range && prev >= 0 ? (v >= prev ? prev + 1 : prev - 1) : v;
            int stp = from <= v ? 1 : -1;
            for (long k = from;; k += stp) {
                if (n < cap) {
                    /* the sound belongs to the last entry of the token: in "a-b" only b has it (0x42ea36) */
                    out[n++] = (ApdOp){APD_OP_PATTERN, (int16_t)k, (int16_t)(k == v ? snd : 0), (uint8_t)(s0 ^ s1)};
                    (*pending)++;
                }
                if (k == v)
                    break;
            }
            prev = v;
            range = 0;
            snd = 0;
        } else if (*p == '(') { /* "(n)" = WAVE\BATTLEnn.WAV for the entry the next number makes; "(#n)" goes through a table the data never uses */
            p++;
            int ind = 0;
            if (*p == '#')
                ind = 1, p++;
            int v = atoi(p);
            snd = ind || v < 1 || v > 255 ? 0 : v;
            while (*p && *p != ')')
                p++;
            if (*p)
                p++;
        } else {
            if (*p == ' ')
                s0 = 0;
            p++; /* modifier letters A B C D H V */
        }
    }
    return n;
}

/* Parse one anim's script text into ops. The exe's compiler (0x42dd21) is a character machine: a command letter (S P M N @) selects
 * what the following numbers mean and the mode lasts until the next letter, across spaces and line breaks. FS2 scripts glue commands
 * ("P1-6M0,0", "S50P48,48", "P11-13,12,N8") and wrap long pattern lists onto lines without a P (V19), so a token is cut at the next
 * command letter and a token that starts with a digit / comma / modifier continues the pattern list.
 * Commands: Sn | Pa[-b][,c[-d]...] | Mx,y | Nn | @name. */
static int parse_script(const ApdSrc *sc, const char *txt, int len, ApdOp *out, int cap, int n, int depth, int *delay,
                        int *pending)
{
    int i = 0, s1 = 0; /* s1: mirror slot 1, set by the letters in front of each P / M */
    char mode = 0;
    while (i < len) {
        if (txt[i] == '\0')
            break;
        int e = i, t0 = i; /* t0: where the token starts in txt (H / V look-back) */
        while (e < len && txt[e] != '\r' && txt[e] != '\n' && txt[e] != '\0' && txt[e] != ' ' && txt[e] != '\t')
            e++;
        int cut = e;
        if (toupper((unsigned char)txt[i]) != '@')
            for (int q = i + 1; q < e; q++) {
                char ch = (char)toupper((unsigned char)txt[q]);
                if (ch == 'M' || ch == 'N' || ch == 'S' || ch == 'P' || ch == '@') {
                    cut = q;
                    break;
                }
            }
        e = cut;
        char line[256];
        int L = e - i < 255 ? e - i : 255;
        memcpy(line, txt + i, (size_t)L);
        line[L] = '\0';
        i = (cut < len && (txt[cut] == '\r' || txt[cut] == '\n' || txt[cut] == '\0' || txt[cut] == ' ' || txt[cut] == '\t')) ? cut + 1 : cut;
        if (L == 0)
            continue;
        char c = (char)toupper((unsigned char)line[0]);
        if (c == 'S') {
            mode = 'S';
            int d = atoi(line + 1);
            *delay = d > 0 ? d : 200;
            if (n < cap)
                out[n++] = (ApdOp){APD_OP_DELAY, (int16_t)atoi(line + 1), 0, 0};
        } else if (c == 'N') {
            mode = 'N';
            if (n < cap)
                out[n++] = (ApdOp){APD_OP_PAD, (int16_t)atoi(line + 1), 0, 0};
        } else if (c == '@') {
            mode = 0;
            if (depth < 4 && sc) {
                char nm[40];
                int k = 0;
                while (line[1 + k] && line[1 + k] != ',' && k < 39) {
                    nm[k] = line[1 + k];
                    k++;
                }
                nm[k] = 0;
                const char *t2;
                int l2;
                if (k > 0 && src_find(sc, nm, k, &t2, &l2) >= 0) {
                    int d2 = 200, p2 = 0, n0 = n;
                    int s2 = apd_hv(txt + t0, txt, 0); /* "H@NAME": the included entries are mirrored, its moves negated (0x4364f6) */
                    n = parse_script(sc, t2, l2, out, cap, n, depth + 1, &d2, &p2);
                    for (int q = n0; q < n; q++) {
                        if (out[q].op == APD_OP_PATTERN)
                            out[q].flip ^= (uint8_t)s2;
                        else if (out[q].op == APD_OP_MOVE) {
                            out[q].a = (int16_t)(s2 & 1 ? -out[q].a : out[q].a);
                            out[q].b = (int16_t)(s2 & 2 ? -out[q].b : out[q].b);
                        }
                    }
                    if (p2 > 0 && n < cap) /* an included script ends its last step */
                        out[n++] = (ApdOp){APD_OP_MOVE, 0, 0, 0};
                    if (n < cap)
                        out[n++] = (ApdOp){APD_OP_DELAY, (int16_t)*delay, 0, 0};
                }
            }
        } else if (c == 'M') {
            mode = 'M';
            int dx = 0, dy = 0;
            /* battle sprites (CHAR_xxB) write "M,-32,16" with a leading comma: the move was parsed as 0,0 and the walk
             * hopped from tile to tile instead of sliding (item 3) */
            sscanf(line[1] == ',' ? line + 2 : line + 1, "%d,%d", &dx, &dy);
            /* "HM-384,192": the letters in front of M (and of each number) negate dx (H) / dy (V) at compile time (0x43648c) */
            s1 = apd_hv(txt + t0, txt, s1);
            {
                const char *q = line + 1, *q2;
                while (*q && !(*q >= '0' && *q <= '9'))
                    q++;
                q2 = q;
                while (*q2 >= '0' && *q2 <= '9')
                    q2++;
                while (*q2 && !(*q2 >= '0' && *q2 <= '9'))
                    q2++;
                int fx = s1 ^ (*q ? apd_hv(txt + t0 + (q - line), txt, 0) : 0);
                int fy = s1 ^ (*q2 ? apd_hv(txt + t0 + (q2 - line), txt, 0) : 0);
                if (fx & 1)
                    dx = -dx;
                if (fy & 2)
                    dy = -dy;
            }
            if (n < cap)
                out[n++] = (ApdOp){APD_OP_MOVE, (int16_t)dx, (int16_t)dy, 0};
            *pending = 0;
        } else if (c == 'P') {
            mode = 'P';
            s1 = apd_hv(txt + t0, txt, s1);
            n = parse_plist(line + 1, txt + t0 + 1, txt, s1, out, cap, n, pending);
        } else if (mode == 'P') {
            n = parse_plist(line, txt + t0, txt, s1, out, cap, n, pending); /* a wrapped pattern list */
        }
    }
    return n;
}

/* Build entries/steps from ops (FS.EXE 0x42dd21 semantics). */
static int compile_anim(ApdAnim *an, const ApdOp *ops, int nops)
{
    int cap_e = 16, cap_s = 4;
    for (int k = 0; k < nops; k++)
        cap_e += ops[k].op == APD_OP_PATTERN ? 1 : 0, cap_s++;
    cap_e *= 2; /* M with no P repeats the previous step */
    cap_e += 64 * cap_s;
    an->entries = malloc(sizeof(ApdEntry) * (size_t)cap_e);
    an->steps = malloc(sizeof(ApdStep) * (size_t)cap_s);
    if (!an->entries || !an->steps)
        return -1;
    int delay = 200, ne = 0, ns = 0, step_first = 0, padn = 0;
    for (int k = 0; k < nops; k++) {
        const ApdOp *o = &ops[k];
        if (o->op == APD_OP_PAD) {
            padn = o->a;
        } else if (o->op == APD_OP_DELAY) {
            delay = o->a > 0 ? o->a : 200;
        } else if (o->op == APD_OP_PATTERN) {
            if (ne < cap_e)
                an->entries[ne++] = (ApdEntry){(uint16_t)o->a, (uint16_t)delay, (uint8_t)o->b, o->flip};
        } else { /* MOVE closes a step */
            if (ne == step_first && ns > 0) {
                const ApdStep *prev = &an->steps[ns - 1];
                for (int e = 0; e < prev->count && ne < cap_e; e++)
                    an->entries[ne++] = an->entries[prev->first + e];
            }
            /* Nn: pad the step to n entries by cycling its entries (0x42e350) */
            for (int c0 = ne - step_first, j = 0; c0 > 0 && ne - step_first < padn && ne < cap_e; j++)
                an->entries[ne++] = an->entries[step_first + j % c0];
            padn = 0;
            if (ns < cap_s) {
                ApdStep *st = &an->steps[ns++];
                st->first = step_first;
                st->count = ne - step_first;
                st->dx = o->a;
                st->dy = o->b;
                st->duration = 0;
                for (int e = 0; e < st->count; e++)
                    st->duration += an->entries[st->first + e].delay;
            }
            step_first = ne;
        }
    }
    for (int c0 = ne - step_first, j = 0; c0 > 0 && ne - step_first < padn && ne < cap_e; j++)
        an->entries[ne++] = an->entries[step_first + j % c0];
    if (ne > step_first && ns < cap_s) {
        ApdStep *st = &an->steps[ns++];
        st->first = step_first;
        st->count = ne - step_first;
        st->dx = st->dy = 0;
        st->duration = 0;
        for (int e = 0; e < st->count; e++)
            st->duration += an->entries[st->first + e].delay;
    }
    /* drop empty steps */
    int w = 0;
    for (int k = 0; k < ns; k++)
        if (an->steps[k].count > 0)
            an->steps[w++] = an->steps[k];
    an->nentries = ne;
    an->nsteps = w;
    return 0;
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
    if (a->nsheets < 0 || a->nsheets > APD_MAX_SHEETS)
        goto fail;
    size_t off = 0x10;
    char sheet_names[APD_MAX_SHEETS][257];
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
    ApdOp *ops = malloc(sizeof(ApdOp) * 4096);
    if (!ops)
        goto fail;
    for (int k = 0; k < a->nanims; k++) {
        const uint8_t *q = buf + anim_off + 36 * k;
        ApdAnim *an = &a->anims[k];
        memcpy(an->name, q, 32);
        an->name[32] = 0;
        int start = rd16(q + 32), len = rd16(q + 34);
        if (text_off + (size_t)start + (size_t)len > sz)
            len = 0;
        ApdSrc sc = {buf, text_off, anim_off, a->nanims};
        int dl = 200, pend = 0;
        int nops = parse_script(&sc, (const char *)buf + text_off + start, len, ops, 4096, 0, 0, &dl, &pend);
        if (compile_anim(an, ops, nops) != 0) {
            free(ops);
            goto fail;
        }
    }
    free(ops);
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
        else
            palsurf_init(&a->ps[k], a->sheets[k]);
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

int apd_find_anim(const Apd *a, const char *anim_name)
{
    for (int k = 0; k < a->nanims; k++)
        if (SDL_strcasecmp(a->anims[k].name, anim_name) == 0)
            return k;
    return -1;
}

/* master colours of the sheets: the map's shared palette of generation `gen`, 0 = the sheets' own */
static void apd_base_palette(Apd *a, unsigned gen)
{
    if (!a || a->map_gen == gen)
        return;
    a->map_gen = gen;
    for (int k = 0; k < a->nsheets; k++) {
        if (!a->sheets[k] || a->ps[k].n == 0)
            continue;
        PalSurf *ps = &a->ps[k];
        if (!a->own[k]) {
            a->own[k] = malloc(sizeof(SDL_Color) * 256);
            if (!a->own[k])
                continue;
            memcpy(a->own[k], ps->orig, sizeof(SDL_Color) * (size_t)ps->n);
        }
        memcpy(ps->orig, a->own[k], sizeof(SDL_Color) * (size_t)ps->n);
        if (gen)
            map_shared_palette_apply(ps->orig, ps->n);
        if (gen && SDL_getenv("FARLAND_OBJPAL_TRACE")) { /* how much the shared palette changes this object's sheet */
            int de = 0;
            long px = 0, tot = 0;
            unsigned char chg[256] = {0};
            for (int i = 0x0a; i < 0x90 && i < ps->n; i++)
                if (a->own[k][i].r != ps->orig[i].r || a->own[k][i].g != ps->orig[i].g || a->own[k][i].b != ps->orig[i].b)
                    chg[i] = 1, de++;
            const SDL_Surface *sf = a->sheets[k];
            for (int y = 0; y < sf->h; y++)
                for (int x = 0; x < sf->w; x++) {
                    unsigned char v = ((const unsigned char *)sf->pixels)[(size_t)y * sf->pitch + x];
                    tot++;
                    px += chg[v];
                }
            fprintf(stderr, "OBJPAL map %d %s sheet %d entries_changed=%d pixels_changed=%ld of %ld\n", map_shared_palette_mapno(), a->name, k, de, px, tot);
        }
        ps->hash ^= 0x9e3779b9u; /* force the next grade to store its palette */
        ps->serial = ~palfx_serial();
        if (!palfx_on)
            SDL_SetPaletteColors(a->sheets[k]->format->palette, ps->orig, 0, ps->n);
    }
}

void apd_use_map_palette(Apd *a)
{
    apd_base_palette(a, map_shared_palette_gen());
}

void apd_use_own_palette(Apd *a)
{
    apd_base_palette(a, 0);
}

void apd_regrade(Apd *a, const PalSpec *sp)
{
    if (!palfx_on || !a)
        return;
    for (int k = 0; k < a->nsheets; k++)
        if (a->sheets[k]) {
            int ch = palsurf_apply(&a->ps[k], a->sheets[k], sp);
            if (ch && SDL_getenv("FS2_TRACE_PAL"))
                fprintf(stderr, "APD %s sheet %d regraded n=%d c10=%d,%d,%d\n", a->name, k, a->ps[k].n,
                        a->sheets[k]->format->palette->colors[10].r, a->sheets[k]->format->palette->colors[10].g,
                        a->sheets[k]->format->palette->colors[10].b);
        }
}

void apd_ungrade(Apd *a)
{
    apd_use_own_palette(a);
    for (int k = 0; a && k < a->nsheets; k++)
        if (a->sheets[k])
            palsurf_ungrade(&a->ps[k], a->sheets[k]);
}

void apd_hl_cycle(Apd *a, int phase)
{
    enum { FIRST = 0x5a, N = 16 };
    if (!a || a->nsheets < 1 || !a->sheets[0] || a->ps[0].n < FIRST + N)
        return;
    PalSurf *ps = &a->ps[0];
    if (!a->cyc_init) {
        memcpy(a->cyc_base, ps->orig + FIRST, sizeof(a->cyc_base));
        a->cyc_init = 1;
        a->cyc_phase = 0;
    }
    phase &= 7;
    if (phase == a->cyc_phase)
        return;
    a->cyc_phase = phase;
    SDL_Color rot[N];
    for (int i = 0; i < N; i++)
        rot[i] = a->cyc_base[(i & 8) | ((i - phase) & 7)];
    memcpy(ps->orig + FIRST, rot, sizeof(rot));
    if (palfx_on)
        ps->serial = 0; /* the next apd_regrade grades the rotated master colours */
    else
        SDL_SetPaletteColors(a->sheets[0]->format->palette, rot, FIRST, N);
}

/* 0x45fac0: dissolve masks, one 4x4 bit word per level (level 8 draws nothing) */
static const uint16_t DITHER[9] = {0x0000, 0x8020, 0xa0a0, 0xa4a4, 0xa5a5, 0xadad, 0xafaf, 0xefbf, 0xffff};

static void blit_dither(SDL_Surface *s, int key, const SDL_Rect *src, SDL_Surface *dst, int dx, int dy, int flip,
                        int level)
{
    if (!s->format->palette || dst->format->BitsPerPixel != 32)
        return;
    unsigned word = DITHER[level];
    const SDL_Color *pal = s->format->palette->colors;
    if (SDL_MUSTLOCK(s))
        SDL_LockSurface(s);
    for (int r = 0; r < src->h; r++) {
        int y = dy + r;
        if (y < 0 || y >= dst->h)
            continue;
        const Uint8 *row = (const Uint8 *)s->pixels + (size_t)(src->y + (flip & 2 ? src->h - 1 - r : r)) * s->pitch + src->x;
        Uint32 *out = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
        int mrow = (r & 3) * 4;
        for (int c = 0; c < src->w; c++) {
            int x = dx + c;
            if (x < 0 || x >= dst->w)
                continue;
            if ((word >> (mrow + (c & 3))) & 1)
                continue; /* bit set: the pixel stays untouched */
            int v = row[flip & 1 ? src->w - 1 - c : c];
            if (v == key)
                continue;
            out[x] = 0xFF000000u | ((Uint32)pal[v].r << 16) | ((Uint32)pal[v].g << 8) | pal[v].b;
        }
    }
    if (SDL_MUSTLOCK(s))
        SDL_UnlockSurface(s);
}

void apd_draw_pattern(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip)
{
    apd_draw_pattern_lvl(a, p, dst, x, y, flip, 0);
}

void apd_draw_pattern_lvl(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip, int level)
{
    if (level >= 8)
        return;
    if (!a || p < 0 || p >= a->npatterns)
        return;
    if (g_dl_on && dst == video_screen())
        dl_sprite(a->name, a->nframes, a->npatterns, a->nanims, p, x, y, flip, level);
    const ApdPattern *pt = &a->patterns[p];
    y -= (int16_t)pt->h2;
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
        /* 0x43c70e: a mirrored frame sits at -(ox + w) / -(oy + h) from the origin (frame record +6 / +8, 0x439807) */
        int left = flip & 1 ? x - fr->ox - fr->w : x + fr->ox;
        int top = flip & 2 ? y - fr->oy - fr->h : y + fr->oy;
        if (level > 0 || (flip & 2)) {
            blit_dither(s, fr->key, &src, dst, left, top, flip, level);
            continue;
        }
        if (!flip) {
            SDL_Rect d = {x + fr->ox, y + fr->oy, 0, 0};
            SDL_BlitSurface(s, &src, dst, &d);
        } else {
            /* mirror: blit column by column (sprites are small) */
            for (int c = 0; c < fr->w; c++) {
                SDL_Rect sc = {fr->x + c, fr->y, 1, fr->h};
                SDL_Rect d = {left + (fr->w - 1 - c), y + fr->oy, 0, 0};
                SDL_BlitSurface(s, &sc, dst, &d);
            }
        }
    }
}

/* --- playback (FS.EXE 0x4346e0) ---------------------------------------- */

void (*apd_sound_cb)(int n);

static void apd_fire(const ApdPlayer *pl, const ApdEntry *e)
{
    if (e->snd && apd_sound_cb && !(pl->flags & APD_MUTE))
        apd_sound_cb(e->snd);
}

void apd_play(ApdPlayer *pl, const Apd *a, int anim, int flags, Uint32 now)
{
    memset(pl, 0, sizeof(*pl));
    pl->apd = a;
    pl->flags = flags;
    pl->step_start = pl->entry_start = now;
    if (!a || anim < 0 || anim >= a->nanims || a->anims[anim].nsteps == 0) {
        pl->finished = 1;
        pl->anim = -1;
        return;
    }
    pl->anim = anim;
    apd_fire(pl, &a->anims[anim].entries[a->anims[anim].steps[0].first]); /* the first tick of the sprite manager (0x423b2c) */
}

void apd_update(ApdPlayer *pl, Uint32 now)
{
    if (!pl->apd || pl->anim < 0 || pl->finished)
        return;
    const ApdAnim *an = &pl->apd->anims[pl->anim];
    for (int guard = 0; guard < 256; guard++) {
        const ApdStep *st = &an->steps[pl->step];
        const ApdEntry *en = &an->entries[st->first + pl->entry];
        Uint32 dl = pl->fixed_delay > 0 ? (Uint32)pl->fixed_delay : en->delay;
        if ((Sint32)(now - (pl->entry_start + dl)) < 0)
            return;
        Uint32 t = pl->entry_start + dl;
        if (pl->entry + 1 < st->count) {
            pl->entry++;
            pl->entry_start = t;
            apd_fire(pl, en + 1);
            continue;
        }
        /* step finished */
        int flip = (pl->flags & APD_HFLIP) != 0;
        pl->cdx += flip ? -st->dx : st->dx;
        pl->cdy += st->dy;
        if (pl->step + 1 < an->nsteps) {
            pl->step++;
            pl->entry = 0;
            pl->entry_start = pl->step_start = t;
            apd_fire(pl, &an->entries[an->steps[pl->step].first]);
            continue;
        }
        if (pl->flags & APD_LOOP) {
            pl->step = pl->entry = 0;
            pl->entry_start = pl->step_start = t;
            if (!(pl->flags & APD_KEEP_OFFSET))
                pl->cdx = pl->cdy = 0;
            apd_fire(pl, &an->entries[an->steps[0].first]);
            continue;
        }
        /* stop on the last pattern; undo the offset commit so it stays put */
        pl->cdx -= flip ? -st->dx : st->dx;
        pl->cdy -= st->dy;
        pl->finished = 1;
        return;
    }
}

int apd_player_flip(const ApdPlayer *pl)
{
    int f = (pl->flags & APD_HFLIP) ? 1 : 0;
    if (!pl->apd || pl->anim < 0)
        return f;
    const ApdAnim *an = &pl->apd->anims[pl->anim];
    const ApdStep *st = &an->steps[pl->step];
    return f ^ an->entries[st->first + pl->entry].flip;
}

int apd_player_pattern(const ApdPlayer *pl)
{
    if (pl->apd && pl->anim < 0 && pl->fix_pat > 0)
        return pl->fix_pat - 1 < pl->apd->npatterns ? pl->fix_pat - 1 : -1;
    if (!pl->apd || pl->anim < 0)
        return -1;
    const ApdAnim *an = &pl->apd->anims[pl->anim];
    const ApdStep *st = &an->steps[pl->step];
    return an->entries[st->first + pl->entry].pattern;
}

void apd_player_offset(const ApdPlayer *pl, Uint32 now, int *ox, int *oy)
{
    *ox = *oy = 0;
    if (!pl->apd || pl->anim < 0 || (pl->flags & APD_STILL))
        return;
    const ApdAnim *an = &pl->apd->anims[pl->anim];
    const ApdStep *st = &an->steps[pl->step];
    int flip = (pl->flags & APD_HFLIP) != 0;
    *ox = pl->cdx;
    *oy = pl->cdy;
    if ((pl->flags & APD_STEPMOVE) && st->count > 0 && (st->dx || st->dy)) {
        /* V37 display list (FS2 77 F.CRACK, S50 9 entries M-32,16): the original moves the egg 32 * k / 9 px after k entries (1344 1341 1337
         * 1334 1330 ..), one jump per 50 ms entry, truncated toward zero; a finished step holds the whole move */
        int k = pl->finished ? st->count : pl->entry;
        int dx = flip ? -st->dx : st->dx;
        *ox += dx * k / st->count;
        *oy += st->dy * k / st->count;
        return;
    }
    if (st->duration > 0) {
        Uint32 el = pl->finished ? (Uint32)st->duration : now - pl->step_start;
        if (el > (Uint32)st->duration)
            el = (Uint32)st->duration;
        int dx = flip ? -st->dx : st->dx;
        *ox += (int)((Sint64)dx * (Sint64)el / st->duration);
        *oy += (int)((Sint64)st->dy * (Sint64)el / st->duration);
    }
}

void apd_player_zero_offset(ApdPlayer *pl, Uint32 now)
{
    int ox, oy;
    apd_player_offset(pl, now, &ox, &oy);
    pl->cdx -= ox;
    pl->cdy -= oy;
}

void apd_player_draw(const ApdPlayer *pl, Uint32 now, SDL_Surface *dst, int x, int y)
{
    apd_player_draw_lvl(pl, now, dst, x, y, 0);
}

void apd_player_draw_lvl(const ApdPlayer *pl, Uint32 now, SDL_Surface *dst, int x, int y, int level)
{
    int p = apd_player_pattern(pl);
    if (p < 0)
        return;
    int ox, oy;
    apd_player_offset(pl, now, &ox, &oy);
    apd_draw_pattern_lvl(pl->apd, p, dst, x + ox, y + oy, apd_player_flip(pl), level);
}
