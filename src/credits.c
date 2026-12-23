/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Scrolling markup text (opening crawl, staff rolls). See credits.h and docs/engine/system-ui.md section 6. */
#include "credits.h"
#include "res.h"
#include "text.h"
#include "video.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

enum { FMT_CLASSIC = 0, FMT_RICH = 1 };

typedef struct {
    uint8_t *text;  /* visible bytes (own copy, NUL-terminated) */
    int len;
    int y;          /* top of the line in scroll space (px from the start of the text) */
    int size;       /* px */
    int x;          /* left edge (px) */
    uint32_t color; /* 0xRRGGBB */
    int mark;       /* "/M" line */
    int italic;     /* informational (the TTF has no italic) */
    int gothic;     /* informational: MS Gothic (/G) instead of MS Mincho */
} CLine;

struct Credits {
    int fmt;
    CLine *lines;
    int n, cap;
    int total_h;    /* height of all lines */
    int dist;       /* total scroll distance in px */
    Uint32 dur;     /* ms */
};

/* FS1 profiles (FS.EXE: 0x4408e6 size/maxbytes/spacing/style, 0x44089c x0, 0x441ba1 duration) */
typedef struct {
    const char *name;
    int size, spacing, maxbytes, x0, style;
    Uint32 dur;
} Profile;

static const Profile profiles[] = {
    {"opening.txt", 24, 8, 44, 64, 3, 120000},  /* style 3 = MS Mincho italic */
    {"ending.txt", 24, 4, 50, 24, 4, 67000},    /* style 4 = MS Mincho upright */
    {"stafflst.txt", 24, 4, 50, 128, 3, 120000},
};

static void add_line(Credits *c, const uint8_t *t, int len, int y, int size, int x, uint32_t color,
                     int mark, int italic, int gothic)
{
    CLine *l;
    if (c->n == c->cap) {
        int nc = c->cap ? c->cap * 2 : 128;
        CLine *nl = (CLine *)realloc(c->lines, (size_t)nc * sizeof *nl);
        if (!nl) return;
        c->lines = nl; c->cap = nc;
    }
    l = &c->lines[c->n++];
    l->text = (uint8_t *)malloc((size_t)len + 1);
    if (l->text) { memcpy(l->text, t, (size_t)len); l->text[len] = 0; }
    l->len = l->text ? len : 0;
    l->y = y; l->size = size; l->x = x; l->color = color;
    l->mark = mark; l->italic = italic; l->gothic = gothic;
}

static int is_lead(const uint8_t *b, int i, int n)
{
    return b[i] >= 0x81 && b[i] <= 0xFE && i + 1 < n;
}

/* ---- classic format (OPENING.TXT / ENDING.TXT / STAFFLST.TXT), FS.EXE 0x44173e ---- */
static void layout_classic(Credits *c, const uint8_t *b, int n, const Profile *p)
{
    int pitch = p->size + p->spacing;
    int pos = 0, lineno = 0;
    int italic_default = (p->style == 3);
    while (pos < n) {
        uint8_t buf[256];
        int vis = 0;
        int mark = 0, f_g = 0, f_i = 0;
        int done_line = 0;
        /* markup is only recognised before the first visible byte of a line */
        while (pos < n && !done_line) {
            if (vis == 0 && b[pos] == '/' && pos + 1 < n) {
                uint8_t k = b[pos + 1];
                if (k == 'M' || k == 'm') { mark = 1; pos += 2; continue; }
                if (k == 'G' || k == 'g') { f_g = 1; pos += 2; continue; }
                if (k == 'I' || k == 'i') { f_i = 1; pos += 2; continue; }
                if (k == 'L' || k == 'l' || k == 'S' || k == 's') { /* size prefix stays in the text */
                    buf[vis++] = b[pos]; buf[vis++] = b[pos + 1]; pos += 2; continue;
                }
            }
            if (vis >= p->maxbytes) break; /* flush a full line */
            if (b[pos] == '\r') { pos += (pos + 1 < n && b[pos + 1] == '\n') ? 2 : 1; done_line = 1; break; }
            if (b[pos] == '\n') { pos++; done_line = 1; break; }
            if (vis + 4 >= (int)sizeof buf) break;
            if (b[pos] == '\t') { buf[vis++] = ' '; buf[vis++] = ' '; pos++; continue; }
            if (is_lead(b, pos, n) && vis + 2 <= p->maxbytes) {
                buf[vis++] = b[pos]; buf[vis++] = b[pos + 1]; pos += 2;
            } else {
                buf[vis++] = b[pos++];
            }
        }
        {
            int size = p->size, off = 0;
            if (vis >= 2 && buf[0] == '/') {
                if (buf[1] == 'L' || buf[1] == 'l') { size = (int)(p->size * 1.2); off = 2; }
                else if (buf[1] == 'S' || buf[1] == 's') { size = (int)(p->size * 0.8); off = 2; }
            }
            add_line(c, buf + off, vis - off, lineno * pitch, size, p->x0, 0xFDFDFD,
                     mark, f_i ? !italic_default : italic_default, f_g);
            lineno++;
        }
    }
    {
        int lpp = (SCREEN_H + pitch - 1) / pitch - 1;     /* lines per page (0x44145a) */
        int ph = (c->n < lpp ? c->n : lpp) * pitch;       /* height of page 0 */
        c->total_h = c->n * pitch;
        c->dist = c->total_h + ph;
    }
    c->dur = p->dur;
}

/* ---- rich format (FS2 STAFF.LST) ---- */
static uint32_t rich_color(int idx)
{
    if (idx == 244) return 0x000000;
    return 0xFFFFFF; /* 243 = (255,255,255) per FS2.EXE 0x455435 */
}

static void layout_rich(Credits *c, const uint8_t *b, int n)
{
    int size = 24, linespace = 6, posx = 50, posy = 0, spacesize = 12, fontcol = 243;
    int gothic = 0, y = 0;
    int pos = 0;
    y = posy;
    while (pos < n) {
        int e = pos, len, only_dir = 1, i;
        const uint8_t *s;
        while (e < n && b[e] != '\n' && b[e] != '\r') e++;
        s = b + pos; len = e - pos;
        pos = e;
        while (pos < n && (b[pos] == '\r' || b[pos] == '\n')) { if (b[pos] == '\n') { pos++; break; } pos++; }
        if (len >= 2 && s[0] == '/' && s[1] == '/') continue; /* comment */
        /* directives: /NAME/ or /NAME:n/ ; a line made only of them changes state */
        i = 0;
        while (i < len && s[i] == '/') {
            int j = i + 1, k;
            char name[24]; int nl = 0, val = 0, has = 0;
            while (j < len && s[j] != '/' && s[j] != ':' && nl < 23) name[nl++] = (char)s[j++];
            name[nl] = 0;
            if (j < len && s[j] == ':') { j++; has = 1; val = atoi((const char *)s + j); while (j < len && s[j] != '/') j++; }
            if (j >= len || s[j] != '/') { only_dir = 0; break; }
            k = j + 1;
            if (!strcmp(name, "SIZE") && has) size = val;
            else if (!strcmp(name, "LINESPACE") && has) linespace = val;
            else if (!strcmp(name, "FONTCOL") && has) fontcol = val;
            else if (!strcmp(name, "POSX") && has) posx = val;
            else if (!strcmp(name, "POSY") && has) { posy = val; y += val; }
            else if (!strcmp(name, "SPACESIZE") && has) spacesize = val;
            else if (!strcmp(name, "MINCHO")) gothic = 0;
            else if (!strcmp(name, "GOTIC") || !strcmp(name, "GOTHIC")) gothic = 1;
            else if (!strcmp(name, "SPACE")) y += spacesize + linespace; /* measured: 18 px with SPACESIZE 12, LINESPACE 6 */
            /* BOLD, DECOCOL: no visible change here (always bold, shadow colour fixed) */
            i = k;
        }
        if (len == 0) continue;           /* blank lines in the file are ignored */
        if (only_dir && i >= len) continue;
        {
            /* Shift-JIS pairs inside the Big5 text (0x8160 after the title, 0x9861 0x8e7d / 0x91d7 0x96ab as the indent of two
             * names, 0x8140 ...) have no Big5 glyph: the original (CP950 + MingLiU) draws them as a blank full-width cell (captured:
             * `神奇傳說～時光道標～  工作人員` has a gap, the indented names align with their neighbours).  Draw them as the Big5
             * ideographic space 0xa140. */
            uint8_t lb[512];
            int n = len - i, k;
            if (n > (int)sizeof lb) n = (int)sizeof lb;
            memcpy(lb, s + i, (size_t)n);
            for (k = 0; k + 1 < n; k++) {
                if (lb[k] >= 0x81 && lb[k] <= 0xA0) {
                    lb[k] = 0xA1;
                    lb[k + 1] = 0x40;
                    k++;
                } else if (lb[k] >= 0x80) {
                    k++;
                }
            }
            /* the port's font puts the ink size * 3 / 16 px lower than MingLiU (as in the dialogue, game.c say_draw) */
            add_line(c, lb, n, y - (size * 3 + 8) / 16, size, posx, rich_color(fontcol), 0, 0, gothic);
        }
        y += size + linespace + 3; /* measured on the original n32 crawl: 33 px per 24 px line, 25 per 16 px line */
    }
    c->total_h = y;
    c->dist = y + SCREEN_H;
    c->dur = 145000; /* FS2.EXE 0x4553a5 pushes 0x23668 */
}

Credits *credits_load(const char *relpath)
{
    size_t sz = 0;
    uint8_t *raw;
    Credits *c;
    const char *base;
    char lower[64];
    size_t i, bl;
    raw = res_load(relpath, &sz);
    if (!raw) return NULL;
    c = (Credits *)calloc(1, sizeof *c);
    if (!c) { free(raw); return NULL; }
    base = strrchr(relpath, '/');
    if (!base) base = strrchr(relpath, '\\');
    base = base ? base + 1 : relpath;
    bl = strlen(base);
    if (bl >= sizeof lower) bl = sizeof lower - 1;
    for (i = 0; i < bl; i++) lower[i] = (char)tolower((unsigned char)base[i]);
    lower[bl] = 0;
    {
        const Profile *p = NULL;
        size_t k;
        int rich = 0;
        for (k = 0; k < sizeof profiles / sizeof *profiles; k++)
            if (!strcmp(lower, profiles[k].name)) p = &profiles[k];
        for (k = 0; k + 6 < sz; k++)
            if (!memcmp(raw + k, "/SIZE:", 6) || !memcmp(raw + k, "/SPACE/", 7)) { rich = 1; break; }
        if (rich || !p) c->fmt = FMT_RICH;
        if (c->fmt == FMT_RICH) layout_rich(c, raw, (int)sz);
        else layout_classic(c, raw, (int)sz, p);
    }
    free(raw);
    return c;
}

void credits_free(Credits *c)
{
    int i;
    if (!c) return;
    for (i = 0; i < c->n; i++) free(c->lines[i].text);
    free(c->lines);
    free(c);
}

Uint32 credits_duration(const Credits *c) { return c ? c->dur : 0; }
void credits_set_duration(Credits *c, Uint32 ms) { if (c) c->dur = ms; }
void credits_set_distance(Credits *c, int px) { if (c && px > 0) c->dist = px; }
int credits_scroll_distance(const Credits *c) { return c ? c->dist : 0; }

int credits_marks(const Credits *c, Uint32 *out_ms, int cap)
{
    int i, k = 0;
    if (!c) return 0;
    for (i = 0; i < c->n; i++) {
        if (!c->lines[i].mark) continue;
        if (k < cap && out_ms)
            out_ms[k] = c->dist > 0 ? (Uint32)((double)c->dur * c->lines[i].y / c->dist) : 0;
        k++;
    }
    return k;
}

int credits_draw(Credits *c, SDL_Surface *dst, Uint32 elapsed_ms)
{
    int i, pos, h = dst ? dst->h : SCREEN_H;
    if (!c || !dst) return 1;
    if (elapsed_ms >= c->dur) return 1;
    /* linear: pos = dist * elapsed / duration; text starts just below the bottom edge */
    pos = (int)((double)c->dist * (double)elapsed_ms / (double)c->dur);
    for (i = 0; i < c->n; i++) {
        const CLine *l = &c->lines[i];
        int y = h - pos + l->y;
        TextStyle st = text_style_default();
        if (y >= h) break;                 /* lines are in increasing y */
        if (y + l->size + 4 < 0 || !l->len) continue;
        st.size = l->size;
        st.color = l->color;
        st.effect = TEXT_SHADOW;
        st.effect_color = l->color == 0x000000 ? 0xFFFFFF : 0x050606; /* palette 245 = (5,6,6) */
        text_draw(dst, l->x, y, l->text, l->len, &st);
    }
    return 0;
}

int credits_line_info(const Credits *c, int i, const uint8_t **text, int *len, int *size)
{
    if (!c || i < 0 || i >= c->n) return 0;
    *text = c->lines[i].text; *len = c->lines[i].len; *size = c->lines[i].size;
    return 1;
}
