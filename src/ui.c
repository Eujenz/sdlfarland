/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Shop / roster / save-slot screens (docs/engine/system-ui.md 2.2, 4, 5). See ui.h. */
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apd.h"
#include "bui.h"
#include "desc_box.h"
#include "audio.h"
#include "exe.h"
#include "fs2.h"
#include "game.h"
#include "res.h"
#include "rules.h"
#include "save.h"
#include "text.h"
#include "ui_strings.h"
#include "video.h"

#define COL_TEXT 0xE8E8D0u
#define COL_DIM 0x808070u
#define COL_GOLD 0xFFDD66u
#define COL_SHADOW 0x201010u
#define COL_HI 0x3050B0u
#define RC_TEXT 0x000000u /* Win95 dialog text */
#define RC_DIM 0x808080u
static int g_push_size = 12; /* button font: 12 px in the 9 pt dialog 143, 13 px in the 10 pt shop dialog */
/* forward declarations of the Win95 helpers shared with the save dialog (defined below) */
static void frame95(SDL_Surface *d, SDL_Rect r, uint32_t tl0, uint32_t tl1, uint32_t br0, uint32_t br1);
static void push95(SDL_Surface *d, SDL_Rect r, const char *label, int enabled, int def);

/* Push buttons act like Windows': the press (left button down inside an enabled button) only draws the button sunken, the
 * command runs when the button is released inside the same button.  The buttons drawn by the last frame are registered by
 * push95 / win_button; ui_event takes the press and replays it as a click on the release. */
#define MAX_BTN 32
static SDL_Rect g_btn[MAX_BTN];
static int g_nbtn, g_draw_depth, g_modal_from; /* g_modal_from: first button of the modal box drawn over the screen (0 = none) */
static int g_child_from; /* first button of the modal child screen drawn over this one (--selftest-input) */
static SDL_Rect g_press_r;
static int g_press_on, g_press_replay, g_pmx, g_pmy;
static int btn_inside(const SDL_Rect *r, int x, int y)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}
static int btn_note(SDL_Rect r, int enabled)
{
    if (enabled && g_nbtn < MAX_BTN)
        g_btn[g_nbtn++] = r;
    return g_press_on && g_press_r.x == r.x && g_press_r.y == r.y && g_press_r.w == r.w && g_press_r.h == r.h &&
           btn_inside(&r, g_pmx, g_pmy);
}
static void sbar95(SDL_Surface *d, int x, int y, int h, int total, int vis, int top, int ax0, int ay0);


#define GOLD_MAX 999999
#define SHOP_ROWS 12 /* full rows of the 252 px list box (the 13th shows 8 px); FS2: 10 rows of its 205 px box (shop_rows) */
#define MAX_SHOP_ITEMS 64

enum { K_SHOP, K_ROSTER, K_SLOTS, K_LIST, K_UNIT };
enum { MT_NONE, MT_WHO, MT_LEAVE, MT_EQ_PACK, MT_EQ_WORN, MT_EQ_SELL };
enum { EQ_FIRST = 1, EQ_SELL, EQ_SURE, EQ_KEEP }; /* popup commands: 裝備 / 解開, 用N販賣, the two answers of the sale question */
#define EQ_GIVE 10 /* MT_EQ_PACK / MT_EQ_WORN ids from here on: give to party[id - EQ_GIVE] */
enum { TAB_STATS, TAB_EQUIP, TAB_SKILL, TAB_ITEM };

typedef struct {
    char label[96];
    int enabled;
    int id;
    Unit *unit; /* shown in the side box (current holdings) */
} MItem;

typedef struct {
    int tag, arg;
    char title[96];
    MItem it[10];
    int n, cur;
} Menu;

typedef struct {
    int active, mode; /* mode 0 buy, 1 sell */
    int item, price, max, n;
    int hold; /* spin button held: +1 up, -1 down, 0 none (auto-repeat, ui_update) */
    Uint32 next; /* time of the next auto-repeat step */
    long gold; /* dialog 151: the party's gold; 買了 is enabled while the amount fits it (FS1 0x40f94f, FS2 0x416f06) */
} Qty;

struct UiScreen {
    int kind, done, result;
    Uint32 now;
    Uint32 saved_at; /* the save list is gone and the "saved" message is up since then, 0 = not yet */
    int mx, my;
    W95Popup *pop; /* the equipment page's popup (menu.tag MT_EQ_*) */
    int ask, afocus, apressed; /* K_SLOTS: the 確認 box (dialog 126) over the list: 1 = overwrite?, 2 = save failed, retry? */
    SDL_Rect win; /* K_UNIT: window rect and client origin */
    int pmx, pmy; /* K_UNIT: pointer position when the dialog opened (restored by the close button, 0x43cd19) */
    int ox, oy;
    int fs2; /* K_SLOTS: FS2 template (wider list, other button positions) */
    Menu menu;
    Qty qty;
    Unit *party[PARTY_SLOTS];
    int np;
    /* shop */
    int items[MAX_SHOP_ITEMS], nitems, cur, top;
    UiScreen *child; /* FS2 shop: the modal 人物一覽 roster (dialog 107 opened by button 1079, 0x41d2fb) */
    /* roster */
    int tab, uc, row[4], rtop;
    int lsel; /* the unit list box has a selection (none at the open: the page shows unit 0, no row highlighted) */
    int isel; /* the 道具 page's list has a selection (none when the page opens: the text box shows the sell hint) */
    int ssel; /* the 特技 page's list has a selection (none at the page's creation or a unit change: the text box is empty) */
    int esel; /* the 裝備 page shows a highlighted row (a pack row clicked, or the port's keyboard / wheel selection) */
    int edesc; /* the 裝備 page's text box: 0 = the dialog's hint, else 1 + the item whose description it shows */
    int face_id;
    SDL_Surface *face;
    Unit *unit; /* K_UNIT: the unit shown */
    /* slots */
    int mode, nslots;
    char desc[SAVE_SLOTS][128];
    int filled[SAVE_SLOTS];
    /* list dialogs (BGM / episode) */
    int lorig; /* BGM at open (restored by Cancel) */
    char lname[25][48];
};

/* ---------------------------------------------------------------------- */
/* drawing helpers                                                         */
/* ---------------------------------------------------------------------- */

static void fillr_rgb(SDL_Surface *d, SDL_Rect r, uint32_t rgb)
{
    SDL_FillRect(d, &r, 0xFF000000u | rgb);
}

static int inr(const SDL_Rect *r, int x, int y)
{
    return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h;
}

static SDL_Rect mkr(int x, int y, int w, int h)
{
    SDL_Rect r = {x, y, w, h};
    return r;
}

static void fill_alpha(SDL_Surface *d, SDL_Rect r, uint32_t rgb, int a)
{
    if (r.x < 0) {
        r.w += r.x;
        r.x = 0;
    }
    if (r.y < 0) {
        r.h += r.y;
        r.y = 0;
    }
    if (r.x + r.w > d->w)
        r.w = d->w - r.x;
    if (r.y + r.h > d->h)
        r.h = d->h - r.y;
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

static int g_plain; /* Win95 dialogs: text without the game's shadow */
static int g_text_size; /* override of the text size (0 = default) */
static int g_fixed; /* FS2 dialogs: 細明體 (MingLiU, half-width ASCII cells) instead of FS1's 新細明體 */
static int g_btn95; /* push buttons as the originals' 256-colour Win95 draws them (outer edge white / black, focus inset 3) */
static int g_btn_left; /* g_btn95 labels left-aligned (the roster's page tabs) */
static void etched(SDL_Surface *d, SDL_Rect r);

static TextStyle tstyle(uint32_t col)
{
    TextStyle st = text_style_default();
    st.size = g_text_size ? g_text_size : g_plain && !g_fixed ? 15 : 16; /* Win95 dialogs: 11 pt PMingLiU = 15 px (embedded bitmap strike); FS2: 12 pt MingLiU = 16 px */
    st.ui = g_plain ? 1 + g_fixed : 0; /* the game-styled panels keep the game font */
    st.color = col;
    st.effect = g_plain ? TEXT_PLAIN : TEXT_SHADOW;
    st.effect_color = COL_SHADOW;
    return st;
}

static int tw(const char *s)
{
    TextStyle st = tstyle(COL_TEXT);
    return text_measure((const uint8_t *)s, (int)strlen(s), &st, NULL);
}

static int T(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    TextStyle st = tstyle(col);
    int sh = g_plain && st.size == 16 && (g_fixed || g_btn95); /* the roster: the 16 px (P)MingLiU glyphs sit 1 px right of the original's */
    return text_draw(d, x - sh, y, (const uint8_t *)s, (int)strlen(s), &st);
}

/* the roster's "HP" / "MP" labels are a bold sans face in the original (not the MingLiU bitmaps) */
static void Tbold(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    TextStyle st = text_style_default();
    st.size = 13;
    st.color = col;
    st.effect = TEXT_PLAIN;
    text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

/* small static labels of the dialogs (equipment slots, "持有物"): the 12 px MingLiU bitmaps */
static void T12(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    TextStyle st = tstyle(col);
    st.size = 12;
    text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

static void Tr(SDL_Surface *d, int xr, int y, uint32_t col, const char *s)
{
    T(d, xr - tw(s), y, col, s);
}

static void Tf(SDL_Surface *d, int x, int y, uint32_t col, const char *fmt, ...)
{
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    T(d, x, y, col, b);
}

/* Wrapped description text (Big5, '\r' dropped). */
static void draw_text_block(SDL_Surface *d, int x, int y, int w, int maxlines, int lh, uint32_t col, const char *s)
{
    char buf[512];
    int n = 0;
    for (; s && *s && n < (int)sizeof(buf) - 1; s++)
        if (*s != '\r')
            buf[n++] = *s;
    buf[n] = 0;
    TextStyle st = tstyle(col);
    TextLine lines[8];
    if (maxlines > 8)
        maxlines = 8;
    text_fix_leading_punct(buf, n, &st, w, NULL); /* no line starts with 。 ， 、 (intentional difference, README) */
    int nl = text_wrap((const uint8_t *)buf, n, w, &st, lines, maxlines);
    for (int i = 0; i < nl; i++)
        text_draw(d, x, y + i * lh, (const uint8_t *)buf + lines[i].start, lines[i].len, &lines[i].style);
}

/* A text of the description boxes (roster pages, shops), joined to the full width of the box (text_flow_desc). */
static void draw_desc(SDL_Surface *d, int x, int y, int w, int lh, const char *s)
{
    char buf[512];
    text_flow_desc(buf, sizeof buf, s, 1);
    draw_text_block(d, x, y, w, DESC_LINES, lh, RC_TEXT, buf);
}

/* ---------------------------------------------------------------------- */
/* data helpers                                                            */
/* ---------------------------------------------------------------------- */

static uint8_t *g_comdata[3];
static size_t g_comsize[3];
static int g_comtried[3];

/* ITEMCOM.DAT (kind 0) / MAGICCOM.DAT (1): u32 offset table padded to 0x400. */
static const char *com_text(int kind, int idx)
{
    static const char *names[3] = {"DATA/ITEMCOM.DAT", "DATA/MAGICCOM.DAT", "DATA/RACECOM.DAT"};
    if (!g_comtried[kind]) {
        g_comtried[kind] = 1;
        g_comdata[kind] = res_load(names[kind], &g_comsize[kind]);
        text_cp950_blank_com(g_comdata[kind], g_comsize[kind]);
    }
    const uint8_t *p = g_comdata[kind];
    size_t n = g_comsize[kind];
    if (!p || idx < 0 || idx >= 255 || n < 0x400)
        return "";
    uint32_t off = (uint32_t)(p[idx * 4] | (p[idx * 4 + 1] << 8) | (p[idx * 4 + 2] << 16) |
                              ((uint32_t)p[idx * 4 + 3] << 24));
    if (off < 0x400 || off >= n)
        return "";
    /* the file always ends with a NUL of the last string; make sure we stop inside it */
    if (memchr(p + off, 0, n - off) == NULL)
        return "";
    return (const char *)p + off;
}

static const char *uname(const Unit *u)
{
    if (u->name[0])
        return u->name;
    return bui_unit_name(u); /* the unit's own name (the roster shows it too), the race name for generic units */
}

static int party_list(Game *g, Unit **out)
{
    int n = 0;
    for (int k = 0; k < PARTY_SLOTS; k++) {
        Unit *u = &g->field.stage.units[k];
        if (u->used && u->id > 0 && u->mode == 0)
            out[n++] = u;
    }
    return n;
}

/* The shop's 誰要買 list (FS1 0x40ef72, FS2 0x4164ee): unit slots 0, 1, .. up to the first slot without a unit (id 0), whatever their
 * team; row i buys for slot i. A member after an empty slot is not listed. */
static int buyer_list(Game *g, Unit **out)
{
    int n = 0;
    for (int k = 0; k < PARTY_SLOTS; k++) {
        Unit *u = &g->field.stage.units[k];
        if (!u->used || u->id == 0)
            break;
        out[n++] = u;
    }
    return n;
}

/* the roster's unit list: FS2 also leaves out hidden (state 9) units (0x442fba); FS1 takes every party unit */
static int roster_list(Game *g, Unit **out)
{
    int n = party_list(g, out), k = 0;
    for (int i = 0; i < n; i++)
        if (!(g->game == 2 && out[i]->state == 9))
            out[k++] = out[i];
    return k;
}

static int free_pack(const Unit *u)
{
    for (int k = 0; k < 4; k++)
        if (u->pack[k] == 0)
            return k;
    return -1;
}

/* ITEM mask +0x36: 0 = anyone, else a bit per unit id (FS1 0x439b1a: bit id - 1). FS2 0x441ebf also maps its two late members onto
 * spare bits: id 23 on 0x80, id 11 on 0x100 (then still its own bit 10). */
static int can_equip(const Unit *u, int item)
{
    int m = item_w(item, 0x36);
    if (m == 0)
        return 1;
    if (tables_game() == 2 && ((u->id == 23 && (m & 0x80)) || (u->id == 11 && (m & 0x100))))
        return 1;
    int bit = u->id - 1;
    return bit >= 0 && bit < 16 && ((m >> bit) & 1);
}

static int item_valid(int item)
{
    return item > 0 && item < item_count();
}

static void set_gold(Game *g, long v)
{
    g->gold = (int)(v < 0 ? 0 : v > GOLD_MAX ? GOLD_MAX : v);
}

static void sfx_register(void)
{
    audio_play_sfx("WAVE/REGISTER.WAV");
}

static int inv_owned(Game *g, int item)
{
    for (int k = 0; k < 80; k++)
        if (g->inv[k].item == item && g->inv[k].count > 0)
            return g->inv[k].count;
    return 0;
}

static int inv_has_room(Game *g, int item)
{
    if (inv_owned(g, item))
        return 1;
    for (int k = 0; k < 80; k++)
        if (g->inv[k].count <= 0)
            return 1;
    return 0;
}

/* ---------------------------------------------------------------------- */
/* popup menu and quantity box                                             */
/* ---------------------------------------------------------------------- */

static void menu_begin(UiScreen *s, int tag, const char *title, int arg)
{
    memset(&s->menu, 0, sizeof s->menu);
    s->menu.tag = tag;
    s->menu.arg = arg;
    snprintf(s->menu.title, sizeof s->menu.title, "%s", title);
}

static void menu_add(UiScreen *s, const char *label, int enabled, int id, Unit *u)
{
    Menu *m = &s->menu;
    if (m->n >= (int)(sizeof m->it / sizeof m->it[0]))
        return;
    snprintf(m->it[m->n].label, sizeof m->it[0].label, "%s", label);
    m->it[m->n].enabled = enabled;
    m->it[m->n].id = id;
    m->it[m->n].unit = u;
    m->n++;
}

/* dialog 152 (請問是誰要買呢？): window (151,121,338,209), client origin (154,143); the list rows are 20 px, 買了！ / 不買 below */
static SDL_Rect who_row(int i) { return mkr(154 + 2, 143 + 2 + i * 20, 144 - 4, 20); }
static SDL_Rect who_ok(void) { return mkr(154 + 154, 143 + 156, 82, 26); }
static SDL_Rect who_cancel(void) { return mkr(154 + 244, 143 + 156, 82, 26); }

static void who_draw(UiScreen *s, SDL_Surface *d)
{
    Menu *m = &s->menu;
    SDL_Rect win = mkr(151, 121, 338, 209);
    int cx = win.x + 3, cy = win.y + 22;
    g_plain = 1;
    w95_window_cap(d, win, m->title, 12);
    SDL_Rect lb = mkr(cx, cy, 144, 184);
    frame95(d, lb, 0x808080u, 0x000000u, 0xFFFFFFu, 0xC0C0C0u);
    w95_wall(d, mkr(lb.x + 2, lb.y + 2, lb.w - 4, lb.h - 4));
    for (int i = 0; i < m->n; i++) {
        SDL_Rect r = mkr(lb.x + 2, lb.y + 2 + i * 20, lb.w - 4, 20);
        if (i == m->cur)
            w95_wall_sel(d, r);
        TextStyle st = tstyle(m->it[i].enabled ? RC_TEXT : RC_DIM);
        st.size = 16;
        text_draw(d, r.x + 6, r.y + 2, (const uint8_t *)m->it[i].label, (int)strlen(m->it[i].label), &st);
    }
    /* group box "現在的持有品" */
    /* V29 (FS2 dialog captured on the original): the group box is 143 px high (frame rows 150 .. 292), the buttons stay where FS1 has them (y 299, not 6 px
     * lower as V28 guessed from the template) */
    SDL_Rect gb = mkr(cx + 152, cy + 7, 176, s->fs2 ? 143 : 150);
    frame95(d, gb, 0x808080u, 0xFFFFFFu, 0xFFFFFFu, 0x808080u);
    {
        const char *hold = s->fs2 ? UI_CURRENT_HOLD_FS2 : UI_CURRENT_HOLD;
        fillr_rgb(d, mkr(gb.x + 8, gb.y - 6, tw(hold) + 4, 14), 0xC0C0C0u);
        T(d, gb.x + 10, gb.y - 8, RC_TEXT, hold);
    }
    const Unit *u = m->n > 0 ? m->it[m->cur].unit : NULL;
    if (u) {
        int ly = cy + 23;
        for (int k = 0; k < 4; k++)
            if (u->equip[k]) {
                T(d, cx + 160, ly, RC_TEXT, item_name(u->equip[k]));
                ly += 18;
            }
        for (int k = 0; k < 4; k++)
            if (u->pack[k]) {
                T(d, cx + 160, ly, RC_TEXT, item_name(u->pack[k]));
                ly += 18;
            }
    }
    g_push_size = 15;
    push95(d, mkr(cx + 154, cy + 156, 82, 26), s->fs2 ? UI_BOUGHT_FS2 : UI_BOUGHT, m->n > 0 && m->it[m->cur].enabled, 1); /* FS2 dialog 152: 買了 */
    push95(d, mkr(cx + 244, cy + 156, 82, 26), UI_NOT_BUY, 1, 0);
    g_push_size = 12;
    g_plain = 0;
}

static void menu_draw(UiScreen *s, SDL_Surface *d)
{
    Menu *m = &s->menu;
    if (m->tag == MT_WHO) {
        who_draw(s, d);
        return;
    }
    if (m->tag == MT_LEAVE) { /* dialog 126: the 確認 box of the F10 confirm, 是(Y) / 否(N) */
        int p0 = btn_note(w95_dialog_button(0), 1), p1 = btn_note(w95_dialog_button(1), 1);
        w95_dialog_draw(d, UI_D_CONFIRM, m->title, m->cur == 0 ? 0 : 1, p0 ? 0 : p1 ? 1 : -1);
        return;
    }
    if (s->pop)
        w95_popup_draw(s->pop, d);
}

/* dialog 152: a click selects a row, 買了！ buys for the selected row if it is enabled, 不買 / Esc cancel. The original's list handles only
 * LBN_SELCHANGE (FS1 0x40f58d, FS2 0x416b38): a double click does not buy, and the dialog has no mouse handling of its own (no right click) */
static int who_event(UiScreen *s, const SDL_Event *e, int *id)
{
    Menu *m = &s->menu;
    if (e->type == SDL_MOUSEBUTTONDOWN) {
        if (e->button.button != SDL_BUTTON_LEFT)
            return 0;
        int x = e->button.x, y = e->button.y;
        SDL_Rect ok = who_ok(), ca = who_cancel();
        if (inr(&ok, x, y)) {
            if (m->n > 0 && m->it[m->cur].enabled) {
                *id = m->it[m->cur].id;
                return 1;
            }
            return 0;
        }
        if (inr(&ca, x, y))
            return 2;
        for (int i = 0; i < m->n; i++) {
            SDL_Rect r = who_row(i);
            if (inr(&r, x, y))
                m->cur = i;
        }
        return 0;
    }
    if (e->type == SDL_MOUSEMOTION)
        return 0; /* a Windows list box does not follow the pointer */
    (void)s;
    return -1; /* keys: the generic handling below */
}

/* the leave confirmation (dialog 126: 是(Y) / 否(N)): Y / N, Enter on the focused button, a click (the release) on a button; a modal box, nothing else closes it
 * except Esc (= No) */
static int leave_event(UiScreen *s, const SDL_Event *e, int *id)
{
    Menu *m = &s->menu;
    (void)s;
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_y) {
            *id = 1;
            return 1;
        }
        if (k == SDLK_n || k == SDLK_ESCAPE)
            return 2;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) {
            if (m->cur == 0) {
                *id = 1;
                return 1;
            }
            return 2;
        }
        if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_TAB || k == SDLK_UP || k == SDLK_DOWN)
            m->cur = !m->cur;
        return 0;
    }
    if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        SDL_Rect yes = w95_dialog_button(0), no = w95_dialog_button(1);
        if (inr(&yes, e->button.x, e->button.y)) {
            *id = 1;
            return 1;
        }
        if (inr(&no, e->button.x, e->button.y))
            return 2;
    }
    return 0;
}

/* 0 = nothing, 1 = chosen (id in *id), 2 = dismissed */
static int eq_popup_event(UiScreen *s, const SDL_Event *e, int *id)
{
    int r = 0;
    if (e->type == SDL_KEYDOWN)
        r = w95_popup_key(s->pop, e->key.keysym.sym == SDLK_KP_ENTER ? SDLK_RETURN : e->key.keysym.sym, id);
    else if (e->type == SDL_MOUSEMOTION)
        w95_popup_mouse(s->pop, e->motion.x, e->motion.y, 0, id);
    else if (e->type == SDL_MOUSEBUTTONDOWN)
        r = w95_popup_mouse(s->pop, e->button.x, e->button.y, e->button.button == SDL_BUTTON_RIGHT ? 3 : 1, id);
    return r == 2 ? 1 : r == 3 ? 2 : 0;
}

/* 0 = nothing, 1 = chosen (id in *id), 2 = cancelled */
static int menu_event(UiScreen *s, const SDL_Event *e, int *id)
{
    Menu *m = &s->menu;
    if (m->tag == MT_LEAVE)
        return leave_event(s, e, id);
    if (s->pop)
        return eq_popup_event(s, e, id);
    if (m->tag == MT_WHO) {
        int r = who_event(s, e, id);
        if (r >= 0)
            return r;
    }
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_UP && m->n)
            m->cur = (m->cur + m->n - 1) % m->n;
        else if (k == SDLK_DOWN && m->n)
            m->cur = (m->cur + 1) % m->n;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z) {
            if (m->n && m->it[m->cur].enabled) {
                *id = m->it[m->cur].id;
                return 1;
            }
        } else if (k == SDLK_ESCAPE || k == SDLK_x)
            return 2;
    }
    return 0;
}

#define QTY_X 178 /* client origin of the Win95 dialog (window 175, 157) */
#define QTY_Y 179
static SDL_Rect qty_rect(int i)
{
    switch (i) {
    case 0: return mkr(QTY_X + 113, QTY_Y + 48, 17, 9); /* spin down (V25: measured on the original, 17 x 9 inside the edit frame) */
    case 1: return mkr(QTY_X + 113, QTY_Y + 38, 17, 9); /* spin up */
    case 2: return mkr(QTY_X + 164, QTY_Y + 36, 100, 26); /* ok */
    default: return mkr(QTY_X + 164, QTY_Y + 73, 100, 26); /* cancel */
    }
}

/* the OK button (買了 / 賣了) is enabled: a sale always, a purchase while the amount does not exceed the gold */
static int qty_ok(const Qty *q)
{
    return q->max >= 1 && (q->mode || (long)q->n * q->price <= q->gold);
}

static void qty_set(Qty *q, int n)
{
    if (n > q->max)
        n = q->max;
    if (n < 1)
        n = 1;
    q->n = n;
}

static void qty_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    Qty *q = &s->qty;
    SDL_Rect win = mkr(175, 157, 290, 138);
    g_plain = 1;
    w95_window_cap(d, win, q->mode ? UI_SELL_HOW_MANY : g->game == 2 ? UI_HOW_MANY_FS2 : UI_HOW_MANY, 12); /* FS2 dialog 151 title 請問要購買幾個？ */
    char b[96];
    snprintf(b, sizeof b, "%s" "\xab\xf9\xa6\xb3" "%d" "\xad\xd3", item_name(q->item), inv_owned(g, q->item));
    T(d, QTY_X + 8, QTY_Y + 5 + 2 * (g->game == 1), RC_TEXT, b); /* FS1 captured: 2 px lower than the FS2 template */ /* "<item>持有N個" */
    T(d, QTY_X + 20, QTY_Y + 38, RC_TEXT, UI_QTY);
    SDL_Rect ed = mkr(QTY_X + 60, QTY_Y + 36, 72, 23);
    /* V25: the original's edit box and its up / down control form ONE sunken frame: white edit area 51 px wide, then a 17 px column of two
     * raised 17 x 9 buttons (up arrow = 1 px over 3 px, down arrow = 3 px over 1 px) */
    fillr_rgb(d, mkr(ed.x + 2, ed.y + 2, 51, 19), 0xFFFFFFu);
    fillr_rgb(d, mkr(ed.x + 53, ed.y + 2, 17, 19), 0xC0C0C0u);
    frame95(d, ed, 0x808080u, 0x000000u, 0xFFFFFFu, 0xC0C0C0u);
    snprintf(b, sizeof b, "%d", q->n);
    T(d, ed.x + 4 - (g->game == 1), ed.y + 3 - (g->game == 1), RC_TEXT, b);
    SDL_Rect up = qty_rect(1), dn = qty_rect(0);
    SDL_Rect *sp[2] = {&up, &dn};
    for (int i = 0; i < 2; i++) {
        fillr_rgb(d, *sp[i], 0xC0C0C0u);
        frame95(d, *sp[i], 0xC0C0C0u, 0xFFFFFFu, 0x000000u, 0x808080u);
        int cx = sp[i]->x + 8;
        if (i == 0) { /* up */
            fillr_rgb(d, mkr(cx, sp[i]->y + 4, 1, 1), 0x000000u);
            fillr_rgb(d, mkr(cx - 1, sp[i]->y + 5, 3, 1), 0x000000u);
        } else { /* down */
            fillr_rgb(d, mkr(cx - 1, sp[i]->y + 3, 3, 1), 0x000000u);
            fillr_rgb(d, mkr(cx, sp[i]->y + 4, 1, 1), 0x000000u);
        }
    }
    /* V29: FS2 dialog 151 captured on the original: the labels and numbers sit 1 px higher (best-fit offsets of each text against the capture, e.g. the
     * amount label 16.4 -> 6.7 % differing pixels); FS1 keeps the V25 positions */
    int f2 = g->game == 2;
    T(d, QTY_X + 20, QTY_Y + 65, RC_TEXT, f2 ? UI_HELD_GOLD_FS2 : UI_HELD_GOLD); /* FS2: 所持金額 */
    long held = g->gold;
    if (q->mode) /* dialog 153: 1087 shows the gold after the sale, at most 999999 (FS1 0x43acd9, FS2 0x442b77) */
        held = SDL_min((long)g->gold + (long)q->n * q->price, 999999L);
    snprintf(b, sizeof b, "%ld", held);
    Tr(d, QTY_X + 132 - 2 * f2, QTY_Y + 65, RC_TEXT, b);
    T(d, QTY_X + 20 + f2, QTY_Y + 87, RC_TEXT, UI_AMOUNT);
    long amount = (long)q->n * q->price;
    if (!q->mode && amount > 999999) /* dialog 151: 1077 reads 很多 (FS1 0x40f90f, FS2 0x416f0f) */
        snprintf(b, sizeof b, "%s", UI_MANY);
    else
        snprintf(b, sizeof b, "%ld", amount);
    Tr(d, QTY_X + 132 - f2, QTY_Y + 87, RC_TEXT, b);
    g_push_size = 15;
    /* dialog 153 (sell) has its own button texts: FS1 賣了！ / 不賣, FS2 賣了 / 不賣！; dialog 151 (buy) 買了！ / 不買 in both */
    push95(d, qty_rect(2), q->mode ? (g->game == 2 ? UI_SOLD_FS2 : UI_SOLD) : UI_BOUGHT, qty_ok(q), 1);
    push95(d, qty_rect(3), q->mode ? (g->game == 2 ? UI_NOT_SELL_FS2 : UI_NOT_SELL) : UI_NOT_BUY, 1, 0);
    g_push_size = 12;
    g_plain = 0;
}

/* The original's spin is a common-controls up-down control (CreateUpDownControl, COMCTL32 ordinal 16): held down, it steps once at the press,
 * again after a delay and then repeatedly while the pointer stays on the button (comctl32 timings: 500 ms, then every 50 ms) */
#define QTY_REPEAT_FIRST 500
#define QTY_REPEAT_EVERY 50

static void qty_repeat(UiScreen *s)
{
    Qty *q = &s->qty;
    if (!q->active || !q->hold || (Sint32)(s->now - q->next) < 0)
        return;
    SDL_Rect r = qty_rect(q->hold > 0 ? 1 : 0);
    if (inr(&r, s->mx, s->my)) /* off the button the control waits */
        qty_set(q, q->n + q->hold);
    q->next = s->now + QTY_REPEAT_EVERY;
}

/* 0 nothing, 1 ok, 2 cancel */
static int qty_event(UiScreen *s, const SDL_Event *e)
{
    Qty *q = &s->qty;
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_RIGHT || k == SDLK_UP)
            qty_set(q, q->n + 1);
        else if (k == SDLK_LEFT || k == SDLK_DOWN)
            qty_set(q, q->n - 1);
        else if (k == SDLK_PAGEUP)
            qty_set(q, q->n + 10);
        else if (k == SDLK_PAGEDOWN)
            qty_set(q, q->n - 10);
        else if (k == SDLK_HOME)
            qty_set(q, 1);
        else if (k == SDLK_END)
            qty_set(q, q->max);
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z)
            return qty_ok(q) ? 1 : 0;
        else if (k == SDLK_ESCAPE || k == SDLK_x)
            return 2;
    } else if (e->type == SDL_MOUSEWHEEL) {
        qty_set(q, q->n + (e->wheel.y > 0 ? 1 : -1));
    } else if (e->type == SDL_MOUSEBUTTONDOWN) { /* dialogs 151 / 153 have no mouse handling of their own: no right click */
        if (e->button.button == SDL_BUTTON_LEFT) {
            int x = e->button.x, y = e->button.y;
            SDL_Rect r0 = qty_rect(0), r1 = qty_rect(1), r2 = qty_rect(2), r3 = qty_rect(3);
            if (inr(&r0, x, y) || inr(&r1, x, y)) {
                q->hold = inr(&r1, x, y) ? 1 : -1;
                q->next = s->now + QTY_REPEAT_FIRST;
                qty_set(q, q->n + q->hold);
            }
            else if (inr(&r2, x, y))
                return qty_ok(q) ? 1 : 0;
            else if (inr(&r3, x, y))
                return 2;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------- */
/* shop                                                                    */
/* ---------------------------------------------------------------------- */

static int shop_rows(const UiScreen *s) { return s->fs2 ? 10 : SHOP_ROWS; }

/* Dialog 150 (物品目錄): a 10 pt template, 2 px per dialog unit both ways; FS1 207 x 205, FS2 207 x 213 (layout measured on the
 * original: window x 110, y 8; client origin = window + (3, 22)). */
static void sh_geom(const UiScreen *s, SDL_Rect *win, int *cx, int *cy)
{
    if (s->fs2) { /* FS2 template 207 x 213 in the 10 pt "細明體" base units (7 x 13): measured on the original, window 367 x 370 at (136, 40) */
        win->w = 367;
        win->h = 370;
        win->x = 136;
        win->y = 40;
        *cx = win->x + 3;
        *cy = win->y + 22;
        return;
    }
    win->w = 207 * 2 + 6;
    win->h = 205 * 2 + 25;
    win->x = (640 - win->w) / 2;
    win->y = 8;
    *cx = win->x + 3;
    *cy = win->y + 22;
}

static SDL_Rect sh_list(const UiScreen *s)
{
    SDL_Rect w;
    int cx, cy;
    sh_geom(s, &w, &cx, &cy);
    return s->fs2 ? mkr(cx, cy + 41, 364, 205) : mkr(cx, cy + 50, 414, 252);
}

/* V29 (FS2 captured on the original, a list of 8 items): the list box has no scroll bar while every row fits, the selection bar then runs the
 * full width of the box */
static int shop_has_sbar(const UiScreen *s) { return !(s->fs2 && s->nitems <= 10); }

static SDL_Rect shop_row_s(const UiScreen *s, int i)
{
    SDL_Rect l = sh_list(s);
    return mkr(l.x + 2, l.y + 2 + i * 20, l.w - 4 - (shop_has_sbar(s) ? 18 : 0), 20);
}

static SDL_Rect shop_buy_btn_s(const UiScreen *s)
{
    SDL_Rect w;
    int cx, cy;
    sh_geom(s, &w, &cx, &cy);
    return s->fs2 ? mkr(cx + 259, cy + 275, 98, 21) : mkr(cx + 302, cy + 338, 100, 28);
}

static SDL_Rect shop_leave_btn_s(const UiScreen *s)
{
    SDL_Rect w;
    int cx, cy;
    sh_geom(s, &w, &cx, &cy);
    return s->fs2 ? mkr(cx + 259, cy + 323, 98, 21) : mkr(cx + 302, cy + 374, 100, 28);
}

/* FS2 dialog 150 button 1079 (人物一覽(&L)): the third push button of the column, between 購買 and 走出商店 */
static SDL_Rect shop_list_btn_s(const UiScreen *s)
{
    SDL_Rect w;
    int cx, cy;
    sh_geom(s, &w, &cx, &cy);
    return mkr(cx + 259, cy + 299, 98, 21);
}

static UiScreen *screen_new(int kind)
{
    UiScreen *s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->kind = kind;
    s->mx = s->my = -1;
    s->face_id = -1;
    return s;
}

UiScreen *ui_shop_open(Game *g, const int *items, int n)
{
    UiScreen *s = screen_new(K_SHOP);
    if (!s)
        return NULL;
    s->fs2 = g && g->game == 2;
    for (int i = 0; i < n && s->nitems < MAX_SHOP_ITEMS; i++)
        if (item_valid(items[i]))
            s->items[s->nitems++] = items[i];
    return s;
}

static int shop_price(const UiScreen *s, int i)
{
    return item_w(s->items[i], 0x14);
}

static void shop_scroll_fix(UiScreen *s)
{
    if (s->cur < s->top)
        s->top = s->cur;
    if (s->cur >= s->top + shop_rows(s))
        s->top = s->cur - shop_rows(s) + 1;
    if (s->top < 0)
        s->top = 0;
}

static void shop_buy(UiScreen *s, Game *g)
{
    if (s->cur < 0 || s->cur >= s->nitems)
        return;
    int item = s->items[s->cur], price = shop_price(s, s->cur);
    if (price > g->gold) /* the original returns without a word (FS1 0x40ed22, FS2 0x41624f) */
        return;
    if (item_w(item, 0x2E) < 3) { /* equipment: who buys */
        Unit *pl[PARTY_SLOTS];
        int np = buyer_list(g, pl);
        menu_begin(s, MT_WHO, g->game == 2 ? UI_WHO_BUYS_FS2 : UI_WHO_BUYS, item); /* FS2 dialog 152 title */
        for (int i = 0; i < np; i++) /* FS2 also refuses a hidden (state 9) unit (0x416583) */
            menu_add(s, uname(pl[i]), free_pack(pl[i]) >= 0 && !(g->game == 2 && pl[i]->state == 9), i, pl[i]);
        s->menu.cur = 0; /* LB_SETCURSEL 0 (FS1 0x40f075, FS2 0x41661f): row 0 even when it cannot buy (買了 greyed) */
        if (s->menu.n == 0)
            s->menu.tag = MT_NONE;
    } else {
        /* dialog 151's range: FS2 1 .. 9999 - owned (0x416d82); FS1 1 .. 99 (0x40f7c9), but its store caps at 99 (0x436b4e) and keeps
         * the gold of what does not fit, so the port stops at 99 - owned too. The amount is not limited by the gold: 買了 greys instead. */
        int owned = inv_owned(g, item);
        int mx = (g->game == 2 ? 9999 : 99) - owned;
        if (!inv_has_room(g, item) || mx < 1) /* nothing more fits: the original would take the gold and add nothing */
            return;
        s->qty.active = 1;
        s->qty.hold = 0;
        s->qty.mode = 0;
        s->qty.item = item;
        s->qty.price = price;
        s->qty.max = mx;
        s->qty.gold = g->gold;
        s->qty.n = 1;
    }
}

static void shop_leave_ask(UiScreen *s)
{
    menu_begin(s, MT_LEAVE, UI_CONFIRM_LEAVE, 0);
    menu_add(s, UI_YES, 1, 1, NULL);
    menu_add(s, UI_NO, 1, 0, NULL);
    s->menu.cur = 1; /* dialog 126 focuses 否 unless the text starts with '*' (FS1 0x43e126); 您確定要走出商店嗎？ has none (FS1 0x40edcc) */
}

static void shop_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_UP && s->cur > 0)
            s->cur--;
        else if (k == SDLK_DOWN && s->cur < s->nitems - 1)
            s->cur++;
        else if (k == SDLK_PAGEUP)
            s->cur = s->cur - shop_rows(s) < 0 ? 0 : s->cur - shop_rows(s);
        else if (k == SDLK_PAGEDOWN)
            s->cur = s->cur + shop_rows(s) >= s->nitems ? (s->nitems ? s->nitems - 1 : 0) : s->cur + shop_rows(s);
        else if (k == SDLK_HOME)
            s->cur = 0;
        else if (k == SDLK_END)
            s->cur = s->nitems ? s->nitems - 1 : 0;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z)
            shop_buy(s, g);
        else if (k == SDLK_ESCAPE || k == SDLK_x)
            shop_leave_ask(s);
        else if (k == SDLK_l && s->fs2) {
            s->child = ui_roster_open(g);
            if (s->child)
                s->child->mode = 1;
        }
        shop_scroll_fix(s);
    } else if (e->type == SDL_MOUSEWHEEL) {
        int c = s->cur - (e->wheel.y > 0 ? 1 : -1);
        s->cur = c < 0 ? 0 : c >= s->nitems ? (s->nitems ? s->nitems - 1 : 0) : c;
        shop_scroll_fix(s);
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        /* V25: the exe's shop dialog (FS1 0x40e862) is a plain Win95 list box: no hover selection, no right-click action (its window
         * procedure only handles WM_COMMAND: LBN_DBLCLK = the buy button, id 2); the wheel is not handled either (Win95 has none) but stays as a convenience */
        int x = e->button.x, y = e->button.y;
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        SDL_Rect bb = shop_buy_btn_s(s), lb = shop_leave_btn_s(s);
        for (int i = 0; i < shop_rows(s) && s->top + i < s->nitems; i++) {
            SDL_Rect r = shop_row_s(s, i);
            if (inr(&r, x, y)) {
                s->cur = s->top + i;
                if (e->button.clicks >= 2)
                    shop_buy(s, g);
            }
        }
        if (inr(&bb, x, y) && s->nitems && shop_price(s, s->cur) <= g->gold)
            shop_buy(s, g);
        else if (inr(&lb, x, y))
            shop_leave_ask(s);
        else if (s->fs2) {
            SDL_Rect pb = shop_list_btn_s(s);
            if (inr(&pb, x, y)) {
                s->child = ui_roster_open(g);
                if (s->child)
                    s->child->mode = 1;
            }
        }
    }
}

static void shop_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    SDL_Rect win;
    int cx, cy;
    sh_geom(s, &win, &cx, &cy);
    int inactive = s->qty.active || s->menu.tag != MT_NONE; /* a sub dialog is up: the caption turns grey */
    g_plain = 1;
    w95_window_cap(d, win, UI_SHOP_TITLE, 12);
    if (inactive)
        fillr_rgb(d, mkr(win.x + 3, win.y + 3, win.w - 6, 18), 0x808080u);
    if (inactive) { /* redraw the caption text over the grey bar */
        TextStyle st = tstyle(0xC0C0C0u);
        st.size = 12;
        text_draw(d, win.x + 5, win.y + 6, (const uint8_t *)UI_SHOP_TITLE, (int)strlen(UI_SHOP_TITLE), &st);
    }
    /* header box: sunken, textured, the column titles */
    SDL_Rect hb = s->fs2 ? mkr(cx, cy + 7, 364, 24) : mkr(cx, cy + 8, 416, 30);
    SDL_Rect hclip0, hclip = mkr(win.x, win.y, hb.x + 414 - win.x, win.h);
    SDL_GetClipRect(d, &hclip0);
    if (!s->fs2) /* V25: the FS1 header (static 208 DU = 416 px) is 2 px wider than the 414 px client: its right frame edge is cut off */
        SDL_SetClipRect(d, &hclip);
    frame95(d, hb, 0x808080u, 0x000000u, 0xFFFFFFu, 0xC0C0C0u);
    w95_wall(d, mkr(hb.x + 2, hb.y + 2, hb.w - 4, hb.h - 4));
    if (!s->fs2) { /* V25: the original's FS1 header is an owner-drawn box whose last 6 rows are plain white (measured y 60..65 of the 40..65 interior) */
        fillr_rgb(d, mkr(hb.x + 2, hb.y + hb.h - 8, hb.w - 4, 6), 0xFFFFFFu);
        SDL_SetClipRect(d, &hclip0);
    }
    {
        TextStyle st = tstyle(RC_TEXT);
        st.size = 16;
        int hy =s->fs2 ? hb.y + 2 : hb.y + 5;
        text_draw(d, cx + 44, hy, (const uint8_t *)UI_HDR_NAME, (int)strlen(UI_HDR_NAME), &st);
        text_draw(d, cx + (s->fs2 ? 283 : 268), hy, (const uint8_t *)UI_HDR_PRICE, (int)strlen(UI_HDR_PRICE), &st);
    }
    /* the list */
    SDL_Rect l = sh_list(s);
    frame95(d, l, 0x808080u, 0x000000u, 0xFFFFFFu, 0xC0C0C0u);
    if (!s->fs2) { /* FS1: the scroll bar covers the right frame edge; what shows of it (captured, x 526): D / K at the top rows, face grey at the second bottom row */
        fillr_rgb(d, mkr(l.x + l.w - 1, l.y, 1, 1), 0x808080u);
        fillr_rgb(d, mkr(l.x + l.w - 2, l.y + 1, 2, 1), 0x000000u);
        fillr_rgb(d, mkr(l.x + l.w - 1, l.y + l.h - 2, 1, 1), 0xC0C0C0u);
    }
    w95_wall(d, mkr(l.x + 2, l.y + 2, l.w - 4, l.h - 4));
    SDL_Rect clip0;
    SDL_GetClipRect(d, &clip0);
    SDL_Rect lc = mkr(l.x + 2, l.y + 2, l.w - 4, l.h - 4);
    SDL_SetClipRect(d, &lc);
    for (int i = 0; i <= shop_rows(s) - (s->fs2 ? 1 : 0); i++) {
        int k = s->top + i;
        if (k >= s->nitems)
            break;
        SDL_Rect r = shop_row_s(s, i);
        if (k == s->cur)
            w95_wall_sel(d, r);
        w95_item_icon(d, s->items[k], g->game == 2, r.x + 12, r.y + 2);
        TextStyle st = tstyle(RC_TEXT);
        st.size = 16;
        const char *nm = item_name(s->items[k]);
        text_draw(d, r.x + 41, r.y + 2, (const uint8_t *)nm, (int)strlen(nm), &st);
        char b[16];
        snprintf(b, sizeof b, "%d", shop_price(s, k));
        int pw = (int)strlen(b) * 8; /* bold sans numerals, 8 px each, right edge at the end of the price column */
        int px = r.x + (s->fs2 ? 313 : 296) - pw;
        if (!s->fs2) /* V22: FS1 prices are centred on the column (measured: '30' and '300' share the centre x = 404) */
            px = r.x + 289 - pw / 2;
        if (s->fs2) /* FS2 dialog font: regular 16 px MingLiU numerals */
            text_draw(d, px, r.y + 2, (const uint8_t *)b, (int)strlen(b), &st);
        else
            for (int q = 0; b[q]; q++) {
                char one[2] = {b[q], 0};
                Tbold(d, px + q * 8, r.y + 1, RC_TEXT, one);
                Tbold(d, px + q * 8 + 1, r.y + 1, RC_TEXT, one);
            }
    }
    SDL_SetClipRect(d, &clip0);
    if (shop_has_sbar(s))
        sbar95(d, l.x + l.w - (s->fs2 ? 2 : 0) - 18, l.y + 2, l.h - 4, s->nitems, shop_rows(s), s->top, l.x, l.y); /* FS1: the bar covers the list's right frame edge (captured: bar x 509..526) */
    /* description box (sunken static) */
    SDL_Rect db = s->fs2 ? mkr(cx, cy + 252, DESC_SHOP_FS2_W, DESC_SHOP_FS2_H) : mkr(cx, cy + 310, DESC_SHOP_FS1_W, DESC_SHOP_FS1_H);
    fillr_rgb(d, db, 0xC0C0C0u);
    fillr_rgb(d, mkr(db.x, db.y, db.w, 1), 0x808080u);
    fillr_rgb(d, mkr(db.x, db.y, 1, db.h), 0x808080u);
    fillr_rgb(d, mkr(db.x, db.y + db.h - 1, db.w, 1), 0xFFFFFFu);
    fillr_rgb(d, mkr(db.x + db.w - 1, db.y, 1, db.h), 0xFFFFFFu);
    if (s->nitems) {
        g_text_size = s->fs2 ? DESC_SHOP_FS2_SIZE : DESC_SHOP_FS1_SIZE; /* V22: FS1 description = 16 px lines on a 16 px pitch (measured) */
        /* padded off the frame (intentional difference, src/desc_box.h): the original's ink starts 1 px below and 3 px right of it */
        draw_desc(d, db.x + DESC_SHOP_TX, db.y + DESC_SHOP_TY, db.w - 2 * DESC_SHOP_TX,
                  s->fs2 ? DESC_SHOP_FS2_PITCH : DESC_SHOP_FS1_PITCH, com_text(0, s->items[s->cur]));
        g_text_size = 0;
    }
    /* 持有金 and the gold amount */
    {
        TextStyle st = tstyle(RC_TEXT);
        char b[16];
        snprintf(b, sizeof b, "%d", g->gold);
        if (s->fs2) { /* static 65535 "所持金額" (24 x 8 DU: only the first three characters fit) and the right aligned amount 1080 */
            st.size = 13;
            /* V29: shifted (+1, -1) / (+2, -1) against the capture of the original (best-fit offsets of both texts, 20.6 / 13.1 % -> 10.5 / 10.0 % differing pixels) */
            text_draw(d, cx + 260, cy + 253, (const uint8_t *)UI_HELD_GOLD_FS2, 6, &st);
            text_draw(d, cx + 356 - (int)strlen(b) * 7, cy + 253, (const uint8_t *)b, (int)strlen(b), &st);
        } else {
            st.size = 16; /* V22: measured on the original: 16 px label, the amount 2 px higher and 1 px to the right */
            text_draw(d, cx + 296, cy + 312, (const uint8_t *)UI_HELD_GOLD, (int)strlen(UI_HELD_GOLD), &st);
            int pw = (int)strlen(b) * 8, px = cx + 348 + 56 - 1 - pw;
            for (int q = 0; b[q]; q++) {
                char one[2] = {b[q], 0};
                Tbold(d, px + q * 8, cy + 311, RC_TEXT, one);
                Tbold(d, px + q * 8 + 1, cy + 311, RC_TEXT, one);
            }
        }
    }
    int can = s->nitems && shop_price(s, s->cur) <= g->gold;
    g_push_size = s->fs2 ? 13 : 15;
    push95(d, shop_buy_btn_s(s), UI_BUY "(B)", can, !s->qty.active); /* the quantity box takes the activation: the inactive window shows no default frame (captured) */
    if (s->fs2)
        push95(d, shop_list_btn_s(s), UI_PARTY_LIST "(L)", 1, 0);
    push95(d, shop_leave_btn_s(s), UI_LEAVE_SHOP "(R)", 1, 0);
    g_push_size = 12;
    g_plain = 0;
}

static void menu_done_shop(UiScreen *s, Game *g, int tag, int arg, int id)
{
    if (tag == MT_LEAVE) {
        if (id == 1) {
            s->done = 1;
            s->result = 0;
        }
    } else if (tag == MT_WHO) {
        Unit *pl[PARTY_SLOTS];
        int np = buyer_list(g, pl);
        if (id < 0 || id >= np)
            return;
        Unit *u = pl[id];
        int f = free_pack(u);
        int price = item_w(arg, 0x14);
        if (f < 0 || price > g->gold)
            return;
        u->pack[f] = (int16_t)arg;
        set_gold(g, (long)g->gold - price);
        sfx_register();
    }
}

/* ---------------------------------------------------------------------- */
/* roster                                                                  */
/* ---------------------------------------------------------------------- */

#define R_CX 340 /* content of the non-ability tabs (Win95 dialog 107 layout, measured from the original) */
#define R_CY 64

/* Dialog 107 is 266 x 203 dialog units in both games, but FS2's font makes the units narrower (2.0 px against FS1's 2.25):
 * its window, unit list and buttons differ while the right half sits at the same pixels (measured on captures of both
 * originals). The unit list box (style 0x50a10121: WS_VSCROLL without LBS_DISABLENOSCROLL) shows 5 rows of 80 px; with
 * more units it scrolls, its scroll bar at x 306..323. */
#define R_VIS 5
static int rl_x(const Game *g) { return g->game == 2 ? 56 : 22; } /* list client left; FS1 20 / FS2 54 is the sunken edge */
static int rl_scroll(const UiScreen *s) { return s->np > R_VIS; }
static int rl_right(const UiScreen *s) { return rl_scroll(s) ? 306 : 324; } /* client right (exclusive), left of the bar */
static SDL_Rect r_unit_row(const UiScreen *s, const Game *g, int i)
{
    return mkr(rl_x(g), 35 + (i - s->top) * 80, rl_right(s) - 1 - rl_x(g), 80);
}
static SDL_Rect r_tab(int i) { return mkr(330 + i * 63, 34, 60, 24); }
static SDL_Rect r_close(const Game *g) { return g->game == 2 ? mkr(470, 408, 88, 28) : mkr(488, 404, 113, 30); }
static SDL_Rect r_move(const Game *g) { return g->game == 2 ? mkr(358, 408, 88, 28) : mkr(344, 404, 113, 30); }
/* Pages 119 / 121 / 118 of the original (measured from live captures, docs/archive/verify/v6-v11.md): equipment boxes
 * (381, 73 + 39k, 196 x 23), the pack list box (381, 230, 196 x 84), the spell / item list box (333, 106, 247 x 184)
 * under a header strip (332, 74, 248 x 22), 販賣 button (346, 296, 70 x 23) and the text frame (332, 327, 248 x 69). */
static SDL_Rect r_sell_btn(void) { return mkr(346, 296, 70, 24); }
static SDL_Rect r_eq_row(int i)
{
    return i < 4 ? mkr(381, 73 + 39 * i, 196, 24) : mkr(382, 231 + (i - 4) * 18, 194, 18);
}
static SDL_Rect r_sk_row(int i) { return mkr(334, 107 + i * 18, 245, 18); }
static SDL_Rect r_it_row(int i) { return mkr(334, 107 + i * 18, 245, 18); }

UiScreen *ui_roster_open(Game *g)
{
    UiScreen *s = screen_new(K_ROSTER);
    if (!s)
        return NULL;
    s->fs2 = g->game == 2;
    s->np = roster_list(g, s->party);
    return s;
}

static void refresh(UiScreen *s, Game *g)
{
    if (s->kind == K_UNIT)
        return;
    if (s->kind == K_SHOP || s->kind == K_SLOTS || s->kind == K_LIST) {
        if (s->kind == K_SHOP)
            s->np = party_list(g, s->party);
        return;
    }
    s->np = roster_list(g, s->party);
    if (s->uc >= s->np)
        s->uc = s->np ? s->np - 1 : 0;
}

static Unit *cur_unit(UiScreen *s)
{
    return s->uc >= 0 && s->uc < s->np ? s->party[s->uc] : NULL;
}

/* inventory entries with count > 0 */
static int inv_list(Game *g, int *idx)
{
    int n = 0;
    for (int k = 0; k < 80; k++)
        if (g->inv[k].item > 0 && g->inv[k].count > 0)
            idx[n++] = k;
    return n;
}

static int tab_rows(UiScreen *s, Game *g)
{
    Unit *u = cur_unit(s);
    int idx[80];
    switch (s->tab) {
    case TAB_EQUIP: return 8;
    case TAB_SKILL: {
        int n = 0;
        for (int k = 0; u && k < 10; k++)
            if (u->magic[k] > 0)
                n++;
        return n;
    }
    case TAB_ITEM: return inv_list(g, idx);
    default: return 0;
    }
}

static void roster_clamp(UiScreen *s, Game *g)
{
    int lmax = s->np > R_VIS ? s->np - R_VIS : 0;
    if (s->top > lmax)
        s->top = lmax;
    if (s->top < 0)
        s->top = 0;
    int n = tab_rows(s, g);
    int *r = &s->row[s->tab];
    if (*r >= n)
        *r = n ? n - 1 : 0;
    if (*r < 0)
        *r = 0;
    if (s->tab == TAB_ITEM) {
        if (*r < s->rtop)
            s->rtop = *r;
        if (*r >= s->rtop + 10)
            s->rtop = *r - 9;
        if (s->rtop < 0)
            s->rtop = 0;
    }
}

static int eq_item_at(const Unit *u, int row)
{
    return row < 4 ? u->equip[row] : u->pack[row - 4];
}

static void eq_clear(Unit *u, int row)
{
    if (row < 4)
        u->equip[row] = 0;
    else
        u->pack[row - 4] = 0;
}

/* An item passes only to a unit within 4 tiles (|dx| + |dy|): FS1 always (0x439c40), FS2 only on the battle map (mode word 1,
 * 0x441970), not in town or over the shop. */
static int give_in_reach(const UiScreen *s, const Game *g, const Unit *u, const Unit *to)
{
    if (g->game == 2 && (s->mode || fs2_town_active(g)))
        return 1;
    return abs(u->x - to->x) + abs(u->y - to->y) <= 4;
}

/* TrackPopupMenu at (x, y): the Win95 popup of the original, no title and no cancel entry (Esc, a right click or a click beside it closes it) */
static W95Popup *eq_popup_begin(UiScreen *s, int tag, int row)
{
    menu_begin(s, tag, "", row);
    w95_popup_free(s->pop);
    s->pop = w95_popup_new();
    w95_popup_set_minw(s->pop, 0);
    return s->pop;
}

static void eq_activate(UiScreen *s, Game *g, int x, int y)
{
    Unit *u = cur_unit(s);
    int r = s->row[TAB_EQUIP], fs2 = g->game == 2;
    if (!u || eq_item_at(u, r) == 0)
        return;
    /* worn slots and pack slots share the sell and give entries, only the first entry differs (FS1 0x439a75, FS2 0x4417f6) */
    int item = eq_item_at(u, r);
    char b[96];
    W95Popup *p = eq_popup_begin(s, r < 4 ? MT_EQ_WORN : MT_EQ_PACK, r);
    if (r < 4) {
        int room = free_pack(u) >= 0;
        w95_popup_add(p, 0, room ? UI_UNEQUIP "(&R)" : fs2 ? UI_CANT_UNEQUIP_FS2 : UI_CANT_UNEQUIP, NULL, EQ_FIRST, room ? 0 : W95_GREY, 0);
    } else {
        int ok = item_w(item, 0x2E) < 3 && can_equip(u, item);
        w95_popup_add(p, 0, ok ? UI_TAB_EQUIP "(&E)" : fs2 ? UI_CANT_EQUIP_FS2 : UI_CANT_EQUIP, NULL, EQ_FIRST, ok ? 0 : W95_GREY, 0);
    }
    Unit *pl[PARTY_SLOTS];
    int np = party_list(g, pl);
    for (int i = 0; i < np; i++) { /* one entry per unit in reach, greyed when its pack is full (FS1 0x439bd1, FS2 0x44192d); every party
                                     * slot with an id, so FS2 also lists the hidden (state 9) members the roster leaves out */
        Unit *to = pl[i];
        if (to == u || !give_in_reach(s, g, u, to))
            continue;
        int room = free_pack(to) >= 0;
        snprintf(b, sizeof b, room ? UI_GIVE_FMT : fs2 ? UI_PACK_FULL_FMT_FS2 : UI_PACK_FULL_FMT, uname(to));
        w95_popup_add(p, 0, b, NULL, EQ_GIVE + i, room ? 0 : W95_GREY, 0);
    }
    /* the original lists the sale second; the port puts it last, away from the first entries (owner, 2026-12-14) */
    snprintf(b, sizeof b, UI_SELL_FMT "(&S)", item_w(item, 0x14) / 2);
    w95_popup_add(p, 0, b, NULL, EQ_SELL, 0, 0);
    w95_popup_open(p, x, y);
}

static void item_activate(UiScreen *s, Game *g)
{
    int idx[80];
    int n = inv_list(g, idx);
    int r = s->row[TAB_ITEM];
    if (!s->isel || r < 0 || r >= n)
        return;
    int item = g->inv[idx[r]].item;
    if (g->game == 2 && item_w(item, 0x14) <= 0) /* FS2: 販賣 is greyed for an item without a sale price (0x44256d) */
        return;
    s->qty.active = 1;
    s->qty.hold = 0;
    s->qty.mode = 1;
    s->qty.item = item;
    s->qty.price = item_w(item, 0x14);
    s->qty.max = g->inv[idx[r]].count;
    s->qty.n = 1;
}

static void menu_done_roster(UiScreen *s, Game *g, int tag, int arg, int id)
{
    Unit *u = cur_unit(s);
    if (!u)
        return;
    int item = eq_item_at(u, arg); /* arg = the row: 0..3 worn, 4..7 pack */
    if (!item)
        return;
    if (tag == MT_EQ_WORN || tag == MT_EQ_PACK) {
        if (id == EQ_FIRST && tag == MT_EQ_WORN) {
            int f = free_pack(u);
            if (f >= 0) {
                u->pack[f] = (int16_t)item;
                u->equip[arg] = 0;
            }
        } else if (id == EQ_FIRST) {
            int cls = item_w(item, 0x2E), slot;
            if (cls < 0 || cls > 2 || !can_equip(u, item))
                return;
            if (cls == 2) /* FS1 0x439822, FS2 0x4415a3: accessory 2 once accessory 1 is taken, even when both are taken (it is swapped out) */
                slot = u->equip[2] == 0 ? 2 : 3;
            else
                slot = cls;
            int old = u->equip[slot];
            u->equip[slot] = (int16_t)item;
            u->pack[arg - 4] = (int16_t)old;
        } else if (id == EQ_SELL) { /* command 40017 only opens the confirmation popup (menu 103 sub-menu 2; FS1 0x4398f6, FS2 0x441677) */
            int x = s->mx, y = s->my;
            if (x < 0)
                w95_popup_origin(s->pop, &x, &y);
            W95Popup *p = eq_popup_begin(s, MT_EQ_SELL, arg);
            w95_popup_add(p, 0, g->game == 2 ? UI_SELL_SURE_FS2 "(&S)" : UI_SELL_SURE "(&S)", NULL, EQ_SURE, 0, 0);
            w95_popup_add(p, 0, g->game == 2 ? UI_SELL_NO_FS2 "(&C)" : UI_SELL_NO "(&S)", NULL, EQ_KEEP, 0, 0);
            w95_popup_open(p, x, y);
        } else if (id >= EQ_GIVE && id - EQ_GIVE < PARTY_SLOTS) {
            Unit *pl[PARTY_SLOTS];
            int np = party_list(g, pl);
            if (id - EQ_GIVE >= np)
                return;
            Unit *to = pl[id - EQ_GIVE];
            int f = free_pack(to);
            if (f >= 0) {
                to->pack[f] = (int16_t)item;
                eq_clear(u, arg);
            }
        }
    } else if (tag == MT_EQ_SELL && id == EQ_SURE) { /* 40018 (FS1 0x43994b, FS2 0x4416cc) */
        set_gold(g, (long)g->gold + item_w(item, 0x14) / 2);
        eq_clear(u, arg);
        sfx_register();
    }
}

/* Dialog 119 (FS1 0x4393fa, FS2 0x44117b): the text box 1026 keeps the template's hint until an item row is DRAWN selected
 * (WM_DRAWITEM with ODS_SELECTED writes its ITEMCOM text, the only write); a click on one of the four worn-slot list boxes clears
 * that box's selection at once (LB_SETCURSEL -1 on its WM_COMMAND), so only the pack list (1032) keeps a highlighted row. The page is
 * created anew on every tab switch. The port's keyboard and wheel selection (no original counterpart) highlight the row as a list. */
static void eq_pick(UiScreen *s, int row, int highlight)
{
    Unit *u = cur_unit(s);
    s->row[TAB_EQUIP] = row;
    s->esel = highlight;
    s->edesc = 1 + (u ? eq_item_at(u, row) : 0);
}

/* The 裝備 page refresh (FS1 0x439f27, FS2 0x441c99) first moves the shown unit's pack items up over empty words, so the pack never
 * shows a gap: it runs when the page opens, when another unit is picked and after every command (equip, unequip, sell, give). It is
 * idempotent, so the port runs it every frame while the page shows a unit. A highlighted pack row whose item moved loses the
 * highlight (the exe's list box is rebuilt with no selection). */
static void eq_compact(UiScreen *s, Unit *u)
{
    int moved = 0;
    for (int i = 0; i < 3; i++)
        for (int j = i + 1; j < 4; j++)
            if (u->pack[i] == 0 && u->pack[j] != 0) {
                u->pack[i] = u->pack[j];
                u->pack[j] = 0;
                moved = 1;
            }
    if (moved && s->esel && s->row[TAB_EQUIP] >= 4)
        s->esel = 0;
}

static void roster_move_unit(UiScreen *s, int d)
{
    if (s->np <= 0)
        return;
    s->uc = (s->uc + d + s->np) % s->np;
    s->lsel = 1;
    s->esel = 0; /* the page is re-initialised: its lists lose their selection, the text box keeps its text */
    s->ssel = 0;
    if (s->uc < s->top) /* the list box scrolls the selection into view */
        s->top = s->uc;
    if (s->uc >= s->top + R_VIS)
        s->top = s->uc - R_VIS + 1;
}

/* a click on the unit list's scroll bar: arrows step a row, the track above / below the thumb pages */
static int roster_sbar_click(UiScreen *s, int x, int y)
{
    if (!rl_scroll(s) || x < 306 || x >= 324 || y < 34 || y >= 434)
        return 0;
    if (y < 52)
        s->top--;
    else if (y >= 416)
        s->top++;
    else {
        int trk = 364, th = (trk * R_VIS + s->np / 2) / s->np;
        int ty = 52 + (trk - th) * s->top / (s->np - R_VIS);
        s->top += y < ty ? -R_VIS : y >= ty + th ? R_VIS : 0;
    }
    return 1;
}

static void roster_set_tab(UiScreen *s, int t)
{
    if (t != s->tab) { /* the page is created anew: FS1's item list has no selection, FS2's selects row 0 (0x44247f) */
        s->isel = s->fs2 && t == TAB_ITEM;
        s->row[TAB_ITEM] = s->rtop = 0;
        s->ssel = 0;
        s->row[TAB_SKILL] = 0;
        s->esel = s->edesc = 0; /* the 裝備 page: no selection, the hint text */
        s->row[TAB_EQUIP] = 0;
    }
    s->tab = t;
}

/* 移動(M) and the double click on a unit row: the map scrolls to the unit and the window closes (0x43b993). Port extra: on the battle map
 * the unit is then selected as a click on it would do (battle_select_unit, from ui_finished; result = unit slot + 1). */
static void roster_goto_unit(UiScreen *s, Game *g)
{
    Unit *cu = cur_unit(s);
    s->done = 1;
    s->result = 0;
    if (cu && g->have_field) {
        field_center_on(&g->field, cu->x, cu->y);
        s->result = (int)(cu - g->field.stage.units) + 1;
    }
}

static void roster_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_TAB)
            roster_set_tab(s, (s->tab + ((e->key.keysym.mod & KMOD_SHIFT) ? 3 : 1)) % 4);
        else if ((k == SDLK_UP || k == SDLK_DOWN) && s->tab == TAB_ITEM && !s->isel)
            s->isel = 1; /* the first arrow key selects the first row (a list box without a selection) */
        else if ((k == SDLK_UP || k == SDLK_DOWN) && s->tab == TAB_SKILL && !s->ssel)
            s->ssel = 1;
        else if ((k == SDLK_UP || k == SDLK_DOWN) && s->tab == TAB_EQUIP && !s->esel)
            eq_pick(s, s->row[TAB_EQUIP], 1); /* port extra: the first arrow key highlights the current row */
        else if (k == SDLK_LEFT || k == SDLK_PAGEUP)
            roster_move_unit(s, -1);
        else if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN)
            roster_move_unit(s, 1);
        else if (k == SDLK_UP) {
            if (s->tab == TAB_STATS)
                roster_move_unit(s, -1);
            else if (s->row[s->tab] > 0)
                s->row[s->tab]--;
        } else if (k == SDLK_DOWN) {
            if (s->tab == TAB_STATS)
                roster_move_unit(s, 1);
            else
                s->row[s->tab]++;
        } else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z) {
            if (s->tab == TAB_EQUIP && s->esel) {
                SDL_Rect r = r_eq_row(s->row[TAB_EQUIP]);
                eq_activate(s, g, r.x + r.w / 2, r.y + r.h / 2);
            } else if (s->tab == TAB_ITEM)
                item_activate(s, g);
        } else if (k == SDLK_ESCAPE || k == SDLK_x) {
            s->done = 1;
            s->result = 0;
        }
    } else if (e->type == SDL_MOUSEWHEEL) {
        if (s->mx >= rl_x(g) - 2 && s->mx < 326 && s->my >= 32 && s->my < 436) /* over the unit list: scroll it */
            s->top -= e->wheel.y > 0 ? 1 : -1;
        else if (s->tab == TAB_EQUIP) {
            int r = s->row[TAB_EQUIP] - (s->esel ? (e->wheel.y > 0 ? 1 : -1) : 0);
            eq_pick(s, r < 0 ? 0 : r > 7 ? 7 : r, 1);
        } else if (s->tab == TAB_SKILL && !s->ssel)
            s->ssel = 1;
        else if (s->tab != TAB_STATS && (s->tab != TAB_ITEM || s->isel))
            s->row[s->tab] -= e->wheel.y > 0 ? 1 : -1;
    } else if (e->type == SDL_MOUSEMOTION) {
        int x = e->motion.x, y = e->motion.y;
        if (s->tab == TAB_EQUIP && s->esel && s->row[TAB_EQUIP] >= 4 && (e->motion.state & SDL_BUTTON_LMASK))
            for (int i = 4; i < 8; i++) { /* a drag in the pack list box; the worn slots are one-row boxes, hovering does nothing */
                SDL_Rect r = r_eq_row(i);
                if (inr(&r, x, y))
                    eq_pick(s, i, 1);
            }
        /* the 特技 and 道具 lists are Windows list boxes (panels 121 / 118): the selection follows the pointer only while the left button is
         * held (a drag from the clicked row), never on a plain hover */
        else if (s->tab == TAB_SKILL && s->ssel && (e->motion.state & SDL_BUTTON_LMASK))
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_sk_row(i);
                if (inr(&r, x, y))
                    s->row[TAB_SKILL] = i;
            }
        else if (s->tab == TAB_ITEM && s->isel && (e->motion.state & SDL_BUTTON_LMASK)) /* a drag moves the selection, it does not make one */
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_it_row(i);
                if (inr(&r, x, y))
                    s->row[TAB_ITEM] = s->rtop + i;
            }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            /* right-click on an equipment row = its popup; elsewhere = close */
            if (s->tab == TAB_EQUIP) {
                for (int i = 0; i < 8; i++) {
                    SDL_Rect r = r_eq_row(i);
                    if (inr(&r, x, y)) {
                        eq_pick(s, i, i >= 4);
                        eq_activate(s, g, x, y);
                        return;
                    }
                }
            }
            s->done = 1;
            s->result = 0;
            return;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        SDL_Rect cl = r_close(g);
        if (inr(&cl, x, y)) {
            s->done = 1;
            s->result = 0;
            return;
        }
        SDL_Rect mv = r_move(g);
        if (inr(&mv, x, y) && !(g->game == 2 && fs2_town_active(g))) { /* 移動(M): scroll the map to the selected unit and close */
            roster_goto_unit(s, g);
            return;
        }
        if (roster_sbar_click(s, x, y))
            return;
        for (int i = s->top; i < s->np && i < s->top + R_VIS; i++) {
            SDL_Rect r = r_unit_row(s, g, i);
            if (inr(&r, x, y) && y < 434) {
                if (i != s->uc)
                    s->ssel = 0;
                s->uc = i;
                s->lsel = 1;
                s->esel = 0;
                if (e->button.clicks >= 2 && !(g->game == 2 && fs2_town_active(g))) {
                    roster_goto_unit(s, g);
                    return;
                }
            }
        }
        for (int i = 0; i < 4; i++) {
            SDL_Rect r = r_tab(i);
            if (inr(&r, x, y))
                roster_set_tab(s, i);
        }
        int dbl = e->button.clicks >= 2;
        if (s->tab == TAB_EQUIP) {
            for (int i = 0; i < 8; i++) {
                SDL_Rect r = r_eq_row(i);
                if (inr(&r, x, y)) {
                    eq_pick(s, i, i >= 4); /* a worn slot shows its text but keeps no highlight */
                    if (dbl)
                        eq_activate(s, g, x, y);
                }
            }
        } else if (s->tab == TAB_SKILL) {
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_sk_row(i);
                if (inr(&r, x, y)) {
                    s->row[TAB_SKILL] = i;
                    s->ssel = 1;
                }
            }
        } else if (s->tab == TAB_ITEM) {
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_it_row(i);
                if (inr(&r, x, y) && s->rtop + i < inv_list(g, (int[80]){0})) {
                    s->row[TAB_ITEM] = s->rtop + i;
                    s->isel = 1;
                    if (dbl)
                        item_activate(s, g);
                }
            }
            SDL_Rect sb = r_sell_btn();
            if (inr(&sb, x, y))
                item_activate(s, g);
        }
    }
}

static void face_ensure(UiScreen *s, const Unit *u)
{
    if (s->face_id == u->id)
        return;
    if (s->face)
        SDL_FreeSurface(s->face);
    s->face = NULL;
    s->face_id = u->id;
    char path[64];
    snprintf(path, sizeof path, "BMP/FACE%02dA.BMP", u->id);
    SDL_Surface *raw = video_load_bmp(path);
    if (raw) {
        s->face = video_to_argb(raw, raw->format->BitsPerPixel == 8 ? 255 : -1);
        SDL_FreeSurface(raw);
    }
}

static void sunken(SDL_Surface *d, SDL_Rect r)
{
    w95_bevel(d, r, 1);
}

static void stats_draw(UiScreen *s, Game *g, SDL_Surface *d, const Unit *u)
{
    /* portrait frame (one grey 128 line top-left, white bottom-right): WALL texture, the face (240 x 192) cut to 240 x 176 */
    fillr_rgb(d, mkr(336, 60, 241, 1), 0x808080u);
    fillr_rgb(d, mkr(336, 60, 1, 177), 0x808080u);
    fillr_rgb(d, mkr(336, 237, 242, 1), 0xFFFFFFu);
    fillr_rgb(d, mkr(577, 60, 1, 178), 0xFFFFFFu);
    w95_wall(d, mkr(337, 61, 240, 176));
    if (s->face) {
        SDL_Rect clip;
        SDL_GetClipRect(d, &clip);
        SDL_Rect cr = mkr(337, 61, 240, 176);
        SDL_SetClipRect(d, &cr);
        SDL_Rect dr = {337, 61, 0, 0};
        SDL_BlitSurface(s->face, NULL, d, &dr);
        SDL_SetClipRect(d, &clip);
    }
    /* name / race / level row; the boxes are etched frames */
    etched(d, mkr(334, 240, 246, 23));
    T(d, 342, 243, RC_TEXT, bui_unit_name(u));
    Tr(d, g->game == 2 ? 528 : 538, 243, RC_TEXT, race_name(u->race)); /* page 117 control 1010 is SS_RIGHT (FS1 61 + 41 du, FS2 56 + 41) */
    char lv[16];
    snprintf(lv, sizeof lv, "L%d", u->level);
    T(d, 558, 243, RC_TEXT, lv);
    /* stat block */
    etched(d, mkr(334, 266, 178, 136));
    static const char *lbl[7] = {UI_LBL_HP "(HP)", UI_LBL_MP "(MP)", UI_LBL_ATK, UI_LBL_DEF, UI_LBL_WIS, UI_LBL_MGR, UI_LBL_AGR};
    int val[5] = {unit_atk(u), unit_dfn(u), unit_wis(u), unit_mgr(u), unit_agr(u)};
    int base[5] = {u->str + u->buff[0], u->def + u->buff[1], u->wis + u->buff[2], u->mgr + u->buff[3], u->agr + u->buff[4]};
    for (int k = 0; k < 7; k++) {
        int y = 269 + (k * 113 + 3) / 6; /* measured 18.8 px row pitch of the original */
        T(d, 342, y, RC_TEXT, lbl[k]);
        if (k == 0)
            Tf(d, 430, y, RC_TEXT, "%3d/%3d", u->hp, u->maxhp);
        else if (k == 1)
            Tf(d, 430, y, RC_TEXT, "%3d/%3d", u->mp, u->maxmp);
        else {
            int b = val[k - 2] - base[k - 2]; /* the equipment part */
            Tf(d, 430, y, RC_TEXT, "%3d(%c%2d)", val[k - 2], b < 0 ? '-' : '+', b < 0 ? -b : b);
        }
    }
    /* experience / elements */
    etched(d, mkr(518, 266, 62, 47));
    T(d, 519 + (60 - tw(UI_LBL_EXP)) / 2, 269, RC_TEXT, UI_LBL_EXP);
    char ex[16];
    snprintf(ex, sizeof ex, "%d", u->exp);
    Tr(d, 570, 288, RC_TEXT, ex);
    etched(d, mkr(518, 316, 62, 85));
    T(d, 519 + (60 - tw(UI_LBL_ELEM)) / 2, 323, RC_TEXT, UI_LBL_ELEM);
    for (int k = 0, row = 0; k < 3; k++) { /* element icons with their strength (WALL.BMP sheet, 16 px cells) */
        int v = unit_elem(u, k);
        if (!v)
            continue;
        w95_sheet_blit(d, mkr((k * 2 + (v < 0)) * 16, 208, 16, 16), 527, 346 + row * 22);
        char nb[16];
        snprintf(nb, sizeof nb, "%d", v < 0 ? -v : v);
        Tr(d, 570, 344 + row * 22, RC_TEXT, nb);
        row++;
    }
}

static void win_button(SDL_Surface *d, SDL_Rect r, const char *label, int enabled, int focus, int pressed)
{
    pressed |= btn_note(r, enabled);
    fillr_rgb(d, r, 0xC0C0C0u);
    if (g_btn95) { /* the 3D light grey is the face grey on the 256-colour screen: one visible line each side (raised: white
                    * top-left, grey 128 inside the black bottom-right; pressed: black and grey 128 top-left, white bottom-right) */
        uint32_t tl = pressed ? 0x000000u : 0xFFFFFFu, br = pressed ? 0xFFFFFFu : 0x000000u;
        fillr_rgb(d, mkr(r.x, r.y, r.w - 1, 1), tl);
        fillr_rgb(d, mkr(r.x, r.y, 1, r.h - 1), tl);
        fillr_rgb(d, mkr(r.x, r.y + r.h - 1, r.w, 1), br);
        fillr_rgb(d, mkr(r.x + r.w - 1, r.y, 1, r.h), br);
        if (pressed) {
            fillr_rgb(d, mkr(r.x + 1, r.y + 1, r.w - 3, 1), 0x808080u);
            fillr_rgb(d, mkr(r.x + 1, r.y + 1, 1, r.h - 3), 0x808080u);
        } else {
            fillr_rgb(d, mkr(r.x + 1, r.y + r.h - 2, r.w - 2, 1), 0x808080u);
            fillr_rgb(d, mkr(r.x + r.w - 2, r.y + 1, 1, r.h - 2), 0x808080u);
        }
    } else
        w95_bevel(d, r, pressed);
    int x = r.x + (r.w - tw(label)) / 2 + pressed, y = r.y + (r.h - 16) / 2 + pressed - g_btn95;
    if (g_btn95 && g_btn_left) /* the roster's page tabs: the label at the left, 7 px in */
        x = r.x + 7 + pressed;
    else if (g_btn95)
        x++; /* centred: keep the 1 px T() takes off */
    T(d, x, y, enabled ? RC_TEXT : RC_DIM, label);
    const char *hk = strrchr(label, '(');
    if (hk && hk[1] && hk[2] == ')') { /* "(M)": the letter is underlined */
        char pre[64];
        snprintf(pre, sizeof pre, "%.*s(", (int)(hk - label), label);
        fillr_rgb(d, mkr(x + tw(pre), y + 15, 8, 1), enabled ? RC_TEXT : RC_DIM);
    }
    int fi = g_btn95 ? 3 : 4; /* focus rectangle inset */
    if (focus)
        for (int xx = r.x + fi; xx < r.x + r.w - fi; xx += 2) {
            fillr_rgb(d, mkr(xx, r.y + fi, 1, 1), 0);
            fillr_rgb(d, mkr(xx, r.y + r.h - 1 - fi, 1, 1), 0);
        }
    if (focus)
        for (int yy = r.y + fi; yy < r.y + r.h - fi; yy += 2) {
            fillr_rgb(d, mkr(r.x + fi, yy, 1, 1), 0);
            fillr_rgb(d, mkr(r.x + r.w - 1 - fi, yy, 1, 1), 0);
        }
}

static void roster_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    Unit *u = cur_unit(s);
    roster_clamp(s, g);
    g_plain = 1;
    int fs2 = g->game == 2;
    g_fixed = fs2; /* dialog 107 and its pages 118 / 119 / 121 use 細明體 in FS2 */
    g_btn95 = 1;
    w95_window(d, fs2 ? mkr(51, 10, 538, 431) : mkr(17, 10, 605, 431), fs2 ? UI_ROSTER_FS2 : UI_ROSTER); /* FS2 renames the dialog caption */
    /* left: one 80-px row per unit on the WALL texture, 5 rows in view */
    int lx = rl_x(g);
    sunken(d, mkr(lx - 2, 32, 328 - lx, 404));
    SDL_Rect lc = mkr(lx, 34, rl_right(s) - lx, 400), oclip;
    w95_wall(d, lc);
    SDL_GetClipRect(d, &oclip);
    SDL_SetClipRect(d, &lc);
    for (int i = s->top; i < s->np && i < s->top + R_VIS; i++) {
        SDL_Rect r = r_unit_row(s, g, i);
        const Unit *pu = s->party[i];
        int sel = i == s->uc && s->lsel; /* both originals open with no row selected (kit saves FS1 5, FS2 6), from the map or the FS2 shop */
        if (sel)
            w95_wall_sel(d, r);
        /* front view whatever the unit's facing (bui_unit_sprite) */
        bui_unit_sprite(d, &g->field, pu, r.x + 32, r.y + 67); /* measured on the original capture (state8_roster.png right half) */
        T(d, r.x + 66, r.y + 10, RC_TEXT, bui_unit_name(pu));
        T(d, r.x + 213, r.y + 10, RC_TEXT, bui_state_name(pu->state));
        if (fs2) { /* FS2: the labels in the plain dialog font, both bar frames 4 / 6 px further left */
            T(d, r.x + 67, r.y + 29, RC_TEXT, "HP");
            T(d, r.x + 67, r.y + 49, RC_TEXT, "MP");
        } else {
            Tbold(d, r.x + 67, r.y + 29, RC_TEXT, "HP");
            Tbold(d, r.x + 67, r.y + 49, RC_TEXT, "MP");
        }
        int hx = r.x + (fs2 ? 82 : 86), mx = r.x + (fs2 ? 82 : 88);
        {
            SDL_Rect fr = sel ? mkr(160, 192, 154, 16) : mkr(0, 160, 154, 16);
            w95_sheet_blit(d, fr, hx, r.y + 31);
            w95_sheet_blit(d, fr, mx, r.y + 51);
        }
        /* FS1 0x43b586..0x43b7d7: the bars are WALL sheet strips, 1 px per point, at most 150, over the frames at (+2, +0):
         * HP = red strip (0, 192) as long as max HP, the green strip (0, 176) over it as long as HP (the red part is the HP lost);
         * MP = strip (160, 176) as long as max MP, strip (160, 160) over it as long as MP */
#define BAR_LEN(v) ((v) < 0 ? 0 : (v) > 150 ? 150 : (v))
        w95_sheet_blit(d, mkr(0, 192, BAR_LEN(pu->maxhp), 16), hx + 2, r.y + 31);
        w95_sheet_blit(d, mkr(0, 176, BAR_LEN(pu->hp), 16), hx + 2, r.y + 31);
        w95_sheet_blit(d, mkr(160, 176, BAR_LEN(pu->maxmp), 16), mx + 2, r.y + 51);
        w95_sheet_blit(d, mkr(160, 160, BAR_LEN(pu->mp), 16), mx + 2, r.y + 51);
#undef BAR_LEN
    }
    SDL_SetClipRect(d, &oclip);
    if (rl_scroll(s))
        sbar95(d, 306, 34, 400, s->np, R_VIS, s->top, 306, 34 + 18);
    /* right: tabs and the page */
    static const char *tabs[4] = {UI_TAB_STATS, UI_TAB_EQUIP, UI_TAB_SKILL, UI_ITEM};
    for (int i = 0; i < 4; i++) {
        SDL_Rect r = r_tab(i);
        g_btn_left = 1;
        g_text_size = 16; /* dialog 107's own font is 12 pt (the pages' 11 pt) */
        win_button(d, r, tabs[i], 1, 0, i == s->tab); /* the open page's tab stays pressed (no focus rectangle) */
        g_btn_left = 0;
        g_text_size = 0;
    }
    char desc[512] = "";
    if (u) {
        if (s->tab == TAB_STATS) {
            face_ensure(s, u);
            stats_draw(s, g, d, u);
        } else {
            /* the pages sit on the dialog face (no wall texture); framed boxes are wall-textured and sunken */
            if (s->tab == TAB_EQUIP) {
                static const char *slot_lbl[4] = {UI_SLOT_WEAPON, UI_SLOT_ARMOR, UI_SLOT_ACC1, UI_SLOT_ACC2};
                for (int i = 0; i < 4; i++) {
                    SDL_Rect r = r_eq_row(i);
                    T12(d, 337, r.y + 4, RC_TEXT, slot_lbl[i]);
                    sunken(d, r);
                    w95_wall(d, mkr(r.x + 1, r.y + 1, r.w - 2, r.h - 2));
                    int sel = s->esel && i == s->row[TAB_EQUIP];
                    if (sel)
                        fill_alpha(d, mkr(r.x + 2, r.y + 2, r.w - 4, r.h - 4), 0x000080u, 255);
                    int it = eq_item_at(u, i);
                    if (it)
                        w95_item_icon(d, it, g->game == 2, r.x + 5, r.y + 3);
                    T(d, r.x + 28, r.y + 4, sel ? 0xFFFFFFu : RC_TEXT, it ? item_name(it) : UI_NOTHING);
                }
                T12(d, 337, 238, RC_TEXT, g->game == 2 ? UI_CARRY_FS2 : UI_CARRY); /* dialog 119: FS1 持有物, FS2 所持物 */
                SDL_Rect pb = mkr(381, 229, 196, 85);
                sunken(d, pb);
                w95_wall(d, mkr(pb.x + 1, pb.y + 1, pb.w - 2, pb.h - 2));
                for (int i = 4; i < 8; i++) {
                    SDL_Rect r = r_eq_row(i);
                    int sel = s->esel && i == s->row[TAB_EQUIP];
                    if (sel)
                        fill_alpha(d, r, 0x000080u, 255);
                    int it = eq_item_at(u, i);
                    if (it) {
                        w95_item_icon(d, it, g->game == 2, r.x + 2, r.y + 1);
                        T(d, r.x + 22, r.y, sel ? 0xFFFFFFu : RC_TEXT, item_name(it));
                    }
                }
                if (s->esel)
                    s->edesc = 1 + eq_item_at(u, s->row[TAB_EQUIP]); /* a highlighted row: its item (it changes when equipped / unequipped) */
                if (!s->edesc)
                    snprintf(desc, sizeof desc, "%s", g->game == 2 ? UI_EQ_HINT_FS2 : UI_EQ_HINT);
                else if (s->edesc > 1)
                    snprintf(desc, sizeof desc, "%s", com_text(0, s->edesc - 1));
            } else {
                int idx[80];
                int n = s->tab == TAB_ITEM ? inv_list(g, idx) : 0;
                SDL_Rect hb = mkr(332, 73, 249, 24);
                sunken(d, hb);
                w95_wall(d, mkr(hb.x + 1, hb.y + 1, hb.w - 2, hb.h - 2));
                T(d, 356, 79, RC_TEXT, UI_HDR_NAME);
                Tr(d, s->tab == TAB_ITEM ? 544 : 550, 79, RC_TEXT, s->tab == TAB_ITEM ? UI_HDR_COUNT : UI_LBL_MP);
                SDL_Rect lb = mkr(332, 106, 249, s->tab == TAB_ITEM ? 185 : 205);
                sunken(d, lb);
                w95_wall(d, mkr(lb.x + 2, lb.y + 2, lb.w - 4, lb.h - 4));
                if (s->tab == TAB_SKILL) {
                    int row = 0;
                    for (int k = 0; k < 10; k++) {
                        int m = u->magic[k];
                        if (m <= 0)
                            continue;
                        SDL_Rect r = r_sk_row(row);
                        int sel = s->ssel && row == s->row[TAB_SKILL];
                        if (sel) {
                            fill_alpha(d, r, 0x000080u, 255);
                            snprintf(desc, sizeof desc, "%s", com_text(1, m)); /* drawn selected: 1039 := its MAGICCOM text (FS1 0x43a209) */
                        }
                        T(d, r.x + 22, r.y, sel ? 0xFFFFFFu : RC_TEXT, magic_name(m));
                        int cost = magic_w(m, 0x16);
                        Tf(d, r.x + r.w - 30, r.y, sel ? 0xFFFFFFu : RC_TEXT, "%2d", cost < 0 ? -cost : cost);
                        row++;
                    }
                } else {
                    for (int i = 0; i < 10 && s->rtop + i < n; i++) {
                        int k = s->rtop + i;
                        SDL_Rect r = r_it_row(i);
                        int sel = s->isel && k == s->row[TAB_ITEM];
                        if (sel)
                            fill_alpha(d, r, 0x000080u, 255);
                        w95_item_icon(d, g->inv[idx[k]].item, g->game == 2, r.x + 2, r.y + 1);
                        T(d, r.x + 22, r.y, sel ? 0xFFFFFFu : RC_TEXT, item_name(g->inv[idx[k]].item));
                        {
                            char cb[16];
                            snprintf(cb, sizeof cb, "%d", g->inv[idx[k]].count);
                            Tbold(d, r.x + r.w - 47, r.y + 1, sel ? 0xFFFFFFu : RC_TEXT, cb);
                        }
                    }
                    if (n && s->isel) {
                        int k = s->row[TAB_ITEM];
                        if (k < n)
                            snprintf(desc, sizeof desc, "%s", com_text(0, g->inv[idx[k]].item));
                    }
                    int sellable = n > 0;
                    if (g->game == 2) /* FS2: EnableWindow(販賣, item && price word +0x14 > 0) for the selected row (0x44256d) */
                        sellable = n > 0 && s->isel && s->row[TAB_ITEM] < n && item_w(g->inv[idx[s->row[TAB_ITEM]]].item, 0x14) > 0;
                    win_button(d, r_sell_btn(), UI_SELL "(S)", sellable, 0, 0);
                    /* dialog 118: FS1 持有金 at (80, 148) du, FS2 所持金額 at (71, 149) du (1.75 x 1.65 px per du from the page origin x 332) */
                    if (g->game == 2)
                        T12(d, 456, 303, RC_TEXT, UI_HELD_GOLD_FS2);
                    else
                        T12(d, 472, 301, RC_TEXT, UI_HELD_GOLD);
                    {
                        char gb[16];
                        snprintf(gb, sizeof gb, "%d", g->gold);
                        T12(d, 528, 301, RC_TEXT, gb);
                    }
                    if (!desc[0])
                        snprintf(desc, sizeof desc, "%s", UI_SELL_HINT);
                }
            }
            /* the description box is a 1 px frame, not the 2 px sunken edge: grey (128) on the top / left, white on the bottom / right, 249 x 70 from
             * (332, 327) in the original (measured on the original FS1 roster 道具 page, out/after_ui/roster_items_orig_vs_port.png: the old 2 px edge put
             * a black line under the text's first row).  The port's frame is 249 x 72: two rows taller, so the text can keep clear of all four edges
             * (intentional difference, README; layout in src/desc_box.h). */
            fillr_rgb(d, mkr(DESC_ROSTER_X, DESC_ROSTER_Y, DESC_ROSTER_W - 1, 1), 0x808080u);
            fillr_rgb(d, mkr(DESC_ROSTER_X, DESC_ROSTER_Y, 1, DESC_ROSTER_H - 1), 0x808080u);
            fillr_rgb(d, mkr(DESC_ROSTER_X + 1, DESC_ROSTER_Y + DESC_ROSTER_H - 1, DESC_ROSTER_W - 1, 1), 0xFFFFFFu);
            fillr_rgb(d, mkr(DESC_ROSTER_X + DESC_ROSTER_W - 1, DESC_ROSTER_Y + 1, 1, DESC_ROSTER_H - 1), 0xFFFFFFu);
            /* the original's description box uses the 12 px face on a 13 px pitch (FS2 capture of the 裝備 page: four lines, ink from box + (2, 1));
             * ITEMCOM / MAGICCOM texts run to five lines, the last one often the stat bonus. The old 15 px / 18 px layout showed three. */
            if (desc[0]) {
                int ts = g_text_size;
                g_text_size = DESC_ROSTER_SIZE;
                draw_desc(d, DESC_ROSTER_X + DESC_ROSTER_TX, DESC_ROSTER_Y + DESC_ROSTER_TY, DESC_ROSTER_TW, DESC_ROSTER_PITCH, desc);
                g_text_size = ts;
            }
        }
    }
    g_text_size = 16;
    win_button(d, r_move(g), UI_MOVE "(M)", !(g->game == 2 && fs2_town_active(g)) && !s->mode, 0, 0); /* greyed on the FS2 town map (no battle map to scroll) */
    win_button(d, r_close(g), UI_CLOSE "(C)", 1, 1, 0);
    g_text_size = 0;
    g_plain = 0;
    g_fixed = 0;
    g_btn95 = 0;
}

/* ---------------------------------------------------------------------- */
/* unit detail dialog (resources 144 / 145, procedure 0x43c7cf)             */
/* ---------------------------------------------------------------------- */

/* Dialog units -> pixels, measured on live captures of both dialogs in both games (2026-12-14): base units 8 x 15, so one unit is 2 px wide and
 * 1.875 px high; frame 3, caption 19. Client origin = (ox, oy). */
#define DU_H(v) (((v) * 15 + 4) / 8)
#define DU_X(v) (s->ox + (v) * 2)
#define DU_Y(v) (s->oy + DU_H(v))

static SDL_Rect du_rect(const UiScreen *s, int x, int y, int w, int h)
{
    return mkr(DU_X(x), DU_Y(y), w * 2, DU_H(h));
}

/* a group box: its frame starts half a text line (7 px) below the top of the control */
static void etched(SDL_Surface *d, SDL_Rect r);
static void du_group(const UiScreen *s, SDL_Surface *d, int x, int y, int w, int h)
{
    SDL_Rect r = du_rect(s, x, y, w, h);
    etched(d, mkr(r.x, r.y + 7, r.w, r.h - 7));
}

/* a static with a thin sunken edge (WS_EX_STATICEDGE / SS_SUNKEN): the edge is the outermost pixel of the control; returns the inside */
static SDL_Rect du_sunken(const UiScreen *s, SDL_Surface *d, int x, int y, int w, int h)
{
    SDL_Rect r = du_rect(s, x, y, w, h);
    fillr_rgb(d, mkr(r.x, r.y, r.w - 1, 1), 0x808080u);
    fillr_rgb(d, mkr(r.x, r.y, 1, r.h - 1), 0x808080u);
    fillr_rgb(d, mkr(r.x, r.y + r.h - 1, r.w, 1), 0xFFFFFFu);
    fillr_rgb(d, mkr(r.x + r.w - 1, r.y, 1, r.h), 0xFFFFFFu);
    return mkr(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
}

UiScreen *ui_unit_open(Game *g, Unit *u)
{
    (void)g;
    UiScreen *s = screen_new(K_UNIT);
    if (!s)
        return NULL;
    s->unit = u;
    /* 0: dialog 144 (monster card), 1: dialog 145 (named unit); FS2 also takes 144 for id 24 (0x4448a9) */
    s->tab = !(u->id == generic_id() || u->id >= 30 || (g->game == 2 && u->id == 24));
    int cw = s->tab ? 210 : 131, ch = s->tab ? 130 : 151;
    int w = cw * 2 + 6, h = DU_H(ch) + 25; /* frame 3 + caption 19 + frame 3 */
    s->win = mkr((640 - w) / 2, (480 - h) / 2, w, h); /* DS_CENTER */
    /* WM_INITDIALOG (0x43c8f1): GetCursorPos is saved, then SetCursorPos puts the pointer on the centre of the close button
     * (control 0x428, the default button) */
    video_mouse_pos(&s->pmx, &s->pmy);
    s->ox = s->win.x + 3;
    s->oy = s->win.y + 22;
    SDL_Rect cb = s->tab ? du_rect(s, 161, 114, 44, 14) : du_rect(s, 41, 136, 44, 14);
    video_warp_mouse(cb.x + cb.w / 2, cb.y + cb.h / 2);
    return s;
}

/* DrawEdge(EDGE_ETCHED) as the original's dialogs paint it: outer sunken edge (grey top / left, white bottom / right, the other two corners mitred
 * to the bottom / right colour), inner raised edge one pixel in (white top / left, grey bottom / right).  Measured on the original roster capture
 * (the name / race row: white at its top-right corner pixel, grey inner right edge starting one row below the top). */
static void etched(SDL_Surface *d, SDL_Rect r)
{
    const uint32_t G = 0x808080u, W = 0xFFFFFFu;
    fillr_rgb(d, mkr(r.x, r.y, r.w - 1, 1), G);
    fillr_rgb(d, mkr(r.x, r.y, 1, r.h - 1), G);
    fillr_rgb(d, mkr(r.x + r.w - 1, r.y, 1, r.h), W);
    fillr_rgb(d, mkr(r.x, r.y + r.h - 1, r.w, 1), W);
    fillr_rgb(d, mkr(r.x + 1, r.y + 1, r.w - 3, 1), W);
    fillr_rgb(d, mkr(r.x + 1, r.y + 1, 1, r.h - 3), W);
    fillr_rgb(d, mkr(r.x + r.w - 2, r.y + 1, 1, r.h - 3), G);
    fillr_rgb(d, mkr(r.x + 1, r.y + r.h - 2, r.w - 2, 1), G);
}

/* static text in a control: align 0 left, 1 centre, 2 right */
static void du_text(UiScreen *s, SDL_Surface *d, int x, int y, int w, int align, const char *t)
{
    int px = DU_X(x), pw = w * 2, tx = px;
    if (align == 1)
        tx = px + (pw - tw(t)) / 2;
    else if (align == 2)
        tx = px + pw - tw(t);
    T(d, tx, DU_Y(y) - 1, RC_TEXT, t);
}

static void unit_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    Unit *u = s->unit;
    int big = s->tab; /* dialog 145 */
    char buf[64];
    g_plain = 1;
    g_fixed = g->game == 2; /* both FS2 templates use the fixed-pitch 細明體, 11 pt = 15 px */
    g_text_size = g_fixed ? 15 : 0;
    snprintf(buf, sizeof buf, UI_D_IDENTITY, bui_unit_name(u));
    w95_window(d, s->win, buf);
    /* frame fixed items: (label y offsets from the resource tables) */
    static const char *lbl[7] = {UI_LBL_HP "(HP)", UI_LBL_MP "(MP)", UI_LBL_ATK, UI_LBL_DEF, UI_LBL_WIS, UI_LBL_MGR, UI_LBL_AGR};
    int lx = big ? 128 : 6, vx = big ? 172 : 50, vw = big ? 32 : 40;
    int ly0 = big ? 6 : 64;
    static const int ybig[7] = {6, 16, 26, 37, 47, 56, 66};
    int val[5] = {unit_atk(u), unit_dfn(u), unit_wis(u), unit_mgr(u), unit_agr(u)};
    int base[5] = {u->str + u->buff[0], u->def + u->buff[1], u->wis + u->buff[2], u->mgr + u->buff[3], u->agr + u->buff[4]};
    for (int k = 0; k < 7; k++) {
        int y = big ? ybig[k] : ly0 + 10 * k;
        du_text(s, d, lx, y, 32, 0, lbl[k]);
        if (k == 0)
            snprintf(buf, sizeof buf, "%3d/%3d", u->hp, u->maxhp);
        else if (k == 1)
            snprintf(buf, sizeof buf, "%3d/%3d", u->mp, u->maxmp);
        else {
            int bn = val[k - 2] - base[k - 2];
            snprintf(buf, sizeof buf, "%3d(%c%2d)", val[k - 2], bn < 0 ? '-' : '+', bn < 0 ? -bn : bn);
        }
        du_text(s, d, vx, y, vw, 0, buf);
    }
    /* elements: swatch + value */
    int ex = big ? 128 : 102, tx = big ? 138 : 112, ey0 = big ? 93 : 104, ey = big ? 10 : 10;
    for (int k = 0, row = 0; k < 3; k++) {
        int v = unit_elem(u, k);
        if (!v)
            continue;
        SDL_Rect sw = du_rect(s, ex, ey0 + row * ey, 6, 6);
        w95_sheet_blit(d, mkr((k * 2 + (v < 0)) * 16, 208, 16, 16), sw.x, sw.y);
        snprintf(buf, sizeof buf, "%d", v < 0 ? -v : v);
        du_text(s, d, tx, ey0 + row * ey, 12, 2, buf);
        row++;
    }
    du_text(s, d, big ? 132 : 106, big ? 82 : 93, 16, 0, UI_LBL_ELEM);
    if (!big) {
        du_group(s, d, 2, 0, 127, 60);
        du_group(s, d, 2, 58, 91, 76);
        du_group(s, d, 98, 58, 31, 29);
        du_group(s, d, 98, 85, 31, 49);
        du_text(s, d, 42, 8, 66, 0, race_name(u->race));
        snprintf(buf, sizeof buf, "L%d", u->level);
        du_text(s, d, 102, 8, 22, 2, buf);
        du_text(s, d, 106, 66, 16, 0, UI_LBL_STATE);
        du_text(s, d, 102, 76, 23, 1, bui_state_name(u->state));
        /* the unit's sprite on the button face, feet at (w/2, h - 16) of the 35 x 50 box */
        SDL_Rect sp = du_rect(s, 5, 7, 35, 50);
        fillr_rgb(d, sp, 0xC0C0C0u);
        SDL_Rect clip;
        SDL_GetClipRect(d, &clip);
        SDL_SetClipRect(d, &sp);
        bui_unit_sprite(d, &g->field, u, sp.x + sp.w / 2, sp.y + sp.h - 16);
        SDL_SetClipRect(d, &clip);
        /* RACECOM text */
        draw_text_block(d, DU_X(42), DU_Y(21) - 1, 85 * 2, 3, 15, RC_TEXT, com_text(2, u->race + 1));
        du_text(s, d, 0, 0, 0, 0, "");
        snprintf(buf, sizeof buf, "%5d", u->exp);
    } else {
        du_group(s, d, 124, 0, 84, 77);
        du_group(s, d, 124, 74, 31, 54);
        du_group(s, d, 157, 74, 51, 38);
        /* the portrait */
        SDL_Rect fr = du_sunken(s, d, 2, 4, 121, 95);
        w95_wall(d, fr);
        face_ensure(s, u);
        if (s->face) {
            SDL_Rect clip;
            SDL_GetClipRect(d, &clip);
            SDL_SetClipRect(d, &fr);
            SDL_Rect dr = {fr.x, fr.y, 0, 0};
            SDL_BlitSurface(s->face, NULL, d, &dr);
            SDL_SetClipRect(d, &clip);
        }
        int fs2 = g->game == 2; /* the FS2 template has no name field (1008), only the race, and the level row sits 3 units higher */
        if (!fs2)
            du_text(s, d, 159, 80, 47, 0, bui_unit_name(u));
        du_text(s, d, 159, fs2 ? 82 : 90, 47, 0, race_name(u->race));
        snprintf(buf, sizeof buf, "L%d", u->level);
        du_text(s, d, 161, fs2 ? 98 : 101, 14, 0, buf);
        du_text(s, d, 180, fs2 ? 97 : 100, 24, 2, bui_state_name(u->state));
        /* the description, joined to three full lines (README): 15 characters a line with an even margin, the whole width when that is not enough */
        SDL_Rect tb = du_sunken(s, d, 2, 100, 121, 27);
        char com[512];
        text_flow_desc(com, sizeof com, com_text(2, u->race + 1), 0);
        TextStyle st = tstyle(RC_TEXT);
        TextLine tl[4];
        int cw = text_wrap((const uint8_t *)com, (int)strlen(com), 15 * 15, &st, tl, 4) > 3 ? tb.w : 15 * 15;
        draw_text_block(d, tb.x + (tb.w - cw) / 2, tb.y + 1, cw, 3, 15, RC_TEXT, com);
    }
    SDL_Rect cb = big ? du_rect(s, 161, 114, 44, 14) : du_rect(s, 41, 136, 44, 14);
    fillr_rgb(d, cb, 0x000000u); /* the default button: a black line around the raised button */
    g_btn95 = 1;
    win_button(d, mkr(cb.x + 1, cb.y + 1, cb.w - 2, cb.h - 2), UI_CLOSE "(C)", 1, 1, 0);
    g_btn95 = 0;
    g_text_size = 0;
    g_fixed = 0;
    g_plain = 0;
}

static void unit_event(UiScreen *s, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_ESCAPE)
            s->done = 1;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_c) { /* the button's command 0x428 */
            s->done = 1;
            video_warp_mouse(s->pmx, s->pmy);
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        SDL_Rect cb = s->tab ? du_rect(s, 161, 114, 44, 14) : du_rect(s, 41, 136, 44, 14);
        if (inr(&cb, e->button.x, e->button.y)) {
            s->done = 1;
            video_warp_mouse(s->pmx, s->pmy); /* 0x43cd19: SetCursorPos(saved position) */
        }
    }
}

/* ---------------------------------------------------------------------- */
/* save slots (dialog 143, a Win95 dialog: layout measured on the original) */
/* ---------------------------------------------------------------------- */

/* Dialog units -> pixels, the 9 pt font's base units 6 x 12 (MulDiv rounding): the template is 275 x 227 (FS2 333 x 227). */
static int dux(int v) { return (v * 6 + 2) / 4; }
static int duy(int v) { return (v * 12 + 4) / 8; }

#define SL_VIS 15
#define SL_ROW 20
#define D95_LIGHT 0xC0C0C0u /* the 256-colour screen maps the 3D light grey (DFDFDF) to C0C0C0 */

/* the window and client origin of the dialog (FS1 110,43 419 x 366; client at +3, +22) */
static void sl_geom(const UiScreen *s, SDL_Rect *win, int *cx, int *cy)
{
    int cw = dux(s->fs2 ? 333 : 275);
    win->w = cw + 6;
    win->h = duy(227) + 25;
    win->x = (640 - win->w) / 2;
    win->y = 43;
    *cx = win->x + 3;
    *cy = win->y + 22;
}

static SDL_Rect sl_list(const UiScreen *s)
{
    SDL_Rect w;
    int cx, cy;
    sl_geom(s, &w, &cx, &cy);
    return s->fs2 ? mkr(cx + dux(7), cy, dux(319), duy(203)) : mkr(cx, cy, dux(276), duy(203));
}

/* content rows of the list box (inside the sunken frame, left of the scroll bar) */
static SDL_Rect sl_row(const UiScreen *s, int i)
{
    SDL_Rect l = sl_list(s);
    return mkr(l.x + 2, l.y + 2 + i * SL_ROW, l.w - 4 - 18, SL_ROW);
}

static SDL_Rect sl_btn(const UiScreen *s, int which) /* 0 ok, 1 cancel, 2 new game */
{
    SDL_Rect w;
    int cx, cy;
    sl_geom(s, &w, &cx, &cy);
    static const int x1[3] = {144, 188, 232}, x2[3] = {184, 232, 279};
    const int *xs = s->fs2 ? x2 : x1;
    return mkr(cx + dux(xs[which]), cy + duy(208), which == 2 && s->fs2 ? dux(47) : dux(40), duy(16));
}

/* 3D frame: top / left outer + inner colours, bottom / right outer + inner */
static void frame95(SDL_Surface *d, SDL_Rect r, uint32_t tl0, uint32_t tl1, uint32_t br0, uint32_t br1)
{
    fillr_rgb(d, mkr(r.x, r.y, r.w - 1, 1), tl0);
    fillr_rgb(d, mkr(r.x, r.y, 1, r.h - 1), tl0);
    fillr_rgb(d, mkr(r.x, r.y + r.h - 1, r.w, 1), br0);
    fillr_rgb(d, mkr(r.x + r.w - 1, r.y, 1, r.h), br0);
    fillr_rgb(d, mkr(r.x + 1, r.y + 1, r.w - 3, 1), tl1);
    fillr_rgb(d, mkr(r.x + 1, r.y + 1, 1, r.h - 3), tl1);
    fillr_rgb(d, mkr(r.x + 1, r.y + r.h - 2, r.w - 2, 1), br1);
    fillr_rgb(d, mkr(r.x + r.w - 2, r.y + 1, 1, r.h - 2), br1);
}

/* push button: white / light then grey / black, the default button has a black outline */
static void push95(SDL_Surface *d, SDL_Rect r, const char *label, int enabled, int def)
{
    SDL_Rect in = r;
    int down = btn_note(r, enabled);
    if (def) {
        fillr_rgb(d, r, 0x000000u);
        in = mkr(r.x + 1, r.y + 1, r.w - 2, r.h - 2);
    }
    fillr_rgb(d, in, D95_LIGHT);
    if (down)
        frame95(d, in, 0x808080u, 0x000000u, 0xFFFFFFu, 0xC0C0C0u);
    else
        frame95(d, in, 0xFFFFFFu, D95_LIGHT, 0x000000u, 0x808080u);
    SDL_Rect clip0;
    SDL_GetClipRect(d, &clip0);
    SDL_Rect cr = mkr(in.x + 2, in.y + 2, in.w - 4, in.h - 4); /* FS1's 重新開始(I) is wider than its button: clipped */
    SDL_SetClipRect(d, &cr);
    TextStyle st = tstyle(enabled ? RC_TEXT : RC_DIM);
    st.size = g_push_size;
    int lw = text_measure((const uint8_t *)label, (int)strlen(label), &st, NULL);
    int tx = in.x + (in.w - lw) / 2 + down, ty = in.y + (in.h - (st.size > 12 ? st.size : 12)) / 2 - 1 + down; /* V22: the label of a bigger font sits higher (FS1 shop buttons, measured) */
    int nb = (int)strlen(label);
    if (lw > in.w - 2) { /* too wide for the button (FS1 重新開始(I)): the glyphs that do not fit are cut off */
        tx = in.x + 2;
        while (nb > 0 && text_measure((const uint8_t *)label, nb, &st, NULL) > in.w - 4)
            nb -= (unsigned char)label[nb - 1] >= 0x80 || (nb > 1 && (unsigned char)label[nb - 2] >= 0x80) ? 2 : 1;
    }
    if (!enabled) { /* disabled: the grey text sits on a white copy 1 px lower right (Win95 emboss) */
        TextStyle sw = st;
        sw.color = 0xFFFFFFu;
        text_draw(d, tx + 1, ty + 1, (const uint8_t *)label, nb, &sw);
    }
    text_draw(d, tx, ty, (const uint8_t *)label, nb, &st);
    const char *hk = strrchr(label, '(');
    if (hk && hk[1] && hk[2] == ')') { /* "(D)": the letter is underlined */
        char pre[64], one[2] = {hk[1], 0};
        snprintf(pre, sizeof pre, "%.*s(", (int)(hk - label), label);
        int px = tx + text_measure((const uint8_t *)pre, (int)strlen(pre), &st, NULL);
        int pw = text_measure((const uint8_t *)one, 1, &st, NULL);
        fillr_rgb(d, mkr(px, ty + 11, pw + 1, 1), enabled ? RC_TEXT : RC_DIM); /* 9 px wide, one row higher (original save list capture) */
    }
    SDL_SetClipRect(d, &clip0);
}

/* vertical scroll bar (18 px wide: 18 x 18 arrow buttons, dithered track, raised thumb) */
static void sbar95(SDL_Surface *d, int x, int y, int h, int total, int vis, int top, int ax0, int ay0)
{
    SDL_Rect up = mkr(x, y, 18, 18), dn = mkr(x, y + h - 18, 18, 18);
    int trk0 = y + 18, trk = h - 36;
    for (int yy = 0; yy < trk; yy++) /* dither: white where (x - ax0) + (y - ay0) is odd; the pattern is anchored at the origin of the list control (captured: FS1 slots, FS1 shop, FS2 slots) */
        for (int xx = 0; xx < 18; xx++)
            fillr_rgb(d, mkr(x + xx, trk0 + yy, 1, 1), ((x + xx - ax0 + trk0 + yy - ay0) & 1) ? 0xFFFFFFu : D95_LIGHT);
    SDL_Rect *bt[2] = {&up, &dn};
    for (int i = 0; i < 2; i++) {
        fillr_rgb(d, *bt[i], D95_LIGHT);
        frame95(d, *bt[i], D95_LIGHT, 0xFFFFFFu, 0x000000u, 0x808080u);
        int ax = bt[i]->x + 8, ay = bt[i]->y + (i ? 8 : 6); /* 7-wide arrow, 4 rows, centred on bar x + 8 (captured, FS1 and FS2) */
        for (int r = 0; r < 4; r++) {
            int hw = i ? 3 - r : r;
            fillr_rgb(d, mkr(ax - hw, ay + r, hw * 2 + 1, 1), 0x000000u);
        }
    }
    if (total > vis) {
        int th = (trk * vis + total / 2) / total; /* MulDiv rounding, as Windows sizes the thumb */
        if (th < 8)
            th = 8;
        int ty = trk0 + (trk - th) * top / (total - vis);
        SDL_Rect t = mkr(x, ty, 18, th);
        fillr_rgb(d, t, D95_LIGHT);
        frame95(d, t, D95_LIGHT, 0xFFFFFFu, 0x000000u, 0x808080u);
    }
}

/* one owner-draw row text: ASCII in the bold sans face (digit 8 px, space / colon 4 px), the rest in the 15 px MingLiU */
static void lb_text(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        if (*p >= 0x80 && p[1]) {
            char c[3] = {(char)p[0], (char)p[1], 0};
            TextStyle st = tstyle(col);
            st.size = 16; /* the list's font: the 16 px MingLiU strike */
            text_draw(d, x, y, (const uint8_t *)c, 2, &st);
            x += 16;
            p += 2;
        } else {
            char c[2] = {(char)*p, 0};
            if (*p == ' ')
                x += 4;
            else {
                Tbold(d, x, y, col, c); /* synthetic bold: drawn twice, 1 px apart */
                Tbold(d, x + 1, y, col, c);
                x += *p == ':' ? 4 : (*p >= '0' && *p <= '9') ? 8 : 7;
            }
            p++;
        }
    }
}

/* FS2 dialog 143 (9 pt "細明體" template): every glyph in the 16 px MingLiU strike, half-width 8 px / full-width 16 px, nothing bold
 * (original capture: "31:" + " 第 1天   Turn1  ..." columns on an 8 px grid, text origin = row x + 10) */
static void lb_text_mono(SDL_Surface *d, int x, int y, uint32_t col, const char *s)
{
    TextStyle st = tstyle(col);
    st.size = 16;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        if (*p >= 0x80 && p[1]) {
            text_draw(d, x - 1, y, p, 2, &st); /* the original's CJK glyphs sit 1 px left of the port's */
            x += 16;
            p += 2;
        } else {
            if (*p != ' ')
                text_draw(d, x, y, p, 1, &st);
            x += 8;
            p++;
        }
    }
}

static void slots_refresh_one(UiScreen *s, int i)
{
    int r = save_slot_info(i, s->desc[i], sizeof s->desc[i]);
    s->filled[i] = r == 1;
    if (r < 0)
        snprintf(s->desc[i], sizeof s->desc[i], "%02d:   ???", i);
}

UiScreen *ui_slots_open(Game *g, int mode)
{
    UiScreen *s = screen_new(K_SLOTS);
    if (!s)
        return NULL;
    s->fs2 = g && g->game == 2;
    s->mode = mode ? 1 : 0;
    s->nslots = mode ? 30 : SAVE_SLOTS;
    for (int i = 0; i < s->nslots; i++)
        slots_refresh_one(s, i);
    /* the initial row (FS1 0x43bd59..0x43be2e, FS2 0x443d22): load = the newest save; save = the first empty slot, else the oldest save */
    {
        int best = -1;
        uint64_t bt = 0;
        for (int i = 0; i < s->nslots; i++) {
            uint64_t t = save_slot_time(i);
            if (s->mode && !t) {
                best = i;
                break;
            }
            /* two saves with the same time: the load list opens on the LATER slot (original capture, FS1 slots 31 / 32 of the same minute: row 32 selected) */
            if (t && (best < 0 || (s->mode ? t < bt : t >= bt))) {
                best = i;
                bt = t;
            }
        }
        s->cur = best < 0 ? 0 : best;
    }
    if (s->cur >= SL_VIS)
        s->top = s->cur - SL_VIS + 1;
    return s;
}

static void slots_fix(UiScreen *s)
{
    if (s->cur < 0)
        s->cur = 0;
    if (s->cur >= s->nslots)
        s->cur = s->nslots - 1;
    if (s->cur < s->top)
        s->top = s->cur;
    if (s->cur >= s->top + SL_VIS)
        s->top = s->cur - SL_VIS + 1;
}

#define SAVED_MS 4000 /* 0x43e614(4, text) */

static void slots_write(UiScreen *s, Game *g)
{
    int i = s->cur;
    if (game_save(g, i) == 0) {
        s->result = i;
        if (g->sys47_save) { /* the save after FS1's ending has neither sound nor message (0x4110b5) */
            s->done = 1;
            return;
        }
        audio_play_sfx("WAVE/FIND.WAV");
        s->saved_at = s->now ? s->now : 1;
    } else { /* the file could not be created: 「進度的保存失敗 要重試嗎？」, 否 focused (FS1 0x43c526, FS2 same) */
        s->ask = 2;
        s->afocus = 1;
        s->apressed = -1;
    }
}

static void slots_confirm(UiScreen *s, Game *g)
{
    int i = s->cur;
    if (s->mode == 0) {
        if (!s->filled[i])
            return;
        s->done = 1;
        s->result = i;
    } else if (s->filled[i]) { /* a used slot: 「這裡已經有進度存在 要取代現有的嗎？」, 否 focused; 否 keeps the list open (FS1 0x43c252) */
        s->ask = 1;
        s->afocus = 1;
        s->apressed = -1;
    } else
        slots_write(s, g);
}

static void slots_answer(UiScreen *s, Game *g, int yes)
{
    int was = s->ask;
    s->ask = 0;
    s->apressed = -1;
    if (yes)
        slots_write(s, g);
    else if (was == 2) { /* no retry: the save is given up */
        s->done = 1;
        s->result = -1;
    }
}

/* the 確認 box's events: the same keys and clicks as the other 126 boxes (main.c quit_dlg_event) */
static void slots_ask_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_y || ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && s->afocus == 0))
            slots_answer(s, g, 1);
        else if (k == SDLK_n || k == SDLK_ESCAPE || ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && s->afocus == 1))
            slots_answer(s, g, 0);
        else if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_TAB)
            s->afocus ^= 1;
    } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        s->apressed = -1;
        for (int k = 0; k < 2; k++) {
            SDL_Rect r = w95_dialog_button(k);
            if (inr(&r, e->button.x, e->button.y))
                s->apressed = k;
        }
    } else if (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT && s->apressed >= 0) {
        int k = s->apressed;
        SDL_Rect r = w95_dialog_button(k);
        s->apressed = -1;
        if (inr(&r, e->button.x, e->button.y))
            slots_answer(s, g, k == 0);
    }
}

static void slots_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (s->ask) {
        slots_ask_event(s, g, e);
        return;
    }
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_UP)
            s->cur--;
        else if (k == SDLK_DOWN)
            s->cur++;
        else if (k == SDLK_PAGEUP)
            s->cur -= SL_VIS;
        else if (k == SDLK_PAGEDOWN)
            s->cur += SL_VIS;
        else if (k == SDLK_HOME)
            s->cur = 0;
        else if (k == SDLK_END)
            s->cur = s->nslots - 1;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z || k == SDLK_d)
            slots_confirm(s, g);
        else if (k == SDLK_ESCAPE || k == SDLK_x || k == SDLK_c) {
            s->done = 1;
            s->result = -1;
        } else if ((k == SDLK_n || k == SDLK_i) && s->mode == 0) {
            s->done = 1;
            s->result = -2;
        }
        slots_fix(s);
    } else if (e->type == SDL_MOUSEWHEEL) { /* a list box: the wheel scrolls, the selection stays */
        s->top -= e->wheel.y > 0 ? 1 : -1;
        if (s->top > s->nslots - SL_VIS)
            s->top = s->nslots - SL_VIS;
        if (s->top < 0)
            s->top = 0;
    } else if (e->type == SDL_MOUSEMOTION && (e->motion.state & SDL_BUTTON_LMASK)) { /* a drag in the list box moves the selection */
        for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
            SDL_Rect r = sl_row(s, i);
            if (inr(&r, e->motion.x, e->motion.y))
                s->cur = s->top + i;
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        /* V25: no right-click action: the exe's list dialogs (FS1 0x43bbd9, FS2 BGM / chooser) only handle WM_COMMAND (LBN_DBLCLK = OK) */
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
            SDL_Rect r = sl_row(s, i);
            if (inr(&r, x, y)) {
                s->cur = s->top + i;
                if (e->button.clicks >= 2)
                    slots_confirm(s, g);
            }
        }
        SDL_Rect l = sl_list(s);
        if (x >= l.x + l.w - 20 && x < l.x + l.w - 2 && y >= l.y + 2 && y < l.y + l.h - 2) { /* scroll bar: arrows, page */
            if (y < l.y + 20)
                s->cur--;
            else if (y >= l.y + l.h - 20)
                s->cur++;
            else
                s->cur += y < l.y + 20 + (l.h - 40) * (s->top + SL_VIS / 2) / (s->nslots ? s->nslots : 1) ? -SL_VIS : SL_VIS;
            slots_fix(s);
        }
        SDL_Rect ok = sl_btn(s, 0), ca = sl_btn(s, 1), nw = sl_btn(s, 2);
        if (inr(&ok, x, y))
            slots_confirm(s, g);
        else if (s->mode == 0 && inr(&nw, x, y)) {
            s->done = 1;
            s->result = -2;
        } else if (inr(&ca, x, y)) {
            s->done = 1;
            s->result = -1;
        }
    }
}

static void slots_draw(UiScreen *s, SDL_Surface *d)
{
    SDL_Rect win;
    int cx, cy;
    sl_geom(s, &win, &cx, &cy);
    g_plain = 1;
    w95_window_cap(d, win, UI_SLOT_TITLE, 12);
    SDL_Rect l = sl_list(s);
    frame95(d, l, 0x808080u, 0x000000u, 0xFFFFFFu, D95_LIGHT);
    if (!s->fs2) /* FS1: the original's right outer edge is the face grey, not white (so the white bottom edge ends one pixel short); the FS2 list keeps the white edge (captured, x 559) */
        fillr_rgb(d, mkr(l.x + l.w - 1, l.y, 1, l.h), D95_LIGHT);
    int woy = l.y + 2 - s->top * SL_ROW; /* the texture scrolls with the rows (captured: the load list opened on slot 32) */
    w95_wall_at(d, mkr(l.x + 2, l.y + 2, l.w - 4, l.h - 4), woy);
    for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
        int k = s->top + i;
        SDL_Rect r = sl_row(s, i);
        if (k == s->cur) {
            SDL_Rect in = mkr(l.x + 2, l.y + 2, l.w - 4, l.h - 4), rc = r; /* the selected row is cut at the list's inner edge */
            if (rc.y + rc.h > in.y + in.h)
                rc.h = in.y + in.h - rc.y;
            w95_wall_sel_at(d, rc, woy);
        }
        uint32_t col = RC_TEXT;
        char *tab = strchr(s->desc[k], '\t'); /* FS2 lines: "text<TAB>date", the date column at x=0x160 */
        int tx = r.x + (s->fs2 ? 10 : 9), ty = r.y + 2;
        /* the unregistered / registered text starts after "%2d:" + padding: the label is a few pixels left of it */
        if (tab) {
            char left[128];
            snprintf(left, sizeof left, "%.*s", (int)(tab - s->desc[k]), s->desc[k]);
            (s->fs2 ? lb_text_mono : lb_text)(d, tx, ty, col, left);
            (s->fs2 ? lb_text_mono : lb_text)(d, r.x + 0x160, ty, col, tab + 1);
        } else
            (s->fs2 ? lb_text_mono : lb_text)(d, tx, ty, col, s->desc[k]);
    }
    sbar95(d, l.x + l.w - 2 - 18, l.y + 2, l.h - 4, s->nslots, SL_VIS, s->top, l.x, l.y);
    {
        TextStyle st = tstyle(RC_TEXT);
        st.size = 12;
        const char *pr = s->mode ? UI_SLOT_PROMPT_SAVE : UI_SLOT_PROMPT_LOAD;
        text_draw(d, cx + dux(8), cy + duy(211), (const uint8_t *)pr, (int)strlen(pr), &st);
    }
    int ok_en = s->mode ? 1 : s->filled[s->cur];
    {
        char okl[24];
        snprintf(okl, sizeof okl, "%s(D)", s->fs2 ? UI_OK_FS2 : UI_OK); /* FS2 dialog 143: 決定(&D) */
        push95(d, sl_btn(s, 0), okl, ok_en, 0);
    }
    /* the default button is 取消 (template); loading with an empty slot selected moves it to 重新開始 (BM_SETSTYLE, FS1 0x43be80, FS2 0x443e52) */
    int def_new = s->mode == 0 && !s->filled[s->cur];
    push95(d, sl_btn(s, 1), UI_CANCEL "(C)", 1, !def_new);
    if (s->mode == 0)
        push95(d, sl_btn(s, 2), UI_NEW_GAME "(I)", 1, def_new);
    g_plain = 0;
    if (s->ask)
        w95_dialog_draw(d, UI_D_CONFIRM, s->ask == 2 ? UI_SAVE_RETRY : s->fs2 ? UI_OVERWRITE_FS2 : UI_OVERWRITE, s->afocus, s->apressed);
}

/* ---------------------------------------------------------------------- */
/* BGM chooser (dialog 0xa0) / episode chooser (dialog 0x7c)               */
/* ---------------------------------------------------------------------- */

/* Both original dialogs are a single-selection list box (id 0x44d / 0x41b) with OK and Cancel.
 * BGM (proc 0x41d03c): the 25 names of table 0x45e8a8, initial selection = the current BGM (0x45e6d8), every selection
 * change plays that track at once (0x41d206 also stores it as the current BGM, which is what the save writes at
 * +0x6a), OK keeps it, Cancel / Esc restores the BGM that was playing when the dialog opened.
 * Episode (proc 0x4291e2): the 17 titles of table 0x45f1ac ("NN:title"), item 0 selected at first, OK / double
 * click returns the number NN parsed from the first two characters, Cancel returns 0. */
/* Both are Win95 dialogs of the original (V22, captured live: BGM = dialog 0xa0 -> window 214 x 313 at (213, 69); episode = dialog 0x7c -> window
 * 302 x 318 at (169, 67); client origin = window + (3, 22), 2.0 x 2.0 / 2.0 x 1.875 px per dialog unit).  The list is a white list box with a navy
 * selection and the 18 px scroll bar; the episode list sits in a group box "請選擇遊戲部分" and its buttons are 遊戲開始(S) / 讀取(L). */
#define LS_VIS_MAX 15

static int ls_vis(const UiScreen *s) { return s->mode == 0 ? 15 : 14; }
static int ls_rowh(const UiScreen *s) { return s->mode == 0 ? 16 : 15; }
static SDL_Rect ls_win(const UiScreen *s) { return s->mode == 0 ? mkr(213, 69, 214, 313) : mkr(169, 67, 302, 318); }
static SDL_Rect ls_box(const UiScreen *s) { return s->mode == 0 ? mkr(216, 91, 208, 244) : mkr(188, 112, 264, 214); }
static SDL_Rect ls_row(const UiScreen *s, int i)
{
    SDL_Rect b = ls_box(s);
    return mkr(b.x + 2, b.y + 2 + i * ls_rowh(s), b.w - 4 - 18, ls_rowh(s));
}
static SDL_Rect ls_btn(const UiScreen *s, int which) /* 0 ok, 1 cancel */
{
    if (s->mode == 0)
        return mkr(232 + which * 96, 343, 80, 28);
    return mkr(194 + which * 136, 344, 112, 30);
}

#define LS_BGM_N 25
#define LS_EP_N 17
#define LS_BGM_TABLE 0x45e8a8u
#define LS_EP_TABLE 0x45f1acu

static void list_play(Game *g, int i)
{
    g->bgm = i; /* 0x45e6d8 */
    if (i < 0)
        audio_stop_bgm();
    else
        audio_play_bgm(i, game_bgm_loops(g, i));
}

static void list_select(UiScreen *s, Game *g, int i)
{
    if (i < 0)
        i = 0;
    if (i >= s->nslots)
        i = s->nslots - 1;
    int changed = i != s->cur;
    s->cur = i;
    if (s->cur < s->top)
        s->top = s->cur;
    if (s->cur >= s->top + ls_vis(s))
        s->top = s->cur - ls_vis(s) + 1;
    if (changed && s->mode == 0) /* LBN_SELCHANGE */
        list_play(g, s->cur);
}

UiScreen *ui_list_open(Game *g, int episode)
{
    UiScreen *s = screen_new(K_LIST);
    if (!s)
        return NULL;
    s->mode = episode ? 1 : 0;
    s->nslots = episode ? LS_EP_N : LS_BGM_N;
    exe_load();
    for (int i = 0; i < s->nslots; i++) {
        const char *nm = exe_string_table(episode ? LS_EP_TABLE : LS_BGM_TABLE, i);
        if (nm && nm[0])
            snprintf(s->lname[i], sizeof s->lname[i], "%s", nm);
        else
            snprintf(s->lname[i], sizeof s->lname[i], "%02d", episode ? i + 1 : i);
    }
    if (episode)
        s->cur = 0;
    else {
        s->lorig = g->bgm;
        s->cur = g->bgm >= 0 && g->bgm < LS_BGM_N ? g->bgm : -1; /* -1: nothing selected */
        if (s->cur >= ls_vis(s))
            s->top = s->cur - ls_vis(s) + 1;
    }
    return s;
}

static void list_finish(UiScreen *s, Game *g, int ok)
{
    s->done = 1;
    if (s->mode == 0) { /* BGM: Cancel puts the opening track back */
        if (!ok && g->bgm != s->lorig)
            list_play(g, s->lorig);
        s->result = ok;
    } else if (ok && s->cur >= 0) {
        s->result = atoi(s->lname[s->cur]); /* "NN:..." */
    } else
        s->result = 0;
}

static SDL_Rect ls_close(const UiScreen *s) /* the caption's close box */
{
    SDL_Rect win = ls_win(s);
    return mkr(win.x + win.w - 3 - 2 - 16, win.y + 5, 16, 14);
}

static void list_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        int c = s->cur;
        if (k == SDLK_UP)
            list_select(s, g, c < 0 ? 0 : c - 1);
        else if (k == SDLK_DOWN)
            list_select(s, g, c + 1);
        else if (k == SDLK_PAGEUP)
            list_select(s, g, c - ls_vis(s));
        else if (k == SDLK_PAGEDOWN)
            list_select(s, g, c + ls_vis(s));
        else if (k == SDLK_HOME)
            list_select(s, g, 0);
        else if (k == SDLK_END)
            list_select(s, g, s->nslots - 1);
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z || (k == SDLK_s && s->mode == 1))
            list_finish(s, g, 1);
        else if (k == SDLK_ESCAPE || k == SDLK_x || (k == SDLK_l && s->mode == 1)) /* 讀取(&L) = IDCANCEL: on to the load list */
            list_finish(s, g, 0);
    } else if (e->type == SDL_MOUSEWHEEL) {
        s->top -= e->wheel.y > 0 ? 1 : -1;
        if (s->top > s->nslots - ls_vis(s))
            s->top = s->nslots - ls_vis(s);
        if (s->top < 0)
            s->top = 0;
    } else if (e->type == SDL_MOUSEMOTION && (e->motion.state & SDL_BUTTON_LMASK)) { /* a drag in the list box moves the selection */
        for (int i = 0; i < ls_vis(s) && s->top + i < s->nslots; i++) {
            SDL_Rect r = ls_row(s, i);
            if (inr(&r, e->motion.x, e->motion.y))
                list_select(s, g, s->top + i);
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button != SDL_BUTTON_LEFT) /* V25: right click does nothing in the Win95 list dialogs */
            return;
        for (int i = 0; i < ls_vis(s) && s->top + i < s->nslots; i++) {
            SDL_Rect r = ls_row(s, i);
            if (inr(&r, x, y)) {
                list_select(s, g, s->top + i);
                if (e->button.clicks >= 2 && s->mode == 1) /* LBN_DBLCLK acts as OK */
                    list_finish(s, g, 1);
            }
        }
        SDL_Rect ok = ls_btn(s, 0), ca = ls_btn(s, 1), cl = ls_close(s);
        if (inr(&ok, x, y))
            list_finish(s, g, 1);
        else if (inr(&ca, x, y))
            list_finish(s, g, 0);
        else if (inr(&cl, x, y)) { /* WM_CLOSE: BGM = Cancel (DefDlgProc); the episode chooser ends with -1 and the game quits (0x429399, 0x429932) */
            list_finish(s, g, 0);
            if (s->mode == 1)
                s->result = -1;
        }
    }
}

static void list_draw(UiScreen *s, SDL_Surface *d)
{
    SDL_Rect win = ls_win(s), bx = ls_box(s);
    g_plain = 1;
    /* caption: "select stage" (Big5) for the episode list, "select BGM" for the BGM list */
    w95_window_cap(d, win, s->mode ? "\xbf\xef\xbe\xdc\xc3\xf6\xa5\x64" : "\xbf\xef\xbe\xdc\xa2\xd0\xa2\xd5\xa2\xdb", 12);
    {   /* the close box (WS_SYSMENU): 16 x 14 at the right end of the caption bar */
        SDL_Rect cb = ls_close(s);
        fillr_rgb(d, cb, D95_LIGHT);
        frame95(d, cb, 0xFFFFFFu, D95_LIGHT, 0x000000u, 0x808080u);
        for (int k = 0; k < 8; k++) { /* the X: two 2-px diagonals */
            fillr_rgb(d, mkr(cb.x + 4 + k, cb.y + 3 + k, 2, 1), 0x000000u);
            fillr_rgb(d, mkr(cb.x + 4 + 7 - k, cb.y + 3 + k, 2, 1), 0x000000u);
        }
    }
    if (s->mode == 1) { /* group box 請選擇遊戲部分 (etched frame, the caption cuts the top line) */
        SDL_Rect gb = mkr(180, 95 + 8, 280, 240 - 8);
        frame95(d, gb, 0x808080u, 0xFFFFFFu, 0xFFFFFFu, 0x808080u);
        const char *cap = "\xbd\xd0\xbf\xef\xbe\xdc\xb9\x43\xc0\xb8\xb3\xa1\xa4\xc0";
        fillr_rgb(d, mkr(gb.x + 8, gb.y - 2, tw(cap) + 4, 4), 0xC0C0C0u);
        T(d, gb.x + 10, gb.y - 8, RC_TEXT, cap);
    }
    frame95(d, bx, 0x808080u, 0x000000u, 0xFFFFFFu, D95_LIGHT);
    fillr_rgb(d, mkr(bx.x + 2, bx.y + 2, bx.w - 4, bx.h - 4), 0xFFFFFFu);
    SDL_Rect clip0;
    SDL_GetClipRect(d, &clip0);
    SDL_Rect lc = mkr(bx.x + 2, bx.y + 2, bx.w - 4, bx.h - 4);
    SDL_SetClipRect(d, &lc);
    for (int i = 0; i < ls_vis(s) && s->top + i < s->nslots; i++) {
        int k = s->top + i;
        SDL_Rect r = ls_row(s, i);
        uint32_t col = RC_TEXT;
        if (k == s->cur) {
            fillr_rgb(d, r, 0x000080u);
            col = 0xFFFFFFu;
            if (s->mode == 1) { /* the episode list owns the keyboard focus: dotted focus rectangle (the BGM list's focus is on 確定) */
                for (int x = r.x; x < r.x + r.w; x += 2) {
                    fillr_rgb(d, mkr(x, r.y, 1, 1), 0xFFFFFFu);
                    fillr_rgb(d, mkr(x, r.y + r.h - 1, 1, 1), 0xFFFFFFu);
                }
                for (int y = r.y; y < r.y + r.h; y += 2) {
                    fillr_rgb(d, mkr(r.x, y, 1, 1), 0xFFFFFFu);
                    fillr_rgb(d, mkr(r.x + r.w - 1, y, 1, 1), 0xFFFFFFu);
                }
            }
        }
        lb_text_mono(d, r.x + 1, r.y - 1, col, s->lname[k]);
    }
    SDL_SetClipRect(d, &clip0);
    sbar95(d, bx.x + bx.w - 2 - 18, bx.y + 2, bx.h - 4, s->nslots, ls_vis(s), s->top, bx.x + bx.w - 2 - 18, bx.y + 2 + 18);
    if (s->mode == 0) {
        g_push_size = 15;
        push95(d, ls_btn(s, 0), UI_OK, 1, 1);
        push95(d, ls_btn(s, 1), UI_CANCEL, 1, 0);
        g_push_size = 12;
        {   /* the keyboard focus sits on 確定 (the list box comes last in the template): dotted focus rectangle */
            SDL_Rect r = ls_btn(s, 0);
            for (int x = r.x + 5; x < r.x + r.w - 5; x += 2) {
                fillr_rgb(d, mkr(x, r.y + 5, 1, 1), 0x000000u);
                fillr_rgb(d, mkr(x, r.y + r.h - 6, 1, 1), 0x000000u);
            }
            for (int y = r.y + 5; y < r.y + r.h - 5; y += 2) {
                fillr_rgb(d, mkr(r.x + 5, y, 1, 1), 0x000000u);
                fillr_rgb(d, mkr(r.x + r.w - 6, y, 1, 1), 0x000000u);
            }
        }
    } else {
        g_push_size = 15;
        push95(d, ls_btn(s, 0), "\xb9\x43\xc0\xb8\xb6\x7d\xa9\x6c(S)", 1, 1); /* 遊戲開始(S) */
        push95(d, ls_btn(s, 1), "\xc5\xaa\xa8\xfa(L)", 1, 0);                     /* 讀取(L) */
        g_push_size = 12;
    }
    g_plain = 0;
}

/* ---------------------------------------------------------------------- */
/* public API                                                              */
/* ---------------------------------------------------------------------- */

int ui_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (!s)
        return 0;
    if (s->child) { /* FS2 shop: the roster dialog is modal over it */
        ui_event(s->child, g, e);
        if (ui_done(s->child, NULL)) {
            ui_close(s->child);
            s->child = NULL;
        }
        return 1;
    }
    int relevant = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP || e->type == SDL_MOUSEMOTION ||
                   e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL ||
                   e->type == SDL_TEXTINPUT;
    if (e->type == SDL_MOUSEMOTION) {
        s->mx = e->motion.x;
        s->my = e->motion.y;
    } else if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
        s->mx = e->button.x;
        s->my = e->button.y;
    }
    if (e->type == SDL_MOUSEMOTION) {
        g_pmx = e->motion.x;
        g_pmy = e->motion.y;
    } else if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
        g_pmx = e->button.x;
        g_pmy = e->button.y;
    }
    if (s->saved_at) { /* the modal wait ends at a key or the press of a mouse button (0x43e4cd) */
        if (e->type == SDL_KEYDOWN || (e->type == SDL_MOUSEBUTTONDOWN && (e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT)))
            s->done = 1;
        return 1;
    }
    if (s->kind == K_SLOTS && s->ask && !s->done && (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP)) {
        /* the 確認 box answers on the release: hand it both halves of the click, past the generic press capture */
        g_press_on = 0;
        refresh(s, g);
        slots_ask_event(s, g, e);
        return 1;
    }
    if (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT)
        s->qty.hold = 0;
    if (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT && g_press_on) { /* the release completes the click */
        SDL_Rect r = g_press_r;
        g_press_on = 0;
        if (!s->done && btn_inside(&r, e->button.x, e->button.y)) {
            SDL_Event dn = *e;
            dn.type = SDL_MOUSEBUTTONDOWN;
            dn.button.state = SDL_PRESSED;
            g_press_replay = 1;
            ui_event(s, g, &dn);
            g_press_replay = 0;
        }
        return 1;
    }
    if (s->done || (e->type != SDL_KEYDOWN && e->type != SDL_MOUSEMOTION && e->type != SDL_MOUSEBUTTONDOWN &&
                    e->type != SDL_MOUSEWHEEL))
        return relevant;
    refresh(s, g);
    if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT && !g_press_replay) {
        int modal = s->qty.active || s->menu.tag != MT_NONE;
        for (int i = g_nbtn - 1; i >= (modal ? g_modal_from : 0); i--) /* the topmost button drawn last frame; a modal box blocks the screen below */
            if (btn_inside(&g_btn[i], e->button.x, e->button.y)) {
                g_press_r = g_btn[i];
                g_press_on = 1;
                return 1;
            }
    }
    if (s->qty.active) {
        int r = qty_event(s, e);
        if (r == 1) {
            Qty q = s->qty;
            s->qty.active = 0;
            if (q.mode == 0) {
                if ((long)q.n * q.price <= g->gold && inv_has_room(g, q.item)) {
                    game_inventory_add(g, q.item, q.n);
                    set_gold(g, (long)g->gold - (long)q.n * q.price);
                    sfx_register();
                }
            } else if (inv_owned(g, q.item) >= q.n) { /* FS1 0x43ad7a: RemoveItem(item, qty), then gold += qty x price even when RemoveItem
                                                        * refused (owned + qty > cap): the FS1 cheat 金錢無限, kept as the original */
                game_inventory_remove(g, q.item, q.n);
                set_gold(g, (long)g->gold + (long)q.n * q.price);
                sfx_register();
            }
        } else if (r == 2)
            s->qty.active = 0;
        return 1;
    }
    if (s->menu.tag != MT_NONE) {
        int id = 0;
        int r = menu_event(s, e, &id);
        if (r) {
            int tag = s->menu.tag, arg = s->menu.arg;
            s->menu.tag = MT_NONE;
            if (r == 1) {
                if (s->kind == K_SHOP)
                    menu_done_shop(s, g, tag, arg, id);
                else
                    menu_done_roster(s, g, tag, arg, id);
            }
            if (s->menu.tag == MT_NONE) { /* no follow-up question */
                w95_popup_free(s->pop);
                s->pop = NULL;
            }
        }
        return 1;
    }
    switch (s->kind) {
    case K_SHOP: shop_event(s, g, e); break;
    case K_ROSTER: roster_event(s, g, e); roster_clamp(s, g); break;
    case K_LIST: list_event(s, g, e); break;
    case K_UNIT: unit_event(s, e); break;
    default: slots_event(s, g, e); break;
    }
    return 1;
}

void ui_update(UiScreen *s, Game *g, Uint32 now)
{
    (void)g;
    if (!s)
        return;
    s->now = now;
    if (s->child) {
        ui_update(s->child, g, now);
        if (ui_done(s->child, NULL)) {
            ui_close(s->child);
            s->child = NULL;
        }
    }
    qty_repeat(s);
    if (s->kind == K_ROSTER && s->tab == TAB_EQUIP && cur_unit(s))
        eq_compact(s, cur_unit(s));
    if (s->saved_at && now - s->saved_at >= SAVED_MS)
        s->done = 1;
}

void ui_draw(UiScreen *s, Game *g, SDL_Surface *dst, Uint32 now)
{
    if (!s || !dst)
        return;
    if (g_draw_depth == 0)
        g_nbtn = 0;
    if (s->saved_at) { /* the list has closed: the game's own message frame over the map or the town (FS1 0x417b2b, FS2 0x41ed0e, town 0x43d79e) */
        g_nbtn = 0;
        bui_message(dst, g->game == 2 && g->mode != 1 ? UI_SAVED_TOWN : UI_SAVED);
        return;
    }
    g_draw_depth++;
    s->now = now;
    refresh(s, g);
    /* V29 / V30: the shop (dialog 150) leaves the scene behind it at full brightness (captured on the original: FS2 shop interior 64 / 55 against 62 / 53
     * in the plain scene; FS1 the strips left and right of the dialog are pixel-identical to the frame before it opens; the port dimmed it to 40 %) */
    if (s->kind != K_ROSTER && s->kind != K_UNIT && s->kind != K_SLOTS && s->kind != K_SHOP) /* these are windows of their own, the battle stays visible */
        fill_alpha(dst, mkr(0, 0, dst->w, dst->h), 0x000000u, 150);
    switch (s->kind) {
    case K_SHOP: shop_draw(s, g, dst); break;
    case K_ROSTER: roster_draw(s, g, dst); break;
    case K_LIST: list_draw(s, dst); break;
    case K_UNIT: unit_draw(s, g, dst); break;
    default: slots_draw(s, dst); break;
    }
    g_modal_from = g_nbtn;
    if (s->qty.active)
        qty_draw(s, g, dst);
    else if (s->menu.tag != MT_NONE)
        menu_draw(s, dst);
    if (s->child) {
        g_child_from = g_nbtn;
        ui_draw(s->child, g, dst, now);
    }
    g_draw_depth--;
}

Uint32 ui_saved_since(const UiScreen *s) { return s ? s->saved_at : 0; }

int ui_done(const UiScreen *s, int *result)
{
    if (!s)
        return 1;
    if (s->done && result)
        *result = s->result;
    return s->done;
}

/* ---- --selftest-input hooks (src/selftest_input.c); only called by the sweep ---- */
int ui_test_buttons(const UiScreen *s, SDL_Rect *out, int max)
{
    int n = 0, from = 0;
    if (s && s->child) {
        s = s->child; /* the modal child (FS2 shop -> roster) */
        from = g_child_from;
    }
    if (s && (s->qty.active || s->menu.tag != MT_NONE))
        from = g_modal_from;
    for (int i = from; i < g_nbtn && n < max; i++)
        out[n++] = g_btn[i];
    return n;
}

unsigned ui_test_sig(const UiScreen *s)
{
    unsigned h = 2166136261u;
    for (; s; s = s->child) {
        int v[] = {s->kind, s->done, s->result, s->ask, s->afocus, s->apressed, s->tab, s->uc, s->row[0], s->row[1], s->row[2],
                   s->row[3], s->rtop, s->lsel, s->isel, s->ssel, s->esel, s->edesc, s->cur, s->top, s->qty.active, s->qty.n,
                   s->menu.tag, s->menu.cur, s->saved_at != 0, s->child != NULL, s->nitems, s->mode};
        for (size_t i = 0; i < sizeof v / sizeof v[0]; i++)
            h = (h ^ (unsigned)v[i]) * 16777619u;
    }
    return h;
}

void ui_test_force_ask(UiScreen *s, int ask)
{
    if (s && s->kind == K_SLOTS) {
        s->ask = ask;
        s->afocus = 1;
        s->apressed = -1;
    }
}

void ui_close(UiScreen *s)
{
    if (!s)
        return;
    g_press_on = 0; /* a press that was still waiting for its release belongs to this screen */
    if (s->child)
        ui_close(s->child);
    if (s->face)
        SDL_FreeSurface(s->face);
    w95_popup_free(s->pop);
    free(s);
}
