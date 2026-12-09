/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* F11 options screen. See options.h. Visual style copied from ui.c. */
#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bui.h"
#include "text.h"
#include "ui_strings.h"

#define COL_TEXT 0xE8E8D0u
#define COL_DIM 0x808070u
#define COL_GOLD 0xFFDD66u
#define COL_SHADOW 0x201010u
#define COL_HI 0x3050B0u

enum { R_MUSIC, R_SFX, R_VMASTER, R_VBGM, R_VVOICE, R_VSFX, R_FULL, R_SCALE, R_CURSOR, R_SWAP, R_NOZOOM, R_NOPAL, R_NOFX,
       R_SKIPF, R_SKIPE, R_SEE, R_QUICK, R_EXP2, R_COUNT };
enum { B_OK = R_COUNT, B_CANCEL, N_FOCUS };
enum { K_CHOICE, K_TOGGLE, K_SLIDER };

#define PX 96
#define PY 6
#define PW 448
#define PH 468
#define ROW_Y0 46
#define ROW_H 20
#define LBL_X 124
#define CTL_X 340
#define SL_W 120

struct OptionsScreen {
    Config *cfg, orig;
    char path[512];
    OptionsApply apply;
    void *ud;
    int cur, done, result, drag;
    int press; /* push button held by the left mouse button: 1 = OK, 2 = Cancel (acts on the release over the same button) */
    int mx, my;
};

static SDL_Rect mkr(int x, int y, int w, int h)
{
    SDL_Rect r = {x, y, w, h};
    return r;
}

static int inr(const SDL_Rect *r, int x, int y)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

static void fill_alpha(SDL_Surface *d, SDL_Rect r, uint32_t rgb, int a)
{
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.x + r.w > d->w) r.w = d->w - r.x;
    if (r.y + r.h > d->h) r.h = d->h - r.y;
    if (r.w <= 0 || r.h <= 0)
        return;
    int sr = (rgb >> 16) & 255, sg = (rgb >> 8) & 255, sb = rgb & 255;
    for (int y = r.y; y < r.y + r.h; y++) {
        uint32_t *p = (uint32_t *)((uint8_t *)d->pixels + (size_t)y * d->pitch) + r.x;
        for (int x = 0; x < r.w; x++, p++) {
            uint32_t v = *p;
            int da = v >> 24, db = v & 255, dg = (v >> 8) & 255, dr = (v >> 16) & 255;
            int ao = a + da * (255 - a) / 255;
            if (ao <= 0)
                continue;
            int wd = da * (255 - a) / 255;
            int rr = (sr * a + dr * wd) / ao, gg = (sg * a + dg * wd) / ao, bb = (sb * a + db * wd) / ao;
            *p = ((uint32_t)ao << 24) | ((uint32_t)rr << 16) | ((uint32_t)gg << 8) | (uint32_t)bb;
        }
    }
}

static TextStyle tstyle(uint32_t col)
{
    TextStyle st = text_style_default();
    st.size = 16;
    st.color = col;
    st.effect = TEXT_SHADOW;
    st.effect_color = COL_SHADOW;
    return st;
}

static int tw(const char *s)
{
    TextStyle st = tstyle(COL_TEXT);
    return text_measure((const uint8_t *)s, (int)strlen(s), &st, NULL);
}

static void T(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    TextStyle st = tstyle(col);
    text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

static void Tc(SDL_Surface *d, SDL_Rect r, uint32_t col, const char *s)
{
    T(d, r.x + (r.w - tw(s)) / 2, r.y + (r.h - 16) / 2 - 1, col, s);
}

static void panel_a(SDL_Surface *d, int x, int y, int w, int h, int a)
{
    int wc = (w + 15) / 16 - 2, hc = (h - 8 + 15) / 16 - 2;
    if (wc < 1) wc = 1;
    if (hc < 1) hc = 1;
    fill_alpha(d, mkr(x + 6, y + 6, (wc + 2) * 16 - 12, (hc + 2) * 16 + 8 - 12), 0x000058u, a);
    game_draw_frame(d, x - 2, y - 2, wc, hc);
}

static void button(SDL_Surface *d, SDL_Rect r, const char *label, int hot)
{
    fill_alpha(d, r, hot ? COL_HI : 0x101830u, hot ? 230 : 200);
    SDL_Rect b[4] = {mkr(r.x, r.y, r.w, 1), mkr(r.x, r.y + r.h - 1, r.w, 1), mkr(r.x, r.y, 1, r.h),
                     mkr(r.x + r.w - 1, r.y, 1, r.h)};
    for (int i = 0; i < 4; i++)
        fill_alpha(d, b[i], 0xB8C0E8u, 255);
    Tc(d, r, COL_TEXT, label);
}

/* ------------------------------------------------------------------ rows */

static int row_kind(int r)
{
    if (r == R_MUSIC || r == R_SCALE || r == R_CURSOR)
        return K_CHOICE;
    if (r >= R_VMASTER && r <= R_VSFX)
        return K_SLIDER;
    return K_TOGGLE;
}

static const char *row_label(int r)
{
    switch (r) {
    case R_MUSIC: return UI_OPT_MUSIC;
    case R_SFX: return UI_OPT_SFX;
    case R_VMASTER: return UI_OPT_VOL_MASTER;
    case R_VBGM: return UI_OPT_VOL_BGM;
    case R_VVOICE: return UI_OPT_VOL_VOICE;
    case R_VSFX: return UI_OPT_VOL_SFX;
    case R_FULL: return UI_OPT_FULLSCREEN;
    case R_SCALE: return UI_OPT_SCALE;
    case R_CURSOR: return UI_OPT_CURSOR;
    case R_SWAP: return UI_OPT_SWAP;
    case R_NOZOOM: return UI_OPT_NOZOOM;
    case R_NOPAL: return UI_OPT_NOPAL;
    case R_NOFX: return UI_OPT_NOFX;
    case R_SKIPF: return UI_OPT_SKIP_FRIEND;
    case R_SEE: return UI_OPT_SEETHRU;
    case R_QUICK: return UI_OPT_QUICKSAVE;
    case R_EXP2: return UI_OPT_EXP2;
    default: return UI_OPT_SKIP_ENEMY;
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
    default: return &c->skip_battle_anim_enemy;
    }
}

/* FS1's dialog 109 has no 1015 「即使被障礙物遮住也看得見」 (only FS2 0x41cc62): the row is left out and the rows below move up */
static int g_no_see;
static int row_hidden(int r) { return g_no_see && r == R_SEE; }
static SDL_Rect row_rect(int r) { return mkr(PX + 14, ROW_Y0 + (r - (g_no_see && r > R_SEE)) * ROW_H, PW - 28, ROW_H); }
static SDL_Rect slider_rect(int r) { return mkr(CTL_X, ROW_Y0 + r * ROW_H + 7, SL_W, 10); }
static SDL_Rect ok_rect(void) { return mkr(PX + 90, ROW_Y0 + (R_COUNT - g_no_see) * ROW_H + 6, 100, 28); }
static SDL_Rect cancel_rect(void) { return mkr(PX + PW - 90 - 100, ROW_Y0 + (R_COUNT - g_no_see) * ROW_H + 6, 100, 28); }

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
    default:
        if (r == R_MUSIC) { /* only the sources that were found (the port's rule, see config.c fit_music) */
            for (int i = 0; i < 3; i++) {
                *v = (*v + (dir < 0 ? 2 : 1)) % 3;
                if (config_music_ok(s->cfg, *v))
                    break;
            }
        }
        else {
            int n = r == R_CURSOR ? 10 : 4;
            *v = (*v - 1 + (dir < 0 ? -1 : 1) + n) % n + 1;
        }
        break;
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
    s->mx = s->my = -1;
    g_no_see = cfg->game != 2;
    return s;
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
            s->cur = (s->cur + N_FOCUS - 1) % N_FOCUS;
            if (row_hidden(s->cur))
                s->cur--;
            break;
        case SDLK_DOWN:
        case SDLK_TAB:
            s->cur = (s->cur + 1) % N_FOCUS;
            if (row_hidden(s->cur))
                s->cur++;
            break;
        case SDLK_LEFT:
            if (s->cur < R_COUNT)
                adjust(s, s->cur, -1);
            else
                s->cur = B_OK;
            break;
        case SDLK_RIGHT:
            if (s->cur < R_COUNT)
                adjust(s, s->cur, 1);
            else
                s->cur = B_CANCEL;
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            if (s->cur == B_OK || (s->cur < R_COUNT && e->key.keysym.sym != SDLK_SPACE && row_kind(s->cur) == K_SLIDER))
                finish_ok(s);
            else if (s->cur == B_CANCEL)
                finish_cancel(s);
            else if (row_kind(s->cur) != K_SLIDER)
                adjust(s, s->cur, 1);
            else
                finish_ok(s);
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
        s->mx = e->motion.x;
        s->my = e->motion.y;
        if (s->drag > 0)
            set_slider_from_x(s, s->drag - 1, s->mx);
        else {
            for (int r = 0; r < R_COUNT; r++) {
                if (row_hidden(r))
                    continue;
                SDL_Rect rr = row_rect(r);
                if (inr(&rr, s->mx, s->my))
                    s->cur = r;
            }
            SDL_Rect ok = ok_rect(), ca = cancel_rect();
            if (inr(&ok, s->mx, s->my)) s->cur = B_OK;
            if (inr(&ca, s->mx, s->my)) s->cur = B_CANCEL;
        }
    } else if (e->type == SDL_MOUSEBUTTONUP) {
        s->drag = 0;
        if (e->button.button == SDL_BUTTON_LEFT && s->press) {
            int k = s->press;
            SDL_Rect r = k == 1 ? ok_rect() : cancel_rect();
            s->press = 0;
            if (inr(&r, e->button.x, e->button.y)) {
                s->cur = k == 1 ? B_OK : B_CANCEL;
                if (k == 1)
                    finish_ok(s);
                else
                    finish_cancel(s);
            }
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        s->mx = x;
        s->my = y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            finish_cancel(s);
            return 1;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return 1;
        SDL_Rect ok = ok_rect(), ca = cancel_rect();
        s->press = 0;
        if (inr(&ok, x, y)) {
            s->cur = B_OK;
            s->press = 1;
            return 1;
        }
        if (inr(&ca, x, y)) {
            s->cur = B_CANCEL;
            s->press = 2;
            return 1;
        }
        for (int r = 0; r < R_COUNT; r++) {
            if (row_hidden(r))
                continue;
            SDL_Rect rr = row_rect(r);
            if (!inr(&rr, x, y))
                continue;
            s->cur = r;
            if (row_kind(r) == K_SLIDER) {
                SDL_Rect sl = slider_rect(r);
                sl.x -= 6; sl.w += 12; sl.y -= 6; sl.h += 12;
                if (inr(&sl, x, y)) {
                    s->drag = r + 1;
                    set_slider_from_x(s, r, x);
                }
            } else
                adjust(s, r, 1);
        }
    }
    return 1;
}

void options_update(OptionsScreen *s, Uint32 now)
{
    (void)s;
    (void)now;
}

void options_draw(OptionsScreen *s, SDL_Surface *d, Uint32 now)
{
    (void)now;
    fill_alpha(d, mkr(0, 0, d->w, d->h), 0x000000u, 120);
    panel_a(d, PX, PY, PW, PH, 235);
    {
        const char *t = UI_OPT_TITLE;
        T(d, PX + (PW - tw(t)) / 2, PY + 20, COL_GOLD, t);
    }
    for (int r = 0; r < R_COUNT; r++) {
        if (row_hidden(r))
            continue;
        SDL_Rect rr = row_rect(r);
        if (s->cur == r)
            fill_alpha(d, rr, COL_HI, 170);
        int y = rr.y + (ROW_H - 16) / 2 - 1;
        T(d, LBL_X, y, COL_TEXT, row_label(r));
        if (row_mnemonic(r)) { /* the mnemonic as the template writes it: (X), its letter underlined */
            char m[8];
            snprintf(m, sizeof m, "(%c)", row_mnemonic(r));
            int mx = LBL_X + tw(row_label(r));
            T(d, mx, y, COL_TEXT, m);
            int lx = mx + tw("("), lw = tw(m + 1) - tw(")");
            fill_alpha(d, mkr(lx, y + 18, lw, 1), COL_TEXT, 255);
        }
        int v = *row_int(s->cfg, r);
        char b[32];
        switch (row_kind(r)) {
        case K_TOGGLE:
            T(d, CTL_X, y, v ? COL_GOLD : COL_DIM, v ? "ON" : "OFF");
            break;
        case K_CHOICE:
            if (r == R_MUSIC)
                T(d, CTL_X, y, v == MUSIC_OFF ? COL_DIM : COL_GOLD,
                  v == MUSIC_CD ? "CD-DA" : v == MUSIC_MIDI ? "MIDI" : UI_OPT_MUSIC_OFF);
            else {
                snprintf(b, sizeof b, "x%d", v);
                T(d, CTL_X, y, COL_GOLD, b);
            }
            break;
        default: {
            SDL_Rect sl = slider_rect(r);
            fill_alpha(d, sl, 0x000000u, 160);
            fill_alpha(d, mkr(sl.x, sl.y, sl.w * v / 100, sl.h), s->cur == r ? 0xB8C0E8u : 0x7088D0u, 230);
            SDL_Rect fr[4] = {mkr(sl.x - 1, sl.y - 1, sl.w + 2, 1), mkr(sl.x - 1, sl.y + sl.h, sl.w + 2, 1),
                              mkr(sl.x - 1, sl.y - 1, 1, sl.h + 2), mkr(sl.x + sl.w, sl.y - 1, 1, sl.h + 2)};
            for (int i = 0; i < 4; i++)
                fill_alpha(d, fr[i], 0xB8C0E8u, 255);
            snprintf(b, sizeof b, "%3d", v);
            T(d, sl.x + sl.w + 12, y, COL_TEXT, b);
            break;
        }
        }
    }
    button(d, ok_rect(), UI_OK, s->cur == B_OK);
    button(d, cancel_rect(), UI_CANCEL, s->cur == B_CANCEL);
    {
        const char *h = UI_OPT_HINT;
        T(d, PX + (PW - tw(h)) / 2, PY + PH - 26, COL_DIM, h);
    }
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
