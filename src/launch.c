/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Launch settings dialog. FS.EXE shows dialog 156 before its window exists (WinMain 0x421bbe, proc 0x4217e1):
 * three radio groups 全畫面顯示 ON/OFF (1092/1093), 使用音源 MIDI/CD-DA (1090/1091), 效果音 ON/OFF (1094/1095), a
 * read-only hint box (1096) that shows the help text of the group that got the focus (全畫面 / 音源: the
 * port's own text; 效果音: FS1 0x44de58 / FS2 0x45f398, read from the user's FS.EXE), 確定 and 取消 (取消 ends the program).
 * Layout: the FS1 template in dialog units (143 x 107, MS Sans-like 9 pt face: 1 DLU = 1.5 px). FS2's extra
 * Direct-X row (硬碟機 / 模擬) is not shown: the port has no DirectDraw mode. */
#include "launch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "bui.h"
#include "exe.h"
#include "text.h"
#include "ui_strings.h"
#include "video.h"

#define C_FACE 0xC0C0C0u
#define C_WHITE 0xFFFFFFu
#define C_LIGHT 0xDFDFDFu
#define C_SHADOW 0x808080u
#define C_BLACK 0x000000u

#define DX(v) ((v) * 3 / 2)
#define DY(v) ((v) * 3 / 2)
#define CLI_W DX(143)
#define CLI_H DY(107)
#define CAP_H 21 /* 3 px frame + 18 px caption (w95_window_cap) */
#define WIN_W (CLI_W + 6)
#define WIN_H (CLI_H + CAP_H + 3)

enum { G_FULL, G_MUSIC, G_SFX, G_N };
enum { F_OK = G_N, F_CANCEL, F_N }; /* focus: a group (its checked radio) or a button */

typedef struct {
    Config cfg;
    int game, focus, hint; /* hint: group whose text is shown, G_N FS2's opening text, -1 none */
    int press;             /* held with the mouse: F_OK / F_CANCEL, PRESS_RADIO + g * 2 + k for a radio, -1 none */
    int ox, oy;            /* top-left of the client area on the screen */
} Launch;

static void fill(SDL_Surface *d, int x, int y, int w, int h, uint32_t rgb)
{
    SDL_Rect r = {x, y, w, h};
    SDL_FillRect(d, &r, 0xFF000000u | rgb);
}

/* radio x (dialog units) of choice k (0 / 1) in group g; the template's two columns */
static SDL_Rect radio_rect(const Launch *L, int g, int k)
{
    static const int ry[G_N] = {8, 24, 40};
    static const int rw[G_N][2] = {{27, 31}, {31, 43}, {27, 31}};
    return (SDL_Rect){L->ox + DX(k ? 96 : 60), L->oy + DY(ry[g]), DX(rw[g][k]), DY(10)};
}

static SDL_Rect button_rect(const Launch *L, int b)
{
    return (SDL_Rect){L->ox + DX(b ? 78 : 14), L->oy + DY(88), DX(50), DY(14)};
}

/* value of group g as choice 0 / 1 (left / right column) */
static int group_get(const Config *c, int g)
{
    if (g == G_FULL)
        return !c->fullscreen;
    if (g == G_MUSIC)
        return c->music == MUSIC_CD;
    return !c->sfx;
}

static int choice_ok(const Config *c, int g, int k)
{
    if (g != G_MUSIC)
        return 1;
    return config_music_ok(c, k ? MUSIC_CD : MUSIC_MIDI);
}

static void group_set(Config *c, int g, int k)
{
    if (!choice_ok(c, g, k))
        return;
    if (g == G_FULL)
        c->fullscreen = !k;
    else if (g == G_MUSIC)
        c->music = k ? MUSIC_CD : MUSIC_MIDI;
    else
        c->sfx = !k;
}

static void text_at(SDL_Surface *d, int x, int y, int enabled, const char *s)
{
    if (!enabled) /* Win95 grey text: white emboss 1 px down-right, grey on top */
        w95_text(d, x + 1, y + 1, C_WHITE, s);
    w95_text(d, x, y, enabled ? C_BLACK : C_SHADOW, s);
}

static void focus_rect(SDL_Surface *d, SDL_Rect r)
{
    for (int x = r.x; x < r.x + r.w; x += 2) {
        fill(d, x, r.y, 1, 1, C_BLACK);
        fill(d, x, r.y + r.h - 1, 1, 1, C_BLACK);
    }
    for (int y = r.y; y < r.y + r.h; y += 2) {
        fill(d, r.x, y, 1, 1, C_BLACK);
        fill(d, r.x + r.w - 1, y, 1, 1, C_BLACK);
    }
}

/* 12 x 12 Win95 radio: grey / white outer ring, black / light inner ring, white well, 4 px dot */
static void radio(SDL_Surface *d, int x, int y, int checked, int enabled)
{
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 12; i++) {
            float dx = i - 5.5f, dy = j - 5.5f, r2 = dx * dx + dy * dy;
            int tl = i + j < 11;
            uint32_t col;
            if (r2 >= 36.0f)
                continue;
            else if (r2 >= 25.0f)
                col = tl ? C_SHADOW : C_WHITE;
            else if (r2 >= 16.0f)
                col = tl ? C_BLACK : C_LIGHT;
            else if (checked && r2 < 4.0f)
                col = enabled ? C_BLACK : C_SHADOW;
            else
                col = enabled ? C_WHITE : C_FACE;
            fill(d, x + i, y + j, 1, 1, col);
        }
}

static const char *hint_text(int game, int g)
{
    /* 全畫面 / 音源: the port's own wording (F4, window size, CUE/BIN search); 效果音: the original's text */
    static char own[2][400];
    if (g == G_FULL || g == G_MUSIC) {
        char *b = own[g == G_MUSIC];
        if (!b[0])
            snprintf(b, sizeof own[0], "%s\n%s", g == G_FULL ? UI_L_HINT_FULL1 : UI_L_HINT_MUSIC1,
                     g == G_FULL ? UI_L_HINT_FULL2 : UI_L_HINT_MUSIC2);
        return b;
    }
    static const uint32_t va[2][G_N] = {{0x44dde4, 0x44de1c, 0x44de58}, {0x45f328, 0x45f360, 0x45f398}}; /* [2] used */
    size_t n = 0;
    /* G_N: FS2's opening text 「請指定動作環境」 (0x45f3e0, 0x42962c) */
    const uint8_t *p = exe_va(g == G_N ? 0x45f3e0u : va[game == 2][g], &n);
    if (!p || n < 4 || !memchr(p, 0, n < 300 ? n : 300))
        return NULL;
    return (const char *)p;
}

static void draw(const Launch *L, SDL_Surface *d)
{
    SDL_FillRect(d, NULL, 0xFF000000u);
    w95_window(d, (SDL_Rect){L->ox - 3, L->oy - CAP_H, WIN_W, WIN_H}, L->game == 2 ? UI_L_TITLE2 : UI_L_TITLE);
    static const char *lbl[G_N] = {UI_OPT_FULLSCREEN, UI_L_MUSIC, UI_OPT_SFX};
    static const char *cho[G_N][2] = {{"ON", "OFF"}, {"MIDI", "CD-DA"}, {"ON", "OFF"}};
    for (int g = 0; g < G_N; g++) {
        SDL_Rect r0 = radio_rect(L, g, 0);
        w95_text(d, L->ox + DX(8), r0.y + 1, C_BLACK, lbl[g]);
        int v = group_get(&L->cfg, g);
        for (int k = 0; k < 2; k++) {
            SDL_Rect r = radio_rect(L, g, k);
            int en = choice_ok(&L->cfg, g, k);
            radio(d, r.x, r.y + (r.h - 12) / 2, v == k, en);
            text_at(d, r.x + 16, r.y + 1, en, cho[g][k]);
            if (L->focus == g && v == k)
                focus_rect(d, (SDL_Rect){r.x + 14, r.y, w95_text_w(cho[g][k]) + 4, r.h});
        }
    }
    /* hint box 1096: read-only multi-line edit, sunken client edge */
    SDL_Rect hb = {L->ox + DX(8), L->oy + DY(56), DX(128), DY(28)};
    w95_bevel(d, hb, 1);
    if (L->hint >= 0) {
        /* the multi-line edit wraps at its width (Big5: a lead byte >= 0x81 starts a 2-byte character) */
        const unsigned char *s = (const unsigned char *)hint_text(L->game, L->hint);
        int line = 0, maxw = hb.w - 8;
        char buf[200];
        size_t n = 0;
        while (s && line < 3) {
            int brk = *s == 0 || *s == '\r' || *s == '\n';
            size_t cl = brk ? 0 : (*s >= 0x81 && s[1]) ? 2 : 1;
            if (!brk && n + cl < sizeof buf) {
                memcpy(buf + n, s, cl);
                buf[n + cl] = 0;
                if (w95_text_w(buf) > maxw && n > 0)
                    brk = 1;
            }
            if (brk) {
                buf[n] = 0;
                w95_text(d, hb.x + 4, hb.y + 3 + line * 12, C_BLACK, buf);
                line++;
                n = 0;
                if (*s == 0)
                    break;
                if (*s == '\r' || *s == '\n') {
                    s += (s[0] == '\r' && s[1] == '\n') ? 2 : 1;
                }
                continue;
            }
            n += cl;
            s += cl;
        }
    }
    static const char *bl[2] = {UI_OK, UI_CANCEL};
    for (int b = 0; b < 2; b++) {
        SDL_Rect r = button_rect(L, b);
        int def = b == 0 ? L->focus != F_CANCEL : L->focus == F_CANCEL; /* the default push button gets the black ring */
        int pr = L->press == F_OK + b;
        if (def)
            fill(d, r.x - 1, r.y - 1, r.w + 2, r.h + 2, C_BLACK);
        fill(d, r.x, r.y, r.w, r.h, C_FACE);
        w95_bevel(d, r, pr);
        int tw = w95_text_w(bl[b]);
        w95_text(d, r.x + (r.w - tw) / 2 + pr, r.y + (r.h - 12) / 2 + pr, C_BLACK, bl[b]);
        if (L->focus == F_OK + b)
            focus_rect(d, (SDL_Rect){r.x + 4, r.y + 4, r.w - 8, r.h - 8});
    }
}

static int inside(SDL_Rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

#define PRESS_RADIO 100

/* the hit box of radio k of group g: the circle and its text */
static SDL_Rect radio_hit(const Launch *L, int g, int k)
{
    SDL_Rect r = radio_rect(L, g, k);
    r.w = 16 + w95_text_w(g == G_MUSIC ? (k ? "CD-DA" : "MIDI") : (k ? "OFF" : "ON")) + 4;
    return r;
}

static void set_focus(Launch *L, int f)
{
    L->focus = f;
    /* the proc sets 1096 from the focused control: a radio's group text, an empty text on 確定 / 取消 (FS1 0x421a17, FS2 0x42962c) */
    L->hint = f < G_N ? f : -1;
}

int launch_dialog(Config *c, int game)
{
    Launch L;
    memset(&L, 0, sizeof L);
    L.cfg = *c;
    L.game = game;
    L.focus = F_OK; /* WM_INITDIALOG returns TRUE: the first tab stop, 確定 */
    L.hint = game == 2 ? G_N : -1; /* FS2 opens with 「請指定動作環境」, FS1 with an empty box */
    L.press = -1;
    L.ox = (SCREEN_W - CLI_W) / 2;
    L.oy = (SCREEN_H - CLI_H + CAP_H) / 2;
    exe_load();
    const char *shot = SDL_getenv("FARLAND_LAUNCH_SHOT"); /* test aid: draw, save the frame, then take OK */
    if (shot && SDL_getenv("FARLAND_LAUNCH_FOCUS"))
        set_focus(&L, atoi(SDL_getenv("FARLAND_LAUNCH_FOCUS")));
    int result = -1;
    while (result < 0) {
        SDL_Event e;
        while (result < 0 && SDL_PollEvent(&e)) {
            video_map_event(&e);
            switch (e.type) {
            case SDL_QUIT:
                result = 0;
                break;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                case SDLK_ESCAPE:
                    result = 0;
                    break;
                case SDLK_RETURN:
                case SDLK_KP_ENTER:
                    result = L.focus != F_CANCEL;
                    break;
                case SDLK_SPACE:
                    if (L.focus >= G_N)
                        result = L.focus == F_OK;
                    break;
                case SDLK_TAB:
                    set_focus(&L, (L.focus + ((e.key.keysym.mod & KMOD_SHIFT) ? F_N - 1 : 1)) % F_N);
                    break;
                case SDLK_UP:
                case SDLK_DOWN:
                    set_focus(&L, L.focus >= G_N ? (e.key.keysym.sym == SDLK_UP ? G_SFX : G_FULL)
                                                 : (L.focus + (e.key.keysym.sym == SDLK_UP ? G_N - 1 : 1)) % G_N);
                    break;
                case SDLK_LEFT:
                case SDLK_RIGHT:
                    if (L.focus < G_N)
                        group_set(&L.cfg, L.focus, e.key.keysym.sym == SDLK_RIGHT);
                    else
                        set_focus(&L, e.key.keysym.sym == SDLK_RIGHT ? F_CANCEL : F_OK);
                    break;
                default:
                    break;
                }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.button != SDL_BUTTON_LEFT)
                    break;
                /* a radio takes the focus at the press and is checked at the release over it (BN_CLICKED) */
                for (int g = 0; g < G_N; g++)
                    for (int k = 0; k < 2; k++)
                        if (inside(radio_hit(&L, g, k), e.button.x, e.button.y) && choice_ok(&L.cfg, g, k)) {
                            L.press = PRESS_RADIO + g * 2 + k;
                            set_focus(&L, g);
                        }
                for (int b = 0; b < 2; b++)
                    if (inside(button_rect(&L, b), e.button.x, e.button.y)) {
                        L.press = F_OK + b;
                        set_focus(&L, F_OK + b);
                    }
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.button == SDL_BUTTON_LEFT && L.press >= PRESS_RADIO) {
                    int g = (L.press - PRESS_RADIO) / 2, k = (L.press - PRESS_RADIO) % 2;
                    if (inside(radio_hit(&L, g, k), e.button.x, e.button.y))
                        group_set(&L.cfg, g, k);
                    L.press = -1;
                } else if (e.button.button == SDL_BUTTON_LEFT && L.press >= 0) {
                    if (inside(button_rect(&L, L.press - F_OK), e.button.x, e.button.y))
                        result = L.press == F_OK;
                    L.press = -1;
                }
                break;
            default:
                break;
            }
        }
        draw(&L, video_screen());
        video_present(256);
        if (shot) {
            video_save(shot);
            result = 1;
        }
        SDL_Delay(10);
    }
    if (result)
        *c = L.cfg;
    return result;
}
