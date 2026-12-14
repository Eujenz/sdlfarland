/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Battle HUD and Win95 widgets, see bui.h. Geometry measured from the original (screenshots of the owner's game and
 * a live DOSBox capture) and FS.EXE 0x403d9e (EXP dialog), 0x418018 (hint), 0x436d31 (unit panel), 0x417709 (arrows). */
#include "bui.h"
#include "dlog.h"
#include "trace.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apd.h"
#include "exe.h"
#include "fs2.h"
#include "field.h"
#include "palfx.h"
#include "rules.h"
#include "text.h"
#include "ui_strings.h"
#include "video.h"

/* ---------------------------------------------------------------------- */
/* helpers                                                                  */
/* ---------------------------------------------------------------------- */

static void fillr(SDL_Surface *d, int x, int y, int w, int h, uint32_t rgb)
{
    SDL_Rect r = {x, y, w, h};
    SDL_FillRect(d, &r, 0xFF000000u | rgb);
}

static int game_text(SDL_Surface *d, int x, int y, const char *s)
{
    TextStyle st = text_style_default();
    st.size = 16;
    st.color = 0xFCFCFC;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x101010u;
    return text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

/* the "HP" / "MP" labels of the unit panel: a bold 13 px sans face (V22: measured on live captures), synthetic bold = drawn twice 1 px apart */
static void game_text_bold(SDL_Surface *d, int x, int y, const char *s)
{
    TextStyle st = text_style_default();
    st.size = 13;
    st.color = 0xFCFCFC;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x101010u;
    text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
    st.effect = TEXT_PLAIN;
    text_draw(d, x + 1, y, (const uint8_t *)s, (int)strlen(s), &st);
}

int w95_text(SDL_Surface *d, int x, int y, uint32_t rgb, const char *s)
{
    TextStyle st = text_style_default();
    st.size = 12;
    st.ui = 1;
    st.color = rgb;
    st.effect = TEXT_PLAIN;
    return text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

int w95_text_w(const char *s)
{
    TextStyle st = text_style_default();
    st.size = 12;
    st.ui = 1;
    return text_measure((const uint8_t *)s, (int)strlen(s), &st, NULL);
}

/* ---------------------------------------------------------------------- */
/* ornate frame, hint, message, panel, EXP dialog                            */
/* ---------------------------------------------------------------------- */

static void draw_frame(SDL_Surface *ui, int x, int y, int wcells, int hcells, int ungraded)
{
    if (g_dl_on)
        dl_box(x, y, wcells, hcells);
    Apd *sys = apd_get("SYSTEM");
    SDL_Surface *s = sys && sys->nsheets > 0 ? sys->sheets[0] : NULL;
    if (!s)
        return;
    if (palfx_on && ungraded && sys->ps[0].n) {
        /* a layer graded when it is drawn (blit_ui_graded) takes the master colours. Baking the palette of now kept the
         * black of a PICTURE fade-in that had just begun for as long as the box stayed (EVENT03 Town00 box: FACE_BOTTOM
         * right after PICTURE) and graded a dimmed palette twice. All frame pixels are UI entries 0x10..0x1d. */
        SDL_SetPaletteColors(s->format->palette, sys->ps[0].orig, 0, sys->ps[0].n);
        sys->ps[0].hash ^= 0x9e3779b9u; /* the next apd_regrade stores its palette again */
        sys->ps[0].serial = ~palfx_serial();
    } else if (palfx_on) {
        /* baked into a layer drawn as it is: it needs the palette of now (the port regrades SYSTEM only when it draws
         * the field, so under a PICTURE it kept the black of the previous FADE_OUT: EVENT00 Town00 box) */
        apd_regrade(sys, &PALSPEC_SYSTEM);
    }
    SDL_SetColorKey(s, SDL_TRUE, 249);
    x += 2;
    y += 2;
    static const SDL_Rect TL = {0, 0, 16, 16}, T = {16, 0, 16, 16}, TR = {48, 0, 16, 16};
    static const SDL_Rect L = {0, 24, 16, 16}, F = {16, 16, 16, 16}, R = {48, 16, 16, 16};
    static const SDL_Rect BL = {0, 40, 16, 24}, B = {24, 40, 16, 24}, BR = {48, 40, 16, 24};
    for (int row = 0; row < hcells + 2; row++)
        for (int col = 0; col < wcells + 2; col++) {
            const SDL_Rect *src;
            int last_col = col == wcells + 1, last_row = row == hcells + 1;
            if (row == 0)
                src = col == 0 ? &TL : last_col ? &TR : &T;
            else if (last_row)
                src = col == 0 ? &BL : last_col ? &BR : &B;
            else
                src = col == 0 ? &L : last_col ? &R : &F;
            SDL_Rect sr = *src;
            SDL_Rect dr = {x + 16 * col, y + 16 * row, 0, 0};
            SDL_BlitSurface(s, &sr, ui, &dr);
        }
}

void game_draw_frame(SDL_Surface *ui, int x, int y, int wcells, int hcells)
{
    draw_frame(ui, x, y, wcells, hcells, 0);
}

void game_draw_frame_ungraded(SDL_Surface *ui, int x, int y, int wcells, int hcells)
{
    draw_frame(ui, x, y, wcells, hcells, 1);
}

void bui_hint(SDL_Surface *dst, const char *text, int fixed_cells)
{
    int cells = fixed_cells > 0 ? fixed_cells : (int)strlen(text) / 2 + 1;
    game_draw_frame(dst, 0, 0, cells, 1);
    dl_text_bias(3); /* the display list records the exe's y (see say_draw) */
    game_text(dst, 16, 20 - 3, text);
    dl_text_bias(0);
}

void bui_message(SDL_Surface *dst, const char *text)
{
    int len = (int)strlen(text), w = (len + 3) / 2, x = (640 - (len * 8 + 0x30)) / 2, y = 0xd2;
    int dl_was = g_dl_on;
    if (dl_was && !dl_msg_new(text))
        g_dl_on = 0; /* the original draws the banner once; the port redraws it every frame */
    game_draw_frame(dst, x, y, w, 1);
    dl_text_bias(3);
    game_text(dst, x + 0x12, y + 0x12 - 3, text);
    dl_text_bias(0);
    g_dl_on = dl_was;
}

/* The name the original shows: the unit's own (named monsters), the character name of its id (the party: 雷龍 ...), else the
 * race name (generic units, id 10). */
const char *bui_unit_name(const Unit *u)
{
    if (u->name[0])
        return u->name;
    if (u->id != generic_id()) {
        const char *n = tables_game() == 2 ? (u->id < 30 ? fs2_speaker_name(NULL, u->id) : NULL) : exe_speaker_name(u->id);
        if (n && n[0])
            return n;
    }
    return race_name(u->race);
}

const char *bui_state_name(int st)
{
    static const char *n[2][9] = {
        {UI_STATE0, UI_STATE1, UI_STATE2, UI_STATE3, UI_STATE4, UI_STATE5, UI_STATE6, UI_STATE7, UI_STATE8},
        {UI_STATE0, UI_STATE1, UI_STATE2_FS2, UI_STATE3, UI_STATE4, UI_STATE5_FS2, UI_STATE6, UI_STATE7_FS2, UI_STATE8_FS2},
    };
    const char *const *t = n[tables_game() == 2];
    return st >= 0 && st < 9 ? t[st] : t[0];
}

/* 12 row gradients of the bars (read from the original's frames) */
static const uint32_t HP_GREEN[12] = {0x447430, 0x549844, 0x64B854, 0x74CC54, 0x8CE46C, 0x74CC54, 0x64B854, 0x549844, 0x447430, 0x305420, 0x203010, 0x203010};
static const uint32_t HP_RED[12] = {0x740030, 0xA80030, 0xDC0030, 0xFC4430, 0xFC8C38, 0xFC4430, 0xDC0030, 0xA80030, 0x800000, 0x740030, 0x441010, 0x441010};
static const uint32_t BAR_TRACK[12] = {0x102064, 0x104488, 0x1064A8, 0x1098CC, 0x9CE0FC, 0x1098CC, 0x1064A8, 0x0044A8, 0x104488, 0x102064, 0x101054, 0x101010};
static const uint32_t BAR_FILL[12] = {0x1098CC, 0x20B8CC, 0x74B8FC, 0x9CE0FC, 0xFCFCFC, 0x9CE0FC, 0x74B8FC, 0x20B8CC, 0x1098CC, 0x1064A8, 0x0044A8, 0x0044A8};

static void bar(SDL_Surface *d, int x, int y, int w, const uint32_t *col)
{
    if (w <= 0)
        return;
    for (int r = 0; r < 12; r++)
        fillr(d, x, y + r, w, 1, col[r]);
}

void bui_unit_sprite(SDL_Surface *dst, const Field *f, const Unit *u, int x, int y)
{
    Apd *a = field_unit_sheet(f, u);
    if (!a)
        return;
    static ApdPlayer pl;
    /* the roster rebuilds the sprite with the map's reload (FS1 0x435ee0, FS2 0x43da80), so it shows the unit's idle pose:
     * COMPLETE once a party unit has moved and acted, the status pose (a poisoned unit kneels on DOWN_DAMAGE: FS2 kit save 6,
     * 艾魯), else STAND (compared pixel-wise with the original captures: user_shots/8.png 雷龍 and 拉魯福 on COMPLETE pattern 0,
     * 布萊伊 on STAND) */
    /* always facing 0 (F., not flipped): every caller copies the 0x7c unit record and zeroes the facing word +6 of the copy
     * before it builds the sprite (FS1 roster row 0x43b3ff, status 144 0x43cbe0; FS2 0x43eae0, 0x44336c). Captured on the
     * original with the kit save FS1 SAVE05: all five rows face front, the port showed the units' battle facings (backs). */
    Unit su = *u; /* the pose test looks for the anim in the unit's own sprite */
    su.apd = a;
    char nm[32];
    snprintf(nm, sizeof nm, "F.%s", unit_idle_base(&su, "F."));
    int ai = apd_find_anim(a, nm);
    if (ai < 0)
        ai = apd_find_anim(a, nm + 2);
    if (ai < 0)
        ai = apd_find_anim(a, "F.STAND");
    if (ai < 0)
        ai = apd_find_anim(a, "STAND");
    if (ai >= 0) {
        apd_play(&pl, a, ai, APD_MUTE, 0);
        /* the first frame, still: the original builds the sprite, draws it once and frees it (0x4366a8 / 0x432c70 / 0x4335eb) and
         * no timer redraws the list (compare/state8_roster.png: its RIGHT half is the original, the left half an old port frame) */
        Uint32 tt = 0;
        apd_update(&pl, tt);
        apd_player_draw(&pl, tt, dst, x, y);
    }
}

#define HUD_BAR_DY 42

void bui_unit_panel(SDL_Surface *dst, const Unit *u, Uint32 now, int tile_screen_x)
{
    if (g_dl_on)
        dl_panel(tile_screen_x);
    int right = tile_screen_x <= 320;
    int px = right ? 348 : 0, py = 380; /* V25: the right panel starts at x 348 (name 438, state 582 measured; was 352) */
    game_draw_frame(dst, px, py - 4, 16, 4); /* V25: frame origin (348 / 0, 376): its white edge pixel is at +4 (measured at 352,380) */
    if (u->apd) { /* the unit's front stand pose (first frame of F.STAND) */
        static ApdPlayer pl;
        int ai = apd_find_anim(u->apd, "F.STAND");
        if (ai < 0)
            ai = apd_find_anim(u->apd, "STAND");
        if (ai >= 0) {
            apd_play(&pl, u->apd, ai, APD_MUTE, 0);
            apd_player_draw(&pl, 0, dst, px + 47, py + 73); /* V25: stand sprite 3 px left / 3 px lower than before (matched against the original) */
        }
    }
    (void)now;
    const char *nm = bui_unit_name(u);
    /* V22: positions / bar sizes measured on live captures of the original (FS1 battle, three units): name ink at x 90, y 402 (panel y 380), state at
     * x 234, labels bold, HP bar from x 110 (y 424), MP bar from x 112 (y 444) and 1 px per MP point (10 / 8 / 12 px for MP 10 / 8 / 12) */
    game_text(dst, px + 88, py + 17, nm);
    game_text(dst, px + 233, py + 17, bui_state_name(u->state));
    /* the original's label ink starts 20 px left of the HP bar and 22 px left of the MP bar ("HP" is 18 px wide, 2 px clear of the bar; FS1
     * capture state3_4_enemy_panel); drawn at 94 the port's wider face ran the P under the bar */
    game_text_bold(dst, px + 89, py + 40, "HP");
    game_text_bold(dst, px + 89, py + 60, "MP");
    /* FS1 0x436f70..0x437146 (FS2 twin 0x43ea2e): the bars are WALL sheet strips, 1 px per point and at most 150 (0x96, no scaling), drawn 2 px
     * right of the label: HP = red strip (0, 192) as long as max HP, the green strip (0, 176) over it as long as HP; MP = strip (160, 176) as
     * long as max MP, strip (160, 160) over it as long as MP (the same strips as the roster, src/ui.c) */
#define BAR_LEN(v) ((v) < 0 ? 0 : (v) > 150 ? 150 : (v))
    w95_sheet_blit(dst, (SDL_Rect){0, 192, BAR_LEN(u->maxhp), 16}, px + 110, py + HUD_BAR_DY);
    w95_sheet_blit(dst, (SDL_Rect){0, 176, BAR_LEN(u->hp), 16}, px + 110, py + HUD_BAR_DY);
    w95_sheet_blit(dst, (SDL_Rect){160, 176, BAR_LEN(u->maxmp), 16}, px + 112, py + HUD_BAR_DY + 20);
    w95_sheet_blit(dst, (SDL_Rect){160, 160, BAR_LEN(u->mp), 16}, px + 112, py + HUD_BAR_DY + 20);
#undef BAR_LEN
}

void bui_exp_dialog(SDL_Surface *dst, int gain, int pct_from, int pct_to, float t, int lvl)
{
    const int X = 160, Y = 300;
    int dl_was = g_dl_on;
    if (dl_was && !dl_msg_new("exp"))
        g_dl_on = 0; /* the original draws the box once, the port every frame */
    game_draw_frame(dst, X, Y, 19, 4);
    char buf[64];
    snprintf(buf, sizeof buf, UI_D_EXP, gain);
    if (g_dl_on)
        dl_text_as(X + 0x10, Y + 0x14, (const uint8_t *)UI_D_EXP, (int)strlen(UI_D_EXP)); /* the exe logs its format string */
    game_text(dst, X + 0x10, Y + 0x14 - 3, buf);
    if (lvl > 0) {
        snprintf(buf, sizeof buf, UI_D_LVUP, lvl);
        game_text(dst, X + 0x10, Y + 0x28 - 3, buf);
    }
    g_dl_on = dl_was;
    /* meter: 300 px = 100 % of the level (3 px per percent); the part up to the animated value is bright */
    int bx = X + 0x14, by = Y + 0x40 + 2;
    float p = pct_from + (pct_to - pct_from) * (t < 0 ? 0 : t > 1 ? 1 : t);
    int fill = (int)(p * 3.f);
    if (fill > 300)
        fill = 300;
    bar(dst, bx, by, 300, BAR_TRACK);
    bar(dst, bx, by, fill, BAR_FILL);
}

void bui_turn_arrows(SDL_Surface *dst, Field *f, int cx, int cy, int sel)
{
    static const char *dirn[4] = {"SOUTH", "EAST", "WEST", "NORTH"};
    if (!f->system)
        return;
    for (int d = 0; d < 4; d++) {
        char nm[32];
        snprintf(nm, sizeof nm, "%sTURN_%s", d == sel ? "S." : "", dirn[d]);
        int ai = apd_find_anim(f->system, nm);
        if (ai < 0)
            continue;
        const ApdAnim *an = &f->system->anims[ai];
        for (int k = 0; k < an->nentries; k++)
            apd_draw_pattern(f->system, an->entries[k].pattern, dst, cx, cy, 0);
    }
}

/* ---------------------------------------------------------------------- */
/* Win95 look                                                                */
/* ---------------------------------------------------------------------- */

#define C_FACE 0xC0C0C0u
#define C_WHITE 0xFFFFFFu
#define C_LIGHT 0xC0C0C0u /* the 3D light grey (DFDFDF) of the original's 256-colour screen is the face grey C0C0C0 (captured: window and box outer edges) */
#define C_SHADOW 0x808080u
#define C_BLACK 0x000000u
#define C_NAVY 0x000080u

/* raised 2-px edge (menus, buttons, windows): outer light / black, inner white / grey */
void w95_bevel(SDL_Surface *d, SDL_Rect r, int sunken)
{
    uilog_rect(sunken ? 2 : 1, r.x, r.y, r.w, r.h);
    uint32_t tl0 = sunken ? C_SHADOW : C_LIGHT, br0 = sunken ? C_WHITE : C_BLACK;
    uint32_t tl1 = sunken ? C_BLACK : C_WHITE, br1 = sunken ? C_LIGHT : C_SHADOW;
    fillr(d, r.x, r.y, r.w - 1, 1, tl0);
    fillr(d, r.x, r.y, 1, r.h - 1, tl0);
    fillr(d, r.x, r.y + r.h - 1, r.w, 1, br0);
    fillr(d, r.x + r.w - 1, r.y, 1, r.h, br0);
    fillr(d, r.x + 1, r.y + 1, r.w - 3, 1, tl1);
    fillr(d, r.x + 1, r.y + 1, 1, r.h - 3, tl1);
    fillr(d, r.x + 1, r.y + r.h - 2, r.w - 2, 1, br1);
    fillr(d, r.x + r.w - 2, r.y + 1, 1, r.h - 2, br1);
}

void w95_window(SDL_Surface *d, SDL_Rect o, const char *title)
{
    w95_window_cap(d, o, title, 11, 1);
}

void w95_window_cap(SDL_Surface *d, SDL_Rect o, const char *title, int size, int bold)
{
    uilog_rect(0, o.x, o.y, o.w, o.h);
    fillr(d, o.x, o.y, o.w, o.h, C_FACE);
    fillr(d, o.x, o.y, o.w - 1, 1, C_LIGHT);
    fillr(d, o.x, o.y, 1, o.h - 1, C_LIGHT);
    fillr(d, o.x + 1, o.y + 1, o.w - 3, 1, C_WHITE);
    fillr(d, o.x + 1, o.y + 1, 1, o.h - 3, C_WHITE);
    fillr(d, o.x, o.y + o.h - 1, o.w, 1, C_BLACK);
    fillr(d, o.x + o.w - 1, o.y, 1, o.h, C_BLACK);
    fillr(d, o.x + 1, o.y + o.h - 2, o.w - 2, 1, C_SHADOW);
    fillr(d, o.x + o.w - 2, o.y + 1, 1, o.h - 2, C_SHADOW);
    fillr(d, o.x + 3, o.y + 3, o.w - 6, 18, C_NAVY);
    { /* the caption font is the 11 px bold bitmap face (synthetic bold = the glyph drawn twice, 1 px apart) */
        TextStyle st = text_style_default();
        st.size = size;
        st.ui = 1;
        st.color = C_WHITE;
        st.effect = TEXT_PLAIN;
        text_draw(d, o.x + 5, o.y + 6, (const uint8_t *)title, (int)strlen(title), &st);
        if (bold)
            text_draw(d, o.x + 6, o.y + 6, (const uint8_t *)title, (int)strlen(title), &st);
    }
}

/* BMP/WALL.BMP is the sheet of the original's dialog art: (0,0,320,80) the list background, (0,80,320,80) the same in
 * blue (selected row), (0,160,154,16) / (160,192,154,16) bar frames, 16 x 16 element icons from y = 208 (fire, ice,
 * wind, earth, light, dark). Colour key = palette index 5. */
static SDL_Surface *wall_sheet(void)
{
    static SDL_Surface *sh;
    if (!sh) {
        SDL_Surface *raw = video_load_bmp("BMP/WALL.BMP");
        if (raw) {
            sh = video_to_argb(raw, 5);
            SDL_FreeSurface(raw);
            if (sh)
                SDL_SetSurfaceBlendMode(sh, SDL_BLENDMODE_BLEND);
        }
    }
    return sh;
}

static int w95_item_icon_cell(int item, int fs2)
{
    /* type word +0x2e: 0 = the lowest set bit of the class mask (+0x36), 1 = cell 9, else +0x32 + 9. The mask loop
     * runs to 9 in FS1 (0x438953) and to 8 in FS2 (0x4406a3), so a mask-less equipment item is cell 9 / 8. */
    int type = item_w(item, 0x2e);
    if (type == 1)
        return 9;
    if (type != 0)
        return item_w(item, 0x32) + 9;
    int lim = fs2 ? 8 : 9, k = 0;
    while (k < lim && !(item_w(item, 0x36) & (1 << k)))
        k++;
    return k;
}

void w95_item_icon(SDL_Surface *d, int item, int fs2, int x, int y)
{
    if (item <= 0 || item >= item_count())
        return;
    int c = w95_item_icon_cell(item, fs2);
    w95_sheet_blit(d, (SDL_Rect){16 * (c % 20), 224 + 16 * (c / 20), 16, 16}, x, y);
}

void w95_sheet_blit(SDL_Surface *d, SDL_Rect src, int x, int y)
{
    SDL_Surface *sh = wall_sheet();
    if (!sh)
        return;
    SDL_Rect dr = {x, y, 0, 0};
    SDL_BlitSurface(sh, &src, d, &dr);
}

static void wall_tiles_at(SDL_Surface *d, SDL_Rect r, int sheet_y, int oy)
{
    SDL_Surface *sh = wall_sheet();
    if (!sh) {
        fillr(d, r.x, r.y, r.w, r.h, sheet_y ? 0x74B8FCu : 0xE0E0E0u);
        return;
    }
    SDL_Rect clip;
    SDL_GetClipRect(d, &clip);
    SDL_SetClipRect(d, &r);
    int y0 = r.y - (((r.y - oy) % 80) + 80) % 80; /* the tile grid starts at oy, the first tile row that reaches r */
    for (int y = y0; y < r.y + r.h; y += 80)
        for (int x = r.x; x < r.x + r.w; x += 320) {
            SDL_Rect src = {0, sheet_y, 320, 80}, dr = {x, y, 0, 0};
            SDL_BlitSurface(sh, &src, d, &dr);
        }
    SDL_SetClipRect(d, &clip);
}

static void wall_tiles(SDL_Surface *d, SDL_Rect r, int sheet_y) { wall_tiles_at(d, r, sheet_y, r.y); }
void w95_wall(SDL_Surface *d, SDL_Rect r) { wall_tiles(d, r, 0); }
void w95_wall_sel(SDL_Surface *d, SDL_Rect r) { wall_tiles(d, r, 80); }
/* the texture of a scrolling list: the tile grid moves with the content (tile rows start at oy), as the original's owner-draw rows do */
void w95_wall_at(SDL_Surface *d, SDL_Rect r, int oy) { wall_tiles_at(d, r, 0, oy); }
void w95_wall_sel_at(SDL_Surface *d, SDL_Rect r, int oy) { wall_tiles_at(d, r, 80, oy); }

void bui_bar(SDL_Surface *d, int x, int y, int w, int kind)
{
    const uint32_t *c[4] = {HP_GREEN, HP_RED, BAR_TRACK, BAR_FILL};
    bar(d, x, y, w, c[kind & 3]);
}

/* ---- popup menu ------------------------------------------------------------------------------------------ */

#define PI_MAX 16
#define PL_MAX 5 /* popup lists: 0 main, 1 magic, 2 items, 3 system, 4 FS2 display (the 4th sub-menu of the FS2 menu) */
typedef struct {
    char text[64], accel[24];
    int id, flags, sub;
    int ul; /* byte offset of the accelerator letter in text, -1 none */
} PItem;
typedef struct {
    PItem it[PI_MAX];
    int n;
    SDL_Rect box;
    int ry[PI_MAX]; /* row top (screen) */
    int rh[PI_MAX];
    int accel_x;
} PList;
struct W95Popup {
    PList l[PL_MAX];
    int x, y;
    int open;  /* sub-menu list currently shown (0 none) */
    int hot[PL_MAX]; /* highlighted row per list, -1 none */
    int focus; /* list that has the keyboard focus */
    int minw;  /* minimum width of the main list (the action popup is wide, the cast confirmation is not) */
};

W95Popup *w95_popup_new(void)
{
    W95Popup *p = calloc(1, sizeof *p);
    p->minw = 150;
    for (int i = 0; i < PL_MAX; i++)
        p->hot[i] = -1;
    return p;
}

void w95_popup_free(W95Popup *p) { free(p); }

void w95_popup_origin(const W95Popup *p, int *x, int *y)
{
    *x = p->x;
    *y = p->y;
}

void w95_popup_set_minw(W95Popup *p, int w) { p->minw = w; }

void w95_popup_add(W95Popup *p, int list, const char *text, const char *accel, int id, int flags, int sub)
{
    PList *l = &p->l[list];
    if (l->n >= PI_MAX)
        return;
    PItem *it = &l->it[l->n++];
    memset(it, 0, sizeof *it);
    it->ul = -1;
    int o = 0;
    for (const char *c = text; *c && o < 62; c++) {
        if (*c == '&' && c[1]) {
            it->ul = o;
            continue;
        }
        it->text[o++] = *c;
    }
    if (accel)
        snprintf(it->accel, sizeof it->accel, "%s", accel);
    it->id = id;
    it->flags = flags;
    it->sub = sub;
}

static void layout(W95Popup *p, int which, int x, int y)
{
    PList *l = &p->l[which];
    int tw = 0, aw = 0, has_sub = 0, h = 0;
    for (int i = 0; i < l->n; i++) {
        int w = w95_text_w(l->it[i].text);
        if (w > tw)
            tw = w;
        w = w95_text_w(l->it[i].accel);
        if (w > aw)
            aw = w;
        has_sub |= l->it[i].sub > 0;
        l->rh[i] = (l->it[i].flags & W95_SEP) ? 9 : 18;
        h += l->rh[i];
    }
    /* measured on the original (V22, town + battle popups, 3 menus): text at +24; with an accelerator column the box is 24 + text + 8 + accel + 22,
     * without one 24 + text + 24 (the room of the sub-menu arrow) */
    int w = aw ? 24 + tw + 8 + aw + 22 : 24 + tw + 24;
    (void)has_sub;
    if (which == 0 && w < p->minw)
        w = p->minw;
    l->box.x = x;
    l->box.y = y;
    l->box.w = w;
    l->box.h = h + 6;
    l->accel_x = x + 24 + tw + 8;
    int yy = y + 3;
    for (int i = 0; i < l->n; i++) {
        l->ry[i] = yy;
        yy += l->rh[i];
    }
}

static void relayout(W95Popup *p)
{
    layout(p, 0, p->x, p->y);
    for (int s = 1; s < PL_MAX; s++) {
        if (!p->l[s].n)
            continue;
        int row = -1;
        for (int i = 0; i < p->l[0].n; i++)
            if (p->l[0].it[i].sub == s)
                row = i;
        int y = row >= 0 ? p->l[0].ry[row] - 3 : p->y;
        int x = p->l[0].box.x + p->l[0].box.w - 6; /* V22: the sub-menu overlaps its parent by 6 px (measured) */
        layout(p, s, x, y);
        if (x + p->l[s].box.w > 640) { /* no room on the right: open to the left of the parent */
            x = p->l[0].box.x - p->l[s].box.w + 6;
            layout(p, s, x, y);
        }
        if (y + p->l[s].box.h > 480)
            layout(p, s, p->l[s].box.x, 480 - p->l[s].box.h);
    }
}

void w95_popup_open(W95Popup *p, int x, int y)
{
    layout(p, 0, 0, 0);
    int w = p->l[0].box.w, h = p->l[0].box.h;
    if (x + w > 640)
        x = 640 - w;
    if (y + h > 480)
        y = 480 - h;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    p->x = x;
    p->y = y;
    p->open = 0;
    p->focus = 0;
    for (int i = 0; i < PL_MAX; i++)
        p->hot[i] = -1;
    relayout(p);
}

static int row_at(const PList *l, int x, int y)
{
    if (x < l->box.x + 3 || x >= l->box.x + l->box.w - 3)
        return -1;
    for (int i = 0; i < l->n; i++)
        if (y >= l->ry[i] && y < l->ry[i] + l->rh[i])
            return (l->it[i].flags & W95_SEP) ? -1 : i;
    return -1;
}

static int in_box(const PList *l, int x, int y)
{
    return x >= l->box.x && y >= l->box.y && x < l->box.x + l->box.w && y < l->box.y + l->box.h;
}

int w95_popup_mouse(W95Popup *p, int x, int y, int button, int *id)
{
    int over = -1, row = -1;
    for (int s = PL_MAX - 1; s >= 0; s--) { /* every list: the FS2 display sub-menu is list 4 */
        if (s && s != p->open)
            continue;
        if (in_box(&p->l[s], x, y)) {
            over = s;
            row = row_at(&p->l[s], x, y);
            break;
        }
    }
    if (button == 0) {
        if (over < 0)
            return 1;
        p->focus = over;
        p->hot[over] = row;
        if (over == 0 && row >= 0) {
            const PItem *it = &p->l[0].it[row];
            p->open = it->sub > 0 && !(it->flags & W95_GREY) ? it->sub : 0;
            if (p->open)
                p->hot[p->open] = -1;
        }
        return 1;
    }
    if (over < 0)
        return 3; /* click outside: dismissed */
    if (button == 3 && row < 0)
        return 1;
    if (row < 0)
        return 1;
    const PItem *it = &p->l[over].it[row];
    if (it->flags & W95_GREY)
        return 1;
    if (it->sub > 0) {
        p->open = it->sub;
        return 1;
    }
    *id = it->id;
    return 2;
}

int w95_popup_key(W95Popup *p, SDL_Keycode key, int *id)
{
    PList *l = &p->l[p->focus];
    int dir = key == SDLK_DOWN ? 1 : key == SDLK_UP ? -1 : 0;
    if (dir) {
        int r = p->hot[p->focus];
        for (int k = 0; k < l->n; k++) {
            r = (r + dir + l->n) % l->n;
            if (!(l->it[r].flags & W95_SEP))
                break;
        }
        p->hot[p->focus] = r;
        if (p->focus == 0)
            p->open = 0;
        return 1;
    }
    if (key == SDLK_RIGHT && p->focus == 0 && p->hot[0] >= 0 && p->l[0].it[p->hot[0]].sub > 0 &&
        !(p->l[0].it[p->hot[0]].flags & W95_GREY)) {
        p->open = p->l[0].it[p->hot[0]].sub;
        p->focus = p->open;
        p->hot[p->open] = 0;
        return 1;
    }
    if (key == SDLK_LEFT && p->focus > 0) {
        p->focus = 0;
        p->open = 0;
        return 1;
    }
    if (key == SDLK_RETURN || key == SDLK_SPACE) {
        int r = p->hot[p->focus];
        if (r < 0)
            return 1;
        const PItem *it = &l->it[r];
        if (it->flags & W95_GREY)
            return 1;
        if (it->sub > 0) {
            p->open = it->sub;
            p->focus = p->open;
            p->hot[p->open] = 0;
            return 1;
        }
        *id = it->id;
        return 2;
    }
    if (key >= SDLK_a && key <= SDLK_z) { /* the underlined letter of an item chooses it */
        int hits = 0, next = -1;
        for (int k = 1; k <= l->n; k++) { /* from the row after the highlighted one */
            int i = (p->hot[p->focus] + k + l->n) % l->n;
            const PItem *it = &l->it[i];
            if (it->ul >= 0 && tolower((unsigned char)it->text[it->ul]) == (int)key && !(it->flags & (W95_GREY | W95_SEP)) &&
                it->sub == 0) {
                if (next < 0)
                    next = i;
                hits++;
            }
        }
        if (hits == 1) {
            *id = l->it[next].id;
            return 2;
        }
        if (hits > 1) /* a letter shared by several items only moves the highlight, as Windows does (FS1's sale question: both are S) */
            p->hot[p->focus] = next;
        return 1;
    }
    if (key == SDLK_ESCAPE) {
        if (p->focus > 0) {
            p->focus = 0;
            p->open = 0;
            return 1;
        }
        return 3;
    }
    return 1;
}

static void draw_list(const W95Popup *p, int which, SDL_Surface *d)
{
    const PList *l = &p->l[which];
    fillr(d, l->box.x, l->box.y, l->box.w, l->box.h, C_FACE);
    w95_bevel(d, l->box, 0);
    /* V22: the 256-colour screen has no 3D light grey (DFDFDF): the popup's outer top / left edge shows the face grey (measured) */
    fillr(d, l->box.x, l->box.y, l->box.w - 1, 1, C_FACE);
    fillr(d, l->box.x, l->box.y, 1, l->box.h - 1, C_FACE);
    for (int i = 0; i < l->n; i++) {
        const PItem *it = &l->it[i];
        int ry = l->ry[i], rh = l->rh[i];
        int x0 = l->box.x + 3, w = l->box.w - 6;
        if (it->flags & W95_SEP) {
            fillr(d, x0, ry + 3, w, 1, C_SHADOW); /* V25: measured on the FS1 popup: the groove sits 1 px higher */
            fillr(d, x0, ry + 4, w, 1, C_WHITE);
            continue;
        }
        uilog_rect(1, x0, ry, w, rh); /* test hook: the row holds its text, not the control the popup covers */
        int hot = p->hot[which] == i && !(it->flags & W95_GREY && 0);
        uint32_t col = C_BLACK;
        if (hot) {
            fillr(d, x0, ry, w, rh, C_NAVY);
            col = C_WHITE;
        }
        int tx = l->box.x + 24, ty = ry + 3; /* V22: the original's ink starts 3 px below the row top */
        if (it->flags & W95_GREY) {
            if (!hot) {
                w95_text(d, tx + 1, ty + 1, C_WHITE, it->text);
                w95_text(d, tx, ty, C_SHADOW, it->text);
            } else
                w95_text(d, tx, ty, C_SHADOW, it->text);
        } else
            w95_text(d, tx, ty, col, it->text);
        if (it->ul >= 0) { /* underline of the accelerator letter */
            char pre[64];
            snprintf(pre, sizeof pre, "%.*s", it->ul, it->text);
            char ch[4] = {0};
            int cl = ((unsigned char)it->text[it->ul] >= 0x80) ? 2 : 1;
            memcpy(ch, it->text + it->ul, (size_t)cl);
            int ux = tx + w95_text_w(pre);
            fillr(d, ux, ty + 11, w95_text_w(ch), 1, (it->flags & W95_GREY) ? C_SHADOW : col); /* V22: measured on the town popup */
        }
        if (it->accel[0]) {
            if (it->flags & W95_GREY && !hot)
                w95_text(d, l->accel_x + 1, ty + 1, C_WHITE, it->accel);
            w95_text(d, l->accel_x, ty, (it->flags & W95_GREY) ? C_SHADOW : col, it->accel);
        }
        if (it->flags & W95_CHECK) {
            /* V22: the check bitmap of the original (pixel dump of the greyed town popup item, row offset from the row top, x from the box) */
            static const unsigned char CHK[7][5] = {{15, 0, 0, 0, 0}, {14, 15, 0, 0, 0}, {9, 13, 14, 15, 0}, {9, 10, 12, 13, 14},
                                                    {9, 10, 11, 12, 13}, {10, 11, 12, 0, 0}, {11, 0, 0, 0, 0}};
            static const int CN[7] = {1, 2, 4, 5, 5, 3, 1};
            uint32_t cc = (it->flags & W95_GREY) ? C_SHADOW : col;
            for (int pass = (it->flags & W95_GREY) ? 1 : 0; pass >= 0; pass--)
                for (int r = 0; r < 7; r++)
                    for (int k = 0; k < CN[r]; k++)
                        fillr(d, l->box.x + CHK[r][k] + pass, ry + 5 + r + pass, 1, 1, pass ? C_WHITE : cc);
        }
        if (it->sub > 0) { /* right arrow */
            /* the standard Windows menu arrow, 4 columns of 7 / 5 / 3 / 1 rows (captured F8 popup: x 487..490, y 265..271 for the row at 261) */
            int ax = l->box.x + l->box.w - 13, ay = ry + 4;
            uint32_t ac = (it->flags & W95_GREY) ? C_SHADOW : col;
            for (int k = 0; k < 4; k++)
                fillr(d, ax + k, ay + k, 1, 7 - 2 * k, ac);
        }
    }
}

void w95_popup_draw(const W95Popup *p, SDL_Surface *dst)
{
    draw_list(p, 0, dst);
    if (p->open)
        draw_list(p, p->open, dst);
}

/* ---- yes / no dialog (resource 126, FS.EXE 0x43df4a) ------------------------------------------------------- */

static const SDL_Rect DLG = {203, 172, 233, 108}; /* captured (FS1 / FS2 F10, F12): y 172..279, title bar 175..192 */

/* FS2 dialog 163 (a '+' question): 107 x 39 du, no icon, the text across the whole width, the buttons at 5,20 and 57,20 du (44 x 16) */
static const SDL_Rect DLG_SMALL = {237, 184, 166, 83};

SDL_Rect w95_dialog_button_k(int small, int which)
{
    if (small) {
        SDL_Rect r = {DLG_SMALL.x + 11 + which * 78, DLG_SMALL.y + 52, 66, 24};
        return r;
    }
    SDL_Rect r = {DLG.x + 75 + which * 78, DLG.y + 70, 66, 24}; /* captured: 是 x 278..343, 否 356..421, y 242..265 */
    return r;
}

SDL_Rect w95_dialog_button(int which) { return w95_dialog_button_k(0, which); }

void w95_dialog_draw(SDL_Surface *dst, const char *title, const char *text, int focus, int pressed)
{
    w95_dialog_draw_k(dst, title, text, focus, pressed, 0);
}

/* --selftest-input registry: the buttons of the Yes / No box drawn since bui_test_clear() */
static SDL_Rect g_dlg_btn[2];
static int g_dlg_btn_n;
void bui_test_clear(void) { g_dlg_btn_n = 0; }
int bui_test_dialog_buttons(SDL_Rect out[2])
{
    if (g_dlg_btn_n) {
        out[0] = g_dlg_btn[0];
        out[1] = g_dlg_btn[1];
    }
    return g_dlg_btn_n;
}

void w95_dialog_draw_k(SDL_Surface *dst, const char *title, const char *text, int focus, int pressed, int small)
{
    g_dlg_btn[0] = w95_dialog_button_k(small, 0);
    g_dlg_btn[1] = w95_dialog_button_k(small, 1);
    g_dlg_btn_n = 2;
    const SDL_Rect DLG = small ? DLG_SMALL : (SDL_Rect){203, 172, 233, 108};
    static SDL_Surface *what;
    if (!what) {
        SDL_Surface *raw = video_load_bmp("BMP/WHAT.BMP");
        if (raw) {
            what = video_to_argb(raw, 7);
            SDL_FreeSurface(raw);
        }
    }
    w95_window_cap(dst, DLG, title, 11, 0); /* a message box: the caption is not bold */
    fillr(dst, DLG.x, DLG.y, DLG.w - 1, 1, C_FACE); /* and its outer top / left edge is the face grey, not the light grey */
    fillr(dst, DLG.x, DLG.y, 1, DLG.h - 1, C_FACE);
    if (what && !small) {
        SDL_Rect dr = {DLG.x + 12, DLG.y + 28, 0, 0}; /* captured: FS1 ink y 201..269 */
        SDL_BlitSurface(what, NULL, dst, &dr);
    }
    /* the text is centred on the line of the longest one, 「您確定要結束回合嗎？」 (x 290..405); the shorter FS1 quit question
     * starts at 302 (captured) */
    /* static 1058 is SS_CENTER, 96 x 16 du: a '\n' text (the save list's questions) puts each line centred, 12 px apart */
    for (int ln = 0; text && *text; ln++) {
        char line[128];
        const char *nl = strchr(text, '\n');
        size_t n = nl ? (size_t)(nl - text) : strlen(text);
        if (n >= sizeof line)
            n = sizeof line - 1;
        memcpy(line, text, n);
        line[n] = 0;
        if (small) /* static 0,6 104 x 8 du, SS_CENTER */
            w95_text(dst, DLG.x + 3 + 78 - w95_text_w(line) / 2, DLG.y + 31 + ln * 12, C_BLACK, line);
        else
            w95_text(dst, DLG.x + 87 + (w95_text_w(UI_D_ENDTURN) - w95_text_w(line)) / 2, DLG.y + 36 + ln * 12, C_BLACK, line);
        text = nl ? nl + 1 : text + n;
    }
    static const char *lbl[2] = {UI_D_YES "(Y)", UI_D_NO "(N)"};
    for (int b = 0; b < 2; b++) {
        SDL_Rect r = w95_dialog_button_k(small, b);
        int pr = pressed == b, fo = focus == b;
        int x0 = r.x, y0 = r.y, x1 = r.x + r.w - 1, y1 = r.y + r.h - 1;
        /* captured original (FS1 / FS2 dialog 126, F10 / F12, before and after Tab): a raised button; the focused one gets a
         * 1 px black frame ON its own outline and the bevel moves 1 px in; only a held mouse button sinks it */
        fillr(dst, r.x, r.y, r.w, r.h, C_FACE);
        if (fo || pr) {
            fillr(dst, x0, y0, r.w, 1, C_BLACK);
            fillr(dst, x0, y1, r.w, 1, C_BLACK);
            fillr(dst, x0, y0, 1, r.h, C_BLACK);
            fillr(dst, x1, y0, 1, r.h, C_BLACK);
            x0++, y0++, x1--, y1--;
        }
        if (pr) { /* held: a grey line inside the frame */
            fillr(dst, x0, y0, x1 - x0 + 1, 1, C_SHADOW);
            fillr(dst, x0, y1, x1 - x0 + 1, 1, C_SHADOW);
            fillr(dst, x0, y0, 1, y1 - y0 + 1, C_SHADOW);
            fillr(dst, x1, y0, 1, y1 - y0 + 1, C_SHADOW);
        } else {
            fillr(dst, x0, y0, x1 - x0, 1, C_WHITE);          /* white top / left */
            fillr(dst, x0, y0, 1, y1 - y0, C_WHITE);
            fillr(dst, x0, y1, x1 - x0 + 1, 1, C_BLACK);      /* black bottom / right, grey inside it */
            fillr(dst, x1, y0, 1, y1 - y0 + 1, C_BLACK);
            fillr(dst, x0 + 1, y1 - 1, x1 - x0 - 1, 1, C_SHADOW);
            fillr(dst, x1 - 1, y0 + 1, 1, y1 - y0 - 1, C_SHADOW);
        }
        /* recaptured 2026-12-10 (original, FS1 end-turn box and the overwrite ask, focused or not): the left button's first column x 278 is face grey, its
         * black focus frame has no left column and the unfocused bevel's white left edge is gone too (the message's static text control overlaps it) */
        if (b == 0)
            fillr(dst, r.x, r.y, 1, r.h, C_FACE);
        int tw = w95_text_w(lbl[b]);
        int tx = r.x + (r.w - tw) / 2 + pr, ty = r.y + 5 + pr;
        w95_text(dst, tx, ty, C_BLACK, lbl[b]);
        /* underlined hot key: the letter in brackets, on its last ink row (as the popup menus, V22) */
        int lw = w95_text_w("(Y)"), ux = tx + tw - lw + w95_text_w("(");
        fillr(dst, ux, ty + 11, w95_text_w("N") + 1, 1, C_BLACK); /* 9 px from x 391 for (N), captured (state9_confirm) */
        if (focus == b) { /* dotted focus rectangle (r.x + 4 .. r.x + w - 5, r.y + 4 .. r.y + h - 5): the dots where the offset
                           * from the button's corner, dx + dy, is odd (captured) */
            int fx0 = r.x + 4, fy0 = r.y + 4, fx1 = r.x + r.w - 5, fy1 = r.y + r.h - 5;
            for (int x = fx0; x <= fx1; x++) {
                if ((x - r.x + fy0 - r.y) & 1)
                    fillr(dst, x, fy0, 1, 1, C_BLACK);
                if ((x - r.x + fy1 - r.y) & 1)
                    fillr(dst, x, fy1, 1, 1, C_BLACK);
            }
            for (int y = fy0; y <= fy1; y++) {
                if ((fx0 - r.x + y - r.y) & 1)
                    fillr(dst, fx0, y, 1, 1, C_BLACK);
                if ((fx1 - r.x + y - r.y) & 1)
                    fillr(dst, fx1, y, 1, 1, C_BLACK);
            }
        }
    }
}

int w95_popup_find(const W95Popup *p, int id, int *list, SDL_Rect *r)
{
    for (int s = 0; s < PL_MAX; s++)
        for (int i = 0; i < p->l[s].n; i++)
            if (p->l[s].it[i].id == id && id != 0 && !(p->l[s].it[i].flags & W95_SEP)) {
                const PList *l = &p->l[s];
                *list = s;
                *r = (SDL_Rect){l->box.x + 3, l->ry[i], l->box.w - 6, l->rh[i]};
                return 1;
            }
    return 0;
}

int w95_popup_items(const W95Popup *p, W95TestItem *out, int max)
{
    int n = 0;
    for (int s = 0; s < PL_MAX; s++) {
        const PList *l = &p->l[s];
        for (int i = 0; i < l->n && n < max; i++) {
            if (l->it[i].flags & W95_SEP)
                continue;
            out[n].list = s;
            out[n].rect = (SDL_Rect){l->box.x + 3, l->ry[i], l->box.w - 6, l->rh[i]};
            out[n].grey = (l->it[i].flags & W95_GREY) != 0;
            out[n].sub = l->it[i].sub;
            out[n].id = l->it[i].id;
            snprintf(out[n].text, sizeof out[n].text, "%s", l->it[i].text);
            n++;
        }
    }
    return n;
}

unsigned w95_popup_sig(const W95Popup *p) { return p ? (unsigned)(p->open * 4 + p->focus + 1) : 0; }

int w95_popup_parent_rect(const W95Popup *p, int list, SDL_Rect *r)
{
    const PList *l = &p->l[0];
    for (int i = 0; i < l->n; i++)
        if (l->it[i].sub == list) {
            *r = (SDL_Rect){l->box.x + 3, l->ry[i], l->box.w - 6, l->rh[i]};
            return 1;
        }
    return 0;
}

/* ---- test hook (tools/uiflow): the popup's items and hit rectangles as JSON ------------------------------------- */
static int pd_str(char *o, size_t cap, const char *t)
{
    size_t n = 0;
    for (; *t && n + 8 < cap; t++) {
        unsigned char c = (unsigned char)*t;
        if (c == '"' || c == '\\')
            n += (size_t)snprintf(o + n, cap - n, "\\%c", c);
        else if (c < 0x20)
            o[n++] = ' ';
        else if (c >= 0x80)
            n += (size_t)snprintf(o + n, cap - n, "\\u%04x", c);
        else
            o[n++] = (char)c;
    }
    o[n] = 0;
    return (int)n;
}

int w95_popup_dump(const W95Popup *p, char *buf, size_t cap)
{
    size_t n = 0;
    n += (size_t)snprintf(buf + n, cap - n, "{\"x\":%d,\"y\":%d,\"open\":%d,\"focus\":%d,\"hot\":[%d,%d,%d,%d,%d],\"lists\":[", p->x, p->y,
                          p->open, p->focus, p->hot[0], p->hot[1], p->hot[2], p->hot[3], p->hot[4]);
    for (int s = 0; s < PL_MAX; s++) {
        const PList *l = &p->l[s];
        n += (size_t)snprintf(buf + n, cap - n, "%s{\"n\":%d,\"shown\":%d,\"box\":[%d,%d,%d,%d],\"items\":[", s ? "," : "", l->n,
                              s == 0 || s == p->open, l->box.x, l->box.y, l->box.w, l->box.h);
        for (int i = 0; i < l->n && n + 400 < cap; i++) {
            char t[200], a[100];
            pd_str(t, sizeof t, l->it[i].text);
            pd_str(a, sizeof a, l->it[i].accel);
            n += (size_t)snprintf(buf + n, cap - n, "%s{\"t\":\"%s\",\"a\":\"%s\",\"id\":%d,\"fl\":%d,\"sub\":%d,\"r\":[%d,%d,%d,%d]}",
                                  i ? "," : "", t, a, l->it[i].id, l->it[i].flags, l->it[i].sub, l->box.x + 3, l->ry[i], l->box.w - 6,
                                  l->rh[i]);
        }
        n += (size_t)snprintf(buf + n, cap - n, "]}");
    }
    n += (size_t)snprintf(buf + n, cap - n, "]}");
    return (int)n;
}
