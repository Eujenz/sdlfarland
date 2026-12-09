/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Farland Saga 2 runtime: SYS sub-command table, FS2-only opcodes and the
 * town-map hub. Everything here was recovered from FS2 FS.EXE; see docs/fs2.md
 * (SYS dispatcher 0x41325f, op table 0x4130a4, town mode 0x43cfdd..0x43d900). */
#include "fs2.h"
#include "u8file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "bui.h"
#include "autoplay_shop.h"
#include "cursors.h"
#include "exe.h"
#include "game.h"
#include "rules.h"
#include "save.h"
#include "text.h"
#include "ui.h"
#include "ui_strings.h"
#include "video.h"

/* ------------------------------------------------------------------------ */
/* SYS argument shapes (FS2 exe table 0x414d66, validated against all 20 event files) */
/* ------------------------------------------------------------------------ */

static const char *const SYS_SHAPE[58] = {
    [1] = "", [2] = "UI", [3] = "UI", [4] = "II", [5] = "U", [6] = "I", [7] = "I", [8] = "S", [9] = "II",
    [10] = "I", [11] = "U", [12] = "", [13] = "UI", [14] = "UI", [15] = "UI", [16] = "U", [17] = "U",
    [18] = "I", [19] = "", [20] = "", [21] = "", [22] = "I", [23] = "I", [24] = "I", [25] = "I",
    [26] = "US", [27] = "", [28] = "I", [29] = "II", [30] = "I", [31] = "U", [32] = "", [33] = "UI",
    [34] = "I", [35] = "", [36] = "U", [37] = "UI", [38] = "I", [39] = "", [40] = "", [41] = "", [42] = "",
    [43] = "U", [44] = "I", [45] = "I", [46] = "U", [47] = "U", [48] = "U", [49] = "I", [50] = "",
    [51] = "I", [52] = "I", [53] = "", [54] = "", [55] = "", [56] = "", [57] = "",
};

const char *fs2_sys_shape(int sub)
{
    return sub >= 1 && sub <= 57 ? SYS_SHAPE[sub] : NULL;
}

/* ------------------------------------------------------------------------ */
/* State                                                                    */
/* ------------------------------------------------------------------------ */

#define NHOT 15

typedef struct {
    SDL_Rect hit;   /* click / hover area */
    SDL_Rect label; /* name balloon: source rect in Town03 == destination on screen */
    char event_label[24];
    char name[48]; /* Big5 */
} Hot;

enum { M_NONE, M_TOWN, M_MSG, M_CONFIRM, M_EXP };

/* test-only: FS2_TEST_ANSWER_NO="ev:pc,ev:pc" ("first" = every box) lists the SYS 8 boxes (event, script offset) the autoplay answers 否, each the first
 * time only (a "no" that loops back to the same box is then answered yes); "all" = every box, every time */
static int test_answer_no(int ev, int pc)
{
    static int done[16][2], ndone;
    const char *e = getenv("FS2_TEST_ANSWER_NO");
    if (!e || !*e)
        return 0;
    if (!strcmp(e, "all"))
        return 1;
    for (int i = 0; i < ndone; i++)
        if (done[i][0] == ev && done[i][1] == pc)
            return 0;
    if (!strcmp(e, "first")) { /* every box, each the first time it opens (tools/regress.py fs2no_NN) */
        if (ndone < 16) {
            done[ndone][0] = ev;
            done[ndone++][1] = pc;
        }
        return 1;
    }
    while (*e) {
        int a = -1, b = -1, n = 0;
        if (sscanf(e, "%d:%d%n", &a, &b, &n) == 2 && a == ev && b == pc) {
            if (ndone < 16) {
                done[ndone][0] = ev;
                done[ndone++][1] = pc;
            }
            return 1;
        }
        const char *c = strchr(e, ',');
        if (!c)
            break;
        e = c + 1;
    }
    return 0;
}

static void exp_begin(Game *g, int pool);
static int exp_event(Game *g, const SDL_Event *e);
static void exp_commit(Game *g);
static void exp_next_msg(Game *g, Uint32 now);
static void exp_after_modal(Game *g, int was); /* SYS 9 reward chain (gold message -> EXP split dialog -> level-up messages) */

static struct {
    int mode;
    Uint32 t0;
    int phase;                 /* 1 day, 2 night, 3 dark (SYS 10) */
    int lamp;                  /* SYS 34: night lamp overlay Town14 */
    int enabled[16];           /* SYS 4 n v */
    int hover;                 /* first hovered enabled location or -1 */
    int show_all;              /* click on empty ground toggles all name balloons */
    int clicks[16];            /* autoplay round-robin */
    uint64_t tried[4096];      /* autoplay: (state signature, location) keys already visited */
    int ntried;
    int nhot;
    Hot hot[NHOT];
    SDL_Surface *img[5];       /* Town(off+0..4) */
    int anim_a, anim_b;        /* 0x471674 / 0x471678 */
    Uint32 anim_t;
    Uint32 stamp;              /* SYS 27 timeGetTime stamp (0x465e90) */
    int stamp_set;
    int quit_after_msg;        /* SYS 19: the game ends once its message is clicked away */
    int complete;             /* registry CompleteFlag */
    char speaker[48];          /* op 3D */
    char title[64];            /* op 3B */
    char msg[256];             /* modal text (Big5 bytes) */
    Uint32 msg_ms;             /* M_MSG closes by itself after this many ms (0x44690e's seconds argument), 0 = click only */
    int confirm_result;
    int ask_small, ask_focus, ask_pressed; /* M_CONFIRM: dialog 163 ('+'), the focused button (0 是, 1 否), the held one */
    int ask_ev, ask_pc;                    /* M_CONFIRM: the SYS 8 that opened it (FS2_TEST_ANSWER_NO) */
    int hot_loaded;
    int menu;                  /* right-click popup open */
    W95Popup *pop;             /* the popup (bui.c Win95 widget) */
} S = {.phase = 1, .hover = -1};

/* Hotspot rectangles, recovered from the exe table 0x45fda0 (stride 0x28): left, top, right, bottom of
 * the click area, then the same for the name balloon. Used when the exe cannot be read. */
static const int HOT_FALLBACK[NHOT][8] = {
    {572, 0, 639, 70, 532, 40, 606, 74},   {434, 186, 480, 212, 468, 168, 514, 204},
    {284, 208, 310, 238, 296, 178, 354, 214}, {148, 240, 170, 260, 156, 218, 218, 254},
    {284, 434, 308, 462, 298, 410, 358, 444}, {402, 90, 420, 112, 410, 66, 456, 102},
    {446, 0, 534, 68, 488, 0, 532, 34},    {512, 350, 578, 378, 542, 328, 582, 362},
    {22, 322, 122, 366, 66, 304, 212, 340}, {120, 26, 232, 96, 168, 24, 262, 58},
    {16, 252, 34, 270, 26, 226, 86, 260},  {398, 288, 440, 324, 420, 280, 466, 314},
    {558, 288, 578, 310, 570, 262, 616, 296}, {364, 138, 452, 192, 406, 130, 448, 164},
    {228, 190, 260, 222, 248, 166, 294, 202},
};
static const char *const HOT_LABEL[NHOT] = {"outfield", "inn",   "guild",  "weapon",     "store",
                                            "church",   "cemetery", "harbor", "cafe",   "macdogal",
                                            "smith",    "depot", "lighthouse", "farm", "backdoor"};

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void load_hot(void)
{
    if (S.hot_loaded)
        return;
    S.hot_loaded = 1;
    S.nhot = NHOT;
    exe_load();
    size_t avail = 0;
    const uint8_t *tab = exe_va(0x45fda0, &avail);
    for (int i = 0; i < NHOT; i++) {
        Hot *h = &S.hot[i];
        int r[8];
        const uint8_t *rec = tab && avail >= (size_t)(i + 1) * 0x28 ? tab + i * 0x28 : NULL;
        for (int k = 0; k < 8; k++)
            r[k] = rec ? (int)rd32(rec + 4 * k) : HOT_FALLBACK[i][k];
        h->hit = (SDL_Rect){r[0], r[1], r[2] - r[0], r[3] - r[1]};
        h->label = (SDL_Rect){r[4], r[5], r[6] - r[4], r[7] - r[5]};
        snprintf(h->event_label, sizeof(h->event_label), "%s", HOT_LABEL[i]);
        h->name[0] = 0;
        if (rec) {
            size_t n;
            const uint8_t *s = exe_va(rd32(rec + 0x24), &n);
            if (s && memchr(s, 0, n < 48 ? n : 48))
                snprintf(h->name, sizeof(h->name), "%s", (const char *)s);
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Small helpers                                                            */
/* ------------------------------------------------------------------------ */

static Unit *unit_of(Game *g, int id)
{
    return g->have_field ? field_unit(&g->field, id) : NULL;
}

/* FS2 [0x4810a4]: the unit a beatNN / afterNN hook is about (set per result at 0x403d6f). SYS 41, 42 and
 * 46 act on it, not on "the unit with the generic id" (EVENT16 beat25 revives Eruvis, not an id-8 unit). */
static Unit *hook_unit(Game *g)
{
    return g->have_field ? g->hook_target : NULL;
}

static void play_sfx(const char *name)
{
    char path[64];
    snprintf(path, sizeof(path), "WAVE/%s.WAV", name);
    audio_play_sfx(path);
}

/* The town map's pointer: the game's own arrow (resource 102), the pointing hand (161) over a place (0x43d5da). */
static void set_cursor(int hand)
{
    cursor_set(hand ? CUR_TOWN : CUR_ARROW);
}

/* Start a modal screen: the script is paused until it closes. */
static void modal(Game *g, int mode, Uint32 now)
{
    S.mode = mode;
    S.t0 = now;
    S.msg_ms = 0;
    g->wait = WAIT_UI;
    if (mode == M_MSG)
        SDL_FillRect(g->ui, NULL, 0); /* 0x44690e clears the UI surface before the box and again after it */
}

static void modal_close(Game *g)
{
    int was = S.mode;
    S.mode = M_NONE;
    if (g->wait == WAIT_UI)
        g->wait = WAIT_NONE;
    if (was == M_MSG)
        SDL_FillRect(g->ui, NULL, 0);
    if (was == M_MSG && S.quit_after_msg) { /* SYS 19 (0x413bdf..): CompleteFlag, WM_DESTROY, screen black */
        S.quit_after_msg = 0;
        fs2_complete(g);
        g->blank = 1;
        g->blank_idx = 0;
        g->quit_request = 1;
        return;
    }
    exp_after_modal(g, was);
}

/* 遊戲結束。謝謝您購買本遊戲 (SYS 19, 0x45e560) */
#define GAME_END_MSG "\xb9" "C\xc0\xb8\xb5\xb2\xa7\xf4\xa1" "C\xc1\xc2\xc1\xc2\xb1z\xc1\xca\xb6R\xa5\xbb\xb9" "C\xc0\xb8"

static void show_message(Game *g, Uint32 now, const char *fmt_bytes, int arg)
{
    snprintf(S.msg, sizeof(S.msg), fmt_bytes, arg);
    modal(g, M_MSG, now);
}

/* Big5 format string stored in the exe (SYS 9 / 37 / 44 messages). Only accepted when its conversions are exactly
 * `spec` (e.g. "d", "ss"); otherwise the built-in fallback is used. */
static const char *exe_fmt(uint32_t va, const char *spec, const char *fallback)
{
    exe_load();
    size_t n = 0;
    const uint8_t *s = exe_va(va, &n);
    if (!s || n < 3 || !memchr(s, 0, n < 64 ? n : 64))
        return fallback;
    const char *f = (const char *)s;
    size_t k = 0;
    for (const char *p = f; *p; p++) {
        if (*p != '%')
            continue;
        if (!spec[k] || p[1] != spec[k])
            return fallback;
        k++;
        p++;
    }
    return spec[k] ? fallback : f;
}

static void face_toward(Unit *a, Unit *b, Uint32 now)
{
    int dx = a->x - b->x, dy = a->y - b->y;
    int fc = abs(dx) > abs(dy) ? (dx < 0 ? 2 : 1) : (dy >= 0 ? 0 : 3);
    unit_set_facing(b, fc, now);
}

/* ------------------------------------------------------------------------ */
/* SYS                                                                      */
/* ------------------------------------------------------------------------ */

static void sys_give_item(Game *g, const Inst *in, Uint32 now)
{
    Unit *u = unit_of(g, in->args[0]);
    int item = in->args[1];
    if (!u)
        return;
    int ok = 0;
    if (item > 0 && item < item_count()) {
        if (item_w(item, 0x2E) < 3) { /* equipment goes into the unit's pack */
            for (int k = 0; k < 4 && !ok; k++)
                if (u->pack[k] == 0) {
                    u->pack[k] = (int16_t)item;
                    ok = 1;
                }
        } else {
            game_inventory_add(g, item, 1);
            ok = 1;
        }
    }
    g->flag_eq = ok;
    const char *iname = item_name(item);
    if (ok) {
        play_sfx("find");
        snprintf(S.msg, sizeof(S.msg), exe_fmt(0x45e59c, "ss", "%s\xc0\xf2\xb1o%s"), u->name[0] ? u->name : race_name(u->race), iname);
    } else { /* 0x41425d: 無法再持有%s gets the unit's name (0x43e957), not the item's (event10 no_thank_you, V36) */
        snprintf(S.msg, sizeof(S.msg), exe_fmt(0x45e5a8, "s", "\xb5L\xaak\xa6" "A\xab\xf9\xa6\xb3%s"), u->name[0] ? u->name : race_name(u->race));
    }
    modal(g, M_MSG, now);
}

/* ---- colour grades: the SYS palette commands act on the shared-palette emulation (palfx.c) ---- */
void fs2_test_battle_save(Game *g)
{
    static int n = 1;
    const char *td = SDL_getenv("FS2_TEST_SAVE_DIR");
    if (!td || g->game != 2)
        return;
    char from[1024], to[1024];
    snprintf(from, sizeof from, "%s/SAVE/SAVE30.DAT", td);
    snprintf(to, sizeof to, "%s/SAVE/VB_%02d.DAT", td, n);
    FILE *fi = u8_fopen(from, "rb"), *fo = u8_fopen(to, "wb");
    for (int c; fi && fo && (c = fgetc(fi)) != EOF;)
        fputc(c, fo);
    if (fi)
        fclose(fi);
    if (fo)
        fclose(fo);
    fprintf(stderr, "[fs2] test battle save VB_%02d (event %d, Flag[0]=%d, Flag[2]=%d)\n", n, g->event_no, g->vars[0], g->vars[2]);
    n++;
}

void fs2_complete(Game *g)
{
    (void)g;
    S.complete = save_complete_flag(1);
}

static void grade_range(int start, int count, int pct, int speed, Uint32 now) /* 0x44602e */
{
    palfx_set_all(start, count, palfx_op_scale(pct, pct, pct), speed, now);
}

/* SYS 25 / 45 / 49: entries 0x20..0xd0 graded, then 0x408df0(buf + 0x10, 0x10, 0xe0): 0x10..0x20 and 0xd0..0xf0
 * are rewritten from the master palette in the same call */
static void grade_scene(PalOp op, int speed, Uint32 now)
{
    PalOp ops[0xe0];
    for (int i = 0; i < 0xe0; i++) {
        int idx = 0x10 + i;
        ops[i] = idx >= 0x20 && idx < 0xd0 ? op : palfx_op_master();
    }
    palfx_set(0x10, 0xe0, ops, speed, now);
}

static void sys_sweat(Game *g, Unit *u, Uint32 now)
{
    Apd *sys = g->have_field ? g->field.system : NULL;
    int ai = sys ? apd_find_anim(sys, (u->facing == 0 || u->facing == 1) ? "F.SWEAT" : "B.SWEAT") : -1;
    if (ai < 0)
        return;
    /* 0x43f194: facings 1 and 2 mirror the drop (flag 0x10), the caller ors in 1 */
    apd_play(&u->fx_sweat_pl, sys, ai, APD_RUN | (u->facing == 1 || u->facing == 2 ? APD_HFLIP : 0), now);
    u->fx_sweat = 1;
}

/* 0x43bc6b: the sprite's dither level steps by one every `ms` (13: current -> 8, 14: 8 -> 0); with I = 0 the pump
 * steps it once per frame */
static void sys_dissolve(Unit *u, int appear, int ms, Uint32 now)
{
    int cur = unit_fx_level(u, now);
    u->fx_set = 1;
    u->fx_from = appear ? 8 : cur;
    u->fx_to = appear ? 0 : 8;
    u->fx_alpha = u->fx_from;
    u->fx_t0 = now;
    u->fx_ms = ms > 0 ? ms : 16;
}

void fs2_sys(Game *g, const Inst *in, Uint32 now)
{
    const int32_t *a = in->args;
    Field *f = &g->field;
    if (SDL_getenv("FS2_TRACE_SYS")) /* test aid: when each SYS runs (ms), to pick screenshot indices */
        fprintf(stderr, "SYS %d t=%u\n", in->sub, (unsigned)now);
    switch (in->sub) {
    case 1: /* 0x41329b: free every record of slots >= 10 whose mode word (+0x12) is 1: the script sprites and the
             * stage's mode-1 guests / NPCs (the first battle's guest, unit 11 race 62, is gone at the next hub: V1 FS2 C5);
             * precedes CLEAR_SCENE nearly everywhere */
        for (int k = 0; g->have_field && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used || k < PARTY_SLOTS)
                continue;
            if (k >= BATTLE_SLOTS || u->mode == 1) { /* our slots >= 50 = the script sprites */
                if (SDL_getenv("FARLAND_TRACE"))
                    fprintf(stderr, "[%6u] SYS 1 frees slot %d (id %d mode %d)\n", now, k, u->id, u->mode);
                u->used = 0;
            } else if (SDL_getenv("FARLAND_TRACE"))
                fprintf(stderr, "[%6u] SYS 1 keeps slot %d (id %d mode %d char %d)\n", now, k, u->id, u->mode, u->is_char);
        }
        break;
    case 2: { /* U I: LARGE.M ground shadow of a script-spawned sprite (0x4132d7) */
        Unit *u = unit_of(g, a[0]);
        if (u && u->is_char) /* 0x413375: I = 0 frees +0x74, a character's own ground shadow too (EVENT16 complete lift) */
            u->no_shadow = a[1] == 0;
        else if (u)
            u->fx_shadow = a[1] != 0;
        break;
    }
    case 11: { /* U: sweat drop animation above the unit (F.SWEAT / B.SWEAT, 0x4136d8) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            sys_sweat(g, u, now);
        break;
    }
    case 12: /* 0x4137e6: free every record of slots 10..49 with id 8, 0x18 or > 0x1e unless it has hp and state 1 (defeated): the story's
            * enemies leave the field (`complete`, and the beat hooks of the boss fights: the victory check then passes) */
        for (int k = PARTY_SLOTS; g->have_field && k < BATTLE_SLOTS && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (u->used && (u->id == 8 || u->id == 0x18 || u->id > 0x1e) && !(u->hp != 0 && u->state == ST_DEAD))
                u->used = 0;
        }
        break;
    case 13: /* U I: sprite dissolves away over I ms (0x43bc6b to level 8) */
    case 14: { /* U I: sprite dissolves in over I ms (level 8 -> 0) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            sys_dissolve(u, in->sub == 14, a[1], now);
        break;
    }
    case 3: { /* U I (0x41339c, unused in the data): acted (+0x60) := moved (+0x5c) := I, refresh (0x43e311) */
        Unit *u = a[0] == 24 ? hook_unit(g) : field_unit(&g->field, a[0]); /* 0x413225: the table, map or not */
        if (u) {
            u->acted = u->moved = a[1];
            if (g->have_field)
                unit_refresh(u, now);
        }
        break;
    }
    case 4: /* town location a[0] enabled := a[1] (array 0x45fd40) */
        if (a[0] >= 0 && a[0] < 16)
            S.enabled[a[0]] = a[1] != 0;
        break;
    case 5: { /* U: solo scene - hide the other party members (slots 0..9) */
        Unit *t = unit_of(g, a[0]);
        if (!t || !g->have_field)
            break;
        for (int k = 0; k < PARTY_SLOTS && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (u->used && u != t)
                u->hidden = 1;
        }
        t->hidden = 0;
        unit_refresh(t, now);
        break;
    }
    case 6: /* I: current episode := Flag[I] (the port reads Flag[0] when the town needs it) */
        break;
    case 7: /* I: 0x44602e(0x20, 0xb0, 60, speed I): map, objects and characters (0x20..0xd0) to 60% */
        grade_range(0x20, 0xb0, 60, a[0], now);
        break;
    case 8: { /* S: yes/no box (0x4461ce): '+' = the small dialog 163, else 126 (with the icon); then '*' = 是 focused, else 否
               * (0x446429); EQ flag := answered yes */
        const char *t = in->strs[0];
        S.ask_small = t[0] == '+';
        if (S.ask_small)
            t++;
        S.ask_focus = 1;
        if (t[0] == '*') {
            S.ask_focus = 0;
            t++;
        }
        S.ask_pressed = -1;
        S.ask_ev = g->event_no;
        S.ask_pc = (int)in->offset;
        snprintf(S.msg, sizeof(S.msg), "%s", t);
        text_cp950_blank(S.msg); /* event13 `？` + Shift-JIS `？`: the second one is a blank cell (see OP_FS2_SPEAKER) */
        modal(g, M_CONFIRM, now);
        break;
    }
    case 9: { /* I gold, I exp (0x413597): gold, message, then the EXP split dialog 162 for the party (V1 FS2 C4) */
        g->gold += a[0];
        if (a[0]) {
            play_sfx("find");
            exp_begin(g, a[1]);
            show_message(g, now, exe_fmt(0x45e52c, "d", UI_GOLD_FMT), a[0]);
        } else {
            exp_begin(g, a[1]);
            exp_after_modal(g, M_MSG); /* straight to the dialog */
        }
        break;
    }
    case 10: /* I: time of day 1 day / 2 night / 3 dark; 0 = leave as is (0x43cec0) */
        if (a[0]) {
            S.phase = a[0] == 3 ? 3 : a[0] == 2 ? 2 : 1;
        }
        S.anim_a = S.anim_b = 0;
        break;
    case 15: { /* U I: show / hide the unit's sprites */
        Unit *u = unit_of(g, a[0]);
        if (u) {
            u->hidden = a[1] == 0;
            if (a[1])
                u->fx_set = 0;
            if (a[1] && u->state == ST_9 && u->mode != 1) /* 0x4139ac: a state-9 unit is revived when shown */
            {
                u->state = ST_OK;
                unit_refresh(u, now);
            }
        }
        break;
    }
    case 16: { /* U: the party turns to face unit U */
        Unit *t = unit_of(g, a[0]);
        for (int k = 0; t && k < PARTY_SLOTS && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (u->used && u != t)
                face_toward(t, u, now);
        }
        break;
    }
    case 20: /* 0x413c25: the UI palette 0x10..0x20 and 0x90..0xd0 are restored from the master immediately, episode
              * 0x46f184 := 0; the script then goes to the title, whose picture brings its own palette.  Episode 0 is what sends
              * the original back: the per-frame tick 0x422926 opens LoadGame(-1) (0x4445e2) whenever 0x46f184 == 0 and quits on
              * cancel.  So after the ending (event17 `comp_sornvice`) the END goes to the title like the defeat script's does
              * (the port went back to the episode 17 town, where the last battle could be fought again) */
        palfx_set_all(0x10, 0x10, palfx_op_master(), 0, now);
        palfx_set_all(0x90, 0x40, palfx_op_master(), 0, now);
        palfx_reset(0);
        g->blank = 0;
        g->game_over = 1;
        break;
    case 17: /* U: unit knocked out: hp 0, state 1 (0x413ac9), redraw in the DOWN pose */
    case 43: /* U: same, also mp 0 (0x414552) */
    case 36: { /* U: state 8 (down), redraw (0x414194) */
        Unit *u = unit_of(g, a[0]);
        if (!u)
            break;
        if (in->sub == 36) {
            u->state = 8;
        } else {
            if (in->sub == 17)
                u->id = 8; /* 0x413ae7: the record becomes a generic enemy, so the `complete` SYS 12 clears the fallen boss */
            u->hp = 0;
            if (in->sub == 43)
                u->mp = 0;
            u->state = ST_DEAD;
        }
        unit_refresh(u, now);
        break;
    }
    case 18: { /* I: SYS 15 for every unit (a state-9 unit is revived when shown) */
        for (int k = 0; g->have_field && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used)
                continue;
            u->hidden = a[0] == 0;
            if (a[0]) {
                u->fx_set = 0;
                if (u->state == ST_9) {
                    u->state = ST_OK;
                    unit_refresh(u, now);
                }
            }
        }
        break;
    }
    case 31: { /* U: sprite lifted by one tile (32 px): base y -= 0x20 (0x413f6f; the hit mark) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            u->dy += 32;
        break;
    }
    case 33: { /* U I: draw priority (0x43bbab): I != 0 -> 5 (above every unit), 0 -> 1 (behind all) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            u->zprio = a[1] ? 5 : 1;
        break;
    }
    case 35: { /* EQ := unit 1 or unit 2 still fights (state not 1 3 4 5 8 9); EVENT02 beat02 -> gameover */
        int alive = 0;
        for (int id = 1; id <= 2; id++) {
            Unit *u = unit_of(g, id);
            if (u && u->state != 1 && u->state != 3 && u->state != 4 && u->state != 5 && u->state != 8 && u->state != 9)
                alive = 1;
        }
        g->flag_eq = alive;
        break;
    }
    case 39: /* shadow sprite (+0x74) of every unit hidden (0x43b72c(sprite, 0)); EVENT10 sauna */
        for (int k = 0; g->have_field && k < f->stage.nunits; k++)
            if (f->stage.units[k].used)
                f->stage.units[k].no_shadow = 1;
        break;
    case 40: /* every unit: hp := max, mp := max / 2, state 0 (not state 9) - the start of EVENT11 battles */
        /* 0x4142f6: the whole table 0x477360..0x478b98, map or not (event11 outfield@8953 runs from the town, before LOAD_MAP) */
        for (int k = 0; k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used)
                continue;
            u->hp = u->maxhp;
            u->mp = (int16_t)(u->maxmp / 2);
            if (u->state != ST_9)
                u->state = ST_OK;
            u->charged = 0; /* 0x414355: +0x64 cleared, a charge does not carry into the next EVENT11 battle */
        }
        break;
    case 41: { /* the generic unit becomes a copy of the acting party unit (race, state, stats; EVENT11 after24) */
        Unit *d = hook_unit(g), *src = g->battle.act.u;
        if (!d || !src || src->mode != 0)
            break;
        d->race = src->race;
        d->state = src->state;
        d->maxhp = src->maxhp;
        d->hp = d->hp < src->maxhp ? d->hp : src->maxhp;
        d->maxmp = src->maxmp;
        d->mp = (int16_t)(src->maxmp / 2);
        d->exp = src->exp;
        d->str = src->str;
        d->def = src->def;
        d->wis = src->wis;
        d->mgr = src->mgr;
        d->agr = src->agr;
        face_toward(src, d, now);
        unit_set_variant(f, d, 'A', now);
        break;
    }
    case 42: { /* the generic unit goes back to its own race 64 (EVENT11 beat24) */
        Unit *d = hook_unit(g);
        if (d) {
            d->race = 64;
            unit_set_variant(f, d, 'A', now);
        }
        break;
    }
    case 46: { /* U: EQ := the acting unit is U; otherwise the generic unit is revived to hp 1 (0x41477c) */
        Unit *u = unit_of(g, a[0]);
        if (!u)
            break;
        g->flag_eq = g->battle.act.u == u;
        if (!g->flag_eq) {
            Unit *d = hook_unit(g);
            if (d) {
                d->hp = 1;
                d->state = ST_OK;
                d->hidden = 0; /* a revived state-9 record gets its sprite shown (V1 C6) */
                int i = 0; /* harness: remember who may finish this unit (autobattle only reads it) */
                while (i < g->req_n && g->req_tgt[i] != d)
                    i++;
                if (i < 8) {
                    g->req_tgt[i] = d;
                    g->req_killer[i] = u;
                    if (i == g->req_n)
                        g->req_n++;
                }
            }
        }
        break;
    }
    case 47: { /* U: EQ := the unit is not down and not an object (0x4147cf) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            g->flag_eq = !(u->state == ST_DEAD || u->mode == 7);
        break;
    }
    case 48: { /* U: hp := max, state 0 (0x41482d); the sprite is reloaded by the script's next face / side op */
        Unit *u = unit_of(g, a[0]);
        if (u) {
            u->hp = u->maxhp;
            u->state = ST_OK;
            u->hidden = 0;
        }
        break;
    }
    case 23: /* I: earthquake amplitude (0x413caa: [0x46f1a4] := I, 0 stops); game_draw shakes the scroll */
        g->shake = a[0] > 0 ? a[0] : 0;
        break;
    case 22: /* I: 0x408df0(white palette 0x481220, 0xa, 0xec, speed I): every managed entry fades to white */
        palfx_set_all(0xa, 0xec, palfx_op_white(), a[0], now);
        break;
    case 24: /* I: screen filled with palette entry 0x10 (0x408fd3 + flip), UI palette 0x10..0x20 restored at speed I */
        g->blank = 1;
        g->blank_idx = 0x10;
        palfx_set_all(0x10, 0x10, palfx_op_master(), a[0], now);
        break;
    case 30: /* I: screen filled with entry 0, palette 0x90..0xd0 restored at speed I */
        g->blank = 1;
        g->blank_idx = 0;
        palfx_set_all(0x90, 0x40, palfx_op_master(), a[0], now);
        break;
    case 25: /* I: 0x20..0xd0 R x1.2 (clamped), G / B x0.8, rest from the master (0x413d1f) */
        grade_scene(palfx_op_scale(120, 80, 80), a[0], now);
        break;
    case 26: { /* U S: play the named animation once */
        Unit *u = unit_of(g, a[0]);
        int ai = u && u->apd ? apd_find_anim(u->apd, in->strs[0]) : -1;
        if (ai >= 0) {
            /* 0x419222 hands the unit's facing (+6) to the effect: facing 1 / 2 draw the anim mirrored (V1 FS2
             * EVENT00: Karen's f.event04 is flipped and walks the other way). The anim runs on an effect copy of the
             * unit (0x418721 / 0x418fdf / 0x4183b7) that does move by the M steps: EVENT00's kicked boy flies back
             * (owner, original). The unit record's own sx / sy stay, which the earlier trace measured. */
            apd_play(&u->anim, u->apd, ai, APD_RUN | (u->facing == 1 || u->facing == 2 ? APD_HFLIP : 0), now);
            u->anim_base[0] = 0;
            u->shadow_anim = ai + 1; /* the copy's shadow lands with it (V1 FS2 EVENT00: no shadow left at the kick spot) */
        }
        break;
    }
    case 29: /* I I: 0x44602e(0xd0, 0x20, pct b, speed a): the generic-unit palette 0xd0..0xf0 (0x413ee8) */
        grade_range(0xd0, 0x20, a[1], a[0], now);
        break;
    case 45: /* I: 0x20..0xd0 dusk (B x0.6, G x0.8, R + B'/2, 0x414615), rest from the master */
        grade_scene(palfx_op_dusk(), a[0], now);
        break;
    case 49: /* I: 0x20..0xd0 night (R/G x0.6, B x0.9, 0x414864) at speed I; the map first, SYS 50 grades the units */
        grade_scene(palfx_op_scale(60, 60, 90), a[0], now);
        break;
    case 50: /* 0x414934: generic units 0xd0..0xf0 night grade, immediate */
        palfx_set_all(0xd0, 0x20, palfx_op_scale(60, 60, 90), 0, now);
        break;
    case 53: /* 0x414a2b magic flash: map 0x20..0x90 half way to white, UI / characters / units to 40% (immediate) */
    case 54: /* 0x414b1c same without the 0xd0..0xf0 units */
        palfx_set_all(0x20, 0x70, palfx_op_half(), 0, now);
        grade_range(0x10, 0x10, 40, 0, now);
        grade_range(0x90, 0x40, 40, 0, now);
        if (in->sub == 53)
            grade_range(0xd0, 0x20, 40, 0, now);
        break;
    case 34: /* I: night lamp overlay on the town map */
        S.lamp = a[0] != 0;
        break;
    case 37: /* U I: give item I to unit U (find sound + message) */
        sys_give_item(g, in, now);
        break;
    case 38: /* I: 0x44602e(0x20, 0x70, 0, speed I): the map palette 0x20..0x90 fades to black (units / UI stay) */
        grade_range(0x20, 0x70, 0, a[0], now);
        break;
    case 19: /* 0x413bd3 (event99 only): message 遊戲結束。謝謝您購買本遊戲 (0x45e560, click only), then CompleteFlag,
              * WM_DESTROY (the game exits) and the screen black; traced in the original (injected from the town) */
        show_message(g, now, exe_fmt(0x45e560, "", GAME_END_MSG), 0);
        S.quit_after_msg = 1;
        break;
    case 21: /* 0x413c5b (event98 only): the back buffer is filled with colour 0 and flipped */
        g->blank = 1;
        g->blank_idx = 0;
        break;
    case 27: /* 0x413e8c: timeGetTime stamp */
        S.stamp = now;
        S.stamp_set = 1;
        break;
    case 28: /* I: 0x413e9c: wait until stamp + I s (the instruction re-runs until then) */
        if (S.stamp_set && now - S.stamp < (Uint32)a[0] * 1000u) {
            g->wait = WAIT_TIME;
            g->wait_until = S.stamp + (Uint32)a[0] * 1000u;
        }
        break;
    case 32: /* 0x413fc6: EQ := battle phase 0x46f1d8 == 7 (the enemy phase; the beatNN / battleNN hooks run inside it) */
        g->flag_eq = g->battle.state == BS_ACTING && g->battle.act.from_ai == 2;
        break;
    case 51: /* I: 0x4149ea: SaveGame(slot I) (0x444417; slot 30 = the autosave) */
        game_save(g, a[0]);
        break;
    case 55: /* 0x414bf8: registry main/CompleteFlag := 1 */
        fs2_complete(g);
        break;
    case 44: /* I: gold reward with message */
        g->gold += a[0];
        play_sfx("myturn");
        show_message(g, now, exe_fmt(0x45e5c0, "d", UI_GOLD_FMT), a[0]);
        break;
    case 52: /* I: Flag[I] := time of day (1 day, 2 night, 3 dark) */
        if (a[0] >= 0 && a[0] < 26)
            g->vars[a[0]] = (int16_t)S.phase;
        break;
    default:
        /* 56 / 57 clear / set bit 0 of sprite +0x57 of every live unit; that bit only gates the sprite state machine
         * 0x43c144 (state / anim changes are refused while clear, so the level-up animation is not overridden by the
         * idle pose): the port's script ANIM already wins, so there is no state to keep. */
        break;
    }
}

/* ------------------------------------------------------------------------ */
/* Opcodes                                                                  */
/* ------------------------------------------------------------------------ */

static void enter_town(Game *g, Uint32 now)
{
    load_hot();
    S.mode = M_TOWN;
    S.t0 = now;
    S.hover = -1;
    if (SDL_getenv("FS2_SHOW_NAMES")) /* test aid: all name balloons from the start */
        S.show_all = 1;
    S.anim_t = now;
    /* the town images bring their own palette: earlier SYS 25/29/45/49/53 grades are gone */
    palfx_reset(0);
    game_clear_faces(g);
    S.complete = save_complete_flag(0);
    g->wait = WAIT_UI;
    g->brightness = g->fade_to = g->fade_from = 256;
    SDL_FillRect(g->ui, NULL, 0);
    g->cur_face = 0;
    SDL_FreeSurface(g->picture);
    g->picture = NULL;
    /* load Town(off+0..4): off 0 day, 10 night, 20 dark (0x43cfdd) */
    int off = S.phase == 3 ? 20 : S.phase == 2 ? 10 : 0;
    int n = (S.phase == 2 && S.lamp) ? 5 : 4;
    for (int i = 0; i < 5; i++) {
        SDL_FreeSurface(S.img[i]);
        S.img[i] = NULL;
        if (i >= n)
            continue;
        char path[48];
        snprintf(path, sizeof(path), "BMP/Town%02d.BMP", off + i);
        SDL_Surface *raw = video_load_bmp(path);
        if (!raw)
            continue;
        int key = -1;
        if (i > 0 && raw->format->BitsPerPixel == 8 && raw->h > 8)
            key = ((const Uint8 *)raw->pixels)[8 * raw->pitch]; /* colour key = pixel (0,8), 0x409714 */
        S.img[i] = video_to_argb(raw, key);
        SDL_FreeSurface(raw);
        if (S.img[i])
            SDL_SetSurfaceBlendMode(S.img[i], i == 0 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
    }
}

static void leave_town(Game *g)
{
    for (int i = 0; i < 5; i++) {
        SDL_FreeSurface(S.img[i]);
        S.img[i] = NULL;
    }
    S.mode = M_NONE;
    set_cursor(0);
    if (g->wait == WAIT_UI)
        g->wait = WAIT_NONE;
}

/* test aid (--ctl hook EV:LABEL): leave the town map as a location click does, then run that label */
int fs2_test_run(Game *g, int ev, const char *label)
{
    if (fs2_town_active(g))
        leave_town(g);
    return game_run_event(g, ev, label) == 0;
}

static void town_trigger(Game *g, int idx)
{
    char label[24];
    snprintf(label, sizeof(label), "%s", S.hot[idx].event_label);
    int stage = g->vars[0]; /* Flag[0] is the episode number (SYS 6 0 copies it to 0x46f184) */
    S.clicks[idx]++;
    leave_town(g);
    /* 0x43d85f: run the label in the current episode's event, else in event 0 */
    if (game_run_event(g, stage, label) != 0 && game_run_event(g, 0, label) != 0) {
        /* neither defines it: stay in the town */
        enter_town(g, SDL_GetTicks());
    }
}

/* Test-only: story-state signature = Flag[] (except Flag[1], the time of day every town entry rewrites) plus the
 * enabled-location mask. A location visit that changes nothing leaves it unchanged. */
static uint64_t town_signature(const Game *g)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 26; i++) {
        if (i == 1)
            continue;
        h = (h ^ (uint16_t)g->vars[i]) * 1099511628211ull;
    }
    for (int i = 0; i < 16; i++)
        h = (h ^ (uint64_t)(S.enabled[i] != 0)) * 1099511628211ull;
    return h;
}

static int tried_has(uint64_t key)
{
    for (int i = 0; i < S.ntried; i++)
        if (S.tried[i] == key)
            return 1;
    return 0;
}

void fs2_preset_chain_start(void)
{
    /* every episode's last scene runs `SYS 4 1 1` (inn on); a run started directly at episode N>=2 needs it too */
    S.enabled[1] = 1;
}

/* Test-only: --autoplay picks a location itself. Candidates: enabled locations whose label the episode's own
 * event defines (story scripts), else the generic hub (event 0). Locations not yet visited in the current story
 * state come first (a visit that changed state starts a fresh round; one that changed nothing is not repeated
 * until the others were tried). Ties: least clicked, lowest index (outfield). */
static int autoplay_pick(Game *g)
{
    int best = -1, best_score = 1 << 30;
    int stage = g->vars[0];
    {   /* test-only FS2_TEST_PICKS="label,label,...": click these town locations in this order first (a label not enabled
         * now is skipped); the original's runner has the same list (ORIG_HUB_PICKS), e.g. to visit a location twice */
        static int used;
        const char *e = SDL_getenv("FS2_TEST_PICKS");
        int k = 0;
        for (const char *p = e; p && *p; k++) {
            const char *c = strchr(p, ',');
            size_t n = c ? (size_t)(c - p) : strlen(p);
            if (k == used) {
                used++;
                for (int i = 0; i < S.nhot; i++)
                    if (S.enabled[i] && strlen(S.hot[i].event_label) == n && !SDL_strncasecmp(S.hot[i].event_label, p, n))
                        return i;
            }
            p = c ? c + 1 : p + n;
        }
    }
    if (S.enabled[3] && autoplay_shop_wanted(g)) /* HOT 3 = weapon: gear up before the story locations */
        return 3;
    uint64_t sig = town_signature(g);
    for (int tier = 0; tier < 2 && best < 0; tier++) {
        Script *sc = script_load(tier == 0 ? stage : 0, 2);
        if (!sc)
            continue;
        for (int i = 0; i < S.nhot; i++) {
            if (!S.enabled[i] || script_find_label(sc, S.hot[i].event_label) < 0)
                continue;
            int score = (tried_has(sig * 31u + (uint64_t)i) ? 1 << 20 : 0) + S.clicks[i] * 16 + i;
            if (score < best_score) {
                best_score = score;
                best = i;
            }
        }
        script_free(sc);
    }
    if (best >= 0 && S.ntried < 4096)
        S.tried[S.ntried++] = sig * 31u + (uint64_t)best;
    return best;
}

/* 0x412ced -> 0x416ff9: the day card is drawn straight onto the screen and the script goes on at once (no wait of its own):
 * "第%d天%s " (FS.EXE 0x45e694; "(Judgement Day)" on day 17) at (64,120), then "「%s」 " (0x45e6a0) centred, both with
 * text style 3 of 0x4457a4 = style 1 (the 4-neighbour outline) in an italic 細明體, colour 30, 48 px and 60 px (setter
 * 0x445773).  Every card in the scripts is followed by HOURGLASS 0 and then a redraw (PICTURE_END, FACE 0, FADE_OUT), so it
 * stays up until that redraw: the port draws it into the UI layer and game.c titlecard_clear takes it away (titlecard 2;
 * a FADE_OUT after the click fades it out with the picture: EVENT08 / 14 / 16 begin).  Same card as
 * FS1's game_fs1_title_text. */
static void title_card(Game *g)
{
    char l1[64], l2[96];
    TextStyle st = text_style_default();
    st.color = text_palette_color(30);
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x101010u;
    st.ui = 1;
    st.italic = 1;
    st.size = 48;
    snprintf(l1, sizeof(l1), "\xb2\xc4%d\xa4\xd1%s ", g->vars[0], g->vars[0] == 17 ? "(Judgement Day)" : "");
    text_draw(g->ui, 64, 120, (const uint8_t *)l1, (int)strlen(l1), &st);
    snprintf(l2, sizeof(l2), "\xa1u%s\xa1v ", S.title);
    text_cp950_blank(l2); /* Shift-JIS leftovers are blank cells in the original (see OP_FS2_SPEAKER) */
    st.size = 60;
    int h = 0, w = text_measure((const uint8_t *)l2, (int)strlen(l2), &st, &h);
    text_draw(g->ui, (SCREEN_W - w) / 2, (SCREEN_H - h) / 2, (const uint8_t *)l2, (int)strlen(l2), &st);
    g->titlecard = 2;
}

int fs2_op(Game *g, const Inst *in, Uint32 now)
{
    const int32_t *a = in->args;
    switch (in->op) {
    case OP_36: /* town map mode */
        enter_town(g, now);
        return 1;
    case OP_FS2_37:
    case OP_FS2_38:
    case OP_FS2_39:
    case OP_FS2_3A: {
        /* 37: Flag[a0] |= 1<<a1 ; 38 (0x412b8d): &= ~(1<<a1) ; 39 (0x412bff): ^= 1<<a1 ; 3A: EQ := Flag[a0] bit a1 set
         * (38 / 39 are unused in the data) */
        int idx = a[0], bit = a[1];
        if (idx < 0 || idx >= 26 || bit < 0 || bit > 15)
            return 1;
        if (in->op == OP_FS2_37)
            g->vars[idx] = (int16_t)(g->vars[idx] | (1 << bit));
        else if (in->op == OP_FS2_38)
            g->vars[idx] = (int16_t)(g->vars[idx] & ~(1 << bit));
        else if (in->op == OP_FS2_39)
            g->vars[idx] = (int16_t)(g->vars[idx] ^ (1 << bit));
        else
            g->flag_eq = (g->vars[idx] >> bit) & 1;
        return 1;
    }
    case OP_FS2_TITLE: /* S title, I show: remember "Episode:%s"; show 第N天「title」 when I != 0 (the I is args[0]: strings
                        * and numbers are kept apart; reading args[1] never showed the card) */
        snprintf(S.title, sizeof(S.title), "%s", in->strs[0]);
        if (a[0])
            title_card(g);
        return 1;
    case OP_FS2_3C: { /* I event, S label: run that event's label */
        char label[48];
        snprintf(label, sizeof(label), "%s", in->strs[0]);
        game_run_event(g, a[0], label);
        return 1;
    }
    case OP_FS2_SPEAKER:
        snprintf(S.speaker, sizeof(S.speaker), "%s", in->strs[0]);
        /* event01's cook is `廚師` + Shift-JIS `ック` (the rest of the Japanese name): FS.EXE draws the name with TextOutA
         * (0x40d3c9) in a CHINESEBIG5 font (CreateFontA 0x40d0e6, charset 0x88) on code page 950, where the Shift-JIS pairs
         * have no glyph: the original shows `廚師` and two blank cells (captured), not katakana */
        text_cp950_blank(S.speaker);
        return 1;
    case OP_FS2_OBJECTIVE: /* S: victory condition, centred message that waits for a click */
        snprintf(S.msg, sizeof(S.msg), "%s", in->strs[0]);
        text_cp950_blank(S.msg); /* Shift-JIS leftovers are blank cells in the original (see OP_FS2_SPEAKER) */
        modal(g, M_MSG, now);
        return 1;
    case OP_FS2_3F: { /* U: wait until the unit is idle, then refresh it */
        Unit *u = unit_of(g, a[0]);
        if (!u)
            return 1;
        if (unit_busy(u)) {
            g->wait = WAIT_UNIT;
            g->wait_unit = a[0];
            g->pc--;
        } else {
            unit_refresh(u, now);
        }
        return 1;
    }
    default:
        return 0;
    }
}

const char *fs2_objective(void) { return S.msg; }

const char *fs2_speaker_name(struct Game *g, int face_id)
{
    if (face_id == 14)
        return S.speaker[0] ? S.speaker : NULL;
    if (face_id >= 30) { /* unit portrait: the unit's name (0x43e957) */
        Unit *u = g && g->have_field ? field_unit(&g->field, face_id) : NULL;
        if (!u)
            return NULL;
        return u->name[0] ? u->name : race_name(u->race);
    }
    if (face_id < 1)
        return NULL;
    exe_load();
    return exe_string_table(0x45fb0c, face_id);
}

/* ------------------------------------------------------------------------ */
/* Modal input / update / draw                                              */
/* ------------------------------------------------------------------------ */

int fs2_town_active(const Game *g)
{
    (void)g;
    return S.mode != M_NONE;
}

int fs2_trace_town(const Game *g, Fs2TownTrace *t)
{
    (void)g;
    t->mode = S.mode;
    t->enabled = 0;
    for (int i = 0; i < 16; i++)
        t->enabled |= (S.enabled[i] != 0) << i;
    t->show_all = S.show_all != 0;
    t->phase = S.phase;
    t->lamp = S.lamp != 0;
    t->hover = S.mode == M_TOWN ? S.hover : -1;
    return 1;
}

int fs2_trace_popup(char *buf, size_t cap)
{
    if (S.mode != M_TOWN || !S.menu || !S.pop)
        return 0;
    return w95_popup_dump(S.pop, buf, cap);
}

/* ---- --selftest-input hooks (src/selftest_input.c) ---- */
W95Popup *fs2_test_popup(void) { return S.mode == M_TOWN && S.menu ? S.pop : NULL; }

unsigned fs2_test_sig(void)
{
    return (unsigned)(S.mode * 1000 + S.menu * 100 + S.show_all * 10 + (S.mode == M_CONFIRM ? S.ask_focus + 1 : 0)) * 2654435761u +
           (unsigned)S.ask_pressed;
}

/* the yes / no box of script op 8 (the '+' question is the small dialog 163), as the op raises it */
void fs2_test_ask(Game *g, int small, int focus_yes)
{
    S.ask_small = small;
    S.ask_focus = focus_yes ? 0 : 1;
    S.ask_pressed = -1;
    snprintf(S.msg, sizeof S.msg, "%s", "test?");
    modal(g, M_CONFIRM, SDL_GetTicks());
}

static int hit_hover(int x, int y)
{
    int first = -1;
    for (int i = 0; i < S.nhot; i++) {
        const SDL_Rect *r = &S.hot[i].hit;
        if (S.enabled[i] && x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h) {
            first = i;
            break;
        }
    }
    return first;
}

static void menu_open(int x, int y);
static int menu_event(Game *g, const SDL_Event *e);


static void confirm_answer(Game *g, int yes)
{
    g->flag_eq = yes;
    S.ask_pressed = -1;
    modal_close(g);
}

int fs2_town_event(Game *g, const SDL_Event *e)
{
    if (S.mode == M_NONE || e->type == SDL_QUIT)
        return 0;
    if (e->type == SDL_KEYDOWN && e->key.keysym.sym == SDLK_F12)
        return 0;
    Uint32 now = SDL_GetTicks();
    switch (S.mode) {
    case M_TOWN:
        if (S.menu && menu_event(g, e))
            return 1;
        if (e->type == SDL_MOUSEMOTION) {
            S.hover = hit_hover(e->motion.x, e->motion.y);
            set_cursor(S.hover >= 0);
            return 1;
        }
        if (e->type == SDL_MOUSEBUTTONDOWN) {
            if (e->button.button == SDL_BUTTON_LEFT) {
                int h = hit_hover(e->button.x, e->button.y);
                if (h >= 0)
                    town_trigger(g, h);
                else
                    S.show_all = !S.show_all; /* click on empty ground: all names (WM 0x9c63) */
            } else if (e->button.button == SDL_BUTTON_RIGHT) {
                menu_open(e->button.x, e->button.y); /* 0x43d8bb */
            }
            return 1;
        }
        if (e->type == SDL_KEYDOWN) {
            SDL_Keycode k = e->key.keysym.sym;
            if (k == SDLK_F2)
                game_open_ui(g, UIK_ROSTER, NULL, 0);
            else if (k == SDLK_F5)
                game_open_ui(g, UIK_SAVE, NULL, 0);
            else if (k == SDLK_F1)
                game_open_ui(g, UIK_LOAD, NULL, 0);
            else
                game_quick_key(g, k);
            return 1;
        }
        return 0;
    case M_EXP:
        return exp_event(g, e);
    case M_MSG:
        if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_KEYDOWN) {
            modal_close(g);
            return 1;
        }
        return 1;
    case M_CONFIRM: /* the same keys and clicks as the other 126 boxes (main.c quit_dlg_event): a click acts on the release */
        if (e->type == SDL_KEYDOWN) {
            SDL_Keycode k = e->key.keysym.sym;
            int enter = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
            if (k == SDLK_y || (enter && S.ask_focus == 0))
                confirm_answer(g, 1);
            else if (k == SDLK_n || k == SDLK_ESCAPE || (enter && S.ask_focus == 1))
                confirm_answer(g, 0);
            else if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_TAB)
                S.ask_focus ^= 1;
        } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
            SDL_Point p = {e->button.x, e->button.y};
            S.ask_pressed = -1;
            for (int k = 0; k < 2; k++) {
                SDL_Rect r = w95_dialog_button_k(S.ask_small, k);
                if (SDL_PointInRect(&p, &r))
                    S.ask_pressed = k;
            }
        } else if (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT && S.ask_pressed >= 0) {
            SDL_Point p = {e->button.x, e->button.y};
            int k = S.ask_pressed;
            SDL_Rect r = w95_dialog_button_k(S.ask_small, k);
            S.ask_pressed = -1;
            if (SDL_PointInRect(&p, &r))
                confirm_answer(g, k == 0);
        }
        (void)now;
        return 1;
    default:
        return 0;
    }
}

void fs2_town_update(Game *g, Uint32 now)
{
    switch (S.mode) {
    case M_TOWN: {
        /* animation clock: one step per 50 ms (0x43d9ef) */
        while ((Sint32)(now - S.anim_t) >= 50) {
            S.anim_t += 50;
            S.anim_b = (S.anim_b + 1) % 30;
            S.anim_a = (S.anim_a + 1) % 15;
            if (S.anim_b == 2 || S.anim_b == 4)
                S.anim_b++;
        }
        {
            /* test-only hooks (env): FS2_TEST_SAVE=N saves slot N once in the hub (and quits with FS2_TEST_QUIT);
             * FS2_TEST_MENU=1/2 opens the right-click popup with the move / system submenu */
            static int save_done, menu_done;
            const char *ts = SDL_getenv("FS2_TEST_SAVE"), *tm = SDL_getenv("FS2_TEST_MENU");
            int nclk = 0;
            for (int i = 0; i < 16; i++)
                nclk += S.clicks[i];
            const char *tc = SDL_getenv("FS2_TEST_CLICKS");
            if (ts && !save_done && now - S.t0 > 400 && nclk >= (tc ? atoi(tc) : 0)) {
                save_done = 1;
                int r = game_save(g, atoi(ts));
                fprintf(stderr, "[fs2] test save slot %s: %d (episode %d)\n", ts, r, g->vars[0]);
                if (SDL_getenv("FS2_TEST_QUIT"))
                    g->quit_request = 1;
            }
            {
                /* test-only: FS2_TEST_SAVE_EACH=K (K = first number) with FS2_TEST_SAVE_DIR=<game dir>: at the first hub visit of every
                 * (episode, Flag[2]) state save slot 1 and copy it to SAVE/V1_<K>.DAT, K++ (V1 verification: hub saves before and
                 * after each battle) */
                static unsigned char seen[100 * 256];
                static int next_slot;
                int ep = g->vars[0], ph = g->vars[2] & 255;
                const char *te = SDL_getenv("FS2_TEST_SAVE_EACH"), *td = SDL_getenv("FS2_TEST_SAVE_DIR");
                if (!next_slot && te)
                    next_slot = atoi(te);
                if (te && td && ep > 0 && ep < 100 && !seen[ep * 256 + ph] && now - S.t0 > 400) {
                    seen[ep * 256 + ph] = 1;
                    int r = game_save(g, 1);
                    char from[1024], to[1024];
                    snprintf(from, sizeof from, "%s/SAVE/SAVE01.DAT", td);
                    snprintf(to, sizeof to, "%s/SAVE/V1_%02d.DAT", td, next_slot);
                    FILE *fi = u8_fopen(from, "rb"), *fo = u8_fopen(to, "wb");
                    for (int c; fi && fo && (c = fgetc(fi)) != EOF;)
                        fputc(c, fo);
                    if (fi)
                        fclose(fi);
                    if (fo)
                        fclose(fo);
                    fprintf(stderr, "[fs2] test save-each V1_%02d: %d (episode %d, Flag[2]=%d, enabled mask ", next_slot, r, ep, g->vars[2]);
                    for (int i = 0; i < 15; i++)
                        fprintf(stderr, "%d", S.enabled[i] ? 1 : 0);
                    fprintf(stderr, ")\n");
                    next_slot++;
                }
            }
            if (SDL_getenv("FS2_TEST_STOP_CHANGE")) { /* test-only: stop in the first hub whose (episode, Flag[2]) differs from the first hub seen */
                static int first = -1;
                int key = g->vars[0] * 256 + (g->vars[2] & 255);
                if (first < 0)
                    first = key;
                else if (key != first && now - S.t0 > 500)
                    g->quit_request = 1;
            }
            if (SDL_getenv("FS2_TEST_STOP_HUB") && now - S.t0 > 500)
                g->quit_request = 1; /* test-only: stop in the first hub (V1 verification) */
            if (SDL_getenv("FS2_TEST_STOP_EP") && g->vars[0] >= atoi(SDL_getenv("FS2_TEST_STOP_EP")) && now - S.t0 > 500)
                g->quit_request = 1; /* test-only: stop in the hub of episode >= N (V1 verification) */
            if (tm && !menu_done && now - S.t0 > 400) {
                menu_done = 1;
                for (int k = 0; k < 4; k++) {
                    const Unit *u = &g->field.stage.units[k];
                    fprintf(stderr, "[fs2] test unit slot %d: used=%d id=%d race=%d lv=%d xy=%d,%d hp=%d\n", k, u->used, u->id, u->race,
                            u->level, u->x, u->y, u->hp);
                }
                fprintf(stderr, "[fs2] test state: Flag[0]=%d Flag[1]=%d gold=%d enabled=%d%d%d phase=%d\n", g->vars[0], g->vars[1],
                        g->gold, S.enabled[0], S.enabled[1], S.enabled[2], S.phase);
                menu_open(420, 150);
                SDL_Rect pr;
                int id;
                if (w95_popup_parent_rect(S.pop, atoi(tm) == 1 ? 1 : 2, &pr))
                    w95_popup_mouse(S.pop, pr.x + pr.w / 2, pr.y + pr.h / 2, 0, &id);
            }
        }
        if (g->autoplay && !S.menu && !fs2_test_seq_active() && now - S.t0 > 900) {
            int pick = autoplay_pick(g);
            if (pick >= 0) {
                fprintf(stderr, "[fs2] autoplay (test-only): town location %d '%s'\n", pick, S.hot[pick].event_label);
                town_trigger(g, pick);
            } else {
                S.t0 = now; /* nothing enabled yet */
            }
        }
        break;
    }
    case M_MSG:
        if (g->fast || (g->autoplay && now - S.t0 > 1200) || (S.msg_ms && now - S.t0 >= S.msg_ms))
            modal_close(g);
        break;
    case M_EXP: /* autoplay: Enter on the dialog's default (the balanced split) */
        if (g->fast || (g->autoplay && now - S.t0 > 600))
            modal_close(g);
        break;
    case M_CONFIRM:
        if (g->fast || (g->autoplay && now - S.t0 > 600)) {
            g->flag_eq = !test_answer_no(S.ask_ev, S.ask_pc); /* test-only: answer yes unless FS2_TEST_ANSWER_NO names it */
            modal_close(g);
        }
        break;
    default:
        break;
    }
}

static void draw_text_centered(SDL_Surface *dst, int cx, int y, const char *s, int size, uint32_t col)
{
    TextStyle st = text_style_default();
    st.size = size;
    st.color = col;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x101010u;
    int w = text_measure((const uint8_t *)s, (int)strlen(s), &st, NULL);
    if (w > 620) {
        st.size = size * 620 / w;
        w = text_measure((const uint8_t *)s, (int)strlen(s), &st, NULL);
    }
    text_draw(dst, cx - w / 2, y, (const uint8_t *)s, (int)strlen(s), &st);
}


static void draw_text_left(SDL_Surface *dst, int x, int y, const char *s, int size, uint32_t col)
{
    TextStyle st = text_style_default();
    st.size = size;
    st.color = col;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x101010u;
    text_draw(dst, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

/* ------------------------------------------------------------------------ */
/* SYS 9 reward EXP split (dialog 162 "fen-pei jing-yan-zhi", proc 0x414e4a, caller 0x413597)           */
/* ------------------------------------------------------------------------ */

#define EXP_ROWS 7
#define EXP_STR_TITLE "\xa4\xc0\xb0t\xb8g\xc5\xe7\xad\xc8"
#define EXP_STR_BALANCE "\xa7\xa1\xbf\xc5\xa4\xc0\xb0t(B)"
#define EXP_STR_EQUAL "\xa4\xbd\xa5\xad\xa4\xc0\xb0t(E)"
#define EXP_STR_OK "\xa8M\xa9w"
#define EXP_STR_POOL "\xb8g\xc5\xe7\xad\xc8    %d"
#define EXP_LV_FMT "%s\xb5\xa5\xaf\xc5\xb4\xa3\xaa@\xa8\xec%d"
#define EXP_LEARN_FMT "%s\xbe\xc7\xb7|\xa4" "F%s" /* "%s學會了%s" (0x460320) */

static struct {
    int pending; /* SYS 9 in progress: the dialog comes after the gold message */
    int pool;    /* 0x4662c0: EXP to hand out */
    int n;       /* 0x4662b4: party records (leading used slots, at most 7 rows) */
    int unit[EXP_ROWS];
    int exp0[EXP_ROWS];
    int alloc[EXP_ROWS]; /* 0x465dc0 */
    int scale;           /* 0x465db8: bar scale = max(exp + pool) */
    int drag;            /* 0x465e88: row whose bar is dragged, -1 */
    int nmsg;            /* level-up messages after the dialog */
    int msgpos;
    char msg[EXP_ROWS * 4][96];
} X;

/* dialog units -> pixels: font 9 pt PMingLiU = 8 x 16 base units, so 1 DLU = 2 px; the box is 246 x 195 DLU, centred */
#define EXP_DLU 2
#define EXP_W (246 * EXP_DLU)
#define EXP_H (195 * EXP_DLU)
static SDL_Rect exp_box(void)
{
    return (SDL_Rect){(SCREEN_W - EXP_W) / 2, (SCREEN_H - EXP_H) / 2, EXP_W, EXP_H};
}
static SDL_Rect exp_bar(int i)
{
    SDL_Rect b = exp_box();
    return (SDL_Rect){b.x + 32 * EXP_DLU, b.y + (18 + 24 * i) * EXP_DLU, 168 * EXP_DLU, 9 * EXP_DLU};
}
static SDL_Rect exp_btn(int k) /* 0 balance, 1 equal, 2 ok */
{
    SDL_Rect b = exp_box();
    return (SDL_Rect){b.x + (60 + 60 * k) * EXP_DLU, b.y + 176 * EXP_DLU, 56 * EXP_DLU, 16 * EXP_DLU};
}

/* balance (0x41593c): pull the lowest-EXP members up to the next one (as far as the pool lasts), then spread the rest */
static void exp_balance(void)
{
    int n = X.n, rem = X.pool, ord[EXP_ROWS];
    for (int i = 0; i < n; i++) {
        ord[i] = i;
        X.alloc[i] = 0;
    }
    for (int i = 0; i < n - 1; i++)
        for (int j = i + 1; j < n; j++)
            if (X.exp0[ord[i]] > X.exp0[ord[j]]) {
                int t = ord[i];
                ord[i] = ord[j];
                ord[j] = t;
            }
    for (int k = 1; k < n && rem > 0; k++) {
        int share = rem / k, diff = X.exp0[ord[k]] - X.exp0[ord[k - 1]];
        int give = share < diff ? share : diff;
        for (int j = 0; j < k; j++) {
            X.alloc[ord[j]] += give;
            rem -= give;
        }
        if (rem < k)
            for (int j = 0; j <= k && rem > 0; j++) {
                X.alloc[ord[j]]++;
                rem--;
            }
    }
    if (rem > 0 && n > 0) {
        int per = rem / n;
        for (int i = 0; i < n; i++) {
            X.alloc[ord[i]] += per;
            rem -= per;
        }
        for (int i = 0; i < n && rem > 0; i++) {
            X.alloc[ord[i]]++;
            rem--;
        }
    }
}

/* equal (0x415c10): the same amount for everybody, the remainder one point each from the first row on */
static void exp_equal(void)
{
    int n = X.n, rem = X.pool;
    for (int i = 0; i < n; i++) {
        X.alloc[i] = X.pool / n;
        rem -= X.alloc[i];
    }
    for (int i = 0; i < n && rem > 0; i++) {
        X.alloc[i]++;
        rem--;
    }
}

/* drag a bar (0x41544d): the row's EXP + allocation follows the pointer; the other rows give / take one point at a time */
static void exp_drag_to(int row, int mx)
{
    SDL_Rect r = exp_bar(row);
    int x = mx - r.x;
    if (x > r.w)
        x = r.w;
    if (x < 0)
        x = 0;
    int target = X.scale * x / r.w;
    if (target > X.exp0[row] + X.pool)
        target = X.exp0[row] + X.pool;
    if (target < X.exp0[row])
        target = X.exp0[row];
    int want = target - X.exp0[row], j = 0, guard = 100000;
    while (X.alloc[row] != want && X.n > 1 && guard-- > 0) {
        if (j != row) {
            if (X.alloc[row] < want && X.alloc[j] > 0) {
                X.alloc[j]--;
                X.alloc[row]++;
            } else if (X.alloc[row] > want) {
                X.alloc[j]++;
                X.alloc[row]--;
            }
        }
        j = (j + 1) % X.n;
    }
}

/* 0x43e957: the record's name = the speaker table entry for story ids (< 30, not 8), else the race name */
static const char *exp_name(const Unit *u)
{
    if (u->id != 8 && u->id < 30) {
        exe_load();
        const char *n = exe_string_table(0x45fb0c, u->id);
        if (n && n[0])
            return n;
    }
    return u->name[0] ? u->name : race_name(u->race);
}

static void exp_open(Game *g, Uint32 now)
{
    X.n = 0;
    X.scale = 0;
    X.drag = -1;
    /* the unit table outlives the map (field_free keeps it): SYS 9 in a town scene with no map (event03 morning, event10
     * details, event11 / 13 retail) pays the party as the original's 0x477360 table does (traced: event03 morning, both 2 -> 4) */
    for (int k = 0; k < PARTY_SLOTS && k < EXP_ROWS; k++) {
        Unit *u = &g->field.stage.units[k];
        if (!u->used || !u->id)
            break; /* 0x414ef7: rows end at the first empty record */
        X.unit[X.n] = k;
        X.exp0[X.n] = u->exp;
        X.n++;
    }
    for (int i = 0; i < X.n; i++)
        if (X.exp0[i] + X.pool > X.scale)
            X.scale = X.exp0[i] + X.pool;
    if (X.scale < 1)
        X.scale = 1;
    if (X.n == 0) /* nobody to pay */
        return;
    if (g->autobattle) { /* soak harness only (--autobattle cannot play tactically): every record gets the whole pool, as before the dialog existed, so
                          * the long chains keep their party strength; autoplay without --autobattle takes the balanced default below */
        for (int k = 0; k < X.n; k++)
            X.alloc[k] = X.pool;
        X.pending = 0;
        exp_commit(g);
        if (X.msgpos < X.nmsg)
            exp_next_msg(g, now);
        return;
    }
    exp_balance(); /* 0x4150b1 presses balance (0x455) right after the dialog opens: Enter alone takes the balanced split */
    modal(g, M_EXP, now);
}

/* OK (0x4158e2): add the allocations, then every record whose EXP reaches level * 100 levels up (0x4136b8..) */
static void exp_commit(Game *g)
{
    X.nmsg = X.msgpos = 0;
    for (int i = 0; i < X.n; i++) {
        Unit *u = &g->field.stage.units[X.unit[i]];
        int lv0 = u->level;
        int gained = unit_gain_exp(u, X.alloc[i]);
        if (SDL_getenv("FARLAND_DEBUG"))
            fprintf(stderr, "[fs2] exp split: unit %d exp %d +%d level %d -> %d (pool %d)\n", u->id, X.exp0[i], X.alloc[i],
                    lv0, u->level, X.pool);
        /* 0x41361d..0x4136b1: one level at a time, each with its levelup sound and its own box */
        for (int l = 1; l <= gained && X.nmsg < (int)(sizeof(X.msg) / sizeof(X.msg[0])); l++) {
            snprintf(X.msg[X.nmsg++], sizeof(X.msg[0]), exe_fmt(0x45e548, "sd", EXP_LV_FMT), exp_name(u), lv0 + l);
            /* 0x4136a9 -> 0x43f8d6..0x43f93b: a spell whose learn level is this new level gets its own box with the levelup
             * sound, "%s學會了%s" (0x460320); traced: event03 morning, 卡羚 Lv 3 -> 溶解 */
            if (u->mode == 0 && u->race != 12 && u->id >= 1)
                for (int i = 1; i < magic_count() && X.nmsg < (int)(sizeof(X.msg) / sizeof(X.msg[0])); i++)
                    if ((magic_w(i, 0x34) & 0xffff & (1 << (u->id - 1))) && magic_w(i, 0x14) == lv0 + l)
                        snprintf(X.msg[X.nmsg++], sizeof(X.msg[0]), exe_fmt(0x460320, "ss", EXP_LEARN_FMT), exp_name(u),
                                 magic_name(i));
        }
    }
}

/* the next level-up box: 0x44690e(4, ...) closes by itself after 4 s (or at a click), after the levelup sound */
static void exp_next_msg(Game *g, Uint32 now)
{
    snprintf(S.msg, sizeof(S.msg), "%s", X.msg[X.msgpos++]);
    play_sfx("levelup");
    modal(g, M_MSG, now);
    S.msg_ms = 4000;
}

static void exp_begin(Game *g, int pool)
{
    (void)g;
    X.pending = 1;
    X.pool = pool > 0 ? pool : 0;
    X.nmsg = X.msgpos = 0;
}

/* called whenever a modal closes: runs the next step of the SYS 9 chain */
static void exp_after_modal(Game *g, int was)
{
    Uint32 now = SDL_GetTicks();
    if (X.pending && was == M_MSG) { /* gold message done -> the split dialog */
        X.pending = 0;
        exp_open(g, now);
    } else if (was == M_EXP) { /* dialog done -> level-up messages, one box each */
        exp_commit(g);
        was = M_MSG;
    }
    if (was == M_MSG && X.msgpos < X.nmsg && S.mode == M_NONE)
        exp_next_msg(g, now);
}

static int exp_event(Game *g, const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_b)
            exp_balance();
        else if (k == SDLK_e)
            exp_equal();
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE)
            modal_close(g);
    } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        SDL_Point p = {e->button.x, e->button.y};
        for (int k = 0; k < 3; k++) {
            SDL_Rect r = exp_btn(k);
            if (SDL_PointInRect(&p, &r)) {
                if (k == 0)
                    exp_balance();
                else if (k == 1)
                    exp_equal();
                else
                    modal_close(g);
                return 1;
            }
        }
        for (int i = 0; i < X.n; i++) {
            SDL_Rect r = exp_bar(i);
            if (SDL_PointInRect(&p, &r)) {
                X.drag = i;
                exp_drag_to(i, p.x);
                break;
            }
        }
    } else if (e->type == SDL_MOUSEMOTION && X.drag >= 0 && (e->motion.state & SDL_BUTTON_LMASK)) {
        exp_drag_to(X.drag, e->motion.x);
    } else if (e->type == SDL_MOUSEBUTTONUP) {
        X.drag = -1;
    }
    return 1;
}

static void draw_exp(Game *g, SDL_Surface *dst)
{
    SDL_Rect b = exp_box();
    SDL_FillRect(dst, &b, 0xFFE8E8F0u);
    SDL_Rect in = {b.x + 2, b.y + 2, b.w - 4, b.h - 4};
    SDL_FillRect(dst, &in, 0xFF202C78u);
    for (int i = 0; i < X.n; i++) {
        Unit *u = &g->field.stage.units[X.unit[i]];
        SDL_Rect r = exp_bar(i);
        const char *nm = exp_name(u);
        draw_text_left(dst, r.x, r.y - 20, nm, 14, 0xFCFCFC);
        SDL_FillRect(dst, &r, 0xFF101028u);
        int w0 = r.w * X.exp0[i] / X.scale, w1 = r.w * (X.exp0[i] + X.alloc[i]) / X.scale;
        SDL_Rect a = {r.x, r.y, w0, r.h}, c = {r.x + w0, r.y, w1 - w0, r.h};
        SDL_FillRect(dst, &a, 0xFF4A74D0u);
        SDL_FillRect(dst, &c, 0xFFFCC830u);
        char t[32];
        if (X.alloc[i] > 0)
            snprintf(t, sizeof(t), "%5d(+%d)", X.exp0[i] + X.alloc[i], X.alloc[i]);
        else
            snprintf(t, sizeof(t), "%5d", X.exp0[i]);
        draw_text_left(dst, b.x + 204 * EXP_DLU, r.y - 2, t, 14, 0xFCFCFC);
    }
    char pool[48];
    snprintf(pool, sizeof(pool), EXP_STR_POOL, X.pool);
    draw_text_left(dst, b.x + 4 * EXP_DLU, b.y + 180 * EXP_DLU, pool, 14, 0xFCFCFC);
    static const char *const lab[3] = {EXP_STR_BALANCE, EXP_STR_EQUAL, EXP_STR_OK};
    for (int k = 0; k < 3; k++) {
        SDL_Rect r = exp_btn(k);
        SDL_FillRect(dst, &r, 0xFFE8E8F0u);
        SDL_Rect q = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
        SDL_FillRect(dst, &q, 0xFF4A5090u);
        draw_text_centered(dst, r.x + r.w / 2, r.y + 8, lab[k], 14, 0xFCFCFC);
    }
}

static void draw_town(SDL_Surface *dst)
{
    if (S.img[0])
        SDL_BlitSurface(S.img[0], NULL, dst, NULL);
    int fr = S.anim_a / 3; /* 0..4 */
    if (S.img[1]) { /* water, 112x64 frames, 2 columns, at (528,0) */
        SDL_Rect src = {(fr / 3) * 112, (fr % 3) * 64, 112, 64};
        SDL_Rect d = {528, 0, 0, 0};
        SDL_BlitSurface(S.img[1], &src, dst, &d);
    }
    if (S.img[2]) { /* ship, 288x160 frames, at (352,320) */
        SDL_Rect src = {(fr / 3) * 288, (fr % 3) * 160, 288, 160};
        SDL_Rect d = {352, 320, 0, 0};
        SDL_BlitSurface(S.img[2], &src, dst, &d);
    }
    if (S.img[4]) { /* night lamps, 128x128 frames, 3 columns, at (496,160) */
        int c = S.anim_b;
        int lf = c < 11 ? 5 - abs(c - 5) : 0;
        SDL_Rect src = {(lf % 3) * 128, (lf / 3) * 128, 128, 128};
        SDL_Rect d = {496, 160, 0, 0};
        SDL_BlitSurface(S.img[4], &src, dst, &d);
    }
    if (S.img[3]) { /* name balloons of the hovered (or all) enabled locations */
        for (int i = 0; i < S.nhot; i++) {
            if (!S.enabled[i] || !(S.show_all || i == S.hover))
                continue;
            SDL_Rect src = S.hot[i].label;
            SDL_Rect d = {src.x, src.y, 0, 0};
            SDL_BlitSurface(S.img[3], &src, dst, &d);
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Right-click popup (FS2 FS.EXE 0x43d8bb): a real Windows popup menu = the menu resource 0x67 sub-menu 6 (the town    */
/* name popup) with the location list inserted at position 0 and, after the ending, "BGM(&B)" appended. Drawn and     */
/* driven by the same Win95 popup as the battle one (bui.c): 18 px rows, bevel, keyboard + mouse.                     */
/* ------------------------------------------------------------------------ */

enum { MC_GOTO = 100, MC_NAMES = 200, MC_ROSTER, MC_FULL, MC_LOAD, MC_SAVE, MC_OPT, MC_QUIT, MC_BGM };

static void menu_open(int x, int y)
{
    if (S.pop)
        w95_popup_free(S.pop);
    W95Popup *p = S.pop = w95_popup_new();
    w95_popup_set_minw(p, 0); /* a Windows menu is as wide as its text */
    /* 0x43d8bb: AppendMenu(sub, 0, i, name 0x45fdc4) for every enabled place, InsertMenu(menu6, 0, POPUP, "\xb2\xbe\xb0\xca(&M)") */
    w95_popup_add(p, 0, "\xb2\xbe\xb0\xca(&M)", NULL, 0, 0, 1);
    for (int i = 0; i < S.nhot && i < 15; i++)
        if (S.enabled[i])
            w95_popup_add(p, 1, S.hot[i].name[0] ? S.hot[i].name : S.hot[i].event_label, NULL, MC_GOTO + i, 0, 0);
    w95_popup_add(p, 0, "\xc5\xe3\xa5\xdc\xa5\x69\xa5\x68\xaa\xba\xb3\xf5\xa9\xd2(&D)", NULL, MC_NAMES, 0, 0);
    w95_popup_add(p, 0, "\xa4\x48\xaa\xab\xa4\x40\xc4\xfd(&L)", "F2", MC_ROSTER, 0, 0);
    w95_popup_add(p, 0, UI_P_FULL "(&F)", "F4", MC_FULL, video_is_fullscreen() ? W95_CHECK : 0, 0);
    w95_popup_add(p, 0, UI_P_SYSTEM "(&S)", NULL, 0, 0, 2);
    w95_popup_add(p, 2, UI_P_LOAD "(&L)", "F1", MC_LOAD, 0, 0);
    w95_popup_add(p, 2, UI_P_SAVE "(&S)", "F5", MC_SAVE, 0, 0);
    w95_popup_add(p, 2, "", NULL, 0, W95_SEP, 0);
    w95_popup_add(p, 2, UI_P_OPT "(&E)", "F11", MC_OPT, 0, 0);
    w95_popup_add(p, 2, UI_P_QUIT "(&Q)", "ALT+F4", MC_QUIT, 0, 0);
    if (S.complete) /* 0x43d968: the ending (SYS 55, registry CompleteFlag) appends "BGM(&B)" (command 0x6b) */
        w95_popup_add(p, 0, "\xbf\xef\xbe\xdc" "BGM(&B)", NULL, MC_BGM, 0, 0);
    w95_popup_open(p, x, y);
    S.menu = 1;
    S.hover = -1;
    set_cursor(0);
}

static void push_key(SDL_Keycode k)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_KEYDOWN;
    ev.key.state = SDL_PRESSED;
    ev.key.keysym.sym = k;
    SDL_PushEvent(&ev);
}

/* WM_COMMAND of the town window (0x43d6a0 switch) */
static void menu_exec(Game *g, int cmd)
{
    S.menu = 0;
    if (cmd >= MC_GOTO && cmd < MC_GOTO + 16) {
        town_trigger(g, cmd - MC_GOTO);
        return;
    }
    switch (cmd) {
    case MC_NAMES: /* 0x9c63 */
        S.show_all = !S.show_all;
        break;
    case MC_ROSTER: /* 0x9c4a */
        game_open_ui(g, UIK_ROSTER, NULL, 0);
        break;
    case MC_FULL: /* 0x9c43: left to the default window proc (F4) */
        push_key(SDLK_F4);
        break;
    case MC_LOAD: /* 0x9c5c */
        game_open_ui(g, UIK_LOAD, NULL, 0);
        break;
    case MC_SAVE: /* 0x9c5d */
        game_open_ui(g, UIK_SAVE, NULL, 0);
        break;
    case MC_BGM: { /* 0x6b: BGM chooser (dialog 0xa0: list box of the 25 names 0x45e8a8, a selection plays at once) */
        game_open_ui(g, UIK_BGM, NULL, 0);
        break;
    }
    case MC_OPT: /* 0x9c4c: options dialog (F11) */
        push_key(SDLK_F11);
        break;
    case MC_QUIT: { /* 0x9c44 */
        SDL_Event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SDL_QUIT;
        SDL_PushEvent(&ev);
        break;
    }
    default:
        break;
    }
}

/* returns 1 when the event was consumed by the popup (a Windows menu loop swallows all input) */
static int menu_event(Game *g, const SDL_Event *e)
{
    int id = 0, r = 1;
    if (e->type == SDL_MOUSEMOTION)
        w95_popup_mouse(S.pop, e->motion.x, e->motion.y, 0, &id);
    else if (e->type == SDL_MOUSEBUTTONDOWN) {
        if (e->button.button == SDL_BUTTON_LEFT || e->button.button == SDL_BUTTON_RIGHT) /* TPM_RIGHTBUTTON */
            r = w95_popup_mouse(S.pop, e->button.x, e->button.y, e->button.button == SDL_BUTTON_RIGHT ? 3 : 1, &id);
    } else if (e->type == SDL_KEYDOWN)
        r = w95_popup_key(S.pop, e->key.keysym.sym, &id);
    if (r == 2)
        menu_exec(g, id);
    else if (r == 3)
        S.menu = 0;
    return 1;
}

/* ------------------------------------------------------------------------ */
/* Test-only scripted input (env FS2_TEST_SEQ): comma separated tokens run one per 700 ms once the hub is up.   */
/*   F1 F2 F4 F5 F11 ESC RET UP DOWN: key press (hotkey path)       rc: right click on the ground (popup)       */
/*   mi:<load|save|roster|full|names|opt|quit|goto<N>>: click that popup item (opens the submenu first)        */
/*   dump: print the hub state to stderr       w: wait 3 s                                                    */
/* ------------------------------------------------------------------------ */

static void push_mouse(int x, int y, int btn)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_MOUSEMOTION;
    ev.motion.x = x;
    ev.motion.y = y;
    SDL_PushEvent(&ev);
    memset(&ev, 0, sizeof(ev));
    ev.type = SDL_MOUSEBUTTONDOWN;
    ev.button.button = (Uint8)btn;
    ev.button.state = SDL_PRESSED;
    ev.button.clicks = 1;
    ev.button.x = x;
    ev.button.y = y;
    SDL_PushEvent(&ev);
}

static void test_dump(Game *g)
{
    int en = 0;
    for (int i = 0; i < 16; i++)
        en |= S.enabled[i] << i;
    fprintf(stderr, "[fs2 test] dump: mode=%d ui=%d menu=%d episode=%d Flag[1..3]=%d,%d,%d gold=%d enabled=0x%04x phase=%d lamp=%d show_all=%d title='%s' event=%d\n",
            S.mode, g->ui_screen ? g->ui_kind : -1, S.menu, g->vars[0], g->vars[1], g->vars[2], g->vars[3], g->gold, en, S.phase, S.lamp,
            S.show_all, S.title, g->event_no);
    for (int k = 0; k < 3 && g->have_field; k++) {
        const Unit *u = &g->field.stage.units[k];
        fprintf(stderr, "[fs2 test]   unit %d: used=%d id=%d lv=%d hp=%d/%d exp=%d name=%s\n", k, u->used, u->id, u->level, u->hp, u->maxhp,
                u->exp, u->name);
    }
}

static int test_seq_run_token(Game *g, const char *t)
{
    static const struct {
        const char *n;
        SDL_Keycode k;
    } keys[] = {{"F1", SDLK_F1}, {"F2", SDLK_F2}, {"F4", SDLK_F4}, {"F5", SDLK_F5}, {"F11", SDLK_F11}, {"ESC", SDLK_ESCAPE},
                {"RET", SDLK_RETURN}, {"UP", SDLK_UP}, {"DOWN", SDLK_DOWN}};
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (!strcmp(t, keys[i].n)) {
            push_key(keys[i].k);
            return 700;
        }
    if (!strcmp(t, "rc")) {
        push_mouse(420, 150, SDL_BUTTON_RIGHT);
        return 700;
    }
    if (!strcmp(t, "dump")) {
        test_dump(g);
        return 100;
    }
    if (!strcmp(t, "w"))
        return 3000;
    if (!strncmp(t, "mi:", 3)) {
        static const struct {
            const char *n;
            int cmd;
        } cmds[] = {{"load", MC_LOAD}, {"save", MC_SAVE}, {"roster", MC_ROSTER}, {"full", MC_FULL},
                    {"names", MC_NAMES}, {"opt", MC_OPT}, {"quit", MC_QUIT}, {"bgm", MC_BGM}};
        int cmd = -1;
        for (size_t i = 0; i < sizeof cmds / sizeof *cmds; i++)
            if (!strcmp(t + 3, cmds[i].n))
                cmd = cmds[i].cmd;
        if (!strncmp(t + 3, "goto", 4))
            cmd = MC_GOTO + atoi(t + 7);
        if (!S.menu)
            menu_open(420, 150);
        int list;
        SDL_Rect r, pr;
        if (cmd >= 0 && w95_popup_find(S.pop, cmd, &list, &r)) {
            if (list && w95_popup_parent_rect(S.pop, list, &pr)) /* the parent row of the submenu first */
                push_mouse(pr.x + pr.w / 2, pr.y + pr.h / 2, SDL_BUTTON_LEFT);
            push_mouse(r.x + r.w / 2, r.y + r.h / 2, SDL_BUTTON_LEFT);
            fprintf(stderr, "[fs2 test] popup item '%s' (list %d)\n", t + 3, list);
            return 900;
        }
        fprintf(stderr, "[fs2 test] popup item '%s' not found\n", t + 3);
        return 300;
    }
    fprintf(stderr, "[fs2 test] unknown token '%s'\n", t);
    return 100;
}

/* Title -> new game (LoadGame -2, 0x44462b): the town block 0x45fcec.. is zeroed (all locations disabled, day, no lamps,
 * no all-names toggle), the episode title is cleared; EVENT00 `begin` then runs. */
void fs2_new_game(Game *g)
{
    leave_town(g);
    S.menu = 0;
    S.show_all = 0;
    S.lamp = 0;
    S.phase = 1;
    memset(S.enabled, 0, sizeof(S.enabled));
    memset(S.clicks, 0, sizeof(S.clicks));
    S.title[0] = S.speaker[0] = 0;
}

void fs2_test_tick(Game *g, Uint32 now)
{
    static const char *seq;
    static int init, pos;
    static Uint32 next;
    if (!init) {
        init = 1;
        seq = SDL_getenv("FS2_TEST_SEQ");
    }
    if (!seq || !seq[pos] || S.mode != M_TOWN)
        return;
    if (!next)
        next = now + 800;
    if ((Sint32)(now - next) < 0)
        return;
    char tok[48];
    int n = 0;
    while (seq[pos] && seq[pos] != ',' && n < 47)
        tok[n++] = seq[pos++];
    tok[n] = 0;
    if (seq[pos] == ',')
        pos++;
    int delay = test_seq_run_token(g, tok);
    next = now + (Uint32)delay;
    if (!seq[pos])
        fprintf(stderr, "[fs2 test] sequence finished\n");
}

int fs2_test_seq_active(void)
{
    const char *q = SDL_getenv("FS2_TEST_SEQ");
    return q && *q;
}

/* ------------------------------------------------------------------------ */
/* Save / load state (SaveGame 0x444417 / LoadGame 0x4445e2)                */
/* ------------------------------------------------------------------------ */

/* offsets in the town block 0x45fce8 (first dword = its size 0xb4) */
#define TOWN_SHOW 0x04    /* 0x45fcec: all-names toggle */
#define TOWN_ENABLED 0x58 /* 0x45fd40: SYS 4 flags, 16 dwords */
#define TOWN_NIGHT 0xa8   /* 0x45fd90 */
#define TOWN_LAMP 0xac    /* 0x45fd94 */
#define TOWN_DARK 0xb0    /* 0x45fd98 */

static void put32le(uint8_t *p, int v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int get32le(const uint8_t *p)
{
    return (int)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

void fs2_save_state(Game *g, SaveGame *s)
{
    s->fs2 = 1;
    snprintf(s->title, sizeof(s->title), "%.31s", S.title);
    memset(s->town, 0, sizeof(s->town));
    put32le(s->town, SAVE_FS2_TOWN);
    put32le(s->town + TOWN_SHOW, S.show_all);
    for (int i = 0; i < 16; i++)
        put32le(s->town + TOWN_ENABLED + 4 * i, S.enabled[i]);
    put32le(s->town + TOWN_NIGHT, S.phase == 2);
    put32le(s->town + TOWN_LAMP, S.lamp);
    put32le(s->town + TOWN_DARK, S.phase == 3);
    if (S.mode != M_NONE) {
        /* town hub: episode number (0x46f184, Flag[0] here) and no battle stage (0x45e6d4 = -1) */
        s->event = (uint16_t)g->vars[0];
        s->stage = -1;
    } else {
        s->stage = (int16_t)s->turn; /* 0x45e6d4 is the battle turn counter (slot list shows it +1) */
    }
}

/* Restores the town block; the caller then runs the `restart` label (EVENT00 for the hub). */
void fs2_load_state(Game *g, const SaveGame *s)
{
    leave_town(g);
    S.menu = 0;
    snprintf(S.title, sizeof(S.title), "%s", s->title);
    S.show_all = get32le(s->town + TOWN_SHOW) != 0;
    for (int i = 0; i < 16; i++)
        S.enabled[i] = get32le(s->town + TOWN_ENABLED + 4 * i) != 0;
    S.phase = get32le(s->town + TOWN_DARK) ? 3 : get32le(s->town + TOWN_NIGHT) ? 2 : 1;
    S.lamp = get32le(s->town + TOWN_LAMP) != 0;
}

void fs2_town_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    (void)now;
    (void)g;
    switch (S.mode) {
    case M_TOWN:
        draw_town(dst);
        if (S.menu) {
            w95_popup_draw(S.pop, dst);
        }
        break;
    case M_MSG: { /* 0x44690e: the dialogue frame (0x41c8f6) of (len + 3) / 2 x 1 cells at y 210, x (640 - (len * 8 + 48)) / 2,
                   * the text at +18 / +18 in 16 px, colour 30, style 1 (0x445773(16, 30, 1)), like FS1's 0x43e614 */
        int len = (int)strlen(S.msg), x = (SCREEN_W - (len * 8 + 0x30)) / 2, y = 0xd2;
        game_draw_frame(dst, x, y, (len + 3) / 2, 1);
        TextStyle st = text_style_default();
        st.size = 16;
        st.color = text_palette_color(30);
        st.effect = TEXT_SHADOW;
        st.effect_color = 0x101010u;
        text_draw(dst, x + 0x12, y + 0x12, (const uint8_t *)S.msg, len, &st);
        break;
    }
    case M_EXP:
        draw_exp(g, dst);
        break;
    case M_CONFIRM:
        w95_dialog_draw_k(dst, UI_D_CONFIRM, S.msg, S.ask_focus, S.ask_pressed, S.ask_small);
        break;
    default:
        break;
    }
}
