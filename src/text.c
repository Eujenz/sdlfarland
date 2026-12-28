/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "text.h"
#include "dlog.h"
#include "trace.h"
#include "codepage_tables.h"
#include <SDL_ttf.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SIZE 96
#define CACHE_SLOTS 8192

typedef struct {
    uint32_t key;        /* 0 = empty, see make_key */
    int w, h, ox, oy, adv;
    uint8_t *alpha;      /* w*h; NULL if the glyph is blank / missing */
} Glyph;

static TTF_Font *fonts[3][MAX_SIZE + 1]; /* game font, UI face, its fixed-pitch sibling */
static char ui_file[512];
static int ui_index = 1; /* PMingLiU inside mingliu.ttc */
static int ui_fixed_index = 1; /* MingLiU (細明體, half-width ASCII cells) inside mingliu.ttc: index 0 when the file has both */
static char font_file[512];
static int font_index = 0;
static int ttf_inited = 0;
static Glyph *cache = NULL;
static int cache_used = 0;
static uint32_t palette[256];
static int palette_set[256];

/* ---------- codepage ---------- */

static uint32_t big5_pair(uint8_t l, uint8_t t)
{
    if (l < BIG5_LEAD_MIN || l > BIG5_LEAD_MAX || t < 0x40) return 0;
    return big5_table[(l - BIG5_LEAD_MIN) * BIG5_TRAIL_N + (t - 0x40)];
}
static uint32_t sjis_pair(uint8_t l, uint8_t t)
{
    if (l < SJIS_LEAD_MIN || l > SJIS_LEAD_MAX || t < 0x40 || t - 0x40 >= SJIS_TRAIL_N) return 0;
    return sjis_table[(l - SJIS_LEAD_MIN) * SJIS_TRAIL_N + (t - 0x40)];
}

/* decode one character at s[i]; returns bytes consumed (1 or 2) and the codepoint */
static int decode_one(const uint8_t *s, int i, int len, uint32_t *cp)
{
    uint8_t c = s[i];
    uint32_t u;
    if (c < 0x80) { *cp = c; return 1; }
    if (i + 1 < len) {
        if ((u = big5_pair(c, s[i + 1])) != 0) { *cp = u; return 2; }
        if ((u = sjis_pair(c, s[i + 1])) != 0) { *cp = u; return 2; }
    }
    if (c >= 0xA1 && c <= 0xDF) { *cp = 0xFF61 + (c - 0xA1); return 1; }
    *cp = 0xFFFD;
    return 1;
}

void text_cp950_blank(char *s)
{
    uint8_t *p = (uint8_t *)s;
    if (!p) return;
    while (*p) {
        if (*p < 0x81 || *p == 0xFF) { p++; continue; }
        if (!p[1]) { *p = 0; break; }         /* lone lead byte at the end */
        if (!big5_pair(p[0], p[1])) { p[0] = 0xA1; p[1] = 0x40; }
        p += 2;
    }
}

void text_cp950_blank_com(uint8_t *p, size_t n)
{
    if (!p || n < 0x400) return;
    for (int i = 0; i < 256; i++) {
        uint32_t off = (uint32_t)(p[i * 4] | (p[i * 4 + 1] << 8) | (p[i * 4 + 2] << 16) | ((uint32_t)p[i * 4 + 3] << 24));
        if (off >= 0x400 && off < n && memchr(p + off, 0, n - off))
            text_cp950_blank((char *)p + off);
    }
}

/* ---------- palette ---------- */

uint32_t text_palette_color(int idx)
{
    if (idx == 0) idx = 30;
    if (idx < 0 || idx > 255) return 0xFFFFFF;
    if (palette_set[idx]) return palette[idx];
    /* 205 = shared-palette entry 0xcd = image index 0x47 of the character range 0x90..0xd0 (PALSPEC_CHAR 0xa -> 0x90): the same
     * colour in SYSTEM.BMP and 260 of the 271 character / effect sheets, RGB(143,228,109) (EVENT08's [C205] names) */
    if (idx == 205) return 0x8FE46D;
    return 0xFFFFFF;
}
void text_set_palette_color(int idx, uint32_t rgb)
{
    if (idx < 0 || idx > 255) return;
    palette[idx] = rgb & 0xFFFFFF;
    palette_set[idx] = 1;
}

/* ---------- fonts / init ---------- */

TextStyle text_style_default(void)
{
    TextStyle s = { 16, 0xFFFFFF, TEXT_SHADOW, 0x000000, 0, 0, 0 };
    return s;
}

static int try_open(const char *path, int index)
{
    TTF_Font *f = TTF_OpenFontIndex(path, 16, index);
    if (!f) return 0;
    TTF_CloseFont(f);
    SDL_strlcpy(font_file, path, sizeof font_file);
    font_index = index;
    return 1;
}

int text_init(const char *font_path)
{
    static const struct { const char *p; int idx; } list[] = {
        { "C:\\Windows\\Fonts\\msjhbd.ttc", 0 },
        { "C:\\Windows\\Fonts\\msjh.ttc", 0 },
        { "C:\\Windows\\Fonts\\mingliu.ttc", 0 },
        { "C:\\Windows\\Fonts\\msyh.ttc", 0 },   /* Windows without the Traditional Chinese fonts: YaHei / SimSun / Meiryo */
        { "C:\\Windows\\Fonts\\simsun.ttc", 0 }, /* still cover the Big5 characters (other glyph shapes, but readable) */
        { "C:\\Windows\\Fonts\\meiryo.ttc", 0 },
        { "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc", 3 },
        { "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 3 },
        { "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc", 3 },
        { "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", 3 },
        { "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc", 3 },
        { "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Bold.ttc", 3 },
        { "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", 3 },
        { "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", 0 },
        { "/usr/share/fonts/wenquanyi/wqy-zenhei/wqy-zenhei.ttc", 0 },
        { "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf", 0 },
        { "/System/Library/Fonts/PingFang.ttc", 0 },
        { "/System/Library/Fonts/STHeiti Medium.ttc", 0 },
        { "/System/Library/Fonts/Hiragino Sans GB.ttc", 0 },
        { "/System/Library/Fonts/Supplemental/Arial Unicode.ttf", 0 },
        { "/Library/Fonts/Arial Unicode.ttf", 0 },
    };
    const char *env = getenv("FARLAND_FONT");
    if (!ttf_inited) {
        if (TTF_Init() != 0) return -1;
        ttf_inited = 1;
    }
    font_file[0] = 0;
    if (!((font_path && *font_path && try_open(font_path, 0)) ||
          (env && *env && try_open(env, 0)))) {
        int found = 0;
        for (size_t i = 0; i < sizeof list / sizeof *list && !found; i++)
            found = try_open(list[i].p, list[i].idx);
        if (!found) {
            SDL_SetError("text_init: no usable CJK font found (set FARLAND_FONT)");
            return -1;
        }
    }
    if (!cache) cache = (Glyph *)calloc(CACHE_SLOTS, sizeof(Glyph));
    return cache ? 0 : -1;
}

static void cache_flush(void)
{
    for (int i = 0; i < CACHE_SLOTS; i++) free(cache[i].alpha);
    memset(cache, 0, CACHE_SLOTS * sizeof(Glyph));
    cache_used = 0;
}

void text_shutdown(void)
{
    if (cache) { cache_flush(); free(cache); cache = NULL; }
    for (int u = 0; u < 3; u++)
        for (int i = 0; i <= MAX_SIZE; i++)
            if (fonts[u][i]) { TTF_CloseFont(fonts[u][i]); fonts[u][i] = NULL; }
    if (ttf_inited) { TTF_Quit(); ttf_inited = 0; }
}

static int clamp_size(int size)
{
    if (size <= 0) size = 16;
    return size > MAX_SIZE ? MAX_SIZE : size;
}

/* ui = 1 / 2 and a UI face loaded: that face (2 = its fixed-pitch sibling); otherwise the game font. The UI faces are opened
 * with normal hinting so that FreeType takes the embedded bitmap strike when the size has one (PMingLiU: 11 12 13 15 16 20 px). */
static int face_of(int ui)
{
    return ui_file[0] && ui >= 1 && ui <= 2 ? ui : 0;
}

static TTF_Font *get_font(int size, int ui)
{
    size = clamp_size(size);
    ui = face_of(ui);
    if (!fonts[ui][size]) {
        if (ui) {
            fonts[ui][size] = TTF_OpenFontIndex(ui_file, size, ui == 2 ? ui_fixed_index : ui_index);
            if (fonts[ui][size]) TTF_SetFontHinting(fonts[ui][size], TTF_HINTING_NORMAL);
        } else {
            fonts[0][size] = TTF_OpenFontIndex(font_file, size, font_index);
            if (fonts[0][size]) TTF_SetFontHinting(fonts[0][size], TTF_HINTING_LIGHT);
        }
    }
    return fonts[ui][size];
}

int text_line_height_ui(int size, int ui)
{
    TTF_Font *f = get_font(size, ui);
    return f ? TTF_FontLineSkip(f) : clamp_size(size);
}

int text_init_ui(const char *spec)
{
    ui_file[0] = 0;
    for (int u = 0; u < 3; u++)
        for (int i = 0; i <= MAX_SIZE; i++)
            if (fonts[u][i]) { TTF_CloseFont(fonts[u][i]); fonts[u][i] = NULL; }
    if (cache) cache_flush();
    if (!ttf_inited && TTF_Init() == 0) ttf_inited = 1;
    if (!ttf_inited || (spec && !SDL_strcasecmp(spec, "off"))) return 0;
    const char *cand = NULL;
    int idx = 1;
    if (spec && *spec && SDL_strcasecmp(spec, "auto")) {
        cand = spec;
        idx = 0;
    } else {
        static const char *win = "C:/Windows/Fonts/mingliu.ttc";
        cand = win;
    }
    TTF_Font *f = TTF_OpenFontIndex(cand, 15, idx);
    if (!f && idx) { idx = 0; f = TTF_OpenFontIndex(cand, 15, 0); }
    if (!f) return 0;
    TTF_CloseFont(f);
    SDL_strlcpy(ui_file, cand, sizeof ui_file);
    ui_index = ui_fixed_index = idx;
    if (idx == 1) /* a collection: face 0 is MingLiU */
        ui_fixed_index = 0;
    return 1;
}

/* ---------- glyph cache (key = size, outline flag, codepoint) ---------- */

static uint32_t make_key(int ui, int size, int outline, uint32_t cp)
{
    return (((uint32_t)ui << 24) /* bits 0-1 face, bit 2 italic */ | ((uint32_t)size << 17) | ((uint32_t)outline << 16) | (cp & 0xFFFF)) + 1;
}

/* Alpha mask of one glyph of f (no outline, upright); NULL on failure. */
static uint8_t *glyph_mask(TTF_Font *f, uint32_t cp, int *w, int *h)
{
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Surface *s, *c;
    uint8_t *m;
    if (!TTF_GlyphIsProvided32(f, cp)) return NULL;
    s = TTF_RenderGlyph32_Blended(f, cp, white);
    if (!s) return NULL;
    c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(s);
    if (!c) return NULL;
    m = (uint8_t *)malloc((size_t)c->w * c->h);
    if (m) {
        for (int y = 0; y < c->h; y++) {
            const uint32_t *row = (const uint32_t *)((uint8_t *)c->pixels + y * c->pitch);
            for (int x = 0; x < c->w; x++) m[y * c->w + x] = (uint8_t)(row[x] >> 24);
        }
        *w = c->w;
        *h = c->h;
    }
    SDL_FreeSurface(c);
    return m;
}

/* Intentional difference from the original (README): the full-width plus U+FF0B (data text such as 「防禦力＋20點」). In the MingLiU / PMingLiU
 * embedded bitmap strikes at 12 and 13 px the font draws it as a bitmap identical to 十 (the horizontal bar sits above the middle), so the two cannot be
 * told apart. When the face's ＋ bitmap equals its 十 bitmap (at most 2 pixels differ: true for those strikes only; at 14 px and above, and in the
 * game font, the two already differ and nothing changes), ＋ is replaced by a plus with 1 px strokes and equal arms, crossing at the vertical centre of the
 * digits (rows of the 0 glyph) on the font's own vertical stroke column, so the advance and the wrapping are unchanged. */
static void synth_plus(TTF_Font *f, Glyph *g, int outline)
{
    int w = 0, h = 0, w2 = 0, h2 = 0, dw = 0, dh = 0;
    uint8_t *pl = glyph_mask(f, 0xFF0B, &w, &h), *ju = glyph_mask(f, 0x5341, &w2, &h2), *dg = glyph_mask(f, '0', &dw, &dh);
    uint8_t *out = NULL;
    int diff = 0, top = -1, bot = -1, cx = 0, best = 0, cy, r;
    if (!pl || !ju || !dg || w != w2 || h != h2 || g->w != w + (outline ? 2 : 0) || g->h != h + (outline ? 2 : 0)) goto done;
    for (int i = 0; i < w * h; i++)
        diff += (pl[i] >= 128) != (ju[i] >= 128);
    if (diff > 2) goto done;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++)
            if (dg[y * dw + x] >= 128) {
                if (top < 0) top = y;
                bot = y;
            }
    for (int x = 0; x < w; x++) {
        int n = 0;
        for (int y = 0; y < h; y++) n += pl[y * w + x] >= 128;
        if (n > best) best = n, cx = x;
    }
    if (top < 0 || bot - top < 2) goto done;
    cy = (top + bot) / 2;
    r = (bot - top) / 2;
    if (r > cx) r = cx;
    if (r > w - 1 - cx) r = w - 1 - cx;
    if (r > cy) r = cy;
    if (r > h - 1 - cy) r = h - 1 - cy;
    if (r < 1) goto done;
    out = (uint8_t *)calloc((size_t)g->w * g->h, 1);
    if (!out) goto done;
    for (int k = -r; k <= r; k++) {
        int px[2] = { cx + k, cx }, py[2] = { cy, cy + k };
        for (int q = 0; q < 2; q++) {
            if (!outline) {
                out[py[q] * g->w + px[q]] = 255;
            } else /* the outline face's own 1 px ring around the plus (the surface is 2 px larger) */
                for (int dy = 0; dy < 3; dy++)
                    for (int dx = 0; dx < 3; dx++) out[(py[q] + dy) * g->w + px[q] + dx] = 255;
        }
    }
    free(g->alpha);
    g->alpha = out;
done:
    free(pl);
    free(ju);
    free(dg);
}

static void render_glyph(Glyph *g, int uiflags, int size, int outline, uint32_t cp)
{
    int ui = uiflags & 3, italic = (uiflags & 4) != 0;
    TTF_Font *f = get_font(size, ui);
    int minx, maxx, miny, maxy, adv;
    g->w = g->h = g->ox = g->oy = 0;
    g->alpha = NULL;
    g->adv = size;
    if (!f) return;
    if (ui && ui_file[0] && cp != ' ' && !TTF_GlyphIsProvided32(f, cp)) { /* not in the UI face: the game font draws it */
        f = get_font(size, 0);
        if (!f) return;
    }
    /* The original draws all text in MingLiU (CHINESEBIG5): its ， and 、 sit low in the cell. The game font (JhengHei / Noto)
     * centres them, which at 16 px reads as a dot (traced: event03 「這下子，我們得出遠門了。」). When the MingLiU UI face is
     * loaded these two come from it; every other glyph keeps the game font. */
    int dy = 0; /* the borrowed glyph sits on the game font's baseline */
    if (!ui && (cp == 0xFF0C || cp == 0x3001) && SDL_strcasestr(ui_file, "mingliu")) {
        TTF_Font *m = get_font(size, 1);
        if (m && TTF_GlyphIsProvided32(m, cp)) {
            dy = TTF_FontAscent(f) - TTF_FontAscent(m);
            f = m;
        }
    }
    TTF_SetFontStyle(f, italic ? TTF_STYLE_ITALIC : TTF_STYLE_NORMAL);
    if (TTF_GlyphIsProvided32(f, cp) && TTF_GlyphMetrics32(f, cp, &minx, &maxx, &miny, &maxy, &adv) == 0)
        g->adv = adv;
    else if (cp != ' ')
        return; /* missing glyph: keep the default advance, draw nothing */
    if (cp == ' ' || cp == 0x3000) return;
    TTF_SetFontOutline(f, outline ? 1 : 0);
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Surface *s = TTF_RenderGlyph32_Blended(f, cp, white);
    TTF_SetFontOutline(f, 0);
    TTF_SetFontStyle(f, TTF_STYLE_NORMAL);
    if (!s) return;
    SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(s);
    if (!c) return;
    g->w = c->w; g->h = c->h;
    g->ox = outline ? -1 : 0;
    g->oy = (outline ? -1 : 0) + dy;
    g->alpha = (uint8_t *)malloc((size_t)c->w * c->h);
    if (g->alpha) {
        for (int y = 0; y < c->h; y++) {
            const uint32_t *row = (const uint32_t *)((uint8_t *)c->pixels + y * c->pitch);
            for (int x = 0; x < c->w; x++) g->alpha[y * c->w + x] = (uint8_t)(row[x] >> 24);
        }
    }
    SDL_FreeSurface(c);
    if (cp == 0xFF0B && g->alpha && !italic) synth_plus(f, g, outline);
}

static const Glyph *get_glyph(int ui, int size, int outline, uint32_t cp)
{
    size = clamp_size(size);
    ui = face_of(ui & 3) | (ui & 4);
    uint32_t key = make_key(ui, size, outline, cp);
    if (cache_used > CACHE_SLOTS * 3 / 4) cache_flush();
    uint32_t h = (key * 2654435761u) % CACHE_SLOTS;
    while (cache[h].key && cache[h].key != key) h = (h + 1) % CACHE_SLOTS;
    if (!cache[h].key) {
        render_glyph(&cache[h], ui, size, outline, cp);
        cache[h].key = key;
        cache_used++;
    }
    return &cache[h];
}

static void blit_mask(SDL_Surface *dst, int x, int y, const Glyph *g, uint32_t rgb)
{
    int r = (rgb >> 16) & 255, gr = (rgb >> 8) & 255, b = rgb & 255;
    SDL_Rect cr;
    if (!g->alpha) return;
    SDL_GetClipRect(dst, &cr); /* V22: honour the surface clip rect (the shop list clips its 13th, half visible row) */
    for (int j = 0; j < g->h; j++) {
        int dy = y + g->oy + j;
        uint32_t *row;
        if (dy < cr.y || dy >= cr.y + cr.h) continue;
        row = (uint32_t *)((uint8_t *)dst->pixels + dy * dst->pitch);
        for (int i = 0; i < g->w; i++) {
            int a = g->alpha[j * g->w + i];
            int dx = x + g->ox + i;
            uint32_t d;
            int dr, dg, db, da;
            if (!a || dx < cr.x || dx >= cr.x + cr.w) continue;
            d = row[dx];
            dr = (d >> 16) & 255; dg = (d >> 8) & 255; db = d & 255; da = d >> 24;
            dr += ((r - dr) * a + 127) / 255;
            dg += ((gr - dg) * a + 127) / 255;
            db += ((b - db) * a + 127) / 255;
            da += ((255 - da) * a + 127) / 255;
            row[dx] = ((uint32_t)da << 24) | ((uint32_t)dr << 16) | ((uint32_t)dg << 8) | (uint32_t)db;
        }
    }
}

/* ---------- inline codes ---------- */

/* Parse "[Xnn]" / "[nn]" at s[i]=='['. Returns bytes consumed (0 = not a code). */
static int parse_code(const uint8_t *s, int i, int len, int *letter, int *num)
{
    int j = i + 1, digits = 0, v = 0;
    *letter = 0; *num = 0;
    if (j < len && ((s[j] >= 'A' && s[j] <= 'Z') || (s[j] >= 'a' && s[j] <= 'z'))) *letter = s[j++];
    while (j < len && s[j] >= '0' && s[j] <= '9') {
        v = v * 10 + (s[j] - '0');
        if (v > 100000) v = 100000;
        j++; digits++;
    }
    if (j < len && s[j] == ']' && (digits || *letter)) { *num = v; return j + 1 - i; }
    return 0;
}

static void apply_code(TextStyle *st, int letter, int num)
{
    if (letter == 'S' || letter == 's') st->size = num ? num : 16;
    else if (letter == 'C' || letter == 'c') st->color = text_palette_color(num);
}

static int glyph_adv(const TextStyle *st, uint32_t cp)
{
    return get_glyph(st->ui | (st->italic ? 4 : 0), st->size, 0, cp)->adv + st->spacing;
}

/* ---------- draw / measure ---------- */

static int g_hero_leon;
void text_set_hero_leon(int on) { g_hero_leon = on != 0; }

/* 雷龍 -> 里昂 in buf (both are two Big5 pairs, so nothing moves). Returns s itself when the name is not in it. */
static const uint8_t *hero_leon(const uint8_t *s, int len, uint8_t *buf, int cap)
{
    static const uint8_t from[4] = {0xB9, 0x70, 0xC0, 0x73}, to[4] = {0xA8, 0xBD, 0xA9, 0xF9};
    const uint8_t *r = s;
    if (len > cap)
        return s;
    for (int i = 0; i + 4 <= len;) {
        if (!memcmp(s + i, from, 4)) {
            if (r == s)
                r = memcpy(buf, s, (size_t)len);
            memcpy(buf + i, to, 4);
            i += 4;
        } else {
            uint32_t cp;
            i += decode_one(s, i, len, &cp);
        }
    }
    return r;
}

int text_draw(SDL_Surface *dst, int x, int y, const uint8_t *s, int len, const TextStyle *style)
{
    TextStyle st = style ? *style : text_style_default();
    int pen = x, i = 0;
    uint8_t renamed[1024];
    if (!cache || !dst) return 0;
    if (g_hero_leon)
        s = hero_leon(s, len, renamed, (int)sizeof renamed);
    if (g_dl_on)
        dl_text(x, y, s, len, st.size, st.ui);
    while (i < len) {
        uint32_t cp;
        if (s[i] == '[') {
            int l, n, k = parse_code(s, i, len, &l, &n);
            if (k) { apply_code(&st, l, n); i += k; continue; }
        }
        if (s[i] == '\n' || s[i] == '\r') { i++; continue; }
        i += decode_one(s, i, len, &cp);
        if (st.effect == TEXT_SHADOW) {
            const Glyph *g = get_glyph(st.ui | (st.italic ? 4 : 0), st.size, 0, cp);
            /* FS.EXE 0x43d654 style 1: the shadow-colour copies are blitted at (2,2) (2,1) (1,2) (2,3) (3,2) and then
             * the whole block is moved by (-1,-1) before the glyph is laid over it at (1,1): a 4-neighbour outline
             * (offsets (0,-1) (-1,0) (0,1) (1,0) around the glyph), not a drop shadow. */
            blit_mask(dst, pen, y - 1, g, st.effect_color);
            blit_mask(dst, pen - 1, y, g, st.effect_color);
            blit_mask(dst, pen, y + 1, g, st.effect_color);
            blit_mask(dst, pen + 1, y, g, st.effect_color);
        } else if (st.effect == TEXT_OUTLINE) {
            blit_mask(dst, pen, y, get_glyph(st.ui | (st.italic ? 4 : 0), st.size, 1, cp), st.effect_color);
        }
        blit_mask(dst, pen, y, get_glyph(st.ui | (st.italic ? 4 : 0), st.size, 0, cp), st.color);
        pen += glyph_adv(&st, cp);
    }
    if (g_uilog_on) /* test hook (tools/uiflow): text rectangles of the frame */
        uilog_text(x, y, pen - x, text_line_height_ui(st.size, st.ui), (const char *)s, len, st.ui);
    return pen - x;
}

int text_measure(const uint8_t *s, int len, const TextStyle *style, int *out_h)
{
    TextStyle st = style ? *style : text_style_default();
    int w = 0, i = 0, h;
    if (!cache) return 0;
    h = text_line_height_ui(st.size, st.ui);
    while (i < len) {
        uint32_t cp;
        if (s[i] == '[') {
            int l, n, k = parse_code(s, i, len, &l, &n);
            if (k) {
                apply_code(&st, l, n);
                i += k;
                if (text_line_height_ui(st.size, st.ui) > h) h = text_line_height_ui(st.size, st.ui);
                continue;
            }
        }
        if (s[i] == '\n' || s[i] == '\r') { i++; continue; }
        i += decode_one(s, i, len, &cp);
        w += glyph_adv(&st, cp);
    }
    if (out_h) *out_h = h;
    return w;
}

/* ---------- wrapping ---------- */

static int is_closing(uint32_t c)
{
    switch (c) {
    case ',': case '.': case '!': case '?': case ';': case ':': case ')': case ']': case '}':
    case 0x3001: case 0x3002: case 0xFF0C: case 0xFF0E: case 0xFF1B: case 0xFF1A: case 0xFF1F:
    case 0xFF01: case 0xFF09: case 0x3009: case 0x300B: case 0x300D: case 0x300F: case 0x3011:
    case 0x3015: case 0x2019: case 0x201D: case 0x2026: case 0x2025: case 0x30FB: case 0xFF5E:
    case 0x00B7: case 0x2027: case 0xFE50: case 0xFE51: case 0xFE52: case 0xFE54: case 0xFE56:
    case 0xFE57: case 0xFF3D: case 0xFF5D: case 0x30FC:
        return 1;
    }
    return 0;
}
static int is_opening(uint32_t c)
{
    switch (c) {
    case '(': case '[': case '{': case 0xFF08: case 0x3008: case 0x300A: case 0x300C: case 0x300E:
    case 0x3010: case 0x3014: case 0x2018: case 0x201C: case 0xFF3B: case 0xFF5B: case 0xFE59:
        return 1;
    }
    return 0;
}

typedef struct { int pos, x; uint32_t cp; TextStyle st; } CharRec; /* a char of the current line */

int text_wrap(const uint8_t *s, int len, int max_width, const TextStyle *style,
              TextLine *lines, int max_lines)
{
    TextStyle st = style ? *style : text_style_default();
    TextStyle line_style = st;
    CharRec *ch;
    int nlines = 0, i = 0, nc = 0, x = 0, line_start = 0;

    if (!cache || max_lines <= 0) return 0;
    ch = (CharRec *)malloc(sizeof(CharRec) * (size_t)(len + 1));
    if (!ch) return 0;

#define EMIT(endpos, wid) do { \
        lines[nlines].start = line_start; lines[nlines].len = (endpos) - line_start; \
        lines[nlines].width = (wid); lines[nlines].style = line_style; nlines++; } while (0)

    while (i < len && nlines < max_lines) {
        int pos, adv;
        uint32_t cp;
        if (s[i] == '[') {
            int l, n, k = parse_code(s, i, len, &l, &n);
            if (k) { apply_code(&st, l, n); i += k; continue; }
        }
        if (s[i] == '\r') { i++; continue; }
        if (s[i] == '\n') {
            EMIT(i, x);
            i++;
            line_start = i; line_style = st; nc = 0; x = 0;
            continue;
        }
        pos = i;
        i += decode_one(s, i, len, &cp);
        adv = glyph_adv(&st, cp);
        if (nc > 0 && x + adv > max_width) {
            /* first char of the new line is ch[brk] (brk == nc: the current char) */
            int brk = nc, moved = 0, bx, bpos;
            TextStyle bst;
            if (is_closing(cp)) {
                while (brk > 1 && is_closing(ch[brk - 1].cp)) brk--;
                if (brk > 1) brk--;
            }
            while (brk > 1 && is_opening(ch[brk - 1].cp)) brk--;
            bpos = brk < nc ? ch[brk].pos : pos;
            bx = brk < nc ? ch[brk].x : x;
            bst = brk < nc ? ch[brk].st : st;
            EMIT(bpos, bx);
            line_start = bpos; line_style = bst;
            for (int k = brk; k < nc; k++) { ch[moved] = ch[k]; ch[moved].x -= bx; moved++; }
            nc = moved;
            x -= bx;
            if (nlines >= max_lines) break;
        }
        ch[nc].pos = pos; ch[nc].x = x; ch[nc].cp = cp; ch[nc].st = st; nc++;
        x += adv;
    }
    if (nlines < max_lines && (nc > 0 || nlines == 0)) EMIT(len, x);
#undef EMIT
    free(ch);
    return nlines;
}

/* Intentional difference from the original (README): description texts whose hard line break is followed by 。 ， or 、 (Big5 A1 43 / A1 41 / A1 42,
 * e.g. FS2 ITEMCOM 「…法衣
。因為…」) would start a line with the punctuation mark.  The mark moves to the end of the previous line (the break stays
 * where it is).  Done only when the previous hard line, wrapped to max_width, keeps its line count with the mark appended (it must not push the line past
 * the width); otherwise the text is left alone and counted in *skipped (may be NULL).  In place, same length; '\n' must already be removed.  Returns
 * the number of marks moved. */
int text_fix_leading_punct(char *buf, int len, const TextStyle *style, int max_width, int *skipped)
{
    int moved = 0, i = 0, ls = 0;
    if (skipped) *skipped = 0;
    while (i < len) {
        unsigned char c = (unsigned char)buf[i];
        if (c >= 0x81 && i + 1 < len) { i += 2; continue; }
        if (c == '\n') {
            if (i + 2 < len && i > ls && (unsigned char)buf[i + 1] == 0xA1 &&
                ((unsigned char)buf[i + 2] == 0x41 || (unsigned char)buf[i + 2] == 0x42 || (unsigned char)buf[i + 2] == 0x43)) {
                TextLine a[8], b[8];
                char *tmp = (char *)malloc((size_t)(i - ls) + 3);
                int ok = 0;
                if (tmp) {
                    memcpy(tmp, buf + ls, (size_t)(i - ls));
                    int n0 = text_wrap((const uint8_t *)tmp, i - ls, max_width, style, a, 8);
                    tmp[i - ls] = (char)0xA1;
                    tmp[i - ls + 1] = buf[i + 2];
                    int n1 = text_wrap((const uint8_t *)tmp, i - ls + 2, max_width, style, b, 8);
                    ok = n0 == n1 && n1 < 8;
                    free(tmp);
                }
                if (ok) {
                    buf[i] = (char)0xA1;
                    buf[i + 1] = buf[i + 2];
                    buf[i + 2] = '\n';
                    moved++;
                    i += 3;
                    ls = i;
                    continue;
                }
                if (skipped) (*skipped)++;
            }
            ls = i + 1;
        }
        i++;
    }
    return moved;
}

/* Does the hard line at s (up to '\n' or the end) hold 裝備 or ＋ (Big5 B8 CB B3 C6 / A1 CF)? */
static int info_line(const char *s)
{
    for (; *s && *s != '\n'; s++)
        if ((unsigned char)*s >= 0x81 && s[1]) {
            if (!memcmp(s, "\xA1\xCF", 2) || !strncmp(s, "\xB8\xCB\xB3\xC6", 4))
                return 1;
            s++;
        }
    return 0;
}

/* Intentional difference from the original (README): the description data breaks its lines by hand after 10 - 18 characters, whatever the width
 * of the box.  The breaks are joined (a space survives only between two ASCII characters) and the caller wraps to the box.  With keep_info a break stays when
 * the line before it ends a sentence (。) or is an info line itself, and the next one is an info line. */
void text_flow_desc(char *dst, int cap, const char *s, int keep_info)
{
    int n = 0, last_ascii = 0, full_stop = 0;
    const char *line = s;
    for (; s && *s && n < cap - 2; s++) {
        if (*s == '\r')
            continue;
        if (*s == '\n') {
            const char *nx = s + 1;
            while (*nx == '\r' || *nx == '\n')
                nx++;
            if (!*nx)
                break; /* the texts end in blank lines */
            while (n > 0 && last_ascii && dst[n - 1] == ' ')
                n--;
            if (keep_info && (full_stop || info_line(line)) && info_line(nx))
                dst[n++] = '\n';
            else if (last_ascii && n > 0 && (unsigned char)dst[n - 1] < 0x80 && (unsigned char)*nx < 0x80 && *nx != ' ')
                dst[n++] = ' ';
            line = nx;
            s = nx - 1;
            last_ascii = full_stop = 0;
            continue;
        }
        if ((unsigned char)*s >= 0x81 && s[1]) { /* Big5: trail bytes can look like ASCII */
            full_stop = !memcmp(s, "\xA1\x43", 2);
            dst[n++] = *s++;
            dst[n++] = *s;
            last_ascii = 0;
        } else {
            dst[n++] = *s;
            if (*s != ' ')
                full_stop = 0;
            last_ascii = 1;
        }
    }
    dst[n] = 0;
}

/* ---------- audit hooks ---------- */

int text_decode_char(const uint8_t *s, int i, int len, uint32_t *cp)
{
    return decode_one(s, i, len, cp);
}

void text_glyph_probe(int ui, int size, uint32_t cp, GlyphProbe *out)
{
    const Glyph *g;
    memset(out, 0, sizeof *out);
    if (!cache) return;
    g = get_glyph(ui, size, 0, cp);
    out->adv = g->adv;
    out->w = g->w; out->h = g->h; out->ox = g->ox; out->oy = g->oy;
    out->alpha = g->alpha;
    if (g->alpha)
        for (int i = 0; i < g->w * g->h; i++) out->ink += g->alpha[i] > 0;
    out->provided = g->alpha != NULL || cp == ' ' || cp == 0x3000;
}
