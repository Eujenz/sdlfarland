/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* F11 options screen, drawn as the original's grey Win95 dialog 109. See options.h. */
#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bui.h"
#include "text.h"
#include "trace.h"
#include "ui_strings.h"

#define C_FACE 0xC0C0C0u
#define C_WHITE 0xFFFFFFu
#define C_SHADOW 0x808080u
#define C_BLACK 0x000000u

/* Layout: the original's dialog 109 (environment settings) pixel for pixel at the top left (1 dialog unit = 1.5 px); the rows that only the
 * port has follow in group boxes of the same style, below it and in a second column. The order is the Tab order. */
enum { R_SWAP, R_NOZOOM, R_NOPAL, R_NOFX, R_SEE, R_SKIPF, R_SKIPE, R_MUSIC, /* dialog 109 */
       R_QUICK, R_EXP2, R_HERO, R_SFX, R_VMASTER, R_VBGM, R_VVOICE, R_VSFX, R_FULL, R_SCALE, R_CURSOR, R_COUNT };
enum { B_OK = R_COUNT, B_CANCEL, N_FOCUS };
enum { K_TOGGLE, K_RADIO, K_SPIN, K_SLIDER };

#define DU(v) (((v) * 3 + 1) / 2)
#define COL_W 207  /* client width of dialog 109 (138 du) */
#define WIN_W (COL_W * 2 - 3 + 6)
#define ROW_H 18   /* row step of the port's own group in the left column */
#define GRP_TOP 18 /* first row below a group box's top, as in the template */
#define SL_X 66    /* slider / spin field, from the row's left edge */
#define SL_W 78

/* what the left mouse button holds (acts on the release over the same control) */
enum { P_NONE, P_OK, P_CANCEL, P_TOGGLE, P_RADIO = P_TOGGLE + R_COUNT, P_SPIN = P_RADIO + 3, P_END = P_SPIN + 2 * R_COUNT };

struct OptionsScreen {
    Config *cfg, orig;
    char path[512];
    OptionsApply apply;
    void *ud;
    int cur, done, result, drag;
    int press, over; /* P_*; the mouse is over the held control */
};

static const int MUSIC_OF[3] = {MUSIC_MIDI, MUSIC_CD, MUSIC_OFF};
static const char *const MUSIC_NAME[3] = {"MIDI", "CD-DA", UI_OPT_MUSIC_OFF};

static SDL_Rect mkr(int x, int y, int w, int h)
{
    SDL_Rect r = {x, y, w, h};
    return r;
}

static int inr(const SDL_Rect *r, int x, int y)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

static void fill(SDL_Surface *d, int x, int y, int w, int h, uint32_t rgb)
{
    SDL_Rect r = {x, y, w, h};
    SDL_FillRect(d, &r, 0xFF000000u | rgb);
}

/* ------------------------------------------------------------------ rows */

static int row_kind(int r)
{
    if (r == R_MUSIC)
        return K_RADIO;
    if (r == R_SCALE || r == R_CURSOR)
        return K_SPIN;
    if (r >= R_VMASTER && r <= R_VSFX)
        return K_SLIDER;
    return K_TOGGLE;
}

static const char *row_label(int r)
{
    switch (r) {
    case R_SFX: return UI_OPT_SFX;
    case R_VMASTER: return UI_OPT_VOL_MASTER;
    case R_VBGM: return UI_OPT_VOL_BGM;
    case R_VVOICE: return UI_OPT_VOL_VOICE;
    case R_VSFX: return UI_OPT_VOL_SFX;
    case R_FULL: return UI_OPT_FULLSCREEN;
    case R_SCALE: return UI_OPT_SCALE;
    case R_CURSOR: return UI_OPT_CURSOR;
    case R_SWAP: return UI_OPT_SWAP "(X)";
    case R_NOZOOM: return UI_OPT_NOZOOM "(Z)";
    case R_NOPAL: return UI_OPT_NOPAL "(P)";
    case R_NOFX: return UI_OPT_NOFX "(E)";
    case R_SEE: return UI_OPT_SEETHRU "(T)";
    case R_SKIPF: return UI_OPT_FRIEND;
    case R_SKIPE: return UI_OPT_ENEMY;
    case R_QUICK: return UI_OPT_QUICKSAVE;
    case R_EXP2: return UI_OPT_EXP2;
    case R_HERO: return UI_OPT_HERO;
    default: return "";
    }
}

static int *row_int(Config *c, int r)
{
    switch (r) {
    case R_MUSIC: return &c->music;
    case R_SFX: return &c->sfx;
    case R_VMASTER: return &c->master_volume;
    case R_VBGM: return &c->bgm_volume;
    case R_VVOICE: return &c->voice_volume;
    case R_VSFX: return &c->sfx_volume;
    case R_FULL: return &c->fullscreen;
    case R_SCALE: return &c->window_scale;
    case R_CURSOR: return &c->cursor_scale;
    case R_SWAP: return &c->swap_mouse;
    case R_NOZOOM: return &c->disable_zoom;
    case R_NOPAL: return &c->disable_palette_fx;
    case R_NOFX: return &c->disable_effect_anim;
    case R_SKIPF: return &c->skip_battle_anim_friend;
    case R_SEE: return &c->see_through;
    case R_QUICK: return &c->quick_save;
    case R_EXP2: return &c->exp_double;
    case R_HERO: return &c->hero_leon;
    default: return &c->skip_battle_anim_enemy;
    }
}

/* FS1's dialog 109 has no 1015 (see through obstacles, only FS2 0x41cc62); R_HERO renames FS1's hero, so FS2 leaves it out */
static int g_fs2;
static int row_hidden(int r) { return r == (g_fs2 ? R_HERO : R_SEE); }

/* group boxes, client coordinates: battle effects and music of dialog 109, then the port's own */
enum { G_BATTLE, G_MUSIC, G_GAME, G_SOUND, G_SCREEN, G_COUNT };
static int client_bottom(void) { return DU(g_fs2 ? 131 : 116) + 6 + GRP_TOP + (g_fs2 ? 2 : 3) * ROW_H + 4; }
static int right_step(void) { return (client_bottom() - 6 - 6 - 2 * (GRP_TOP + 4)) / 8; } /* the 5 + 3 rows fill the column's height */
static SDL_Rect group_box(int g)
{
    int y = DU(g_fs2 ? 131 : 116) + 6, b = client_bottom(), h = GRP_TOP + 5 * right_step() + 4;
    switch (g) {
    case G_BATTLE: return mkr(6, DU(g_fs2 ? 71 : 56), 192, 42);
    case G_MUSIC: return mkr(6, DU(g_fs2 ? 103 : 88), 192, 42);
    case G_GAME: return mkr(6, y, 192, b - y);
    case G_SOUND: return mkr(COL_W, 6, 192, h);
    default: return mkr(COL_W, 6 + h + 6, 192, b - 6 - h - 6);
    }
}

static SDL_Rect window_rect(void)
{
    int h = 22 + client_bottom() + 9 + 21 + 9 + 3;
    return mkr((640 - WIN_W) / 2, (480 - h) / 2, WIN_W, h);
}

static int cx0(void) { return window_rect().x + 3; }
static int cy0(void) { return window_rect().y + 22; }

/* top left of a row's control, screen coordinates (a 15 px high line, as the template's 10 du) */
static SDL_Point row_at(int r)
{
    int x, y;
    if (r <= R_SEE) {
        static const int ty[5] = {8, 20, 32, 44, 55};
        x = 12;
        y = DU(ty[r]);
    } else if (r == R_SKIPF || r == R_SKIPE) {
        x = DU(r == R_SKIPF ? 12 : 68);
        y = group_box(G_BATTLE).y + GRP_TOP;
    } else {
        int g = r == R_MUSIC ? G_MUSIC : r <= R_HERO ? G_GAME : r <= R_VSFX ? G_SOUND : G_SCREEN;
        int first = g == G_MUSIC ? R_MUSIC : g == G_GAME ? R_QUICK : g == G_SOUND ? R_SFX : R_FULL;
        int step = g == G_GAME ? ROW_H : right_step();
        SDL_Rect b = group_box(g);
        x = b.x + 12;
        y = b.y + GRP_TOP + (r - first) * step + (g == G_GAME ? 0 : (step - ROW_H) / 2);
        if (g == G_MUSIC)
            y = b.y + GRP_TOP;
    }
    return (SDL_Point){cx0() + x, cy0() + y};
}

/* box / circle and its text */
static SDL_Rect toggle_rect(int r)
{
    SDL_Point p = row_at(r);
    return mkr(p.x, p.y, 18 + w95_text_w(row_label(r)) + 2, 15);
}

static SDL_Rect radio_rect(int k)
{
    static const int rx[3] = {12, 68, 109}; /* MIDI and CD-DA as in the template, the port's "off" behind them */
    SDL_Point p = row_at(R_MUSIC);
    return mkr(cx0() + DU(rx[k]), p.y, 18 + w95_text_w(MUSIC_NAME[k]) + 2, 15);
}

static SDL_Rect slider_rect(int r) /* the groove's travel, the whole row high */
{
    SDL_Point p = row_at(r);
    return mkr(p.x + SL_X, p.y - 1, SL_W, 17);
}

static SDL_Rect spin_field(int r)
{
    SDL_Point p = row_at(r);
    return mkr(p.x + SL_X + 42, p.y - 2, 34, 18);
}

static SDL_Rect spin_button(int r, int k)
{
    SDL_Rect f = spin_field(r);
    return mkr(f.x + f.w + k * 16, f.y, 16, f.h);
}

static SDL_Rect push_rect(int k) /* 50 x 14 du, 63 du apart as in the template */
{
    SDL_Rect w = window_rect();
    return mkr(w.x + (w.w - 170) / 2 + k * 95, cy0() + client_bottom() + 9, 75, 21);
}
static SDL_Rect ok_rect(void) { return push_rect(0); }
static SDL_Rect cancel_rect(void) { return push_rect(1); }

/* P_* of the control under the mouse */
static int hit(const OptionsScreen *s, int x, int y)
{
    SDL_Rect q = ok_rect();
    if (inr(&q, x, y))
        return P_OK;
    q = cancel_rect();
    if (inr(&q, x, y))
        return P_CANCEL;
    for (int r = 0; r < R_COUNT; r++) {
        if (row_hidden(r))
            continue;
        if (row_kind(r) == K_TOGGLE) {
            q = toggle_rect(r);
            if (inr(&q, x, y))
                return P_TOGGLE + r;
        }
        for (int k = 0; k < 2 && row_kind(r) == K_SPIN; k++) {
            q = spin_button(r, k);
            if (inr(&q, x, y))
                return P_SPIN + r * 2 + k;
        }
    }
    for (int k = 0; k < 3; k++) {
        q = radio_rect(k);
        if (inr(&q, x, y) && config_music_ok(s->cfg, MUSIC_OF[k]))
            return P_RADIO + k;
    }
    return P_NONE;
}

static void changed(OptionsScreen *s)
{
    config_sanitize(s->cfg);
    if (s->apply)
        s->apply(s->cfg, s->ud);
}

static void adjust(OptionsScreen *s, int r, int dir)
{
    int *v = row_int(s->cfg, r);
    int old = *v;
    switch (row_kind(r)) {
    case K_TOGGLE:
        *v = !*v;
        break;
    case K_SLIDER:
        *v += dir * 5;
        break;
    case K_RADIO: { /* the next source that was found, no wrap (the port's rule, see config.c fit_music) */
        int k = 0;
        while (k < 2 && MUSIC_OF[k] != *v)
            k++;
        for (k += dir; k >= 0 && k < 3; k += dir)
            if (config_music_ok(s->cfg, MUSIC_OF[k])) {
                *v = MUSIC_OF[k];
                break;
            }
        break;
    }
    default: {
        int n = r == R_CURSOR ? 10 : 4;
        if (*v + dir >= 1 && *v + dir <= n)
            *v += dir;
        break;
    }
    }
    if (*v < 0 && row_kind(r) == K_SLIDER) *v = 0;
    if (*v > 100 && row_kind(r) == K_SLIDER) *v = 100;
    if (*v != old)
        changed(s);
}

static void set_slider_from_x(OptionsScreen *s, int r, int x)
{
    SDL_Rect sl = slider_rect(r);
    int v = (x - sl.x) * 100 / (sl.w - 1);
    v = v < 0 ? 0 : v > 100 ? 100 : (v + 2) / 5 * 5;
    int *p = row_int(s->cfg, r);
    if (*p != v) {
        *p = v;
        changed(s);
    }
}

/* dialog 109's mnemonics: 將左鍵改為右鍵(&X), 不執行縮放處理(&Z), 不執行色彩效果(&P), 不執行特殊效果(&E), FS2 即使被障礙物遮住也看得見(&T);
 * the dialog has no edit control, so the letter alone (or with Alt) clicks the check box */
static int row_mnemonic(int r)
{
    switch (r) {
    case R_SWAP: return 'X';
    case R_NOZOOM: return 'Z';
    case R_NOPAL: return 'P';
    case R_NOFX: return 'E';
    case R_SEE: return 'T';
    default: return 0;
    }
}

static void finish_ok(OptionsScreen *s)
{
    config_sanitize(s->cfg);
    if (s->path[0])
        config_save(s->cfg, s->path);
    s->done = 1;
    s->result = 1;
}

static void finish_cancel(OptionsScreen *s)
{
    *s->cfg = s->orig;
    if (s->apply)
        s->apply(s->cfg, s->ud);
    s->done = 1;
    s->result = 0;
}

/* ------------------------------------------------------------------ API */

OptionsScreen *options_open(Config *cfg, const char *save_path, OptionsApply apply, void *ud)
{
    OptionsScreen *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->cfg = cfg;
    s->orig = *cfg;
    if (save_path)
        snprintf(s->path, sizeof s->path, "%s", save_path);
    s->apply = apply;
    s->ud = ud;
    s->cur = B_OK; /* the first tab stop of the template */
    g_fs2 = cfg->game == 2;
    return s;
}

static void move_focus(OptionsScreen *s, int dir)
{
    do
        s->cur = (s->cur + dir + N_FOCUS) % N_FOCUS;
    while (row_hidden(s->cur));
}

int options_event(OptionsScreen *s, const SDL_Event *e)
{
    if (s->done)
        return 1;
    if (e->type == SDL_KEYDOWN) {
        switch (e->key.keysym.sym) {
        case SDLK_ESCAPE:
        case SDLK_F11:
            finish_cancel(s);
            break;
        case SDLK_UP:
            move_focus(s, -1);
            break;
        case SDLK_DOWN:
            move_focus(s, 1);
            break;
        case SDLK_TAB:
            move_focus(s, (e->key.keysym.mod & KMOD_SHIFT) ? -1 : 1);
            break;
        case SDLK_LEFT:
        case SDLK_RIGHT: {
            int dir = e->key.keysym.sym == SDLK_LEFT ? -1 : 1;
            if (s->cur >= R_COUNT)
                s->cur = dir < 0 ? B_OK : B_CANCEL;
            else if (s->cur == R_SKIPF || s->cur == R_SKIPE)
                s->cur = dir < 0 ? R_SKIPF : R_SKIPE;
            else if (row_kind(s->cur) != K_TOGGLE)
                adjust(s, s->cur, dir);
            break;
        }
        case SDLK_RETURN: /* the default button: the focused one, else OK */
        case SDLK_KP_ENTER:
            if (s->cur == B_CANCEL)
                finish_cancel(s);
            else
                finish_ok(s);
            break;
        case SDLK_SPACE:
            if (s->cur == B_OK)
                finish_ok(s);
            else if (s->cur == B_CANCEL)
                finish_cancel(s);
            else if (row_kind(s->cur) == K_TOGGLE)
                adjust(s, s->cur, 1);
            break;
        default: {
            SDL_Keycode k = e->key.keysym.sym;
            for (int r = 0; r < R_COUNT; r++)
                if (row_mnemonic(r) && !row_hidden(r) && k == SDLK_a + (row_mnemonic(r) - 'A')) {
                    s->cur = r;
                    adjust(s, r, 1);
                }
            break;
        }
        }
    } else if (e->type == SDL_MOUSEMOTION) {
        if (s->drag > 0)
            set_slider_from_x(s, s->drag - 1, e->motion.x);
        s->over = s->press && hit(s, e->motion.x, e->motion.y) == s->press;
    } else if (e->type == SDL_MOUSEBUTTONUP) {
        if (e->button.button != SDL_BUTTON_LEFT)
            return 1;
        int p = s->press;
        s->drag = s->press = 0;
        if (!p || hit(s, e->button.x, e->button.y) != p)
            return 1;
        if (p == P_OK)
            finish_ok(s);
        else if (p == P_CANCEL)
            finish_cancel(s);
        else if (p < P_RADIO)
            adjust(s, p - P_TOGGLE, 1);
        else if (p < P_SPIN && s->cfg->music != MUSIC_OF[p - P_RADIO]) {
            s->cfg->music = MUSIC_OF[p - P_RADIO];
            changed(s);
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            finish_cancel(s);
            return 1;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return 1;
        int p = s->press = hit(s, x, y);
        s->over = p != P_NONE;
        if (p == P_OK || p == P_CANCEL)
            s->cur = p == P_OK ? B_OK : B_CANCEL;
        else if (p >= P_SPIN) { /* an up-down control steps at the press */
            s->cur = (p - P_SPIN) / 2;
            adjust(s, s->cur, (p - P_SPIN) % 2 ? 1 : -1);
        } else if (p >= P_RADIO)
            s->cur = R_MUSIC;
        else if (p >= P_TOGGLE)
            s->cur = p - P_TOGGLE;
        for (int r = R_VMASTER; r <= R_VSFX && !p; r++) {
            SDL_Rect sl = slider_rect(r);
            sl.x -= 6;
            sl.w += 12;
            if (inr(&sl, x, y)) {
                s->cur = r;
                s->drag = r + 1;
                set_slider_from_x(s, r, x);
            }
        }
    }
    return 1;
}

void options_update(OptionsScreen *s, Uint32 now)
{
    (void)s;
    (void)now;
}

/* sunken 2 px well (check box, edit field): shadow / black top left, white / face bottom right */
static void well(SDL_Surface *d, SDL_Rect r, uint32_t in)
{
    fill(d, r.x, r.y, r.w, r.h, C_WHITE);
    fill(d, r.x, r.y, r.w - 1, r.h - 1, C_SHADOW);
    fill(d, r.x + 1, r.y + 1, r.w - 2, r.h - 2, C_FACE);
    fill(d, r.x + 1, r.y + 1, r.w - 3, r.h - 3, C_BLACK);
    fill(d, r.x + 2, r.y + 2, r.w - 4, r.h - 4, in);
}

/* dotted focus rectangle: dots where the offset from (ox, oy) is odd, as on the captured buttons (bui.c) */
static void focus_rect(SDL_Surface *d, SDL_Rect r, int ox, int oy)
{
    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++)
            if ((x == r.x || x == r.x + r.w - 1 || y == r.y || y == r.y + r.h - 1) && ((x - ox + y - oy) & 1))
                fill(d, x, y, 1, 1, C_BLACK);
}

static void check_box(SDL_Surface *d, int x, int y, int on, int held)
{
    static const char *const M[7] = {"......#", ".....##", "#...###", "##.###.", "#####..", ".###...", "..#...."};
    well(d, mkr(x, y, 13, 13), held ? C_FACE : C_WHITE);
    for (int j = 0; j < 7 && on; j++)
        for (int i = 0; i < 7; i++)
            if (M[j][i] == '#')
                fill(d, x + 3 + i, y + 3 + j, 1, 1, C_BLACK);
}

/* 12 x 12 radio button, pixel dump of the original's (FS1 dialog 109) */
static void radio(SDL_Surface *d, int x, int y, int on, int held)
{
    static const char *const M[12] = {"....ssss....", "..ss####ss..", ".s##wwww##w.", ".s#wwwwww.w.", "s#wwwddwww.w", "s#wwddddww.w",
                                      "s#wwddddww.w", "s#wwwddwww.w", ".s#wwwwww.w.", ".s..wwww..w.", "..ww....ww..", "....wwww...."};
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 12; i++) {
            char c = M[j][i];
            int in = i >= 2 && i <= 9 && j >= 2 && j <= 9;
            if (c == 'd')
                c = on ? '#' : 'w';
            uint32_t col = c == 's' ? C_SHADOW : c == '#' ? C_BLACK : c == 'w' ? (held && in ? C_FACE : C_WHITE) : C_FACE;
            fill(d, x + i, y + j, 1, 1, col);
        }
}

static void label(SDL_Surface *d, int x, int y, int enabled, const char *t)
{
    if (!enabled)
        w95_text(d, x + 1, y + 1, C_WHITE, t);
    w95_text(d, x, y, enabled ? C_BLACK : C_SHADOW, t);
}

static void group(SDL_Surface *d, int g, const char *t)
{
    SDL_Rect r = group_box(g);
    r.x += cx0();
    r.y += cy0() + 6;
    r.h -= 6;
    /* etched frame: white 1 px right / below the shadow line */
    fill(d, r.x + 1, r.y + 1, r.w - 1, 1, C_WHITE);
    fill(d, r.x + 1, r.y + 1, 1, r.h - 2, C_WHITE);
    fill(d, r.x, r.y + r.h - 1, r.w, 1, C_WHITE);
    fill(d, r.x + r.w - 1, r.y, 1, r.h, C_WHITE);
    fill(d, r.x, r.y, r.w - 1, 1, C_SHADOW);
    fill(d, r.x, r.y, 1, r.h - 1, C_SHADOW);
    fill(d, r.x, r.y + r.h - 2, r.w - 1, 1, C_SHADOW);
    fill(d, r.x + r.w - 2, r.y, 1, r.h - 1, C_SHADOW);
    fill(d, r.x + 7, r.y, w95_text_w(t) + 4, 2, C_FACE);
    w95_text(d, r.x + 9, r.y - 6, C_BLACK, t);
}

/* the template's push button: the default one has a black frame on its outline (captured) */
static void push_button(SDL_Surface *d, SDL_Rect r, const char *t, int def, int focus, int held)
{
    SDL_Rect q = r;
    uilog_rect(1, r.x, r.y, r.w, r.h);
    if (def) {
        fill(d, r.x, r.y, r.w, r.h, C_BLACK);
        q = mkr(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    }
    if (held) {
        fill(d, q.x, q.y, q.w, q.h, C_SHADOW);
        fill(d, q.x + 1, q.y + 1, q.w - 2, q.h - 2, C_FACE);
    } else {
        fill(d, q.x, q.y, q.w, q.h, C_BLACK);
        fill(d, q.x, q.y, q.w - 1, q.h - 1, C_WHITE);
        fill(d, q.x + 1, q.y + 1, q.w - 2, q.h - 2, C_SHADOW);
        fill(d, q.x + 1, q.y + 1, q.w - 3, q.h - 3, C_FACE);
    }
    w95_text(d, r.x + (r.w - w95_text_w(t)) / 2 + held, r.y + 5 + held, C_BLACK, t);
    if (focus)
        focus_rect(d, mkr(r.x + 4, r.y + 4, r.w - 8, r.h - 8), r.x, r.y);
}

void options_draw(OptionsScreen *s, SDL_Surface *d, Uint32 now)
{
    (void)now;
    char b[32];
    w95_window_cap(d, window_rect(), UI_OPT_TITLE, 12, 0);
    group(d, G_BATTLE, UI_OPT_SKIP_BATTLE);
    group(d, G_MUSIC, UI_OPT_MUSIC);
    group(d, G_GAME, UI_OPT_G_GAME);
    group(d, G_SOUND, UI_OPT_G_SOUND);
    group(d, G_SCREEN, UI_OPT_G_SCREEN);
    for (int r = 0; r < R_COUNT; r++) {
        if (row_hidden(r))
            continue;
        SDL_Point p = row_at(r);
        const char *t = row_label(r);
        int v = *row_int(s->cfg, r), kind = row_kind(r), tx = p.x + (kind == K_TOGGLE ? 18 : 0);
        if (kind == K_RADIO) {
            for (int k = 0; k < 3; k++) {
                SDL_Rect q = radio_rect(k);
                radio(d, q.x + 1, q.y + 1, v == MUSIC_OF[k], s->over && s->press == P_RADIO + k);
                label(d, q.x + 18, q.y + 1, config_music_ok(s->cfg, MUSIC_OF[k]), MUSIC_NAME[k]);
                if (s->cur == r && v == MUSIC_OF[k])
                    focus_rect(d, mkr(q.x + 16, q.y, q.w - 15, 15), q.x, q.y);
            }
            continue;
        }
        label(d, tx, p.y + 1, 1, t);
        if (s->cur == r)
            focus_rect(d, mkr(tx - 2, p.y, w95_text_w(t) + 4, 15), p.x, p.y);
        if (kind == K_TOGGLE) {
            check_box(d, p.x, p.y + 1, v, s->over && s->press == P_TOGGLE + r);
            if (row_mnemonic(r)) { /* the letter in the closing brackets is underlined */
                char m[4] = {(char)row_mnemonic(r), ')', 0, 0};
                int lx = tx + w95_text_w(t) - w95_text_w(m);
                m[1] = 0;
                fill(d, lx, p.y + 12, w95_text_w(m), 1, C_BLACK);
            }
        } else if (kind == K_SPIN) {
            SDL_Rect f = spin_field(r);
            uilog_rect(2, f.x, f.y, f.w, f.h);
            well(d, f, C_WHITE);
            snprintf(b, sizeof b, "x%d", v);
            w95_text(d, f.x + 6, f.y + 3, C_BLACK, b);
            for (int k = 0; k < 2; k++) {
                SDL_Rect q = spin_button(r, k);
                int held = s->over && s->press == P_SPIN + r * 2 + k;
                int en = k ? v < (r == R_CURSOR ? 10 : 4) : v > 1;
                fill(d, q.x, q.y, q.w, q.h, C_FACE);
                w95_bevel(d, q, held);
                for (int i = 0; i < 4; i++) /* arrow: columns of 1, 3, 5, 7 pixels */
                    fill(d, q.x + 6 + (k ? 3 - i : i) + held, q.y + 8 - i + held, 1, 2 * i + 1, en ? C_BLACK : C_SHADOW);
            }
        } else { /* trackbar: groove and thumb */
            SDL_Rect sl = slider_rect(r);
            well(d, mkr(sl.x - 4, sl.y + 6, sl.w + 8, 5), C_FACE);
            SDL_Rect th = mkr(sl.x + (sl.w - 1) * v / 100 - 4, sl.y, 9, sl.h);
            fill(d, th.x, th.y, th.w, th.h, C_FACE);
            w95_bevel(d, th, 0);
            snprintf(b, sizeof b, "%d", v);
            w95_text(d, p.x + 174 - w95_text_w(b), p.y + 1, C_BLACK, b);
        }
    }
    push_button(d, ok_rect(), UI_OK, s->cur != B_CANCEL, s->cur == B_OK, s->over && s->press == P_OK);
    push_button(d, cancel_rect(), UI_CANCEL, s->cur == B_CANCEL, s->cur == B_CANCEL, s->over && s->press == P_CANCEL);
}

/* --selftest-input: the OK / Cancel rectangles */
void options_test_buttons(SDL_Rect out[2])
{
    out[0] = ok_rect();
    out[1] = cancel_rect();
}

int options_done(const OptionsScreen *s, int *result)
{
    if (s->done && result)
        *result = s->result;
    return s->done;
}

void options_close(OptionsScreen *s)
{
    free(s);
}
