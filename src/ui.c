/* Shop / roster / save-slot screens (docs/system-ui.md 2.2, 4, 5). See ui.h. */
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apd.h"
#include "bui.h"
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
#define COL_WARN 0xFF8878u

#define GOLD_MAX 999999
#define SHOP_ROWS 10
#define MAX_SHOP_ITEMS 64

enum { K_SHOP, K_ROSTER, K_SLOTS, K_LIST, K_UNIT };
enum { MT_NONE, MT_WHO, MT_LEAVE, MT_EQ_PACK, MT_EQ_WORN, MT_GIVE };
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
    int side; /* draw the holdings box for the unit of the current row */
} Menu;

typedef struct {
    int active, mode; /* mode 0 buy, 1 sell */
    int item, price, max, n;
} Qty;

struct UiScreen {
    int kind, done, result;
    Uint32 now, done_at;
    int mx, my;
    SDL_Rect win; /* K_UNIT: window rect and client origin */
    int pmx, pmy; /* K_UNIT: pointer position when the dialog opened (restored by the close button, 0x43cd19) */
    int ox, oy;
    char msg[128];
    Uint32 msg_until;
    Menu menu;
    Qty qty;
    Unit *party[PARTY_SLOTS];
    int np;
    /* shop */
    int items[MAX_SHOP_ITEMS], nitems, cur, top;
    /* roster */
    int tab, uc, row[4], rtop;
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

static TextStyle tstyle(uint32_t col)
{
    TextStyle st = text_style_default();
    st.size = g_plain ? 15 : 16; /* Win95 dialogs: 11 pt PMingLiU = 15 px (embedded bitmap strike) */
    st.ui = g_plain; /* the game-styled panels keep the game font */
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
    return text_draw(d, x, y, (const uint8_t *)s, (int)strlen(s), &st);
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

static void Tc(SDL_Surface *d, SDL_Rect r, uint32_t col, const char *s)
{
    T(d, r.x + (r.w - tw(s)) / 2, r.y + (r.h - 16) / 2 - 1, col, s);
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
    int nl = text_wrap((const uint8_t *)buf, n, w, &st, lines, maxlines);
    for (int i = 0; i < nl; i++)
        text_draw(d, x, y + i * lh, (const uint8_t *)buf + lines[i].start, lines[i].len, &lines[i].style);
}

/* 9-slice frame from SYSTEM.APD sheet 0 (copy of game.c draw_frame; FS.EXE 0x41598a). */
static void draw_frame(SDL_Surface *ui, int x, int y, int wcells, int hcells)
{
    Apd *sys = apd_get("SYSTEM");
    SDL_Surface *s = sys && sys->nsheets > 0 ? sys->sheets[0] : NULL;
    if (!s)
        return;
    SDL_SetColorKey(s, SDL_TRUE, 249);
    x += 2;
    y += 2;
    static const SDL_Rect TL = {0, 0, 16, 16}, T_ = {16, 0, 16, 16}, TR = {48, 0, 16, 16};
    static const SDL_Rect L = {0, 24, 16, 16}, F = {16, 16, 16, 16}, R = {48, 16, 16, 16};
    static const SDL_Rect BL = {0, 40, 16, 24}, B = {24, 40, 16, 24}, BR = {48, 40, 16, 24};
    for (int row = 0; row < hcells + 2; row++) {
        for (int col = 0; col < wcells + 2; col++) {
            const SDL_Rect *src;
            int last_col = col == wcells + 1, last_row = row == hcells + 1;
            if (row == 0)
                src = col == 0 ? &TL : last_col ? &TR : &T_;
            else if (last_row)
                src = col == 0 ? &BL : last_col ? &BR : &B;
            else
                src = col == 0 ? &L : last_col ? &R : &F;
            SDL_Rect sr = *src;
            SDL_Rect dr = {x + 16 * col, y + 16 * row, 0, 0};
            SDL_BlitSurface(s, &sr, ui, &dr);
        }
    }
}

/* Frame whose outer box is about (x,y,w,h); content should start 20 px inside. The frame's fill
 * is a colour-key checkerboard, so a dark underlay (alpha `a`, 255 for popups) keeps text legible. */
static void panel_a(SDL_Surface *d, int x, int y, int w, int h, int a)
{
    int wc = (w + 15) / 16 - 2, hc = (h - 8 + 15) / 16 - 2;
    if (wc < 1)
        wc = 1;
    if (hc < 1)
        hc = 1;
    fill_alpha(d, mkr(x + 6, y + 6, (wc + 2) * 16 - 12, (hc + 2) * 16 + 8 - 12), 0x000058u, a);
    draw_frame(d, x - 2, y - 2, wc, hc);
}

static void panel(SDL_Surface *d, int x, int y, int w, int h)
{
    panel_a(d, x, y, w, h, 170);
}

static void popup_panel(SDL_Surface *d, int x, int y, int w, int h)
{
    panel_a(d, x, y, w, h, 255);
}

static void button(UiScreen *s, SDL_Surface *d, SDL_Rect r, const char *label, int enabled)
{
    int hot = enabled && inr(&r, s->mx, s->my);
    fill_alpha(d, r, hot ? COL_HI : 0x101830u, hot ? 230 : 200);
    SDL_Rect b[4] = {mkr(r.x, r.y, r.w, 1), mkr(r.x, r.y + r.h - 1, r.w, 1), mkr(r.x, r.y, 1, r.h),
                     mkr(r.x + r.w - 1, r.y, 1, r.h)};
    for (int i = 0; i < 4; i++)
        fill_alpha(d, b[i], enabled ? 0xB8C0E8u : 0x585860u, 255);
    Tc(d, r, enabled ? COL_TEXT : COL_DIM, label);
}

static void row_cursor(SDL_Surface *d, SDL_Rect r)
{
    fill_alpha(d, r, COL_HI, 170);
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
    return race_name(u->race);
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

static int free_pack(const Unit *u)
{
    for (int k = 0; k < 4; k++)
        if (u->pack[k] == 0)
            return k;
    return -1;
}

static int can_equip(const Unit *u, int item)
{
    int m = item_w(item, 0x36);
    if (m == 0)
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

static void set_msg(UiScreen *s, const char *m)
{
    snprintf(s->msg, sizeof s->msg, "%s", m);
    s->msg_until = s->now + 1800;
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

static void inv_remove(Game *g, int item, int n)
{
    for (int k = 0; k < 80 && n > 0; k++)
        if (g->inv[k].item == item && g->inv[k].count > 0) {
            int t = g->inv[k].count < n ? g->inv[k].count : n;
            g->inv[k].count = (int16_t)(g->inv[k].count - t);
            n -= t;
            if (g->inv[k].count <= 0) {
                g->inv[k].count = 0;
                g->inv[k].item = 0;
            }
        }
}

/* ---------------------------------------------------------------------- */
/* popup menu and quantity box                                             */
/* ---------------------------------------------------------------------- */

#define MENU_W 220
#define MENU_ROW 24

static SDL_Rect menu_box(const Menu *m)
{
    int w = MENU_W, h = 52 + m->n * MENU_ROW + 12;
    int x = m->side ? 56 : (640 - w) / 2;
    return mkr(x, 110, w, h);
}

static SDL_Rect menu_row(const Menu *m, int i)
{
    SDL_Rect b = menu_box(m);
    return mkr(b.x + 18, b.y + 46 + i * MENU_ROW, b.w - 36, MENU_ROW - 2);
}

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
    if (m->n >= 10)
        return;
    snprintf(m->it[m->n].label, sizeof m->it[0].label, "%s", label);
    m->it[m->n].enabled = enabled;
    m->it[m->n].id = id;
    m->it[m->n].unit = u;
    m->n++;
}

static void menu_start_cursor(Menu *m)
{
    m->cur = 0;
    for (int i = 0; i < m->n; i++)
        if (m->it[i].enabled) {
            m->cur = i;
            return;
        }
}

static void holdings_box(UiScreen *s, SDL_Surface *d, const Unit *u, int x, int y)
{
    popup_panel(d, x, y, 250, 250);
    T(d, x + 20, y + 18, COL_GOLD, UI_CURRENT_HOLD);
    int ly = y + 44;
    if (!u)
        return;
    T(d, x + 20, ly, COL_GOLD, uname(u));
    ly += 22;
    for (int k = 0; k < 4; k++)
        if (u->equip[k]) {
            T(d, x + 20, ly, COL_TEXT, item_name(u->equip[k]));
            ly += 20;
        }
    for (int k = 0; k < 4; k++)
        if (u->pack[k]) {
            T(d, x + 20, ly, COL_TEXT, item_name(u->pack[k]));
            ly += 20;
        }
    (void)s;
}

static void menu_draw(UiScreen *s, SDL_Surface *d)
{
    Menu *m = &s->menu;
    SDL_Rect b = menu_box(m);
    popup_panel(d, b.x, b.y, b.w, b.h);
    T(d, b.x + 20, b.y + 18, COL_GOLD, m->title);
    for (int i = 0; i < m->n; i++) {
        SDL_Rect r = menu_row(m, i);
        if (i == m->cur)
            row_cursor(d, r);
        T(d, r.x + 6, r.y + 2, m->it[i].enabled ? COL_TEXT : COL_DIM, m->it[i].label);
    }
    if (m->side && m->n > 0)
        holdings_box(s, d, m->it[m->cur].unit, b.x + b.w + 8, b.y);
}

/* 0 = nothing, 1 = chosen (id in *id), 2 = cancelled */
static int menu_event(UiScreen *s, const SDL_Event *e, int *id)
{
    Menu *m = &s->menu;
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
    } else if (e->type == SDL_MOUSEMOTION) {
        for (int i = 0; i < m->n; i++) {
            SDL_Rect r = menu_row(m, i);
            if (inr(&r, e->motion.x, e->motion.y))
                m->cur = i;
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        if (e->button.button == SDL_BUTTON_RIGHT)
            return 2;
        if (e->button.button == SDL_BUTTON_LEFT)
            for (int i = 0; i < m->n; i++) {
                SDL_Rect r = menu_row(m, i);
                if (inr(&r, e->button.x, e->button.y)) {
                    m->cur = i;
                    if (m->it[i].enabled) {
                        *id = m->it[i].id;
                        return 1;
                    }
                }
            }
    }
    return 0;
}

#define QTY_X 170
#define QTY_Y 130
static SDL_Rect qty_rect(int i)
{
    switch (i) {
    case 0: return mkr(QTY_X + 130, QTY_Y + 84, 28, 26); /* - */
    case 1: return mkr(QTY_X + 206, QTY_Y + 84, 28, 26); /* + */
    case 2: return mkr(QTY_X + 30, QTY_Y + 168, 110, 28); /* ok */
    default: return mkr(QTY_X + 160, QTY_Y + 168, 110, 28); /* cancel */
    }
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
    popup_panel(d, QTY_X, QTY_Y, 300, 214);
    T(d, QTY_X + 22, QTY_Y + 20, COL_GOLD, q->mode ? UI_SELL_HOW_MANY : UI_HOW_MANY);
    T(d, QTY_X + 22, QTY_Y + 50, COL_TEXT, item_name(q->item));
    T(d, QTY_X + 22, QTY_Y + 86, COL_TEXT, UI_QTY);
    button(s, d, qty_rect(0), "-", q->n > 1);
    button(s, d, qty_rect(1), "+", q->n < q->max);
    char b[16];
    snprintf(b, sizeof b, "%2d", q->n);
    SDL_Rect nr = mkr(QTY_X + 160, QTY_Y + 84, 44, 26);
    Tc(d, nr, COL_TEXT, b);
    T(d, QTY_X + 22, QTY_Y + 120, COL_TEXT, UI_AMOUNT);
    Tf(d, QTY_X + 100, QTY_Y + 120, COL_GOLD, "%7d", q->n * q->price);
    T(d, QTY_X + 22, QTY_Y + 142, COL_TEXT, UI_HELD_GOLD);
    Tf(d, QTY_X + 100, QTY_Y + 142, COL_TEXT, "%7d", g->gold);
    button(s, d, qty_rect(2), q->mode ? UI_SELL : UI_BOUGHT, q->max >= 1);
    button(s, d, qty_rect(3), UI_CANCEL, 1);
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
            return q->max >= 1 ? 1 : 0;
        else if (k == SDLK_ESCAPE || k == SDLK_x)
            return 2;
    } else if (e->type == SDL_MOUSEWHEEL) {
        qty_set(q, q->n + (e->wheel.y > 0 ? 1 : -1));
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        if (e->button.button == SDL_BUTTON_RIGHT)
            return 2;
        if (e->button.button == SDL_BUTTON_LEFT) {
            int x = e->button.x, y = e->button.y;
            SDL_Rect r0 = qty_rect(0), r1 = qty_rect(1), r2 = qty_rect(2), r3 = qty_rect(3);
            if (inr(&r0, x, y))
                qty_set(q, q->n - 1);
            else if (inr(&r1, x, y))
                qty_set(q, q->n + 1);
            else if (inr(&r2, x, y))
                return q->max >= 1 ? 1 : 0;
            else if (inr(&r3, x, y))
                return 2;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------- */
/* shop                                                                    */
/* ---------------------------------------------------------------------- */

static SDL_Rect shop_row(int i) { return mkr(44, 54 + i * 22, 540, 22); }
static SDL_Rect shop_buy_btn(void) { return mkr(340, 424, 110, 28); }
static SDL_Rect shop_leave_btn(void) { return mkr(470, 424, 120, 28); }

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
    (void)g;
    UiScreen *s = screen_new(K_SHOP);
    if (!s)
        return NULL;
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
    if (s->cur >= s->top + SHOP_ROWS)
        s->top = s->cur - SHOP_ROWS + 1;
    if (s->top < 0)
        s->top = 0;
}

static void shop_buy(UiScreen *s, Game *g)
{
    if (s->cur < 0 || s->cur >= s->nitems)
        return;
    int item = s->items[s->cur], price = shop_price(s, s->cur);
    if (price > g->gold) {
        set_msg(s, UI_NOT_ENOUGH);
        return;
    }
    if (item_w(item, 0x2E) < 3) { /* equipment: who buys */
        Unit *pl[PARTY_SLOTS];
        int np = party_list(g, pl);
        menu_begin(s, MT_WHO, UI_WHO_BUYS, item);
        s->menu.side = 1;
        for (int i = 0; i < np; i++)
            menu_add(s, uname(pl[i]), free_pack(pl[i]) >= 0, i, pl[i]);
        menu_start_cursor(&s->menu);
        if (s->menu.n == 0)
            s->menu.tag = MT_NONE;
    } else {
        int owned = inv_owned(g, item);
        int mx = 99 - owned;
        if (price > 0 && g->gold / price < mx)
            mx = g->gold / price;
        if (!inv_has_room(g, item) || mx < 1) {
            set_msg(s, UI_NOT_ENOUGH);
            return;
        }
        s->qty.active = 1;
        s->qty.mode = 0;
        s->qty.item = item;
        s->qty.price = price;
        s->qty.max = mx;
        s->qty.n = 1;
    }
}

static void shop_leave_ask(UiScreen *s)
{
    menu_begin(s, MT_LEAVE, UI_CONFIRM_LEAVE, 0);
    menu_add(s, UI_YES, 1, 1, NULL);
    menu_add(s, UI_NO, 1, 0, NULL);
    menu_start_cursor(&s->menu);
    /* the title is long: widen via side-less box is enough at 16px (10 chars) */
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
            s->cur = s->cur - SHOP_ROWS < 0 ? 0 : s->cur - SHOP_ROWS;
        else if (k == SDLK_PAGEDOWN)
            s->cur = s->cur + SHOP_ROWS >= s->nitems ? (s->nitems ? s->nitems - 1 : 0) : s->cur + SHOP_ROWS;
        else if (k == SDLK_HOME)
            s->cur = 0;
        else if (k == SDLK_END)
            s->cur = s->nitems ? s->nitems - 1 : 0;
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z)
            shop_buy(s, g);
        else if (k == SDLK_ESCAPE || k == SDLK_x)
            shop_leave_ask(s);
        shop_scroll_fix(s);
    } else if (e->type == SDL_MOUSEWHEEL) {
        int c = s->cur - (e->wheel.y > 0 ? 1 : -1);
        s->cur = c < 0 ? 0 : c >= s->nitems ? (s->nitems ? s->nitems - 1 : 0) : c;
        shop_scroll_fix(s);
    } else if (e->type == SDL_MOUSEMOTION) {
        for (int i = 0; i < SHOP_ROWS && s->top + i < s->nitems; i++) {
            SDL_Rect r = shop_row(i);
            if (inr(&r, e->motion.x, e->motion.y))
                s->cur = s->top + i;
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            shop_leave_ask(s);
            return;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        SDL_Rect bb = shop_buy_btn(), lb = shop_leave_btn();
        for (int i = 0; i < SHOP_ROWS && s->top + i < s->nitems; i++) {
            SDL_Rect r = shop_row(i);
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
    }
}

static void shop_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    panel(d, 24, 10, 592, 284);
    T(d, 44, 24, COL_GOLD, UI_SHOP_TITLE);
    T(d, 130, 28, COL_GOLD, UI_HDR_NAME);
    Tr(d, 584, 28, COL_GOLD, UI_HDR_PRICE);
    for (int i = 0; i < SHOP_ROWS; i++) {
        int k = s->top + i;
        if (k >= s->nitems)
            break;
        SDL_Rect r = shop_row(i);
        int afford = shop_price(s, k) <= g->gold;
        if (k == s->cur)
            row_cursor(d, r);
        w95_item_icon(d, s->items[k], g->game == 2, r.x + 6, r.y + 3);
        T(d, r.x + 28, r.y + 2, afford ? COL_TEXT : COL_DIM, item_name(s->items[k]));
        char b[16];
        snprintf(b, sizeof b, "%6d", shop_price(s, k));
        Tr(d, r.x + r.w - 6, r.y + 2, afford ? COL_GOLD : COL_DIM, b);
    }
    if (s->nitems > SHOP_ROWS) { /* scroll thumb */
        int th = 220 * SHOP_ROWS / s->nitems;
        int ty = 54 + (220 - th) * s->top / (s->nitems - SHOP_ROWS);
        fill_alpha(d, mkr(588, 54, 4, 220), 0x000000u, 120);
        fill_alpha(d, mkr(588, ty, 4, th), 0xB8C0E8u, 220);
    }
    panel(d, 24, 300, 592, 170);
    if (s->nitems) {
        draw_text_block(d, 44, 318, 540, 4, 20, COL_TEXT, com_text(0, s->items[s->cur]));
    }
    T(d, 44, 430, COL_TEXT, UI_HELD_GOLD);
    Tf(d, 124, 430, COL_GOLD, "%7d", g->gold);
    button(s, d, shop_buy_btn(), UI_BUY, s->nitems && shop_price(s, s->cur) <= g->gold);
    button(s, d, shop_leave_btn(), UI_LEAVE_SHOP, 1);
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
        int np = party_list(g, pl);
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

static SDL_Rect r_unit_row(int i) { return mkr(22, 35 + i * 80, 301, 80); }
static SDL_Rect r_tab(int i) { return mkr(330 + i * 63, 34, 59, 23); }
static SDL_Rect r_close(void) { return mkr(488, 404, 112, 29); }
static SDL_Rect r_move(void) { return mkr(344, 404, 113, 29); }
/* Pages 119 / 121 / 118 of the original (measured from live captures, docs/verify/v6-v11.md): equipment boxes
 * (381, 73 + 39k, 196 x 23), the pack list box (381, 230, 196 x 84), the spell / item list box (333, 106, 247 x 184)
 * under a header strip (332, 74, 248 x 22), 販賣 button (346, 296, 70 x 23) and the text frame (332, 327, 248 x 69). */
static SDL_Rect r_sell_btn(void) { return mkr(346, 296, 70, 23); }
static SDL_Rect r_eq_row(int i)
{
    return i < 4 ? mkr(381, 73 + 39 * i + (i == 3), 196, 23) : mkr(382, 231 + (i - 4) * 18, 194, 18);
}
static SDL_Rect r_sk_row(int i) { return mkr(334, 107 + i * 18, 245, 18); }
static SDL_Rect r_it_row(int i) { return mkr(334, 107 + i * 18, 245, 18); }

UiScreen *ui_roster_open(Game *g)
{
    UiScreen *s = screen_new(K_ROSTER);
    if (!s)
        return NULL;
    s->np = party_list(g, s->party);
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
    s->np = party_list(g, s->party);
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

static void eq_activate(UiScreen *s, Game *g)
{
    Unit *u = cur_unit(s);
    int r = s->row[TAB_EQUIP];
    (void)g;
    if (!u || eq_item_at(u, r) == 0)
        return;
    if (r < 4) {
        menu_begin(s, MT_EQ_WORN, item_name(u->equip[r]), r);
        menu_add(s, free_pack(u) >= 0 ? UI_UNEQUIP : UI_CANT_UNEQUIP, free_pack(u) >= 0, 0, NULL);
        menu_add(s, UI_CANCEL, 1, 1, NULL);
    } else {
        int item = u->pack[r - 4];
        char b[96];
        snprintf(b, sizeof b, UI_SELL_FMT, item_w(item, 0x14) / 2);
        int ok = item_w(item, 0x2E) < 3 && can_equip(u, item);
        menu_begin(s, MT_EQ_PACK, item_name(item), r - 4);
        menu_add(s, ok ? UI_TAB_EQUIP : UI_CANT_EQUIP, ok, 0, NULL);
        menu_add(s, b, 1, 1, NULL);
        menu_add(s, UI_GIVE, s->np > 1, 2, NULL);
        menu_add(s, UI_CANCEL, 1, 3, NULL);
    }
    menu_start_cursor(&s->menu);
}

static void item_activate(UiScreen *s, Game *g)
{
    int idx[80];
    int n = inv_list(g, idx);
    int r = s->row[TAB_ITEM];
    if (r < 0 || r >= n)
        return;
    int item = g->inv[idx[r]].item;
    s->qty.active = 1;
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
    if (tag == MT_EQ_WORN) {
        int f = free_pack(u);
        if (id == 0 && f >= 0 && u->equip[arg]) {
            u->pack[f] = u->equip[arg];
            u->equip[arg] = 0;
        }
    } else if (tag == MT_EQ_PACK) {
        int item = u->pack[arg];
        if (!item)
            return;
        if (id == 0) {
            int cls = item_w(item, 0x2E), slot;
            if (cls < 0 || cls > 2 || !can_equip(u, item))
                return;
            if (cls == 2)
                slot = u->equip[2] == 0 ? 2 : u->equip[3] == 0 ? 3 : 2;
            else
                slot = cls;
            int old = u->equip[slot];
            u->equip[slot] = (int16_t)item;
            u->pack[arg] = (int16_t)old;
        } else if (id == 1) {
            set_gold(g, (long)g->gold + item_w(item, 0x14) / 2);
            u->pack[arg] = 0;
            sfx_register();
        } else if (id == 2) {
            menu_begin(s, MT_GIVE, UI_GIVE_WHO, arg);
            s->menu.side = 1;
            for (int i = 0; i < s->np; i++)
                if (s->party[i] != u)
                    menu_add(s, uname(s->party[i]), 1, i, s->party[i]);
            menu_start_cursor(&s->menu);
        }
    } else if (tag == MT_GIVE) {
        if (id < 0 || id >= s->np)
            return;
        Unit *to = s->party[id];
        int f = free_pack(to);
        if (f < 0) {
            char b[160];
            snprintf(b, sizeof b, UI_PACK_FULL_FMT, uname(to));
            set_msg(s, b);
            return;
        }
        to->pack[f] = u->pack[arg];
        u->pack[arg] = 0;
    }
}

static void roster_move_unit(UiScreen *s, int d)
{
    if (s->np <= 0)
        return;
    s->uc = (s->uc + d + s->np) % s->np;
}

static void roster_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_TAB)
            s->tab = (s->tab + ((e->key.keysym.mod & KMOD_SHIFT) ? 3 : 1)) % 4;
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
            if (s->tab == TAB_EQUIP)
                eq_activate(s, g);
            else if (s->tab == TAB_ITEM)
                item_activate(s, g);
        } else if (k == SDLK_ESCAPE || k == SDLK_x) {
            s->done = 1;
            s->result = 0;
        }
    } else if (e->type == SDL_MOUSEWHEEL) {
        if (s->tab != TAB_STATS)
            s->row[s->tab] -= e->wheel.y > 0 ? 1 : -1;
    } else if (e->type == SDL_MOUSEMOTION) {
        int x = e->motion.x, y = e->motion.y;
        if (s->tab == TAB_EQUIP)
            for (int i = 0; i < 8; i++) {
                SDL_Rect r = r_eq_row(i);
                if (inr(&r, x, y))
                    s->row[TAB_EQUIP] = i;
            }
        else if (s->tab == TAB_SKILL)
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_sk_row(i);
                if (inr(&r, x, y))
                    s->row[TAB_SKILL] = i;
            }
        else if (s->tab == TAB_ITEM)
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
                        s->row[TAB_EQUIP] = i;
                        eq_activate(s, g);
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
        SDL_Rect cl = r_close();
        if (inr(&cl, x, y)) {
            s->done = 1;
            s->result = 0;
            return;
        }
        SDL_Rect mv = r_move();
        if (inr(&mv, x, y) && !(g->game == 2 && fs2_town_active(g))) { /* 移動(M): scroll the map to the selected unit and close */
            Unit *cu = cur_unit(s);
            if (cu && g->have_field)
                field_center_on(&g->field, cu->x, cu->y);
            s->done = 1;
            s->result = 0;
            return;
        }
        for (int i = 0; i < s->np; i++) {
            SDL_Rect r = r_unit_row(i);
            if (inr(&r, x, y))
                s->uc = i;
        }
        for (int i = 0; i < 4; i++) {
            SDL_Rect r = r_tab(i);
            if (inr(&r, x, y))
                s->tab = i;
        }
        int dbl = e->button.clicks >= 2;
        if (s->tab == TAB_EQUIP) {
            for (int i = 0; i < 8; i++) {
                SDL_Rect r = r_eq_row(i);
                if (inr(&r, x, y)) {
                    s->row[TAB_EQUIP] = i;
                    if (dbl)
                        eq_activate(s, g);
                }
            }
        } else if (s->tab == TAB_SKILL) {
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_sk_row(i);
                if (inr(&r, x, y))
                    s->row[TAB_SKILL] = i;
            }
        } else if (s->tab == TAB_ITEM) {
            for (int i = 0; i < 10; i++) {
                SDL_Rect r = r_it_row(i);
                if (inr(&r, x, y)) {
                    s->row[TAB_ITEM] = s->rtop + i;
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

static const char *state_text(int st)
{
    static const char *n[9] = {UI_STATE0, UI_STATE1, UI_STATE2, UI_STATE3, UI_STATE4, UI_STATE5, UI_STATE6, UI_STATE7, UI_STATE8};
    return st >= 0 && st < 9 ? n[st] : n[0];
}

#define RC_TEXT 0x000000u
#define RC_DIM 0x808080u

static void sunken(SDL_Surface *d, SDL_Rect r)
{
    w95_bevel(d, r, 1);
}

static void stats_draw(UiScreen *s, Game *g, SDL_Surface *d, const Unit *u)
{
    (void)g;
    /* portrait frame: WALL texture, the face (240 x 192) cut to the frame */
    SDL_Rect fr = mkr(336, 60, 241, 177);
    sunken(d, fr);
    w95_wall(d, mkr(338, 62, 237, 173));
    if (s->face) {
        SDL_Rect clip;
        SDL_GetClipRect(d, &clip);
        SDL_Rect cr = mkr(338, 62, 237, 173);
        SDL_SetClipRect(d, &cr);
        SDL_Rect dr = {338, 62, 0, 0};
        SDL_BlitSurface(s->face, NULL, d, &dr);
        SDL_SetClipRect(d, &clip);
    }
    /* name / race / level row */
    sunken(d, mkr(334, 241, 245, 22));
    T(d, 342, 243, RC_TEXT, bui_unit_name(u));
    T(d, 508, 243, RC_TEXT, race_name(u->race));
    char lv[16];
    snprintf(lv, sizeof lv, "L%d", u->level);
    T(d, 558, 243, RC_TEXT, lv);
    /* stat block */
    sunken(d, mkr(334, 266, 177, 135));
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
    sunken(d, mkr(519, 266, 60, 46));
    T(d, 519 + (60 - tw(UI_LBL_EXP)) / 2, 269, RC_TEXT, UI_LBL_EXP);
    char ex[16];
    snprintf(ex, sizeof ex, "%d", u->exp);
    Tr(d, 570, 288, RC_TEXT, ex);
    sunken(d, mkr(519, 317, 60, 84));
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
    fillr_rgb(d, r, 0xC0C0C0u);
    w95_bevel(d, r, pressed);
    int x = r.x + (r.w - tw(label)) / 2 + pressed, y = r.y + (r.h - 16) / 2 + pressed;
    T(d, x, y, enabled ? RC_TEXT : RC_DIM, label);
    const char *hk = strrchr(label, '(');
    if (hk && hk[1] && hk[2] == ')') { /* "(M)": the letter is underlined */
        char pre[64];
        snprintf(pre, sizeof pre, "%.*s(", (int)(hk - label), label);
        fillr_rgb(d, mkr(x + tw(pre), y + 15, 8, 1), enabled ? RC_TEXT : RC_DIM);
    }
    if (focus)
        for (int xx = r.x + 4; xx < r.x + r.w - 4; xx += 2) {
            fillr_rgb(d, mkr(xx, r.y + 4, 1, 1), 0);
            fillr_rgb(d, mkr(xx, r.y + r.h - 5, 1, 1), 0);
        }
    if (focus)
        for (int yy = r.y + 4; yy < r.y + r.h - 4; yy += 2) {
            fillr_rgb(d, mkr(r.x + 4, yy, 1, 1), 0);
            fillr_rgb(d, mkr(r.x + r.w - 5, yy, 1, 1), 0);
        }
}

static void roster_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    Unit *u = cur_unit(s);
    roster_clamp(s, g);
    g_plain = 1;
    w95_window(d, mkr(17, 10, 605, 431), g->game == 2 ? UI_ROSTER_FS2 : UI_ROSTER); /* FS2 renames the dialog caption */
    /* left: one 80-px row per unit on the WALL texture */
    SDL_Rect lp = mkr(20, 33, 305, 401);
    sunken(d, lp);
    w95_wall(d, mkr(22, 35, 301, 397));
    for (int i = 0; i < s->np; i++) {
        SDL_Rect r = r_unit_row(i);
        const Unit *pu = s->party[i];
        if (i == s->uc)
            w95_wall_sel(d, r);
        if (pu->apd) /* the front stand pose (F.STAND), not the unit's current battle animation (which can face away) */
            bui_unit_sprite(d, pu, r.x + 31, r.y + 72);
        T(d, r.x + 66, r.y + 10, RC_TEXT, bui_unit_name(pu));
        T(d, r.x + 213, r.y + 10, RC_TEXT, state_text(pu->state));
        Tbold(d, r.x + 67, r.y + 29, RC_TEXT, "HP");
        Tbold(d, r.x + 67, r.y + 49, RC_TEXT, "MP");
        {
            SDL_Rect fr = i == s->uc ? mkr(160, 192, 154, 16) : mkr(0, 160, 154, 16);
            w95_sheet_blit(d, fr, r.x + 86, r.y + 31);
            w95_sheet_blit(d, fr, r.x + 88, r.y + 51);
        }
        int maxhp = pu->maxhp > 0 ? pu->maxhp : 1, hp = pu->hp < 0 ? 0 : pu->hp > maxhp ? maxhp : pu->hp;
        int hw = hp > 148 ? 148 : hp;
        bui_bar(d, r.x + 88, r.y + 33, hw, 0);
        int mw = (pu->mp > 0 ? pu->mp : 0) * 2 + 2;
        bui_bar(d, r.x + 90, r.y + 53, mw > 148 ? 148 : mw, 2);
    }
    /* right: tabs and the page */
    static const char *tabs[4] = {UI_TAB_STATS, UI_TAB_EQUIP, UI_TAB_SKILL, UI_ITEM};
    for (int i = 0; i < 4; i++) {
        SDL_Rect r = r_tab(i);
        win_button(d, r, tabs[i], 1, i == s->tab, 0);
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
                    int sel = i == s->row[TAB_EQUIP];
                    if (sel)
                        fill_alpha(d, mkr(r.x + 2, r.y + 2, r.w - 4, r.h - 4), 0x000080u, 255);
                    int it = eq_item_at(u, i);
                    if (it)
                        w95_item_icon(d, it, g->game == 2, r.x + 5, r.y + 3);
                    T(d, r.x + 28, r.y + 4, sel ? 0xFFFFFFu : RC_TEXT, it ? item_name(it) : UI_NOTHING);
                }
                T12(d, 337, 238, RC_TEXT, UI_CARRY);
                SDL_Rect pb = mkr(381, 230, 196, 84);
                sunken(d, pb);
                w95_wall(d, mkr(pb.x + 1, pb.y + 1, pb.w - 2, pb.h - 2));
                for (int i = 4; i < 8; i++) {
                    SDL_Rect r = r_eq_row(i);
                    int sel = i == s->row[TAB_EQUIP];
                    if (sel)
                        fill_alpha(d, r, 0x000080u, 255);
                    int it = eq_item_at(u, i);
                    if (it) {
                        w95_item_icon(d, it, g->game == 2, r.x + 2, r.y + 1);
                        T(d, r.x + 22, r.y, sel ? 0xFFFFFFu : RC_TEXT, item_name(it));
                    }
                }
                int it = eq_item_at(u, s->row[TAB_EQUIP]);
                if (it)
                    snprintf(desc, sizeof desc, "%s", com_text(0, it));
            } else {
                int idx[80];
                int n = s->tab == TAB_ITEM ? inv_list(g, idx) : 0;
                SDL_Rect hb = mkr(332, 74, 248, 22);
                sunken(d, hb);
                w95_wall(d, mkr(hb.x + 1, hb.y + 1, hb.w - 2, hb.h - 2));
                T(d, 356, 79, RC_TEXT, UI_HDR_NAME);
                Tr(d, s->tab == TAB_ITEM ? 544 : 550, 79, RC_TEXT, s->tab == TAB_ITEM ? UI_HDR_COUNT : UI_LBL_MP);
                SDL_Rect lb = mkr(333, 106, 247, s->tab == TAB_ITEM ? 185 : 207);
                sunken(d, lb);
                w95_wall(d, mkr(lb.x + 1, lb.y + 1, lb.w - 2, lb.h - 2));
                if (s->tab == TAB_SKILL) {
                    int row = 0;
                    for (int k = 0; k < 10; k++) {
                        int m = u->magic[k];
                        if (m <= 0)
                            continue;
                        SDL_Rect r = r_sk_row(row);
                        int sel = row == s->row[TAB_SKILL];
                        if (sel)
                            fill_alpha(d, r, 0x000080u, 255);
                        T(d, r.x + 22, r.y, sel ? 0xFFFFFFu : RC_TEXT, magic_name(m));
                        int cost = magic_w(m, 0x16);
                        Tf(d, r.x + r.w - 30, r.y, sel ? 0xFFFFFFu : RC_TEXT, "%2d", cost < 0 ? -cost : cost);
                        row++;
                    }
                } else {
                    for (int i = 0; i < 10 && s->rtop + i < n; i++) {
                        int k = s->rtop + i;
                        SDL_Rect r = r_it_row(i);
                        int sel = k == s->row[TAB_ITEM];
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
                    if (n) {
                        int k = s->row[TAB_ITEM];
                        if (k < n)
                            snprintf(desc, sizeof desc, "%s", com_text(0, g->inv[idx[k]].item));
                    }
                    win_button(d, r_sell_btn(), UI_SELL "(S)", n > 0, 0, 0);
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
            sunken(d, mkr(332, 327, 248, 69));
            if (desc[0])
                draw_text_block(d, 335, 330, 242, 3, 18, RC_TEXT, desc);
        }
    }
    win_button(d, r_move(), UI_MOVE "(M)", !(g->game == 2 && fs2_town_active(g)), 0, 0); /* greyed on the FS2 town map (no battle map to scroll) */
    win_button(d, r_close(), UI_CLOSE "(C)", 1, 1, 0);
    g_plain = 0;
}

/* ---------------------------------------------------------------------- */
/* unit detail dialog (resources 144 / 145, procedure 0x43c7cf)             */
/* ---------------------------------------------------------------------- */

/* Dialog units -> pixels: the dialogs use the 11 pt 新細明體 font, one unit is 2 px wide and 1.95 px high (the same
 * scale as the roster's status page, which is dialog 117 laid out the same way). Client origin = (UD_X, UD_Y). */
#define DU_X(v) (s->ox + (v) * 2)
#define DU_Y(v) (s->oy + ((v) * 39 + 10) / 20)

static SDL_Rect du_rect(const UiScreen *s, int x, int y, int w, int h)
{
    return mkr(DU_X(x), DU_Y(y), w * 2, (h * 39 + 10) / 20);
}

UiScreen *ui_unit_open(Game *g, Unit *u)
{
    (void)g;
    UiScreen *s = screen_new(K_UNIT);
    if (!s)
        return NULL;
    s->unit = u;
    s->tab = !(u->id == generic_id() || u->id >= 30); /* 0: dialog 144 (monster card), 1: dialog 145 (named unit) */
    int cw = s->tab ? 210 : 131, ch = s->tab ? 130 : 151;
    int w = cw * 2 + 6, h = (ch * 39 + 10) / 20 + 26; /* frame 3 + caption 20 + frame 3 */
    s->win = mkr((640 - w) / 2, (480 - h) / 2, w, h); /* DS_CENTER */
    /* WM_INITDIALOG (0x43c8f1): GetCursorPos is saved, then SetCursorPos puts the pointer on the centre of the close button
     * (control 0x428, the default button) */
    video_mouse_pos(&s->pmx, &s->pmy);
    s->ox = s->win.x + 3;
    s->oy = s->win.y + 23;
    SDL_Rect cb = s->tab ? du_rect(s, 161, 114, 44, 14) : du_rect(s, 41, 136, 44, 14);
    video_warp_mouse(cb.x + cb.w / 2, cb.y + cb.h / 2);
    return s;
}

static void etched(SDL_Surface *d, SDL_Rect r)
{
    SDL_Rect o = mkr(r.x, r.y, r.w - 1, r.h - 1);
    SDL_Rect i = mkr(r.x + 1, r.y + 1, r.w - 1, r.h - 1);
    for (int k = 0; k < 2; k++) {
        SDL_Rect q = k ? i : o;
        uint32_t c = k ? 0xFFFFFFu : 0x808080u;
        fillr_rgb(d, mkr(q.x, q.y, q.w, 1), c);
        fillr_rgb(d, mkr(q.x, q.y + q.h - 1, q.w, 1), c);
        fillr_rgb(d, mkr(q.x, q.y, 1, q.h), c);
        fillr_rgb(d, mkr(q.x + q.w - 1, q.y, 1, q.h), c);
    }
}

/* static text in a control: align 0 left, 1 centre, 2 right */
static void du_text(UiScreen *s, SDL_Surface *d, int x, int y, int w, int align, const char *t)
{
    int px = DU_X(x), pw = w * 2, tx = px;
    if (align == 1)
        tx = px + (pw - tw(t)) / 2;
    else if (align == 2)
        tx = px + pw - tw(t);
    T(d, tx, DU_Y(y) - 3, RC_TEXT, t);
}

static void unit_draw(UiScreen *s, Game *g, SDL_Surface *d)
{
    (void)g;
    Unit *u = s->unit;
    int big = s->tab; /* dialog 145 */
    char buf[64];
    g_plain = 1;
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
        w95_sheet_blit(d, mkr((k * 2 + (v < 0)) * 16, 208, 16, 16), sw.x - 2, sw.y - 2);
        snprintf(buf, sizeof buf, "%d", v < 0 ? -v : v);
        du_text(s, d, tx, ey0 + row * ey, 12, 0, buf);
        row++;
    }
    du_text(s, d, big ? 132 : 106, big ? 82 : 93, 16, 0, UI_LBL_ELEM);
    if (!big) {
        etched(d, du_rect(s, 2, 0, 127, 60));
        etched(d, du_rect(s, 2, 58, 91, 76));
        etched(d, du_rect(s, 98, 58, 31, 29));
        etched(d, du_rect(s, 98, 85, 31, 49));
        du_text(s, d, 42, 8, 66, 0, race_name(u->race));
        snprintf(buf, sizeof buf, "L%d", u->level);
        du_text(s, d, 102, 8, 22, 0, buf);
        du_text(s, d, 106, 66, 16, 0, UI_LBL_STATE);
        du_text(s, d, 102, 76, 23, 1, state_text(u->state));
        /* the unit's sprite on the button face, feet at (w/2, h - 16) of the 35 x 50 box */
        SDL_Rect sp = du_rect(s, 5, 7, 35, 50);
        fillr_rgb(d, sp, 0xC0C0C0u);
        SDL_Rect clip;
        SDL_GetClipRect(d, &clip);
        SDL_SetClipRect(d, &sp);
        bui_unit_sprite(d, u, sp.x + sp.w / 2, sp.y + sp.h - 16);
        SDL_SetClipRect(d, &clip);
        /* RACECOM text */
        draw_text_block(d, DU_X(42), DU_Y(21) - 2, 85 * 2, 3, 17, RC_TEXT, com_text(2, u->race + 1));
        du_text(s, d, 0, 0, 0, 0, "");
        snprintf(buf, sizeof buf, "%5d", u->exp);
    } else {
        etched(d, du_rect(s, 124, 0, 84, 77));
        etched(d, du_rect(s, 124, 74, 31, 54));
        etched(d, du_rect(s, 157, 74, 51, 38));
        /* the portrait */
        SDL_Rect fr = du_rect(s, 2, 4, 121, 95);
        sunken(d, mkr(fr.x - 1, fr.y - 1, fr.w + 2, fr.h + 2));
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
        du_text(s, d, 159, 80, 47, 0, bui_unit_name(u));
        du_text(s, d, 159, 90, 47, 0, race_name(u->race));
        snprintf(buf, sizeof buf, "L%d", u->level);
        du_text(s, d, 161, 101, 14, 0, buf);
        du_text(s, d, 180, 100, 24, 2, state_text(u->state));
        draw_text_block(d, DU_X(2) + 2, DU_Y(100) - 2, 117 * 2, 2, 17, RC_TEXT, com_text(2, u->race + 1));
    }
    SDL_Rect cb = big ? du_rect(s, 161, 114, 44, 14) : du_rect(s, 41, 136, 44, 14);
    win_button(d, cb, UI_CLOSE "(C)", 1, 1, 0);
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
/* save slots                                                              */
/* ---------------------------------------------------------------------- */

#define SL_VIS 13

static SDL_Rect sl_row(int i) { return mkr(46, 58 + i * 24, 548, 24); }
static SDL_Rect sl_btn(const UiScreen *s, int which) /* 0 ok, 1 new game, 2 cancel */
{
    if (s->mode == 0) {
        /* the original's order: 確定, 取消, 重新開始 (dialog 143: IDOK, IDCANCEL, then the new-game button) */
        static const int xs[3] = {120, 400, 260};
        return mkr(xs[which], 410, 120, 30);
    }
    return mkr(which == 0 ? 200 : 340, 410, 120, 30);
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
    (void)g;
    UiScreen *s = screen_new(K_SLOTS);
    if (!s)
        return NULL;
    s->mode = mode ? 1 : 0;
    s->nslots = mode ? 30 : SAVE_SLOTS;
    for (int i = 0; i < s->nslots; i++)
        slots_refresh_one(s, i);
    if (!s->mode) /* start on the first used slot */
        for (int i = 0; i < s->nslots; i++)
            if (s->filled[i]) {
                s->cur = i;
                break;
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

static void slots_confirm(UiScreen *s, Game *g)
{
    int i = s->cur;
    if (s->mode == 0) {
        if (!s->filled[i])
            return;
        s->done = 1;
        s->result = i;
    } else {
        if (game_save(g, i) == 0) {
            audio_play_sfx("WAVE/FIND.WAV");
            slots_refresh_one(s, i);
            set_msg(s, UI_SAVED);
            s->msg_until = s->now + 5000;
            s->done_at = s->now + 700;
            s->result = i;
        } else
            set_msg(s, "Save failed");
    }
}

static void slots_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (s->done_at) /* saved: waiting to close */
        return;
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
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z)
            slots_confirm(s, g);
        else if (k == SDLK_ESCAPE || k == SDLK_x) {
            s->done = 1;
            s->result = -1;
        } else if (k == SDLK_n && s->mode == 0) {
            s->done = 1;
            s->result = -2;
        }
        slots_fix(s);
    } else if (e->type == SDL_MOUSEWHEEL) {
        s->cur -= e->wheel.y > 0 ? 1 : -1;
        slots_fix(s);
    } else if (e->type == SDL_MOUSEMOTION) {
        for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
            SDL_Rect r = sl_row(i);
            if (inr(&r, e->motion.x, e->motion.y))
                s->cur = s->top + i;
        }
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            s->done = 1;
            s->result = -1;
            return;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
            SDL_Rect r = sl_row(i);
            if (inr(&r, x, y)) {
                s->cur = s->top + i;
                if (e->button.clicks >= 2)
                    slots_confirm(s, g);
            }
        }
        SDL_Rect ok = sl_btn(s, 0), nw = sl_btn(s, 1), ca = sl_btn(s, s->mode == 0 ? 2 : 1);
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
    panel(d, 24, 16, 592, 384);
    T(d, 44, 30, COL_GOLD, UI_SLOT_TITLE);
    T(d, 44, 376, COL_TEXT, s->mode ? UI_SLOT_PROMPT_SAVE : UI_SLOT_PROMPT_LOAD); /* the original's prompt line */
    for (int i = 0; i < SL_VIS && s->top + i < s->nslots; i++) {
        int k = s->top + i;
        SDL_Rect r = sl_row(i);
        if (k == s->cur)
            row_cursor(d, r);
        uint32_t col = (s->mode || s->filled[k]) ? COL_TEXT : COL_DIM;
        char *tab = strchr(s->desc[k], '\t'); /* FS2 lines: "text<TAB>date", the date column at x=0x160 */
        if (tab) {
            char left[128];
            snprintf(left, sizeof left, "%.*s", (int)(tab - s->desc[k]), s->desc[k]);
            T(d, r.x + 6, r.y + 3, col, left);
            T(d, r.x + 6 + 0x160, r.y + 3, col, tab + 1);
        } else
            T(d, r.x + 6, r.y + 3, col, s->desc[k]);
    }
    if (s->nslots > SL_VIS) {
        int th = 312 * SL_VIS / s->nslots;
        int ty = 58 + (312 - th) * s->top / (s->nslots - SL_VIS);
        fill_alpha(d, mkr(598, 58, 4, 312), 0x000000u, 120);
        fill_alpha(d, mkr(598, ty, 4, th), 0xB8C0E8u, 220);
    }
    int ok_en = s->mode ? 1 : s->filled[s->cur];
    button(s, d, sl_btn(s, 0), UI_OK, ok_en && !s->done_at);
    if (s->mode == 0)
        button(s, d, sl_btn(s, 1), UI_NEW_GAME, 1);
    button(s, d, sl_btn(s, s->mode == 0 ? 2 : 1), UI_CANCEL, !s->done_at);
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
#define LS_VIS 13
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
        audio_play_bgm(i, i != 21);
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
    if (s->cur >= s->top + LS_VIS)
        s->top = s->cur - LS_VIS + 1;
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
        if (s->cur >= LS_VIS)
            s->top = s->cur - LS_VIS + 1;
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
            list_select(s, g, c - LS_VIS);
        else if (k == SDLK_PAGEDOWN)
            list_select(s, g, c + LS_VIS);
        else if (k == SDLK_HOME)
            list_select(s, g, 0);
        else if (k == SDLK_END)
            list_select(s, g, s->nslots - 1);
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_z)
            list_finish(s, g, 1);
        else if (k == SDLK_ESCAPE || k == SDLK_x)
            list_finish(s, g, 0);
    } else if (e->type == SDL_MOUSEWHEEL) {
        s->top -= e->wheel.y > 0 ? 1 : -1;
        if (s->top > s->nslots - LS_VIS)
            s->top = s->nslots - LS_VIS;
        if (s->top < 0)
            s->top = 0;
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        int x = e->button.x, y = e->button.y;
        if (e->button.button == SDL_BUTTON_RIGHT) {
            list_finish(s, g, 0);
            return;
        }
        if (e->button.button != SDL_BUTTON_LEFT)
            return;
        for (int i = 0; i < LS_VIS && s->top + i < s->nslots; i++) {
            SDL_Rect r = sl_row(i);
            if (inr(&r, x, y)) {
                list_select(s, g, s->top + i);
                if (e->button.clicks >= 2 && s->mode == 1) /* LBN_DBLCLK acts as OK */
                    list_finish(s, g, 1);
            }
        }
        SDL_Rect ok = sl_btn(s, 0), ca = sl_btn(s, 1);
        if (inr(&ok, x, y))
            list_finish(s, g, 1);
        else if (inr(&ca, x, y))
            list_finish(s, g, 0);
    }
}

static void list_draw(UiScreen *s, SDL_Surface *d)
{
    panel(d, 24, 16, 592, 384);
    /* title: "select stage" (Big5) for the episode list, "select BGM" for the BGM list */
    T(d, 44, 30, COL_GOLD, s->mode ? "\xbf\xef\xbe\xdc\xc3\xf6\xa5\x64" : "\xbf\xef\xbe\xdc" "BGM");
    for (int i = 0; i < LS_VIS && s->top + i < s->nslots; i++) {
        int k = s->top + i;
        SDL_Rect r = sl_row(i);
        if (k == s->cur)
            row_cursor(d, r);
        T(d, r.x + 6, r.y + 3, COL_TEXT, s->lname[k]);
    }
    if (s->nslots > LS_VIS) {
        int th = 312 * LS_VIS / s->nslots;
        int ty = 58 + (312 - th) * s->top / (s->nslots - LS_VIS);
        fill_alpha(d, mkr(598, 58, 4, 312), 0x000000u, 120);
        fill_alpha(d, mkr(598, ty, 4, th), 0xB8C0E8u, 220);
    }
    button(s, d, sl_btn(s, 0), UI_OK, 1);
    button(s, d, sl_btn(s, 1), UI_CANCEL, 1);
}

/* ---------------------------------------------------------------------- */
/* public API                                                              */
/* ---------------------------------------------------------------------- */

int ui_event(UiScreen *s, Game *g, const SDL_Event *e)
{
    if (!s)
        return 0;
    int relevant = e->type == SDL_KEYDOWN || e->type == SDL_KEYUP || e->type == SDL_MOUSEMOTION ||
                   e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP || e->type == SDL_MOUSEWHEEL ||
                   e->type == SDL_TEXTINPUT;
    if (e->type == SDL_MOUSEMOTION) {
        s->mx = e->motion.x;
        s->my = e->motion.y;
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        s->mx = e->button.x;
        s->my = e->button.y;
    }
    if (s->done || (e->type != SDL_KEYDOWN && e->type != SDL_MOUSEMOTION && e->type != SDL_MOUSEBUTTONDOWN &&
                    e->type != SDL_MOUSEWHEEL))
        return relevant;
    refresh(s, g);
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
            } else if (inv_owned(g, q.item) >= q.n) {
                inv_remove(g, q.item, q.n);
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
    if (s->done_at && (Sint32)(now - s->done_at) >= 0)
        s->done = 1;
}

void ui_draw(UiScreen *s, Game *g, SDL_Surface *dst, Uint32 now)
{
    if (!s || !dst)
        return;
    s->now = now;
    refresh(s, g);
    if (s->kind != K_ROSTER && s->kind != K_UNIT) /* these are windows of their own, the battle stays visible */
        fill_alpha(dst, mkr(0, 0, dst->w, dst->h), 0x000000u, 150);
    switch (s->kind) {
    case K_SHOP: shop_draw(s, g, dst); break;
    case K_ROSTER: roster_draw(s, g, dst); break;
    case K_LIST: list_draw(s, dst); break;
    case K_UNIT: unit_draw(s, g, dst); break;
    default: slots_draw(s, dst); break;
    }
    if (s->qty.active)
        qty_draw(s, g, dst);
    else if (s->menu.tag != MT_NONE)
        menu_draw(s, dst);
    if (s->msg[0] && (Sint32)(now - s->msg_until) < 0) {
        int w = tw(s->msg) + 40;
        popup_panel(dst, (640 - w) / 2, 214, w, 52);
        T(dst, (640 - w) / 2 + 20, 232, COL_WARN, s->msg);
    }
}

int ui_done(const UiScreen *s, int *result)
{
    if (!s)
        return 1;
    if (s->done && result)
        *result = s->result;
    return s->done;
}

void ui_close(UiScreen *s)
{
    if (!s)
        return;
    if (s->face)
        SDL_FreeSurface(s->face);
    free(s);
}
