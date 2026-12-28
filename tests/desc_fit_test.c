/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Description boxes: every ITEMCOM / MAGICCOM text of both games, wrapped with the real text_wrap at the box widths of src/desc_box.h and
 * rendered with the real text_draw, must fit: at most five lines, not cut by the 511 byte line buffer of ui.c, and the ink keeps at least 3 px clear of
 * the frame on all four sides.  Also: the full-width plus U+FF0B is drawn as a plus (not 十) at 12 / 13 px, every other character is untouched.
 * Run: build/desc_fit_test.exe GAMEDATA_ROOT   (the folder holding FS/ and FS2/; skipped without the MingLiU face)
 * Build: ninja -C build desc_fit_test (sources: CMakeLists.txt). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "desc_box.h"
#include "text.h"

#define MIN_CLEAR 3

typedef struct {
    const char *name;
    int game, magic; /* game 1 / 2; magic: also MAGICCOM */
    int ui, size, pitch, tx, ty, tw, fw, fh;
} Box;

static int fails, g_changed, g_skipped; /* entries whose line-leading 。 ， 、 moved / could not move */
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *slurp(const char *root, int game, const char *name, size_t *n)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s/DATA/%s", root, game == 2 ? "FS2" : "FS", name);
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

/* ink bounds of the surface (any pixel with alpha) */
static int ink(SDL_Surface *s, int *x0, int *y0, int *x1, int *y1)
{
    int any = 0;
    *x0 = s->w; *y0 = s->h; *x1 = *y1 = -1;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++)
            if (((uint32_t *)((uint8_t *)s->pixels + y * s->pitch))[x] >> 24) {
                any = 1;
                if (x < *x0) *x0 = x;
                if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y;
                if (y > *y1) *y1 = y;
            }
    return any;
}

static void check_box(const Box *b, const char *root, const char *file, int *entries, int *maxl, int *clipped, int *minc)
{
    size_t n = 0;
    uint8_t *p = slurp(root, b->game, file, &n);
    if (!p || n < 0x400) { printf("  (%s of FS%d missing)\n", file, b->game); free(p); return; }
    text_cp950_blank_com(p, n); /* as com_text (ui.c) */
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, b->fw, b->fh, 32, SDL_PIXELFORMAT_ARGB8888);
    for (int idx = 0; idx < 255; idx++) {
        uint32_t off = (uint32_t)(p[idx * 4] | (p[idx * 4 + 1] << 8) | (p[idx * 4 + 2] << 16) | ((uint32_t)p[idx * 4 + 3] << 24));
        if (off < 0x400 || off >= n || !memchr(p + off, 0, n - off)) continue;
        char buf[512];
        int raw = (int)strlen((const char *)p + off);
        text_flow_desc(buf, sizeof buf, (const char *)p + off, 1);
        int len = (int)strlen(buf);
        if (getenv("DESC_DUMP")) printf("@%s FS%d %s %d %s\n", b->name, b->game, file, idx, buf);
        if (!len) continue;
        (*entries)++;
        for (int i = 0; i < len;) { /* no kana: they are Shift-JIS leftovers of the Japanese text */
            uint32_t cp = 0;
            i += text_decode_char((const uint8_t *)buf, i, len, &cp);
            CHECK(!(cp >= 0x3040 && cp <= 0x30FF) && !(cp >= 0xFF61 && cp <= 0xFF9F), "kana U+%04X in FS%d %s #%d", (unsigned)cp, b->game, file, idx);
        }
        int bad = raw - (int)(sizeof buf - 1) > 0 && len >= (int)sizeof buf - 1; /* cut by ui.c's buffer */
        TextStyle st = text_style_default();
        st.size = b->size; st.ui = b->ui; st.effect = TEXT_PLAIN; st.color = 0xFFFFFF;
        TextLine lines[8];
        int sk = 0;
        if (text_fix_leading_punct(buf, len, &st, b->tw, &sk) > 0)
            g_changed++;
        g_skipped += sk;
        int nl = text_wrap((const uint8_t *)buf, len, b->tw, &st, lines, 8);
        for (int i = 0; i < nl; i++) /* no line starts with 。 ， 、 */
            if (lines[i].len >= 2 && (uint8_t)buf[lines[i].start] == 0xA1 && ((uint8_t)buf[lines[i].start + 1] >= 0x41 && (uint8_t)buf[lines[i].start + 1] <= 0x43)) {
                printf("  line starts with punctuation: %s FS%d %s #%d\n", b->name, b->game, file, idx);
                bad = 1;
            }
        while (nl > 0 && lines[nl - 1].width == 0) /* the texts end in blank lines ("

"): not shown, not counted */
            nl--;
        if (nl > *maxl) *maxl = nl;
        if (nl > DESC_LINES) bad = 1;
        SDL_FillRect(s, NULL, 0);
        for (int i = 0; i < nl && i < DESC_LINES; i++)
            text_draw(s, b->tx, b->ty + i * b->pitch, (const uint8_t *)buf + lines[i].start, lines[i].len, &lines[i].style);
        int x0, y0, x1, y1;
        if (ink(s, &x0, &y0, &x1, &y1)) {
            /* the frame occupies row / column 0 and the last ones; clear pixels between it and the ink */
            int c[4] = { y0 - 1, x0 - 1, b->fw - 2 - x1, b->fh - 2 - y1 };
            for (int k = 0; k < 4; k++) {
                if (c[k] < minc[k]) minc[k] = c[k];
                if (c[k] < MIN_CLEAR) bad = 1;
            }
        }
        if (bad) {
            (*clipped)++;
            printf("  clipped: %s FS%d %s #%d (%d lines)\n", b->name, b->game, file, idx, nl);
        }
    }
    SDL_FreeSurface(s);
    free(p);
}

/* the glyph the full-width plus draws: ink bounds and the pixel rows / columns of its strokes, at one face and size */
static SDL_Surface *draw_one(int ui, int size, const char *bytes)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 48, 32, 32, SDL_PIXELFORMAT_ARGB8888);
    TextStyle st = text_style_default();
    st.size = size; st.ui = ui; st.effect = TEXT_PLAIN; st.color = 0xFFFFFF;
    SDL_FillRect(s, NULL, 0);
    text_draw(s, 4, 4, (const uint8_t *)bytes, (int)strlen(bytes), &st);
    return s;
}

static int same(SDL_Surface *a, SDL_Surface *b)
{
    for (int y = 0; y < a->h; y++)
        if (memcmp((uint8_t *)a->pixels + y * a->pitch, (uint8_t *)b->pixels + y * b->pitch, (size_t)a->w * 4)) return 0;
    return 1;
}

static void check_plus(void)
{
    static const char plus[] = "\xA1\xCF", ten[] = "\xA4\x51", digit[] = "0";
    for (int ui = 1; ui <= 2; ui++)
        for (int size = 12; size <= 16; size++) {
            SDL_Surface *p = draw_one(ui, size, plus), *t = draw_one(ui, size, ten), *z = draw_one(ui, size, digit);
            int x0, y0, x1, y1, zx0, zy0, zx1, zy1;
            CHECK(ink(p, &x0, &y0, &x1, &y1), "plus draws nothing (ui %d size %d)", ui, size);
            ink(z, &zx0, &zy0, &zx1, &zy1);
            if (size <= 13) {
                CHECK(!same(p, t), "plus equals ten (ui %d size %d)", ui, size);
                /* symmetric: equal arms, 1 px strokes, centre on the digit rows */
                int cyv = (zy0 + zy1) / 2, row = 0, col = 0, cx = -1;
                for (int x = x0; x <= x1; x++) {
                    int n = 0;
                    for (int y = y0; y <= y1; y++) n += (((uint32_t *)((uint8_t *)p->pixels + y * p->pitch))[x] >> 24) > 0;
                    if (n > col) col = n, cx = x;
                }
                for (int x = x0; x <= x1; x++) row += (((uint32_t *)((uint8_t *)p->pixels + cyv * p->pitch))[x] >> 24) > 0;
                CHECK(row == x1 - x0 + 1 && col == y1 - y0 + 1, "plus is not a clean cross (ui %d size %d: row %d/%d col %d/%d)", ui, size, row, x1 - x0 + 1, col, y1 - y0 + 1);
                CHECK(x1 - x0 == y1 - y0, "plus arms differ (ui %d size %d: %d x %d)", ui, size, x1 - x0 + 1, y1 - y0 + 1);
                CHECK(y0 + y1 == 2 * cyv || y0 + y1 == 2 * cyv + 1 || y0 + y1 == 2 * cyv - 1, "plus not at the digit centre (ui %d size %d)", ui, size);
                CHECK(cx >= 0 && x0 + x1 == 2 * cx, "plus not horizontally symmetric (ui %d size %d)", ui, size);
            }
            SDL_FreeSurface(p); SDL_FreeSurface(t); SDL_FreeSurface(z);
        }
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "../gamedata";
    SDL_Init(0);
    if (text_init(NULL) != 0) { printf("desc_fit_test: SKIP (no CJK font: %s)\n", SDL_GetError()); return 0; }
    if (!text_init_ui("auto")) { printf("desc_fit_test: SKIP (no MingLiU face)\n"); return 0; }
    check_plus();
    Box boxes[] = {
        { "roster", 1, 1, 1, DESC_ROSTER_SIZE, DESC_ROSTER_PITCH, DESC_ROSTER_TX, DESC_ROSTER_TY, DESC_ROSTER_TW, DESC_ROSTER_W, DESC_ROSTER_H },
        { "roster", 2, 1, 2, DESC_ROSTER_SIZE, DESC_ROSTER_PITCH, DESC_ROSTER_TX, DESC_ROSTER_TY, DESC_ROSTER_TW, DESC_ROSTER_W, DESC_ROSTER_H },
        { "shop", 1, 0, 1, DESC_SHOP_FS1_SIZE, DESC_SHOP_FS1_PITCH, DESC_SHOP_TX, DESC_SHOP_TY, DESC_SHOP_FS1_W - 2 * DESC_SHOP_TX, DESC_SHOP_FS1_W, DESC_SHOP_FS1_H },
        { "shop", 2, 0, 1, DESC_SHOP_FS2_SIZE, DESC_SHOP_FS2_PITCH, DESC_SHOP_TX, DESC_SHOP_TY, DESC_SHOP_FS2_W - 2 * DESC_SHOP_TX, DESC_SHOP_FS2_W, DESC_SHOP_FS2_H },
    };
    for (size_t k = 0; k < sizeof boxes / sizeof boxes[0]; k++) {
        int entries = 0, maxl = 0, clipped = 0, minc[4] = { 99, 99, 99, 99 };
        g_changed = g_skipped = 0;
        check_box(&boxes[k], root, "ITEMCOM.DAT", &entries, &maxl, &clipped, minc);
        if (boxes[k].magic)
            check_box(&boxes[k], root, "MAGICCOM.DAT", &entries, &maxl, &clipped, minc);
        printf("%s FS%d: %d entries, max lines %d, %d clipped, %d punctuation moved, %d left (min clear px top %d left %d right %d bottom %d)\n",
               boxes[k].name, boxes[k].game, entries, maxl, clipped, g_changed, g_skipped, minc[0], minc[1], minc[2], minc[3]);
        CHECK(g_skipped == 0, "%d line-leading punctuation marks could not be moved in %s FS%d", g_skipped, boxes[k].name, boxes[k].game);
        CHECK(entries > 0, "no entries read for %s FS%d (data root %s)", boxes[k].name, boxes[k].game, root);
        CHECK(clipped == 0, "%d clipped descriptions in %s FS%d", clipped, boxes[k].name, boxes[k].game);
    }
    printf("desc_fit_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
