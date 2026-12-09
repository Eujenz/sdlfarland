/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz/sdlfarland */
/* --selftest-input: the in-process input sweep (see selftest_input.h).
 *
 * One process opens every UI screen and modal box of the running game in turn.  For each it takes the buttons registered by
 * the last drawn frame (ui.c g_btn, the Yes / No box registry of bui.c, the Win95 popup items, the options OK / Cancel) and,
 * for every enabled one, on a freshly opened screen:
 *   1. presses and releases the left mouse button at its centre (real SDL events through main.c's dispatch_event) and
 *      asserts that the logical state changed (greyed popup items: that it did NOT change);
 *   2. presses on it and releases elsewhere (outside every button, and on another button): nothing may happen;
 *   3. where the button has a keyboard accelerator: the key must give exactly the state the mouse click gave.
 * Output: `input-sweep: N buttons, F fail`, then one line per failure `screen/button: expected X got Y`.
 * Test code: only reachable through --selftest-input, never part of normal play. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "battle.h"
#include "bui.h"
#include "fs2.h"
#include "options.h"
#include "rules.h"
#include "save.h"
#include "selftest_input.h"
#include "ui.h"
#include "video.h"

enum { BASE_BATTLE, BASE_TOWN };
enum { MAXB = 96 };

typedef struct {
    SDL_Rect r;
    int grey, list, sub; /* popup item: list (0 = the popup, 1..3 = sub-menu), enabled parent that opens a sub-menu */
    char label[80];
} Btn;

typedef struct Case Case;
struct Case {
    const char *name;
    int base;             /* BASE_* the screen opens over */
    int games;            /* bit 0 = FS1, bit 1 = FS2 */
    void (*open)(Game *g, const Case *c);
    int arg;
    int expect;           /* number of buttons the screen must show (setup check), 0 = any */
    const SDL_Keycode *keys; /* accelerator per button index (0 = none) */
    unsigned noop;        /* bit i: button i is legitimately inert (e.g. the tab that is already selected) */
    int popup;            /* buttons are popup items (no press / release-elsewhere test: the popup acts on the press) */
    unsigned noop_fs1;    /* bit i: button i is inert in FS1 only (a finding: see the report) */
};

static Game g_game;
static int g_game_no, g_slot[2], g_checks, g_buttons, g_fail, g_screens, g_reloads;
static unsigned g_base_sig[2];
static int g_dump;
static Unit g_unit_copy;

/* ---------------------------------------------------------------------------------------------------------------- */
/* helpers                                                                                                          */
/* ---------------------------------------------------------------------------------------------------------------- */

static void fail(const char *scr, const char *btn, const char *want, const char *got)
{
    g_fail++;
    printf("%s/%s: expected %s got %s\n", scr, btn, want, got);
}

static void frames(int n)
{
    for (int i = 0; i < n; i++)
        st_frame(&g_game);
}

static unsigned mix(unsigned h, unsigned v) { return (h ^ v) * 16777619u; }

static unsigned sig(const Game *g)
{
    unsigned h = 2166136261u;
    h = mix(h, ui_test_sig(g->ui_screen));
    h = mix(h, g->ui_screen != NULL);
    h = mix(h, (unsigned)g->ui_kind * (g->ui_screen != NULL));
    h = mix(h, st_host_sig());
    h = mix(h, (unsigned)g->mode);
    h = mix(h, (unsigned)g->gold);
    h = mix(h, (unsigned)g->bgm);
    h = mix(h, (unsigned)g->event_no);
    h = mix(h, (unsigned)g->wait);
    h = mix(h, (unsigned)g->quit_request);
    if (g->mode == 1) {
        const Battle *b = &g->battle;
        h = mix(h, (unsigned)b->state);
        h = mix(h, (unsigned)b->dlg);
        h = mix(h, (unsigned)b->dlg_focus);
        h = mix(h, (unsigned)b->turn);
        h = mix(h, (unsigned)(size_t)b->sel);
        h = mix(h, (unsigned)b->pending_action);
        h = mix(h, (unsigned)b->cast_pop);
        h = mix(h, b->pop != NULL);
        h = mix(h, w95_popup_sig(b->pop));
        h = mix(h, b->msg[0] != 0);
    }
    if (g->game == 2) {
        h = mix(h, fs2_test_sig());
        h = mix(h, w95_popup_sig(fs2_test_popup()));
    }
    return h;
}

static void clean_label(char *d, size_t n, const char *s)
{
    size_t i = 0;
    for (; *s && i + 1 < n; s++)
        d[i++] = (unsigned char)*s >= 0x80 ? '?' : *s;
    d[i] = 0;
}

static W95Popup *cur_popup(Game *g)
{
    if (g->mode == 1 && g->battle.pop)
        return g->battle.pop;
    if (g->game == 2)
        return fs2_test_popup();
    return NULL;
}

/* the buttons of the topmost modal thing, as the last frame registered them */
static int gather(Game *g, Btn *out, int max)
{
    int n = 0;
    SDL_Rect r[MAXB];
    if (st_opt_is_open()) {
        options_test_buttons(r);
        static const char *nm[2] = {"ok", "cancel"};
        for (int i = 0; i < 2; i++) {
            out[n] = (Btn){.r = r[i]};
            snprintf(out[n++].label, sizeof out[0].label, "%s", nm[i]);
        }
        return n;
    }
    if (bui_test_dialog_buttons(r)) {
        static const char *nm[2] = {"yes", "no"};
        for (int i = 0; i < 2; i++) {
            out[n] = (Btn){.r = r[i]};
            snprintf(out[n++].label, sizeof out[0].label, "%s", nm[i]);
        }
        return n;
    }
    W95Popup *p = cur_popup(g);
    if (p) {
        W95TestItem it[48];
        int m = w95_popup_items(p, it, 48), k = 0;
        for (int i = 0; i < m && n < max; i++) {
            char t[56];
            clean_label(t, sizeof t, it[i].text);
            out[n] = (Btn){.r = it[i].rect, .grey = it[i].grey, .list = it[i].list, .sub = it[i].sub > 0 && !it[i].grey};
            snprintf(out[n].label, sizeof out[0].label, "item%d.%d%s%s", it[i].list, k++, t[0] ? ":" : "", t);
            n++;
        }
        return n;
    }
    if (g->ui_screen) {
        int m = ui_test_buttons(g->ui_screen, r, MAXB);
        for (int i = 0; i < m && n < max; i++) {
            out[n] = (Btn){.r = r[i]};
            snprintf(out[n++].label, sizeof out[0].label, "btn%d", i);
        }
    }
    return n;
}

static void centre(const Btn *b, int *x, int *y)
{
    *x = b->r.x + b->r.w / 2;
    *y = b->r.y + b->r.h / 2;
}

static void click_at(int x, int y)
{
    st_mouse("move", x, y);
    frames(1);
    st_mouse("down", x, y);
    frames(1);
    st_mouse("up", x, y);
    frames(2);
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* bases: a settled battle player phase / the FS2 town hub, reloaded from a save whenever a case changed the game          */
/* ---------------------------------------------------------------------------------------------------------------- */

static int base_ready(const Game *g, int base)
{
    if (g->ui_screen || g->scene)
        return 0;
    if (base == BASE_BATTLE)
        return g->mode == 1 && g->battle.state == BS_PLAYER && !g->battle.dlg && !g->battle.pop;
    Fs2TownTrace t;
    return g->game == 2 && fs2_trace_town(g, &t) && t.mode == 1 && g->mode != 1;
}

static int settle(int base)
{
    int stable = 0;
    for (int i = 0; i < 3000 && stable < 40; i++) {
        st_frame(&g_game);
        if (g_game.ui_screen) { /* a start-up question: leave it */
            st_key(SDLK_ESCAPE);
        }
        stable = base_ready(&g_game, base) ? stable + 1 : 0;
    }
    if (stable < 40 && g_dump) {
        Fs2TownTrace t = {0};
        int tt = g_game.game == 2 ? fs2_trace_town(&g_game, &t) : 0;
        fprintf(stderr, "settle(%d) failed: mode %d scene %d ui %d wait %d town %d/%d battle.state %d event %d\n", base, g_game.mode,
                g_game.scene != NULL, g_game.ui_screen != NULL, g_game.wait, tt, t.mode, g_game.battle.state, g_game.event_no);
    }
    return stable >= 40;
}

static double g_reload_s, g_restore_s;
static int g_restores;
static double now_s(void) { return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

/* ---- in-memory snapshot of a settled starting state ----------------------------------------------------------------
 * The logical hash covers what the screens read and change: gold, vars, the inventory, every unit's record, the camera / cursor,
 * the highlight grid and the battle's scalars.  A restore is a shallow copy of the Game struct (all inline state) plus the
 * highlight grid contents, allowed only while the heap objects the Game points at are the very ones the snapshot saw.  It is
 * verified once per starting state against a fresh save load (hash after restore == hash after load); a state that fails
 * that, or that keeps state outside the Game struct (the FS2 town: static modal state in fs2.c), is reloaded instead. */
typedef struct {
    Game *g;
    uint32_t *hl;
    size_t hln;
    unsigned hash, parts[6];
    int ok;
} Snap;
static Snap g_snap[2];
static int g_snap_state[2]; /* 0 untried, 1 verified, -1 reload only */

static unsigned hmix(unsigned h, unsigned v) { return (h ^ v) * 16777619u; }

static unsigned g_hpart[6];
static unsigned state_hash(const Game *g)
{
    unsigned h = 2166136261u;
    h = hmix(h, (unsigned)g->gold);
    h = hmix(h, (unsigned)g->bgm);
    h = hmix(h, (unsigned)g->event_no);
    h = hmix(h, (unsigned)g->mode);
    h = hmix(h, (unsigned)g->wait);
    for (int i = 0; i < 26; i++)
        h = hmix(h, (unsigned)g->vars[i]);
    for (int i = 0; i < 80; i++)
        h = hmix(hmix(h, (unsigned)g->inv[i].item), (unsigned)g->inv[i].count);
    g_hpart[0] = h;
    for (int i = 0; i < MAX_UNITS; i++) {
        const Unit *u = &g->field.stage.units[i];
        int v[] = {u->used, u->id, u->race, u->level, u->facing, u->x, u->y, u->state, u->mode, u->equip[0], u->equip[1], u->equip[2],
                   u->equip[3], u->pack[0], u->pack[1], u->pack[2], u->pack[3], u->maxhp, u->hp, u->maxmp, u->mp, u->exp, u->moved, u->acted,
                   u->hidden, u->buff[0], u->buff[1], u->buff[2], u->buff[3], u->buff[4]};
        for (size_t k = 0; k < sizeof v / sizeof v[0]; k++)
            h = hmix(h, (unsigned)v[k]);
    }
    g_hpart[1] = h;
    h = hmix(h, (unsigned)g->field.scroll_x);
    h = hmix(h, (unsigned)g->field.scroll_y);
    h = hmix(h, (unsigned)g->field.cursor_x);
    h = hmix(h, (unsigned)g->field.cursor_y);
    g_hpart[2] = h;
    if (g->field.hl && g->field.map)
        for (int i = 0; i < g->field.map->n * g->field.map->n; i++)
            if (g->field.hl[i]) /* a missing grid and an all-zero one are the same state */
                h = hmix(hmix(h, (unsigned)i), g->field.hl[i]);
    g_hpart[3] = h;
    if (g->mode == 1) {
        const Battle *b = &g->battle;
        int v[] = {b->state, b->turn, b->dlg, b->dlg_focus, b->pending_action, b->cast_pop, b->fdir, b->vmoved, b->vx, b->vy,
                   b->sel ? (int)(b->sel - g->field.stage.units) : -1, b->pop != NULL, b->msg[0] != 0, b->result};
        for (size_t k = 0; k < sizeof v / sizeof v[0]; k++)
            h = hmix(h, (unsigned)v[k]);
    }
    return h;
}

static void snap_take(int base)
{
    Snap *s = &g_snap[base];
    if (!s->g)
        s->g = malloc(sizeof(Game));
    memcpy(s->g, &g_game, sizeof(Game));
    free(s->hl);
    s->hl = NULL;
    s->hln = 0;
    if (g_game.field.hl && g_game.field.map) {
        s->hln = (size_t)g_game.field.map->n * (size_t)g_game.field.map->n;
        s->hl = malloc(s->hln * sizeof(uint32_t));
        memcpy(s->hl, g_game.field.hl, s->hln * sizeof(uint32_t));
    }
    s->hash = state_hash(&g_game);
    memcpy(s->parts, g_hpart, sizeof s->parts);
    s->ok = 1;
}

/* 1 = restored */
static int snap_restore(int base)
{
    Snap *s = &g_snap[base];
    Game *c = &g_game, *o = s->g;
    if (!s->ok || c->scene || c->ui_screen || c->field.map != o->field.map || (o->field.hl && !c->field.hl) || c->field.system != o->field.system ||
        c->script != o->script || c->ui != o->ui || c->picture != o->picture) {
        if (g_dump)
            fprintf(stderr, "restore refused: scene %d ui_screen %d map %d hl %d system %d script %d ui %d picture %d\n", c->scene != NULL,
                    c->ui_screen != NULL, c->field.map != o->field.map, c->field.hl != o->field.hl, c->field.system != o->field.system,
                    c->script != o->script, c->ui != o->ui, c->picture != o->picture);
        return 0;
    }
    if (c->battle.pop && c->battle.pop != o->battle.pop)
        w95_popup_free(c->battle.pop);
    uint32_t *cur_hl = c->field.hl; /* the highlight grid is scratch memory the battle may have re-allocated: keep the live one, refill it */
    memcpy(c, o, sizeof(Game));
    c->field.hl = cur_hl;
    if (s->hl)
        memcpy(cur_hl, s->hl, s->hln * sizeof(uint32_t));
    else if (cur_hl && c->field.map)
        memset(cur_hl, 0, (size_t)c->field.map->n * (size_t)c->field.map->n * sizeof(uint32_t));
    return 1;
}

static int load_base_(int base);
static int load_base(int base)
{
    double t0 = now_s();
    int r = load_base_(base);
    g_reload_s += now_s() - t0;
    return r;
}

static int load_base_(int base)
{
    g_reloads++;
    st_quit_reset();
    if (g_game.ui_screen) {
        ui_close(g_game.ui_screen);
        g_game.ui_screen = NULL;
    }
    g_game.quit_request = 0;
    if (game_load(&g_game, g_slot[base]) != 0)
        return 0;
    if (!settle(base))
        return 0;
    g_base_sig[base] = sig(&g_game);
    if (g_snap_state[base] == 1) {
        snap_take(base); /* the reload made new heap objects: the snapshot follows them */
    } else if (g_snap_state[base] == 0) {
        g_snap_state[base] = 2; /* proving now */
        if (base != BASE_BATTLE) {
            g_snap_state[base] = -1; /* the FS2 town keeps modal state in static variables of fs2.c: reload only */
            printf("note: restore of the %s start state is not exact (state outside the Game struct): reloaded per check\n", "FS2 town");
        } else {
            snap_take(base);
            unsigned h0 = g_snap[base].hash;
            st_key(SDLK_F10); /* dirty it: end the turn, the whole enemy phase runs */
            frames(3);
            st_key(SDLK_y);
            frames(80);
            int rs = snap_restore(base);
            if (g_dump) { /* trivial restore: the hash must come back */
                fprintf(stderr, "restore-after-dirty hash %08x snapshot %08x\n", state_hash(&g_game), h0);
                fprintf(stderr, "  parts now %08x %08x %08x %08x, at take %08x %08x %08x %08x\n", g_hpart[0], g_hpart[1], g_hpart[2], g_hpart[3], g_snap[base].parts[0], g_snap[base].parts[1], g_snap[base].parts[2], g_snap[base].parts[3]);
            }
            unsigned hr = rs ? state_hash(&g_game) : 0;
            g_snap_state[base] = 2;
            int again = load_base_(base); /* a fresh load for the comparison */
            unsigned hf = state_hash(&g_game);
            g_snap_state[base] = rs && again && hr == hf && hr == h0 ? 1 : -1;
            if (g_snap_state[base] == 1) {
                snap_take(base);
                printf("input-sweep: restore verified for the battle start state: hash %08x after restore == %08x after a fresh load\n", hr, hf);
            } else
                printf("note: restore of the battle start state is not exact (restored %08x, fresh load %08x, snapshot %08x, restorable %d): reloaded per check\n", hr, hf, h0, rs);
            return again;
        }
    }
    return 1;
}

static int ensure_base(int base)
{
    if (g_game.ui_screen) {
        ui_close(g_game.ui_screen);
        g_game.ui_screen = NULL;
    }
    st_quit_reset();
    if (st_opt_is_open()) {
        st_key(SDLK_ESCAPE);
        frames(2);
    }
    for (int tries = 0; tries < 3 && (g_game.battle.pop || g_game.battle.dlg) && g_game.mode == 1; tries++) {
        st_key(SDLK_ESCAPE);
        frames(2);
    }
    if (g_base_sig[base] && base_ready(&g_game, base) && sig(&g_game) == g_base_sig[base])
        return 1;
    if (g_snap_state[base] == 1) {
        double t0 = now_s();
        int r = snap_restore(base);
        if (r) {
            frames(2);
            g_restores++;
        }
        g_restore_s += now_s() - t0;
        if (r && base_ready(&g_game, base) && sig(&g_game) == g_base_sig[base])
            return 1;
    }
    return load_base(base);
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* the screens                                                                                                      */
/* ---------------------------------------------------------------------------------------------------------------- */

static void open_ui(Game *g, const Case *c)
{
    game_open_ui(g, c->arg, NULL, 0);
    if (c->arg == UIK_SAVE || c->arg == UIK_LOAD || c->arg == UIK_TITLE) {
        frames(1);
        st_key(SDLK_HOME); /* the list opens on the newest save, which each write of an earlier check moved: start from slot 0 */
        frames(1);
    }
}

static void open_shop(Game *g, const Case *c)
{
    (void)c;
    int items[16], n = 0;
    for (int i = 1; i < item_count() && n < 16; i++)
        if (item_w(i, 0x2E) >= 0)
            items[n++] = i;
    game_open_ui(g, UIK_SHOP, items, n);
}

static void open_overwrite(Game *g, const Case *c)
{
    (void)c;
    game_open_ui(g, UIK_SAVE, NULL, 0);
    frames(2);
    st_key(SDLK_HOME); /* slot 0 of the kit saves is a used one */
    frames(1);
    st_key(SDLK_RETURN); /* 儲存 on a used slot: the 確認 box */
    frames(2);
}

static void open_retry(Game *g, const Case *c)
{
    (void)c;
    game_open_ui(g, UIK_SAVE, NULL, 0);
    frames(2);
    st_key(SDLK_HOME);
    frames(1);
    ui_test_force_ask(g->ui_screen, 2); /* what slots_write raises when the file cannot be created */
}

static void open_roster_tab(Game *g, const Case *c)
{
    game_open_ui(g, UIK_ROSTER, NULL, 0);
    frames(2);
    Btn b[MAXB];
    int n = gather(g, b, MAXB);
    if (c->arg > 0 && n > c->arg) { /* the four page tabs are the first four buttons */
        int x, y;
        centre(&b[c->arg], &x, &y);
        click_at(x, y);
    }
}

static void open_unit(Game *g, const Case *c)
{
    /* c->arg 1 = a named unit (dialog 145, big), 0 = a generic one (dialog 144, small): a copy of a stage unit with the id set */
    for (int i = 0; i < MAX_UNITS; i++) {
        Unit *u = &g->field.stage.units[i];
        if (u->used) {
            g_unit_copy = *u;
            g_unit_copy.id = c->arg ? 1 : generic_id();
            game_open_unit_info(g, &g_unit_copy);
            return;
        }
    }
}

static void open_shop_roster(Game *g, const Case *c)
{
    open_shop(g, c);
    frames(2);
    Btn b[MAXB];
    if (gather(g, b, MAXB) > 0) { /* FS2: the first button, 人物一覽, opens the modal roster over the shop */
        int x, y;
        centre(&b[0], &x, &y);
        click_at(x, y);
    }
}

static void open_f_key(Game *g, const Case *c)
{
    (void)g;
    st_key((SDL_Keycode)c->arg);
    frames(2);
}

static void open_options(Game *g, const Case *c)
{
    (void)g;
    (void)c;
    st_opt_open();
    frames(2);
}

static void open_town_rclick(Game *g, const Case *c)
{
    (void)c;
    int x = 20, y = 460;
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    st_mouse("move", x, y);
    frames(1);
    ev.type = SDL_MOUSEBUTTONDOWN;
    ev.button.button = SDL_BUTTON_RIGHT;
    ev.button.state = SDL_PRESSED;
    ev.button.x = x;
    ev.button.y = y;
    SDL_PushEvent(&ev);
    ev.type = SDL_MOUSEBUTTONUP;
    ev.button.state = SDL_RELEASED;
    SDL_PushEvent(&ev);
    frames(2);
    (void)g;
}

static void open_battle_popup(Game *g, const Case *c)
{
    (void)c;
    st_mouse("move", 320, 240);
    frames(1);
    st_key(SDLK_F8); /* the next unit that can act, with its popup at the pointer */
    frames(2);
    (void)g;
}

static void open_ask(Game *g, const Case *c)
{
    fs2_test_ask(g, c->arg, 0);
    frames(2);
}

static const SDL_Keycode K_YN[2] = {SDLK_y, SDLK_n};
static const SDL_Keycode K_CANCEL[2] = {0, SDLK_ESCAPE};

#define B1 1
#define B2 2
#define BOTH 3
static const Case g_cases[] = {
    {"quit-box", BASE_BATTLE, BOTH, open_f_key, SDLK_F12, 2, K_YN, 0, 0},
    {"options", BASE_BATTLE, BOTH, open_options, 0, 2, K_CANCEL, 0, 0},
    {"endturn-box", BASE_BATTLE, BOTH, open_f_key, SDLK_F10, 2, K_YN, 0, 0},
    {"battle-popup", BASE_BATTLE, BOTH, open_battle_popup, 0, 0, NULL, 0, 1},
    {"save-list", BASE_BATTLE, BOTH, open_ui, UIK_SAVE, 0, NULL, 0, 0},
    {"save-overwrite-box", BASE_BATTLE, BOTH, open_overwrite, 0, 2, K_YN, 0, 0},
    {"save-failed-retry-box", BASE_BATTLE, BOTH, open_retry, 0, 2, K_YN, 0, 0},
    {"load-list", BASE_BATTLE, BOTH, open_ui, UIK_LOAD, 0, NULL, 0, 0},
    {"title-list", BASE_BATTLE, B1, open_ui, UIK_TITLE, 0, NULL, 0, 0},
    {"roster-stats", BASE_BATTLE, BOTH, open_roster_tab, 0, 0, NULL, 1, 0},
    {"roster-equip", BASE_BATTLE, BOTH, open_roster_tab, 1, 0, NULL, 2, 0},
    {"roster-skills", BASE_BATTLE, BOTH, open_roster_tab, 2, 0, NULL, 4, 0},
    {"roster-items", BASE_BATTLE, BOTH, open_roster_tab, 3, 0, NULL, 8, 0, 16},
    {"shop", BASE_BATTLE, BOTH, open_shop, 0, 0, NULL, 0, 0},
    {"shop-roster-child", BASE_BATTLE, B2, open_shop_roster, 0, 2, NULL, 0, 0},
    {"unit-small", BASE_BATTLE, BOTH, open_unit, 0, 0, NULL, 0, 0},
    {"unit-big", BASE_BATTLE, BOTH, open_unit, 1, 0, NULL, 0, 0},
    {"bgm-list", BASE_BATTLE, B2, open_ui, UIK_BGM, 0, NULL, 0, 0},
    {"episode-list", BASE_BATTLE, B2, open_ui, UIK_EPISODE, 0, NULL, 0, 0},
    {"town-popup", BASE_TOWN, B2, open_town_rclick, 0, 0, NULL, 0, 1},
    {"town-ask", BASE_TOWN, B2, open_ask, 0, 2, K_YN, 0, 0},
    {"town-ask-small", BASE_TOWN, B2, open_ask, 1, 2, K_YN, 0, 0},
    {"town-quit-box", BASE_TOWN, B2, open_f_key, SDLK_F12, 2, K_YN, 0, 0},
    {"town-save-list", BASE_TOWN, B2, open_ui, UIK_SAVE, 0, NULL, 0, 0},
    {"town-load-list", BASE_TOWN, B2, open_ui, UIK_LOAD, 0, NULL, 0, 0},
    {"town-roster", BASE_TOWN, B2, open_ui, UIK_ROSTER, 0, NULL, 1, 0},
};

static int setup(const Case *c)
{
    if (!ensure_base(c->base))
        return 0;
    c->open(&g_game, c);
    frames(3);
    return 1;
}

/* press + release the button i of a fresh screen; returns the state signature after, *before = the one before */
static unsigned do_click(const Case *c, int i, int n, unsigned *before, int *ok)
{
    Btn b[MAXB];
    *ok = 0;
    if (!setup(c))
        return 0;
    int m = gather(&g_game, b, MAXB);
    if (m != n)
        return 0;
    if (b[i].list > 0) { /* a sub-menu item: its parent row first */
        SDL_Rect pr;
        W95Popup *p = cur_popup(&g_game);
        if (p && w95_popup_parent_rect(p, b[i].list, &pr)) {
            Btn pb = {.r = pr};
            int px, py;
            centre(&pb, &px, &py);
            click_at(px, py);
        }
    }
    *before = sig(&g_game);
    int x, y;
    centre(&b[i], &x, &y);
    click_at(x, y);
    *ok = 1;
    return sig(&g_game);
}

static int outside_point(const Btn *b, int n, int *ox, int *oy)
{
    static const int cand[][2] = {{2, 2}, {637, 2}, {2, 477}, {637, 477}, {320, 2}, {2, 240}};
    for (size_t k = 0; k < sizeof cand / sizeof cand[0]; k++) {
        int hit = 0;
        for (int i = 0; i < n; i++)
            if (cand[k][0] >= b[i].r.x && cand[k][0] < b[i].r.x + b[i].r.w && cand[k][1] >= b[i].r.y && cand[k][1] < b[i].r.y + b[i].r.h)
                hit = 1;
        if (!hit) {
            *ox = cand[k][0];
            *oy = cand[k][1];
            return 1;
        }
    }
    return 0;
}

static void run_case(const Case *c)
{
    Btn b[MAXB];
    if (!setup(c)) {
        fail(c->name, "setup", "the base state to come up", "no player phase / town within 3000 frames");
        return;
    }
    int n = gather(&g_game, b, MAXB);
    if (c->expect && n != c->expect) {
        char got[32], want[32];
        snprintf(got, sizeof got, "%d buttons", n);
        snprintf(want, sizeof want, "%d buttons", c->expect);
        fail(c->name, "setup", want, got);
        return;
    }
    if (n == 0) {
        fail(c->name, "setup", "at least one registered button", "none");
        return;
    }
    g_screens++;
    if (g_dump)
        for (int i = 0; i < n; i++)
            fprintf(stderr, "  %s #%d %s (%d,%d %dx%d) grey=%d\n", c->name, i, b[i].label, b[i].r.x, b[i].r.y, b[i].r.w, b[i].r.h, b[i].grey);
    for (int i = 0; i < n; i++) {
        Btn bi = b[i];
        char nm[80];
        snprintf(nm, sizeof nm, "%s", bi.label);
        g_buttons++;
        /* one freshly opened screen serves the press-then-release-elsewhere checks and the click: a check that passes
         * leaves the logical state (the hash) unchanged, so the screen is provably the same one the click needs */
        unsigned before = 0, after = 0, s0 = 0;
        int ok = 0, fresh = 0, x, y;
        if (!c->popup && !bi.grey && setup(c) && gather(&g_game, b, MAXB) == n) {
            fresh = 1;
            s0 = sig(&g_game);
            int ox, oy;
            centre(&b[i], &x, &y);
            if (outside_point(b, n, &ox, &oy)) {
                st_mouse("move", x, y);
                frames(1);
                st_mouse("down", x, y);
                frames(1);
                st_mouse("move", ox, oy);
                frames(1);
                st_mouse("up", ox, oy);
                frames(2);
                g_checks++;
                if (sig(&g_game) != s0) {
                    fail(c->name, nm, "press on the button, release outside: nothing", "state changed");
                    fresh = 0;
                }
            }
            if (fresh && n > 1) { /* ... and released on another button */
                int x2, y2;
                centre(&b[(i + 1) % n], &x2, &y2);
                st_mouse("move", x, y);
                frames(1);
                st_mouse("down", x, y);
                frames(1);
                st_mouse("move", x2, y2);
                frames(1);
                st_mouse("up", x2, y2);
                frames(2);
                g_checks++;
                if (sig(&g_game) != s0) {
                    fail(c->name, nm, "press on one button, release on another: nothing", "state changed");
                    fresh = 0;
                }
            }
        }
        /* the click: press and release at the centre */
        if (fresh) {
            before = s0;
            click_at(x, y);
            after = sig(&g_game);
            ok = 1;
        } else {
            after = do_click(c, i, n, &before, &ok);
        }
        g_checks++;
        if (!ok) {
            fail(c->name, nm, "the screen to reopen with the same buttons", "a different set of buttons");
            continue;
        }
        int effect = after != before;
        if (bi.grey) {
            if (effect)
                fail(c->name, nm, "no effect (greyed)", "state changed");
        } else if (!effect && !(c->noop >> i & 1) && !(g_game_no == 1 && (c->noop_fs1 >> i & 1))) {
            fail(c->name, nm, "a state change (closed / opened / value changed)", "nothing happened");
        }
        /* 3. the keyboard accelerator gives the same result as the mouse */
        if (c->keys && c->keys[i] && !bi.grey) {
            if (setup(c)) {
                st_key(c->keys[i]);
                frames(2);
                g_checks++;
                unsigned sk = sig(&g_game);
                if (sk != after) {
                    char want[64];
                    snprintf(want, sizeof want, "key %s = the mouse result", SDL_GetKeyName(c->keys[i]));
                    fail(c->name, nm, want, "a different state");
                }
            }
        }
    }
    st_quit_reset();
}

/* the F keys of the battle / town open their screens (the keyboard side of "same as the mouse": F1 = the 讀取 popup item) */
static void check_fkeys(void)
{
    static const struct {
        SDL_Keycode k;
        int kind;
        const char *name;
    } fk[] = {{SDLK_F1, UIK_LOAD, "F1-load"}, {SDLK_F2, UIK_ROSTER, "F2-roster"}, {SDLK_F5, UIK_SAVE, "F5-save"}};
    for (int base = 0; base < 2; base++) {
        if (base == BASE_TOWN && g_game_no != 2)
            continue;
        for (int i = 0; i < 3; i++) {
            if (!ensure_base(base)) {
                fail("fkeys", fk[i].name, "the base state", "none");
                continue;
            }
            st_key(fk[i].k);
            frames(3);
            g_checks++;
            if (!g_game.ui_screen || g_game.ui_kind != fk[i].kind) {
                char nm[40];
                snprintf(nm, sizeof nm, "%s/%s", base ? "town" : "battle", fk[i].name);
                fail("fkeys", nm, "its screen to open", "no such screen");
            }
        }
    }
}

int selftest_input_run(int game_no)
{
    g_game_no = game_no == 2 ? 2 : 1;
    g_dump = getenv("SELFTEST_INPUT_DUMP") != NULL;
    const char *sd = getenv("FARLAND_SAVE_DIR");
    if (!sd || !sd[0]) {
        printf("input-sweep: SKIP (FARLAND_SAVE_DIR not set: the sweep writes saves and must never touch the game data)\n");
        return 0;
    }
    g_slot[BASE_BATTLE] = g_game_no == 2 ? 2 : 0;
    g_slot[BASE_TOWN] = 1; /* the kit saves: FS2 slot 1 lands in the town hub */
    double t_start = now_s();
    game_init(&g_game, g_game_no);
    g_game.chain = 1; /* as `--load N` (g_play): END / RESET follow into the next event, which is how a save reaches the FS2 town hub */
    if (g_game_no == 2)
        load_base(BASE_TOWN);
    if (!load_base(BASE_BATTLE)) {
        printf("input-sweep: SKIP (no battle save in %s)\n", sd);
        return 0;
    }
    for (size_t i = 0; i < sizeof g_cases / sizeof g_cases[0]; i++) {
        const Case *c = &g_cases[i];
        if (!(c->games >> (g_game_no - 1) & 1))
            continue;
        if (c->base == BASE_TOWN && !g_base_sig[BASE_TOWN] && !load_base(BASE_TOWN)) {
            fail(c->name, "setup", "the FS2 town hub from save 1", "never reached");
            continue;
        }
        run_case(c);
    }
    check_fkeys();
    printf("input-sweep: %d buttons, %d fail\n", g_buttons, g_fail);
    double total = now_s() - t_start;
    printf("input-sweep: %d screens, %d checks (%s) %.2f s, %.1f ms per check; %.2f s in %d reloads, %.2f s in %d restores\n", g_screens,
           g_checks, g_game_no == 2 ? "FS2" : "FS1", total, total * 1000.0 / (g_checks ? g_checks : 1), g_reload_s, g_reloads, g_restore_s,
           g_restores);
    game_shutdown(&g_game);
    return g_fail ? 1 : 0;
}
