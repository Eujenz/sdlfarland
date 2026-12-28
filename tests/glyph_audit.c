/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Glyph audit (coverage audit G5).  Every code point of every displayed string is rendered with the real text module at the face and size
 * the screen that shows it uses, and checked:
 *   - decodes (no U+FFFD),
 *   - some face provides it and it leaves ink (no tofu / empty cell where ink is expected),
 *   - the advance the wrapper uses equals what text_measure, a one-char text_wrap line and the return value of text_draw say,
 *     and (full-width characters) is within the font's own cell, and the ink does not leave the advance by more than OVERHANG px.
 * String sources (contexts = face + size):
 *   event SAY / speaker / title / objective / SYS text of both games (game font, 16 px and every [Snn] size found)
 *   ITEMCOM / MAGICCOM descriptions (roster and shop boxes of desc_box.h), RACECOM, item / magic / race names,
 *   staff and story rolls (OPENING / ENDING / STAFFLST .TXT, FS2 STAFF.LST at the sizes credits.c lays them out),
 *   every Big5 string literal written with hex escapes in the C sources and headers of src (ui_strings.h and the inline labels).
 * Then the confusable-pairs table: which look-alike pairs (＋/十, 一/ー/－, 0/O/Ｏ, 口/ロ, 二/ニ, 卜/ト, full / half width digits, ...) render
 * as the same bitmap at which face and size.  That part is DATA (written to out/glyph_audit/confusables.txt and printed); only ＋ vs 十, whose
 * fix is intentional, is asserted.
 * Run (from the checkout root): build/glyph_audit.exe GAMEDATA_ROOT [SRC_DIR]   (skipped without the MingLiU face)
 * Build: ninja -C build glyph_audit (sources: CMakeLists.txt). */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "credits.h"
#include "res.h"
#include "rules.h"
#include "script.h"
#include "text.h"

#define OVERHANG 3 /* px the ink may extend past the advance (italic / bold bearings) */
#define MAXCTX 96
#define MAXENT 6000

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint32_t cp; uint8_t b[2]; int nb; char src[40]; } Ent;
typedef struct {
    char name[48];
    int ui, size;
    uint8_t *seen; /* 65536 */
    Ent *ent;
    int n;
} Ctx;
static Ctx ctx[MAXCTX];
static int nctx;
static int n_strings, n_lits, n_utf8_lits, n_binary_lits;

static Ctx *get_ctx(const char *name, int ui, int size)
{
    for (int i = 0; i < nctx; i++)
        if (ctx[i].ui == ui && ctx[i].size == size && !strcmp(ctx[i].name, name)) return &ctx[i];
    if (nctx >= MAXCTX) return NULL;
    Ctx *c = &ctx[nctx++];
    snprintf(c->name, sizeof c->name, "%s", name);
    c->ui = ui; c->size = size;
    c->seen = calloc(65536, 1);
    c->ent = calloc(MAXENT, sizeof(Ent));
    return c;
}

/* walk game bytes like text_draw does; each character goes to the context of its face and size ([Snn] codes switch size when `codes`) */
static void add_text(const char *cat, int codes, const int (*base)[2], int nbase, const uint8_t *s, int len, const char *src)
{
    for (int b = 0; b < nbase; b++) {
        int size = base[b][1];
        int i = 0;
        while (i < len) {
            if (s[i] == '[') {
                int j = i + 1, v = 0, digits = 0, letter = 0;
                if (j < len && ((s[j] >= 'A' && s[j] <= 'Z') || (s[j] >= 'a' && s[j] <= 'z'))) letter = s[j++];
                while (j < len && s[j] >= '0' && s[j] <= '9') { v = v * 10 + (s[j] - '0'); j++; digits++; }
                if (j < len && s[j] == ']' && (digits || letter)) {
                    if (codes && (letter == 'S' || letter == 's')) size = v ? v : base[b][1];
                    i = j + 1;
                    continue;
                }
            }
            if (s[i] == '\n' || s[i] == '\r') { i++; continue; }
            uint32_t cp;
            int nb = text_decode_char(s, i, len, &cp);
            if (size > 96) size = 96;
            Ctx *c = get_ctx(cat, base[b][0], size);
            if (c && !(cp < 65536 && c->seen[cp] && cp != 0xFFFD) && c->n < MAXENT) {
                Ent *e = &c->ent[c->n++];
                e->cp = cp; e->nb = nb; e->b[0] = s[i]; e->b[1] = nb > 1 ? s[i + 1] : 0;
                snprintf(e->src, sizeof e->src, "%s", src);
                if (cp < 65536) c->seen[cp] = 1;
            }
            i += nb;
        }
    }
    n_strings++;
}

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz + 1);
    if (!b || fread(b, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[sz] = 0;
    *n = (size_t)sz;
    return b;
}

/* ---------- sources ---------- */

static void do_events(int game)
{
    static const int say1[][2] = { { 0, 16 } };
    char cat[16], src[40];
    snprintf(cat, sizeof cat, "say-FS%d", game);
    for (int no = 0; no <= 99; no++) {
        Script *sc = script_load(no, game);
        if (!sc) continue;
        for (int k = 0; k < sc->ninsts; k++) {
            const Inst *in = &sc->insts[k];
            int text = in->op == OP_SAY || in->op == OP_FS2_SPEAKER || in->op == OP_FS2_TITLE || in->op == OP_FS2_OBJECTIVE ||
                       (in->op == OP_SYS && game == 2);
            if (!text) continue;
            for (int q = 0; q < in->nstrs; q++) {
                char buf[1024];
                snprintf(buf, sizeof buf, "%s", in->strs[q]);
                if (in->op == OP_SYS && !((uint8_t)buf[0] >= 0x80)) continue; /* SYS strings that are not Chinese text (names, labels) */
                text_cp950_blank(buf); /* as the dialogue draws it (game.c say_op) */
                snprintf(src, sizeof src, "FS%d EVENT%02d @%u", game, no, (unsigned)in->offset);
                add_text(cat, 1, say1, 1, (const uint8_t *)buf, (int)strlen(buf), src);
            }
        }
        script_free(sc);
    }
}

static void do_com(int game, const char *root)
{
    /* roster boxes: 12 px (FS1 PMingLiU = ui 1, FS2 MingLiU = ui 2); shop: FS1 16 px, FS2 13 px (ui 1) */
    const int ui_r = game == 1 ? 1 : 2;
    const int desc[2][2] = { { ui_r, 12 }, { 1, game == 1 ? 16 : 13 } };
    const int race[4][2] = { { ui_r, 12 }, { ui_r, game == 1 ? 15 : 16 }, { 1, 12 }, { 1, 15 } };
    static const char *files[3] = { "ITEMCOM.DAT", "MAGICCOM.DAT", "RACECOM.DAT" };
    for (int f = 0; f < 3; f++) {
        char path[1024], cat[32], src[40];
        size_t n = 0;
        snprintf(path, sizeof path, "%s/%s/DATA/%s", root, game == 2 ? "FS2" : "FS", files[f]);
        uint8_t *p = slurp(path, &n);
        if (!p || n < 0x400) { printf("  (%s of FS%d missing)\n", files[f], game); free(p); continue; }
        text_cp950_blank_com(p, n); /* as com_text (ui.c) */
        snprintf(cat, sizeof cat, "%s-FS%d", f == 2 ? "racecom" : "desc", game);
        for (int idx = 0; idx < 255; idx++) {
            uint32_t off = (uint32_t)(p[idx * 4] | (p[idx * 4 + 1] << 8) | (p[idx * 4 + 2] << 16) | ((uint32_t)p[idx * 4 + 3] << 24));
            if (off < 0x400 || off >= n || !memchr(p + off, 0, n - off)) continue;
            snprintf(src, sizeof src, "FS%d %s #%d", game, files[f], idx);
            if (f == 2) add_text(cat, 0, race, 4, p + off, (int)strlen((char *)p + off), src);
            else add_text(cat, 0, desc, 2, p + off, (int)strlen((char *)p + off), src);
        }
        free(p);
    }
}

static void do_names(int game)
{
    const int base[4][2] = { { game == 1 ? 1 : 2, 12 }, { game == 1 ? 1 : 2, game == 1 ? 15 : 16 }, { 0, 16 }, { 0, 13 } };
    char cat[24], src[40];
    snprintf(cat, sizeof cat, "names-FS%d", game);
    if (tables_load(game) != 0) { printf("  (tables of FS%d missing)\n", game); return; }
    for (int i = 0; i < race_count(); i++) {
        const char *s = race_name(i);
        snprintf(src, sizeof src, "FS%d race %d", game, i);
        if (s && *s) add_text(cat, 0, base, 4, (const uint8_t *)s, (int)strlen(s), src);
    }
    for (int i = 0; i < item_count(); i++) {
        const char *s = item_name(i);
        snprintf(src, sizeof src, "FS%d item %d", game, i);
        if (s && *s) add_text(cat, 0, base, 4, (const uint8_t *)s, (int)strlen(s), src);
    }
    for (int i = 0; i < magic_count(); i++) {
        const char *s = magic_name(i);
        snprintf(src, sizeof src, "FS%d magic %d", game, i);
        if (s && *s) add_text(cat, 0, base, 4, (const uint8_t *)s, (int)strlen(s), src);
    }
}

static void do_staff(int game)
{
    static const char *files[] = { "DATA/OPENING.TXT", "DATA/ENDING.TXT", "DATA/STAFFLST.TXT", "DATA/STAFF.LST" };
    char cat[24];
    snprintf(cat, sizeof cat, "staff-FS%d", game);
    for (int f = 0; f < 4; f++) {
        Credits *c = credits_load(files[f]);
        if (!c) continue;
        const uint8_t *t;
        int len, size, line = 0;
        while (credits_line_info(c, line, &t, &len, &size)) {
            char src[40];
            const int base[1][2] = { { 0, size } };
            snprintf(src, sizeof src, "FS%d %s line %d", game, files[f] + 5, line);
            add_text(cat, 0, base, 1, t, len, src);
            line++;
        }
        credits_free(c);
    }
}

/* a literal is text when every byte >= 0x80 is half of a pair the text module can decode (other literals hold binary data: key tables, escape bytes) */
static int text_like(const uint8_t *s, int len)
{
    for (int i = 0; i < len;) {
        uint32_t cp;
        if (s[i] < 0x80) { i++; continue; }
        int nb = text_decode_char(s, i, len, &cp);
        if (nb != 2 || cp == 0xFFFD) return 0;
        i += nb;
    }
    return 1;
}

/* Big5 string literals of the sources: every "..." (adjacent literals joined) whose bytes come from \x escapes and include one >= 0x80 */
static void scan_file(const char *path, const char *name)
{
    static const int ui[][2] = { { 0, 16 }, { 0, 13 }, { 0, 12 }, { 1, 12 }, { 1, 13 }, { 1, 15 }, { 1, 16 }, { 2, 12 }, { 2, 13 }, { 2, 15 }, { 2, 16 } };
    size_t n = 0;
    uint8_t *s = slurp(path, &n);
    if (!s) return;
    size_t i = 0;
    while (i < n) {
        if (s[i] == '/' && i + 1 < n && s[i + 1] == '/') { while (i < n && s[i] != '\n') i++; continue; }
        if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        if (s[i] == '\'') { /* char literal */
            i++;
            while (i < n && s[i] != '\'') { if (s[i] == '\\') i++; i++; }
            i++;
            continue;
        }
        if (s[i] == '"') {
            uint8_t lit[2048];
            size_t ln = 0;
            int hex_hi = 0, raw_hi = 0;
            for (;;) { /* one literal, then adjacent ones */
                i++;
                while (i < n && s[i] != '"' && s[i] != '\n') {
                    uint8_t c = s[i];
                    if (c == '\\' && i + 1 < n) {
                        i++;
                        c = s[i];
                        if (c == 'x') {
                            int v = 0, d = 0;
                            while (i + 1 < n && d < 2 && ((s[i + 1] >= '0' && s[i + 1] <= '9') || (s[i + 1] >= 'a' && s[i + 1] <= 'f') || (s[i + 1] >= 'A' && s[i + 1] <= 'F'))) {
                                i++;
                                v = v * 16 + (s[i] <= '9' ? s[i] - '0' : (s[i] | 32) - 'a' + 10);
                                d++;
                            }
                            c = (uint8_t)v;
                            if (c >= 0x80) hex_hi = 1;
                        } else if (c == 'n') c = '\n';
                        else if (c == 't') c = '\t';
                        else if (c == '0') c = 0;
                    } else if (c >= 0x80) raw_hi = 1;
                    if (ln < sizeof lit - 1) lit[ln++] = c;
                    i++;
                }
                i++; /* closing quote */
                size_t k = i;
                while (k < n && (s[k] == ' ' || s[k] == '\t' || s[k] == '\r' || s[k] == '\n')) k++;
                if (k < n && s[k] == '"') { i = k; continue; }
                break;
            }
            lit[ln] = 0;
            if (raw_hi) n_utf8_lits++;
            else if (hex_hi && !text_like(lit, (int)ln)) n_binary_lits++;
            else if (hex_hi) {
                char src[40];
                snprintf(src, sizeof src, "%s", name);
                add_text("ui-literal", 1, ui, (int)(sizeof ui / sizeof ui[0]), lit, (int)ln, src);
                n_lits++;
            }
            continue;
        }
        i++;
    }
    free(s);
}

static void scan_dir(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) { printf("  (no source dir %s)\n", dir); return; }
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 2 && (!strcmp(e->d_name + l - 2, ".c") || !strcmp(e->d_name + l - 2, ".h"))) {
            char p[1024];
            snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
            scan_file(p, e->d_name);
        }
    }
    closedir(d);
}

/* ---------- checks ---------- */

static int is_wide(uint32_t cp)
{
    return (cp >= 0x2E80 && cp <= 0xD7FF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF01 && cp <= 0xFF60) || (cp >= 0xFFE0 && cp <= 0xFFE6);
}

/* Named exceptions: findings that are data, not port bugs; each is reported, counted, and does not fail the audit (the owner decides on them). */
static const struct { uint32_t cp; const char *src; const char *note; } known[] = {
    { 0xFFFD, "FS1 EVENT06", "a stray 0xFF byte starts the SAY at 0x79b (script data defect); drawn as one blank cell" },
    { 0x001A, "ENDING.TXT", "DOS end-of-file marker 0x1A at the end of the text; a blank cell below the last line" },
    { 0x001A, "STAFFLST.TXT", "DOS end-of-file marker 0x1A at the end of the text; a blank cell below the last line" },
    { 0x0009, "STAFF.LST", "tab in the FS2 rich staff list (the loader keeps it); drawn as a blank cell of the line size, the original's width is unmeasured" },
};
static int n_known;
static int known_note(uint32_t cp, const char *src)
{
    for (size_t k = 0; k < sizeof known / sizeof known[0]; k++)
        if (cp == known[k].cp && strstr(src, known[k].src)) return (int)k + 1;
    return 0;
}
static int known_seen[8];

static void audit_ctx(Ctx *c, int *nmiss, int *nempty, int *nadv, int *nover, int *nundec)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 160, 128, 32, SDL_PIXELFORMAT_ARGB8888);
    int shown = 0;
    for (int k = 0; k < c->n; k++) {
        const Ent *e = &c->ent[k];
        GlyphProbe p;
        TextStyle st = text_style_default();
        st.size = c->size; st.ui = c->ui; st.effect = TEXT_PLAIN; st.color = 0xFFFFFF;
        if (e->cp == 0xFFFD && known_note(e->cp, e->src)) { known_seen[known_note(e->cp, e->src)]++; n_known++; continue; }
        if (e->cp < 0x20 && known_note(e->cp, e->src)) { known_seen[known_note(e->cp, e->src)]++; n_known++; continue; }
        if (e->cp == 0xFFFD) {
            (*nundec)++;
            CHECK(0, "[%s %s] undecodable bytes %02X %02X (%s)", c->name, c->ui ? (c->ui == 1 ? "ui1" : "ui2") : "game", e->b[0], e->nb > 1 ? e->b[1] : 0, e->src);
            continue;
        }
        text_glyph_probe(c->ui, c->size, e->cp, &p);
        int blank_ok = e->cp == ' ' || e->cp == 0x3000 || e->cp == 0x00A0;
        if (!p.provided || (!blank_ok && p.ink == 0)) {
            (*(p.provided ? nempty : nmiss))++;
            if (shown++ < 6)
                CHECK(0, "[%s ui%d/%dpx] U+%04X has no ink (%s): %s", c->name, c->ui, c->size, e->cp, e->src, p.provided ? "empty glyph" : "no face provides it");
            else { checks++; fails++; }
            continue;
        }
        /* the advance the wrapper uses against the other three views of the same character */
        TextLine ln[2];
        int m = text_measure(e->b, e->nb, &st, NULL);
        int nl = text_wrap(e->b, e->nb, 10000, &st, ln, 2);
        SDL_FillRect(s, NULL, 0);
        int d = text_draw(s, 8, 8, e->b, e->nb, &st);
        if (!(m == p.adv && nl == 1 && ln[0].width == p.adv && d == p.adv)) {
            (*nadv)++;
            if (shown++ < 6) CHECK(0, "[%s ui%d/%dpx] U+%04X advance: probe %d measure %d wrap %d draw %d", c->name, c->ui, c->size, e->cp, p.adv, m, nl ? ln[0].width : -1, d);
            else { checks++; fails++; }
            continue;
        }
        checks++;
        /* the ink stays inside the cell (+ OVERHANG) and a full-width character is one cell wide */
        int over = p.ox + p.w - p.adv, under = -p.ox;
        if (p.ink && (over > OVERHANG || under > OVERHANG)) {
            (*nover)++;
            if (shown++ < 6) CHECK(0, "[%s ui%d/%dpx] U+%04X ink outside the advance (adv %d, ink x %d..%d)", c->name, c->ui, c->size, e->cp, p.adv, p.ox, p.ox + p.w);
            else { checks++; fails++; }
        }
        checks++;
        if (is_wide(e->cp) && (p.adv < c->size - 1 || p.adv > c->size + 1)) {
            (*nadv)++;
            if (shown++ < 6) CHECK(0, "[%s ui%d/%dpx] full-width U+%04X advance %d not one cell", c->name, c->ui, c->size, e->cp, p.adv);
            else { checks++; fails++; }
        }
    }
    SDL_FreeSurface(s);
}

/* ---------- confusable pairs ---------- */

typedef struct { uint32_t a, b; const char *note; int extra; } Pair;
static const Pair pairs[] = {
    { 0xFF0B, 0x5341, "full-width plus / ten (the one already fixed)", 0 },
    { 0x4E00, 0x30FC, "one / katakana long mark", 0 },
    { 0x4E00, 0xFF0D, "one / full-width hyphen-minus", 0 },
    { 0x30FC, 0xFF0D, "katakana long mark / full-width hyphen-minus", 0 },
    { 0x4E00, 0x2500, "one / box-drawing light horizontal", 1 },
    { 0x4E00, 0x2014, "one / em dash", 1 },
    { 0x4E00, 0x2015, "one / horizontal bar", 1 },
    { '0', 'O', "digit zero / latin O", 0 },
    { '0', 0xFF2F, "digit zero / full-width O", 0 },
    { 'O', 0xFF2F, "latin O / full-width O", 0 },
    { '0', 0xFF10, "digit zero / full-width zero", 0 },
    { 'O', 0xFF10, "latin O / full-width zero", 0 },
    { 0xFF10, 0xFF2F, "full-width zero / full-width O", 0 },
    { '0', 0x25CB, "digit zero / white circle", 1 },
    { 0x53E3, 0x30ED, "kou (mouth) / katakana ro", 0 },
    { 0x4E8C, 0x30CB, "two / katakana ni", 0 },
    { 0x535C, 0x30C8, "bu (divination) / katakana to", 0 },
    { 0x529B, 0x30AB, "chikara (force) / katakana ka", 1 },
    { 0x5915, 0x30BF, "yuu (evening) / katakana ta", 1 },
    { 0x5DE5, 0x30A8, "kou (work) / katakana e", 1 },
    { 0x516B, 0x30CF, "hachi (eight) / katakana ha", 1 },
    { 0x4E09, 0x30DF, "three / katakana mi", 1 },
    { 'l', 'I', "latin l / latin I", 1 },
    { 'l', '1', "latin l / digit one", 1 },
    { 'I', '1', "latin I / digit one", 1 },
};
/* digits: each full-width digit against its half-width one (compared as a pair: they differ in advance, so also report "same ink shape") */

typedef struct { int ui, size; } Face;
static const Face faces[] = {
    { 0, 12 }, { 0, 13 }, { 0, 14 }, { 0, 15 }, { 0, 16 }, { 0, 18 }, { 0, 20 }, { 0, 24 }, { 0, 28 }, { 0, 32 }, { 0, 48 }, { 0, 60 },
    { 1, 12 }, { 1, 13 }, { 1, 15 }, { 1, 16 }, { 1, 20 }, { 1, 48 }, { 1, 60 },
    { 2, 12 }, { 2, 13 }, { 2, 15 }, { 2, 16 },
};

/* 0 = differ, 1 = identical mask and offsets, 2 = same ink shape (cropped bitmap) but another position / advance; -1 = a glyph is missing */
static int compare(const GlyphProbe *a, const GlyphProbe *b, int *diffpx)
{
    *diffpx = -1;
    if (!a->provided || !b->provided || !a->alpha || !b->alpha) return -1;
    /* crop both to the ink box */
    int ax0 = a->w, ay0 = a->h, ax1 = -1, ay1 = -1, bx0 = b->w, by0 = b->h, bx1 = -1, by1 = -1;
    for (int y = 0; y < a->h; y++) for (int x = 0; x < a->w; x++) if (a->alpha[y * a->w + x]) { if (x < ax0) ax0 = x; if (x > ax1) ax1 = x; if (y < ay0) ay0 = y; if (y > ay1) ay1 = y; }
    for (int y = 0; y < b->h; y++) for (int x = 0; x < b->w; x++) if (b->alpha[y * b->w + x]) { if (x < bx0) bx0 = x; if (x > bx1) bx1 = x; if (y < by0) by0 = y; if (y > by1) by1 = y; }
    if (ax1 < 0 || bx1 < 0) return -1;
    /* pixel difference in the shared page frame (position included) */
    {
        int x0 = a->ox + ax0 < b->ox + bx0 ? a->ox + ax0 : b->ox + bx0, y0 = a->oy + ay0 < b->oy + by0 ? a->oy + ay0 : b->oy + by0;
        int x1 = a->ox + ax1 > b->ox + bx1 ? a->ox + ax1 : b->ox + bx1, y1 = a->oy + ay1 > b->oy + by1 ? a->oy + ay1 : b->oy + by1;
        int dp = 0;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                int ia = x - a->ox, ja = y - a->oy, ib = x - b->ox, jb = y - b->oy;
                int va = ia >= 0 && ia < a->w && ja >= 0 && ja < a->h ? a->alpha[ja * a->w + ia] >= 128 : 0;
                int vb = ib >= 0 && ib < b->w && jb >= 0 && jb < b->h ? b->alpha[jb * b->w + ib] >= 128 : 0;
                dp += va != vb;
            }
        *diffpx = dp;
        if (dp == 0 && a->adv == b->adv) return 1;
    }
    if (ax1 - ax0 == bx1 - bx0 && ay1 - ay0 == by1 - by0) {
        for (int y = 0; y <= ay1 - ay0; y++)
            for (int x = 0; x <= ax1 - ax0; x++)
                if ((a->alpha[(ay0 + y) * a->w + ax0 + x] >= 128) != (b->alpha[(by0 + y) * b->w + bx0 + x] >= 128)) return 0;
        return 2;
    }
    return 0;
}

static void confusables(FILE *out)
{
    const int nf = (int)(sizeof faces / sizeof faces[0]);
    fprintf(out, "# pair | note | at each face/size: = identical bitmap, ~ same ink shape at another position/advance, N = pixels that differ (threshold 128)\n");
    fprintf(out, "# faces: g = game font (JhengHei), p = PMingLiU (ui 1), m = MingLiU fixed pitch (ui 2); the number is the pixel size\n");
    /* pairs, then the digit pairs */
    int total = (int)(sizeof pairs / sizeof pairs[0]) + 10;
    for (int pi = 0; pi < total; pi++) {
        uint32_t a, b;
        const char *note;
        char dn[40];
        if (pi < (int)(sizeof pairs / sizeof pairs[0])) { a = pairs[pi].a; b = pairs[pi].b; note = pairs[pi].note; }
        else { int d = pi - (int)(sizeof pairs / sizeof pairs[0]); a = '0' + d; b = 0xFF10 + d; snprintf(dn, sizeof dn, "digit %d half-width / full-width", d); note = dn; }
        fprintf(out, "U+%04X / U+%04X | %s | ", a, b, note);
        int ident = 0, shape = 0, near = 0, eval = 0;
        char idl[512] = "", shl[512] = "", nel[512] = "";
        for (int f = 0; f < nf; f++) {
            GlyphProbe pa, pb, ta, tb;
            int dpx;
            text_glyph_probe(faces[f].ui, faces[f].size, a, &pa);
            ta = pa;
            uint8_t *ca = pa.alpha ? malloc((size_t)pa.w * pa.h) : NULL;
            if (ca) { memcpy(ca, pa.alpha, (size_t)pa.w * pa.h); ta.alpha = ca; }
            text_glyph_probe(faces[f].ui, faces[f].size, b, &pb);
            tb = pb;
            int r = compare(&ta, &tb, &dpx);
            free(ca);
            if (r < 0) continue;
            eval++;
            char tag[24];
            snprintf(tag, sizeof tag, "%c%d ", faces[f].ui == 0 ? 'g' : faces[f].ui == 1 ? 'p' : 'm', faces[f].size);
            if (r == 1) { ident++; strncat(idl, tag, sizeof idl - strlen(idl) - 1); }
            else if (r == 2) { shape++; strncat(shl, tag, sizeof shl - strlen(shl) - 1); }
            else if (dpx >= 0 && dpx <= 2) { near++; strncat(nel, tag, sizeof nel - strlen(nel) - 1); }
            fprintf(out, "%s%s%s%s", r == 1 ? "=" : r == 2 ? "~" : "", tag, r == 0 ? "" : "", "");
            if (r == 0) fprintf(out, "(%d) ", dpx);
        }
        fprintf(out, "| identical %d, same-shape %d, within 2 px %d of %d faces\n", ident, shape, near, eval);
        if (near) fprintf(out, "#   within 2 pixels (not identical) at: %s\n", nel);
        if (ident) fprintf(out, "#   identical at: %s\n", idl);
        if (shape) fprintf(out, "#   same ink, other position/advance at: %s\n", shl);
    }
}

static int pair_differs_everywhere(uint32_t a, uint32_t b)
{
    for (size_t f = 0; f < sizeof faces / sizeof faces[0]; f++) {
        GlyphProbe pa, pb;
        int dpx;
        text_glyph_probe(faces[f].ui, faces[f].size, a, &pa);
        uint8_t *ca = pa.alpha ? malloc((size_t)pa.w * pa.h) : NULL;
        GlyphProbe ta = pa;
        if (ca) { memcpy(ca, pa.alpha, (size_t)pa.w * pa.h); ta.alpha = ca; }
        text_glyph_probe(faces[f].ui, faces[f].size, b, &pb);
        int r = compare(&ta, &pb, &dpx);
        free(ca);
        if (r == 1) return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "../gamedata";
    const char *srcdir = argc > 2 ? argv[2] : "src";
    char p[1024];
    SDL_Init(0);
    if (text_init(NULL) != 0) { printf("glyph_audit: SKIP (no CJK font: %s)\n", SDL_GetError()); return 0; }
    if (!text_init_ui("auto")) { printf("glyph_audit: SKIP (no MingLiU face)\n"); return 0; }

    for (int game = 1; game <= 2; game++) {
        snprintf(p, sizeof p, "%s/%s", root, game == 2 ? "FS2" : "FS");
        if (res_init(p) != 0) { printf("glyph_audit: no game data at %s\n", p); return 1; }
        do_events(game);
        do_com(game, root);
        do_names(game);
        do_staff(game);
    }
    scan_dir(srcdir);

    int tot_cp = 0, tot_miss = 0, tot_empty = 0, tot_adv = 0, tot_over = 0, tot_undec = 0;
    for (int i = 0; i < nctx; i++) {
        int m = 0, e = 0, a = 0, o = 0, u = 0;
        audit_ctx(&ctx[i], &m, &e, &a, &o, &u);
        tot_cp += ctx[i].n; tot_miss += m; tot_empty += e; tot_adv += a; tot_over += o; tot_undec += u;
        printf("  %-14s %-6s %2dpx: %4d code points%s\n", ctx[i].name, ctx[i].ui == 0 ? "game" : ctx[i].ui == 1 ? "PMing" : "MingLiU", ctx[i].size, ctx[i].n,
               m + e + a + o + u ? "  <- problems" : "");
    }
    for (size_t k = 0; k < sizeof known / sizeof known[0]; k++)
        printf("  known exception [%s U+%04X] x%d: %s\n", known[k].src, known[k].cp, known_seen[k + 1], known[k].note);
    printf("glyph_audit: %d strings (%d Big5 source literals; skipped: %d UTF-8, %d binary), %d contexts, %d (context, code point) cases: %d missing, %d empty, %d advance, %d overhang, %d undecodable\n",
           n_strings, n_lits, n_utf8_lits, n_binary_lits, nctx, tot_cp, tot_miss, tot_empty, tot_adv, tot_over, tot_undec);

    /* confusable pairs: data, plus the one asserted pair */
#ifdef _WIN32
    (void)_mkdir("out"); (void)_mkdir("out/glyph_audit");
#else
    mkdir("out", 0777); mkdir("out/glyph_audit", 0777);
#endif
    FILE *f = fopen("out/glyph_audit/confusables.txt", "w");
    confusables(f ? f : stdout);
    if (f) { fclose(f); printf("confusable-pairs table: out/glyph_audit/confusables.txt\n"); }
    CHECK(pair_differs_everywhere(0xFF0B, 0x5341), "full-width plus renders identically to ten at some face / size");

    printf("glyph_audit: %d checks, %d failed: %s\n", checks, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
