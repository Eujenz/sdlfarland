/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Farland Saga engine reimplementation — entry point.
 *
 *   farland <game_dir> [--fs2] [--cd file.cue]
 *           [--stage N [--units M]] [--shot out.bmp] [--window WxH --present-shot out.bmp]
 *           [--event N [--label begin] [--play] [--autoplay] [--autobattle]
 *                      [--shots DIR MS] [--max-ms MS]]
 *
 * Without --stage/--event: logo + title screens (milestone 0).
 * --stage N: map viewer for MAP/STAGEnn.MAP (milestone 1); arrows / right-drag scroll.
 * --event N: play EVENTnn.DAT from a label (milestone 2). Click/Enter/Space
 *            advances dialogue; --autoplay advances by itself; --shots saves a
 *            screenshot every MS milliseconds into DIR (testing). */
#include "version.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "audio.h"
#include "bui.h"
#include "ui_strings.h"
#include "u8file.h"
#include "clock.h"
#include "cursors.h"
#include "exe.h"
#include "apd.h"
#include "field.h"
#include "fs2.h"
#include "game.h"
#include "map.h"
#include "res.h"
#include "rules.h"
#include "save.h"
#include "script.h"
#include "selftest_input.h"
#include "text.h"
#include "ui.h"
#include "config.h"
#include "launch.h"
#include "options.h"
#include "dlog.h"
#include "trace.h"
#include "video.h"
#include "weather.h"


static int g_quit;
static const char *g_shot, *g_pshot; /* --shot: the 640x480 back buffer; --present-shot: the composed window */
/* test aid: --input FILE, a timed script of injected events (docs/engine/system-ui.md "Reference driver workflow"):
 *   <ms> move X Y | down L|R X Y | up L|R X Y | click L|R X Y | key NAME | keydown NAME | keyup NAME (NAME = SDL key name, "_" for a space) | shot NAME | quit
 * ms counts from the start of the run loop; `shot NAME` writes <shots dir or .>/NAME.bmp */
typedef struct {
    Uint32 ms;
    char cmd[10], arg[32];
    int x, y;
    int done;
} InputEv;
static InputEv g_inp[512];
static int g_ninp;
static const char *g_input_file, *g_shot_dir = ".";

static void input_load(const char *path)
{
    FILE *f = u8_fopen(path, "r");
    char line[160];
    if (!f) {
        fprintf(stderr, "cannot open input script %s\n", path);
        return;
    }
    while (fgets(line, sizeof line, f) && g_ninp < 512) {
        InputEv *e = &g_inp[g_ninp];
        unsigned ms;
        char a[32] = "", b[32] = "";
        memset(e, 0, sizeof *e);
        if (line[0] == '#' || sscanf(line, "%u %9s", &ms, e->cmd) < 2)
            continue;
        e->ms = ms;
        const char *rest = strstr(line, e->cmd) + strlen(e->cmd);
        if (!strcmp(e->cmd, "move"))
            sscanf(rest, "%d %d", &e->x, &e->y);
        else if (!strcmp(e->cmd, "down") || !strcmp(e->cmd, "up") || !strcmp(e->cmd, "click")) {
            sscanf(rest, "%31s %d %d", a, &e->x, &e->y);
            snprintf(e->arg, sizeof e->arg, "%s", a);
        } else {
            sscanf(rest, "%31s %31s", a, b);
            snprintf(e->arg, sizeof e->arg, "%s", a);
        }
        g_ninp++;
    }
    fclose(f);
}

/* push the events that are due; returns the index of a due `shot` (or -1) through *shot */
/* SDL key name with '_' standing for a space in the script ("Left_Shift") */
static SDL_Keycode key_from_arg(const char *arg)
{
    char n[32];
    snprintf(n, sizeof n, "%s", arg);
    for (char *c = n; *c; c++)
        if (*c == '_')
            *c = ' ';
    return SDL_GetKeyFromName(n);
}

/* inject one event (shared by --input and --ctl); returns 1 when the command was understood */
static int ev_push(const char *cmd, const char *arg, int x, int y, int *quit)
{
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    static Uint32 held; /* buttons pressed by "down" and not yet released: motion events carry them, as SDL's do (list-box drags) */
    int btn = arg[0] == 'R' ? SDL_BUTTON_RIGHT : arg[0] == 'M' ? SDL_BUTTON_MIDDLE : SDL_BUTTON_LEFT;
    if (!strcmp(cmd, "move")) {
        ev.type = SDL_MOUSEMOTION;
        ev.motion.state = held;
        ev.motion.x = x;
        ev.motion.y = y;
        video_virtual_mouse(x, y);
        SDL_PushEvent(&ev);
    } else if (!strcmp(cmd, "down") || !strcmp(cmd, "click") || !strcmp(cmd, "dclick")) {
        ev.type = SDL_MOUSEMOTION;
        ev.motion.x = x;
        ev.motion.y = y;
        video_virtual_mouse(x, y);
        SDL_PushEvent(&ev);
        for (int k = 0; k < (!strcmp(cmd, "dclick") ? 2 : 1); k++) { /* dclick = a double click: the second press carries clicks = 2 */
            ev.type = SDL_MOUSEBUTTONDOWN;
            ev.button.button = (Uint8)btn;
            ev.button.state = SDL_PRESSED;
            ev.button.clicks = (Uint8)(k + 1);
            ev.button.x = x;
            ev.button.y = y;
            SDL_PushEvent(&ev);
            if (!strcmp(cmd, "down"))
                held |= SDL_BUTTON(btn);
            else {
                ev.type = SDL_MOUSEBUTTONUP;
                ev.button.state = SDL_RELEASED;
                SDL_PushEvent(&ev);
            }
        }
    } else if (!strcmp(cmd, "up")) {
        held &= ~SDL_BUTTON(btn);
        ev.type = SDL_MOUSEBUTTONUP;
        ev.button.button = (Uint8)btn;
        ev.button.x = x;
        ev.button.y = y;
        video_virtual_mouse(x, y);
        SDL_PushEvent(&ev);
    } else if (!strcmp(cmd, "key")) {
        SDL_Keycode k = key_from_arg(arg);
        ev.type = SDL_KEYDOWN;
        ev.key.keysym.sym = k;
        ev.key.keysym.scancode = SDL_GetScancodeFromKey(k);
        ev.key.state = SDL_PRESSED;
        SDL_PushEvent(&ev);
        ev.type = SDL_KEYUP;
        ev.key.state = SDL_RELEASED;
        SDL_PushEvent(&ev);
    } else if (!strcmp(cmd, "keydown") || !strcmp(cmd, "keyup")) {
        SDL_Keycode k = key_from_arg(arg);
        ev.type = cmd[3] == 'd' ? SDL_KEYDOWN : SDL_KEYUP;
        ev.key.keysym.sym = k;
        ev.key.keysym.scancode = SDL_GetScancodeFromKey(k);
        ev.key.state = cmd[3] == 'd' ? SDL_PRESSED : SDL_RELEASED;
        SDL_PushEvent(&ev);
    } else if (!strcmp(cmd, "quit"))
        *quit = 1;
    else
        return 0;
    return 1;
}

static void input_pump(Uint32 t, int *quit)
{
    for (int i = 0; i < g_ninp; i++) {
        InputEv *e = &g_inp[i];
        if (e->done || (Sint32)(t - e->ms) < 0)
            continue;
        if (!strcmp(e->cmd, "shot"))
            continue; /* handled after drawing */
        e->done = 1;
        ev_push(e->cmd, e->arg, e->x, e->y, quit);
    }
}

static void input_shots(Uint32 t, SDL_Surface *scr)
{
    for (int i = 0; i < g_ninp; i++) {
        InputEv *e = &g_inp[i];
        if (e->done || strcmp(e->cmd, "shot") || (Sint32)(t - e->ms) < 0)
            continue;
        char path[512];
        snprintf(path, sizeof path, "%s/%s.bmp", g_shot_dir, e->arg);
        SDL_SaveBMP(scr, path);
        e->done = 1;
    }
}

/* test aid: --ctl, a synchronous driver on stdin / stdout for tools/uiflow (docs/testing/ui-flows.md).  Needs --turbo (virtual
 * clock: one frame = FARLAND_TURBO_STEP_MS, fully deterministic).  Commands, one per line, every reply line starts with "@ ":
 *   run N [emit]      run N frames (with emit: one state record per frame, then "@ done")
 *   state             one state record now (JSON, trace schema + the "p" probe object)
 *   click|down|up|move L|R X Y, key|keydown|keyup NAME   inject input (queued, consumed by the next frame)
 *   shot PATH         save the current screen as BMP
 *   textlog 0|1       record text / control rectangles ("texts", "rects" in "p")
 *   quit */
static int g_ctl, g_ctl_run, g_ctl_emit, g_opt_on;

static void ctl_state(Game *g, Uint32 now)
{
    char extra[64];
    snprintf(extra, sizeof extra, "\"opt\":%d", g_opt_on);
    char *j = trace_probe(g, now, extra);
    printf("@ %s\n", j);
    free(j);
    fflush(stdout);
}

/* called once per frame after drawing; reads commands until one starts a run */
static void ctl_frame(Game *g, SDL_Surface *scr, Uint32 now, int *quit)
{
    if (g_ctl_run > 0) {
        if (g_ctl_emit)
            ctl_state(g, now);
        if (--g_ctl_run > 0)
            return;
        printf("@ done\n");
        fflush(stdout);
    }
    char line[512];
    for (;;) {
        if (!fgets(line, sizeof line, stdin)) {
            *quit = 1;
            return;
        }
        char cmd[16] = "", a1[256] = "";
        int x = 0, y = 0, n = 0;
        if (sscanf(line, "%15s", cmd) < 1)
            continue;
        const char *rest = line + strlen(cmd);
        if (!strcmp(cmd, "run")) {
            char em[16] = "";
            sscanf(rest, "%d %15s", &n, em);
            g_ctl_run = n > 0 ? n : 1;
            g_ctl_emit = !strcmp(em, "emit");
            return;
        } else if (!strcmp(cmd, "state")) {
            ctl_state(g, now);
        } else if (!strcmp(cmd, "shot")) {
            while (*rest == ' ')
                rest++;
            snprintf(a1, sizeof a1, "%s", rest); /* the path may hold spaces: the rest of the line */
            a1[strcspn(a1, "\r\n")] = 0;
            SDL_SaveBMP(scr, a1);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "winshot")) { /* the composed window (needs --window WxH) */
            while (*rest == ' ')
                rest++;
            snprintf(a1, sizeof a1, "%s", rest);
            a1[strcspn(a1, "\r\n")] = 0;
            video_save_window(a1);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "window")) { /* window W H: resize (turns the 4:3 snap off) */
            sscanf(rest, "%d %d", &x, &y);
            video_set_window_size(x, y);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "resize") || !strcmp(cmd, "winsize")) { /* resize W H (a user-style resize, the snap applies) / winsize */
            int ww, wh;
            if (cmd[1] == 'e') {
                sscanf(rest, "%d %d", &x, &y);
                video_resize_like_user(x, y);
                SDL_PumpEvents();
            }
            video_window_size(&ww, &wh);
            printf("@ %d %d\n", ww, wh);
            fflush(stdout);
        } else if (!strcmp(cmd, "display")) { /* display KEEP FILTER BORDER (0/1, 0..2, 0/1) as the farland.cfg keys */
            int f = 0, b = 0;
            sscanf(rest, "%d %d %d", &n, &f, &b);
            video_set_display(n, f, b);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "textlog")) {
            sscanf(rest, "%d", &n);
            g_uilog_on = n;
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "click") || !strcmp(cmd, "dclick") || !strcmp(cmd, "down") || !strcmp(cmd, "up")) {
            sscanf(rest, "%255s %d %d", a1, &x, &y);
            ev_push(cmd, a1, x, y, quit);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "move")) {
            sscanf(rest, "%d %d", &x, &y);
            ev_push(cmd, "", x, y, quit);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "key") || !strcmp(cmd, "keydown") || !strcmp(cmd, "keyup")) {
            sscanf(rest, "%255s", a1);
            ev_push(cmd, a1, 0, 0, quit);
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "set")) { /* set SLOT FIELD VALUE: hp mp st x y f moved acted loot lootg p2 p3 e0..e3 id (then the idle pose is refreshed) */
            char fld[16] = "";
            int slot = -1, v = 0;
            sscanf(rest, "%d %15s %d", &slot, fld, &v);
            if (slot >= 0 && slot < MAX_UNITS && g->field.stage.units[slot].used) { /* no map needed: the unit table outlives it (town) */
                Unit *u = &g->field.stage.units[slot];
                if (!strcmp(fld, "hp")) u->hp = (int16_t)v;
                else if (!strcmp(fld, "mp")) u->mp = (int16_t)v;
                else if (!strcmp(fld, "st")) u->state = (int16_t)v;
                else if (!strcmp(fld, "x")) u->x = v;
                else if (!strcmp(fld, "y")) u->y = v;
                else if (!strcmp(fld, "f")) u->facing = (int16_t)v;
                else if (!strcmp(fld, "moved")) u->moved = v;
                else if (!strcmp(fld, "acted")) u->acted = v;
                else if (!strcmp(fld, "charged")) u->charged = v; /* unit +0x64 (ATTACK6, afterimages) */
                else if (!strcmp(fld, "loot")) u->loot_item = (int16_t)v; /* dropped item / gold on death (unit +0x1c / +0x1e) */
                else if (!strcmp(fld, "lootg")) u->loot_gold = (int16_t)v;
                else if (!strcmp(fld, "id")) u->id = (int16_t)v; /* who the record is (equip masks, names) */
                else if (!strcmp(fld, "p2")) u->pack[2] = (int16_t)v; /* the party's pack words 3 / 4 (loot / lootg are words 1 / 2) */
                else if (!strcmp(fld, "p3")) u->pack[3] = (int16_t)v;
                else if (fld[0] == 'e' && fld[1] >= '0' && fld[1] <= '3' && !fld[2]) u->equip[fld[1] - '0'] = (int16_t)v; /* worn slots */
                if (g->have_field)
                    unit_refresh(u, now);
                printf("@ ok\n");
            } else
                printf("@ err no such unit\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "cam")) { /* cam X Y: put the view at scroll X Y (clamped like the exe's 0x415395) */
            sscanf(rest, "%d %d", &x, &y);
            if (g->have_field && g->field.map) {
                map_clamp_scroll(g->field.map, &x, &y);
                g->field.scroll_x = x;
                g->field.scroll_y = y;
                printf("@ ok\n");
            } else
                printf("@ err no map\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "auto")) { /* auto 0|1: the --autobattle party player takes over the party (now and in later battles) */
            int on = 0;
            sscanf(rest, "%d", &on);
            g->autobattle = on;
            if (g->mode == 1)
                g->battle.auto_party = on;
            printf("@ ok\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "plan")) { /* plan SLOT: "@ P dx dy action tx ty face" of the --autobattle party player (test aid) */
            int slot = -1, o[6] = {0};
            sscanf(rest, "%d", &slot);
            if (battle_suggest(g, slot, o) == 0)
                printf("@ P %d %d %d %d %d %d\n", o[0], o[1], o[2], o[3], o[4], o[5]);
            else
                printf("@ err no plan\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "tile")) { /* screen centre of tile X Y: "@ T sx sy" (sy = -9999 when there is no map) */
            sscanf(rest, "%d %d", &x, &y);
            int wx = 0, wy = -9999;
            if (g->have_field && g->field.map)
                map_tile_world(g->field.map, x, y, &wx, &wy);
            printf("@ T %d %d\n", wx - g->field.scroll_x, wy == -9999 ? wy : wy - g->field.scroll_y);
            fflush(stdout);
        } else if (!strcmp(cmd, "dump")) { /* dump: vars, stock and the party records' moved / acted / pack / worn slots (test aid) */
            printf("@ vars");
            for (int k = 0; k < 26; k++)
                printf(" %d", g->vars[k]);
            printf(" inv");
            for (int k = 0; k < 80; k++)
                if (g->inv[k].item)
                    printf(" %d:%d", g->inv[k].item, g->inv[k].count);
            printf(" units");
            for (int k = 0; k < 10; k++) {
                const Unit *u = &g->field.stage.units[k];
                if (u->used)
                    printf(" %d:%d/%d/%d/%d,%d,%d,%d/%d,%d,%d,%d", k, u->id, u->moved, u->acted, u->pack[0], u->pack[1], u->pack[2], u->pack[3],
                           u->equip[0], u->equip[1], u->equip[2], u->equip[3]);
            }
            printf("\n");
            fflush(stdout);
        } else if (!strcmp(cmd, "hook")) { /* hook LABEL: run a battle hook label now, as the exe's 0x40c0f0 (event, label) */
            sscanf(rest, "%47s", a1);
            char *colon = strchr(a1, ':'); /* EV:LABEL runs another event's label (FS2: leaves the town map first) */
            if (colon) {
                *colon = 0;
                printf("@ %d\n", g->game == 2 ? fs2_test_run(g, atoi(a1), colon + 1) : game_run_event(g, atoi(a1), colon + 1) == 0);
            } else
                printf("@ %d\n", game_hook(g, a1));
            fflush(stdout);
        } else if (!strcmp(cmd, "quit")) {
            *quit = 1;
            return;
        } else {
            printf("@ err unknown command\n");
            fflush(stdout);
        }
    }
}

static int g_play, g_autobattle, g_load = -1, g_save_at_start = -1, g_endturn;
static const char *g_hook_label; /* --hook LABEL: run that script label (a battle hook) once in the first stable player phase */
static int g_force_win, g_force_lose, g_end_turn_once; /* test aids for tools/origtrace cross-verification (docs/archive/verify) */
static int g_ffwd; /* test aid: --ffwd N fast-forwards (like Ctrl) while the script pc < N */
static Config g_cfg;
static int g_see_flag;
static OptionsScreen *g_opt; /* F11 options screen */
static void update_cursor(Game *g, Uint32 now);
static int g_qdlg, g_qfocus, g_qpressed = -1; /* the 結束遊戲 question box (quit_dlg_open) */

/* The mouse cursor of the moment (FS.EXE's own: docs/engine/system-ui.md "Mouse cursors"): battle map cursors come from
 * battle.c, the script's click-wait hourglass blinks between two arrows every 600 ms (0x41165b), Windows dialogs and
 * menus (options, roster, shops, save list) keep the system arrow, script mode shows the system "busy" arrow
 * (0x7f81, as captured from the original); the FS2 town map sets its own. */
static void update_cursor(Game *g, Uint32 now)
{
    Uint32 saved = ui_saved_since(g->ui_screen);
    int fs2b = 0, fs2c = g->game == 2 && fs2_town_active(g) ? fs2_modal_cursor(now, &fs2b) : -1;
    if (g_qdlg) /* the 結束遊戲 question is a Windows message box over whatever runs: the system arrow (owner report: the script's
                 * click-wait arrow stayed while it was up) */
        cursor_set(CUR_SYSTEM);
    else if (saved) /* the "saved" message is a modal wait, not a window */
        cursor_set(((now - saved) / 600) & 1 ? CUR_WAIT_B : CUR_WAIT_A);
    else if (g_opt || g->ui_screen)
        cursor_set(CUR_SYSTEM);
    else if (fs2c == FS2_CUR_SYSTEM) /* FS2 confirm / EXP split dialogs, also over the battle map */
        cursor_set(CUR_SYSTEM);
    else if (fs2c == FS2_CUR_WAIT)
        cursor_set(fs2b ? CUR_WAIT_B : CUR_WAIT_A);
    else if (g->mode == 1)
        cursor_set(battle_cursor(g));
    else if (g->game == 2 && fs2_town_active(g))
        return;
    else if (g->wait == WAIT_CLICK)
        cursor_set(((now - g->click_since) / 600) & 1 ? CUR_WAIT_B : CUR_WAIT_A);
    else
        cursor_set(CUR_BUSY);
}

static int g_win_w, g_win_h; /* --window WxH (test aid) */
static int g_cur_bgm_device = -1;
static int g_launch; /* --launch: show the launch settings dialog even with arguments */
static int g_shift_start; /* Shift held at launch (0x4298e7 GetAsyncKeyState(VK_SHIFT)); consumed by the first title */

/* Apply settings live (options screen callback and at startup). */
static void apply_cfg(const Config *c, void *ud)
{
    (void)ud;
    audio_set_master_volume(c->master_volume / 100.f);
    audio_set_bgm_volume(c->music == MUSIC_OFF ? 0.f : c->bgm_volume / 100.f); /* off = muted: the BGM keeps its timing */
    audio_set_voice_volume(c->voice_volume / 100.f);
    audio_set_sfx_volume(c->sfx ? c->sfx_volume / 100.f : 0.f);
    weather_set_disabled(c->disable_effect_anim);
    battle_set_zoom_enabled(!c->disable_zoom);
    battle_set_exp_double(c->exp_double);
    text_set_hero_leon(c->game != 2 && c->hero_leon);
    game_set_quick_save(c->quick_save);
    field_set_see(c->game == 2, c->see_through);
    video_set_fullscreen(c->fullscreen);
    video_set_display(c->keep_aspect, c->scale_filter, c->border);
    video_set_scale(c->window_scale);
    cursor_set_scale(c->cursor_scale);
    /* hot switch: CD-DA <-> MIDI takes effect at once; the BGM that is playing starts again on the new device */
    int dev = c->music == MUSIC_CD && c->cd_image[0] ? MUSIC_CD : MUSIC_MIDI;
    if (dev != g_cur_bgm_device) {
        int first = g_cur_bgm_device < 0, was = audio_bgm_playing();
        g_cur_bgm_device = dev;
        if (!first)
            audio_stop_bgm();
        if (audio_set_cd_image(dev == MUSIC_CD ? c->cd_image : NULL) != 0 && dev == MUSIC_CD)
            audio_set_cd_image(NULL);
        if (!first && was)
            audio_restart_bgm();
    }
}


/* test aids (--force-win, --end-turn-once): the first stable player phase with --force-win kills every enemy-side unit and
 * ends the battle as a victory (the original side does the same through its unit table); --end-turn-once presses
 * F10 + Enter in the next stable player phase and quits once the following player phase has been reached. */
static void test_battle_driver(Game *g)
{
    static int fw_done, et_stage, et_wait, et_turn, hk_stage;
    if (g_hook_label && g->mode == 1 && g->have_field && !g->ui_screen && hk_stage == 0) {
        Battle *hb = &g->battle;
        int hs = hb->state == BS_PLAYER && !hb->dlg && !hb->pop;
        if (hs && ++et_wait > 90) {
            et_wait = 0;
            hk_stage = game_hook(g, g_hook_label) ? 1 : 2;
            if (hk_stage == 2)
                g_quit = 1;
        } else if (!hs)
            et_wait = 0;
        return;
    }
    if (g_hook_label && hk_stage == 1 && g->mode == 1) { /* the hook ended and handed back to the battle */
        if (++et_wait > 120)
            g_quit = 1;
        return;
    }
    if (!(g_force_win || g_force_lose || g_end_turn_once) || g->mode != 1 || !g->have_field || g->ui_screen)
        return;
    Battle *b = &g->battle;
    int stable = b->state == BS_PLAYER && !b->dlg && !b->pop;
    if (g_force_win && !fw_done) {
        if (stable && ++et_wait > 90) {
            fw_done = 1;
            et_wait = 0;
            for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
                Unit *u = &g->field.stage.units[k];
                if (u->used && u->mode != 1 && u->mode != 7)
                    u->hp = 0;
            }
            b->result = 1;
            b->state = BS_DONE;
        } else if (!stable)
            et_wait = 0;
        return;
    }
    if (g_force_lose && !fw_done) { /* V26: every party unit dead, the battle ends as a defeat (GAMEOVER label of EVENT99) */
        if (stable && ++et_wait > 90) {
            fw_done = 1;
            et_wait = 0;
            for (int k = 0; k < PARTY_SLOTS; k++) {
                Unit *u = &g->field.stage.units[k];
                if (u->used) {
                    u->hp = 0;
                    u->state = ST_DEAD;
                }
            }
            b->result = -1;
            b->state = BS_DONE;
        } else if (!stable)
            et_wait = 0;
        return;
    }
    if (!g_end_turn_once)
        return;
    SDL_Event ev;
    memset(&ev, 0, sizeof ev);
    if (et_stage == 0) {
        if (stable && ++et_wait > 90) {
            ev.type = SDL_KEYDOWN;
            ev.key.keysym.sym = SDLK_F10;
            ev.key.keysym.scancode = SDL_GetScancodeFromKey(SDLK_F10);
            SDL_PushEvent(&ev);
            et_stage = 1;
            et_wait = 0;
            et_turn = b->turn;
        } else if (!stable)
            et_wait = 0;
    } else if (et_stage == 1) {
        if (b->dlg && ++et_wait > 10) {
            ev.type = SDL_KEYDOWN;
            ev.key.keysym.sym = SDLK_RETURN;
            ev.key.keysym.scancode = SDL_GetScancodeFromKey(SDLK_RETURN);
            SDL_PushEvent(&ev);
            et_stage = 2;
            et_wait = 0;
        }
    } else if (et_stage == 2) {
        if (stable && b->turn > et_turn) {
            if (++et_wait > 120)
                g_quit = 1;
        } else if (b->state == BS_DONE)
            g_quit = 1;
    }
}

/* 結束遊戲 (F12, Alt+F4, the system menu, the window's close box): the original asks first, FS1 「您確定要結束嗎？」, FS2
 * 「您確定要結束遊戲嗎？」, with 否(N) focused (captured on both originals). The game stands still while it is up. */
static void quit_dlg_open(void)
{
    g_qdlg = 1;
    g_qfocus = 1;
    g_qpressed = -1;
}

static void quit_dlg_answer(int yes)
{
    g_qdlg = 0;
    g_qpressed = -1;
    if (yes)
        g_quit = 1;
}

static int quit_dlg_hit(int x, int y)
{
    for (int k = 0; k < 2; k++) {
        SDL_Rect r = w95_dialog_button(k);
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h)
            return k;
    }
    return -1;
}

/* the events while the box is up (the same keys as the end-turn question) */
static void quit_dlg_event(const SDL_Event *e)
{
    if (e->type == SDL_KEYDOWN) {
        SDL_Keycode k = e->key.keysym.sym;
        if (k == SDLK_y || ((k == SDLK_RETURN || k == SDLK_SPACE) && g_qfocus == 0))
            quit_dlg_answer(1);
        else if (k == SDLK_n || k == SDLK_ESCAPE || ((k == SDLK_RETURN || k == SDLK_SPACE) && g_qfocus == 1))
            quit_dlg_answer(0);
        else if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_TAB)
            g_qfocus ^= 1;
    } else if (e->type == SDL_MOUSEBUTTONDOWN && e->button.button == SDL_BUTTON_LEFT) {
        g_qpressed = quit_dlg_hit(e->button.x, e->button.y);
    } else if (e->type == SDL_MOUSEBUTTONUP && e->button.button == SDL_BUTTON_LEFT && g_qpressed >= 0) {
        int k = g_qpressed;
        g_qpressed = -1;
        if (quit_dlg_hit(e->button.x, e->button.y) == k)
            quit_dlg_answer(k == 0);
    }
}

/* --prof: per-phase wall-clock split of the main loop (0 update, 1 draw, 2 trace, 3 overlays, 4 present, 5 audio) */
static int g_prof;
static int g_max_battles; /* --max-battles N: stop after N finished battles (smoke tier) */
static int g_ro_data;     /* --ro-data: data dir read-only, saves in a per-run temp dir (tools/regress.py) */
static Uint64 g_prof_t, g_prof_acc[8];
#define PROF_LAP(i) do { if (g_prof) { Uint64 n_ = SDL_GetPerformanceCounter(); g_prof_acc[i] += n_ - g_prof_t; g_prof_t = n_; } } while (0)

/* --ro-data: the game dir is only ever read.  SAVE/* is copied once into a fresh per-run temp dir (the original files stay
 * visible to the game, as in a full data copy) and every save / load / COMPLETE.FLG path is pointed there.  FARLAND_SAVE_DIR
 * names that temp dir when set (tools/regress.py gives each run its own); otherwise a unique one under $TEMP is made. */
static void ro_mkdir(const char *path)
{
    char b[1200];
    snprintf(b, sizeof b, "%s", path);
    for (char *p = b + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            u8_mkdir(b);
            *p = '/';
        }
    u8_mkdir(b);
}

static int ro_data_setup(void)
{
    char tmp[1024], sav[1100], dst[1200], rel[64];
    const char *e = getenv("FARLAND_SAVE_DIR");
    if (e && e[0])
        snprintf(tmp, sizeof tmp, "%s", e);
    else {
        const char *t = getenv("TEMP");
        snprintf(tmp, sizeof tmp, "%s/farland_ro_%u", t && t[0] ? t : ".", (unsigned)SDL_GetPerformanceCounter());
    }
    for (char *p = tmp; *p; p++)
        if (*p == '\\')
            *p = '/';
    if (res_path_in_data(tmp)) {
        fprintf(stderr, "ro-data: save dir %s is inside the data dir\n", tmp);
        return -1;
    }
    snprintf(sav, sizeof sav, "%s/SAVE", tmp);
    ro_mkdir(sav);
    /* seed with the data dir's own saves (<= 32 slots of ~5 KB, plus COMPLETE.FLG) */
    for (int i = -1; i < 32; i++) {
        size_t n = 0;
        if (i < 0)
            snprintf(rel, sizeof rel, "SAVE/COMPLETE.FLG");
        else
            snprintf(rel, sizeof rel, "SAVE/SAVE%02d.DAT", i);
        uint8_t *d = res_load(rel, &n);
        if (!d)
            continue;
        if (i < 0)
            snprintf(dst, sizeof dst, "%s/COMPLETE.FLG", sav);
        else
            snprintf(dst, sizeof dst, "%s/SAVE%02d.DAT", sav, i);
        FILE *fo = u8_fopen(dst, "wb");
        if (fo) {
            fwrite(d, 1, n, fo);
            fclose(fo);
        }
        free(d);
    }
    res_set_save_overlay(sav);
    save_set_root(tmp); /* COMPLETE.FLG etc: <tmp>/SAVE/... */
    SDL_setenv("FARLAND_SAVE_DIR", sav, 1);
    return 0;
}

/* One SDL event through the game: the quit box, options, modal screens, the FS2 town and the battle / script input
 * (the body of the event loop of run_event; --selftest-input drives the same function). */
static void dispatch_event(Game *g_, SDL_Event e)
{
    video_map_event(&e);
    Uint32 tnow = SDL_GetTicks();
    if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) &&
        (e.key.keysym.sym == SDLK_LSHIFT || e.key.keysym.sym == SDLK_RSHIFT))
        battle_set_shift(g_, e.type == SDL_KEYDOWN); /* map drag mode */
    if (g_qdlg) {
        if (e.type == SDL_QUIT)
            g_quit = 1; /* a second close request while the box is up: no second box */
        else
            quit_dlg_event(&e);
        return;
    }
    if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F12)) {
        quit_dlg_open();
        return;
    }
    if (g_opt && e.type != SDL_QUIT) {
        options_event(g_opt, &e);
        return;
    }
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F11 && !g_->ui_screen) {
        g_opt = options_open(&g_cfg, config_default_path(), apply_cfg, NULL);
        return;
    }
    if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F4 && !g_->ui_screen) {
        g_cfg.fullscreen = !g_cfg.fullscreen;
        apply_cfg(&g_cfg, NULL);
        return;
    }
    if (g_cfg.swap_mouse && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)) {
        if (e.button.button == SDL_BUTTON_LEFT)
            e.button.button = SDL_BUTTON_RIGHT;
        else if (e.button.button == SDL_BUTTON_RIGHT)
            e.button.button = SDL_BUTTON_LEFT;
    }
    if (g_->ui_screen && e.type != SDL_QUIT) {
        ui_event(g_->ui_screen, g_, &e);
        return;
    }
    if (g_->game == 2 && fs2_town_active(g_) && fs2_town_event(g_, &e))
        return;
    if (e.type == SDL_KEYDOWN && g_->mode == 1 && g_->battle.state == BS_PLAYER) {
        SDL_Keycode fk = e.key.keysym.sym;
        if (fk == SDLK_F2) {
            game_open_ui(g_, UIK_ROSTER, NULL, 0);
            return;
        }
        if (fk == SDLK_F5) {
            game_open_ui(g_, UIK_SAVE, NULL, 0);
            return;
        }
        if (fk == SDLK_F1) {
            game_open_ui(g_, UIK_LOAD, NULL, 0);
            return;
        }
        if (game_quick_key(g_, fk))
            return;
    }
    if (e.type == SDL_QUIT)
        g_quit = 1;
    else if (e.type == SDL_KEYDOWN) {
        SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_F12) /* FS.EXE: 結束遊戲 = F12 / Alt+F4; Esc only closes the front dialog (accelerator 106) */
            g_quit = 1;
        else if (g_->mode == 1)
            battle_key(g_, k, tnow);
        else
            game_click(g_); /* any key advances dialogue */
    } else if (e.type == SDL_MOUSEBUTTONDOWN) {
        if (g_->mode == 1)
            battle_mouse(g_, e.button.x, e.button.y, e.button.button, tnow);
        else if (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)
            game_click(g_);
    } else if (e.type == SDL_MOUSEBUTTONUP && g_->mode == 1) {
        battle_mouse_up(g_, e.button.x, e.button.y, e.button.button, tnow);
    } else if (e.type == SDL_MOUSEMOTION && g_->mode == 1) {
        battle_motion(g_, e.motion.x, e.motion.y);
    }
}

static void run_event(int game_no, int event_no, const char *label, int autoplay, const char *shots_dir,
                      int shots_ms, int max_ms)
{
    static Game g;
    game_init(&g, game_no);
    g.autoplay = autoplay;
    g.chain = g_play;
    g.autobattle = g_autobattle;
    if (event_no < 0) {
        /* title: TITLE.BMP with the load / new game / quit dialog (system-ui 2.2) */
        SDL_Surface *raw = video_load_bmp("BMP/TITLE.BMP");
        if (raw) {
            g.picture = video_to_argb(raw, -1);
            SDL_SetSurfaceBlendMode(g.picture, SDL_BLENDMODE_NONE);
            SDL_FreeSurface(raw);
        }
        g.brightness = g.fade_to = 256;
        palfx_reset(0); /* the title picture is shown as it is */
        g.finished = 1; /* no script until a choice is made */
        /* FS2 with CompleteFlag set and Shift held at start: the episode chooser (dialog 0x7c) comes first; OK starts that
         * episode (RunEvent(N, "fraud")), Cancel goes on to the title */
        int ep_menu = game_no == 2 && g_shift_start && save_complete_flag(0);
        g_shift_start = 0;
        game_open_ui(&g, ep_menu ? UIK_EPISODE : UIK_TITLE, NULL, 0);
    } else if (g_load >= 0) {
        if (game_load(&g, g_load) != 0) {
            fprintf(stderr, "cannot load save slot %d\n", g_load);
            return;
        }
        event_no = g.event_no;
    } else {
        /* FS2 episode N>=2 `begin` does Flag[0] += 1 (episode 1 relies on event 0 having set 1), so start from N-1: the town hub then uses EVENT<N>'s labels
         * (as in a chained run) instead of falling back to EVENT01's. */
        if (game_no == 2 && event_no > 1 && strcmp(label, "begin") == 0)
            fs2_preset_chain_start();
        if (game_no == 2 && event_no > 0 && strcmp(label, "begin") == 0)
            g.vars[0] = (int16_t)(event_no > 1 ? event_no - 1 : 1); /* event 0 sets Flag[0]=1 */
        if (game_no == 2 && event_no > 0 && strcmp(label, "begin") == 0) {
            /* the party (stage 1 units 1,2) is loaded by event00 and persists; a direct start has none */
            g.field.script_mode = 1;
            if (field_load(&g.field, 8, 1) == 0)
                g.have_field = 1;
        }
        if (game_run_event(&g, event_no, label) != 0)
            return;
        if (g_save_at_start >= 0) { /* test aid (tools/origtrace): original-format save of this event's start, then quit */
            int r = game_save(&g, g_save_at_start);
            fprintf(stderr, "save-at-start slot %d event %d: %s\n", g_save_at_start, event_no, r == 0 ? "ok" : "failed");
            return;
        }
    }
    SDL_Surface *scr = video_screen();
    Uint32 t0 = SDL_GetTicks(), next_shot = t0;
    int shot_no = 0, nbattles = 0, prev_mode = g.mode;
    static int fm_on;
    fm_on = SDL_getenv("FARLAND_FRAMEMS") != NULL;
    int test_ep_done = 0; /* test aid FS2_TEST_EP=N: after 1.5 s in the episode chooser press Down N-1 times, then Enter */
    while (!g_quit) {
        SDL_Event e;
        PROF_LAP(6);
        if (g_ninp) {
            int q = 0;
            input_pump(SDL_GetTicks() - t0, &q);
            if (q)
                g_quit = 1;
        }
        if (!test_ep_done && g.ui_screen && g.ui_kind == UIK_EPISODE && SDL_getenv("FS2_TEST_EP") &&
            SDL_GetTicks() - t0 > 1500) {
            test_ep_done = 1;
            for (int i = 0; i < atoi(SDL_getenv("FS2_TEST_EP")) - 1; i++) {
                SDL_Event k = {0};
                k.type = SDL_KEYDOWN;
                k.key.keysym.sym = SDLK_DOWN;
                SDL_PushEvent(&k);
            }
            SDL_Event k = {0};
            k.type = SDL_KEYDOWN;
            k.key.keysym.sym = SDLK_RETURN;
            SDL_PushEvent(&k);
        }
        while (SDL_PollEvent(&e)) {
            dispatch_event(&g, e);
        }
        Uint32 now = SDL_GetTicks();
        if (g.game == 2)
            fs2_test_tick(&g, now);
        const Uint8 *ks = SDL_GetKeyboardState(NULL);
        g.fast = ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_RCTRL] || (g_ffwd && g.script && g.pc < g_ffwd);
        if (g_opt) {
            int r = 0;
            options_update(g_opt, now);
            if (options_done(g_opt, &r)) {
                options_close(g_opt);
                g_opt = NULL;
            }
        } else if (!g_qdlg) {
            game_update(&g, now);
        }
        Uint32 fm_a = SDL_GetTicks();
        PROF_LAP(0);
        if (g_max_battles) { /* a battle was finished by game_update (mode 1 -> 0 with BS_DONE; battle hooks also leave mode 1 but not in BS_DONE) */
            if (prev_mode == 1 && g.mode != 1 && g.battle.state == BS_DONE && ++nbattles >= g_max_battles) {
                fprintf(stderr, "event %d: max-battles %d reached (%u ms)\n", event_no, nbattles, now - t0);
                break;
            }
            prev_mode = g.mode;
        }
        test_battle_driver(&g);
        Uint32 fm_b = SDL_GetTicks();
        if (farland_nodraw) {
            /* soak mode: nothing is rendered.  The scene player is advanced by game_update (WAIT_SCENE); the palette fade
             * (palfx_tick) and field_draw's weather / highlight state still run; everything else in game_draw is pure
             * drawing (checked identical by tools/regress.py --verify-nodraw: every frame of the state trace). */
            if (!g.scene) {
                palfx_tick(now);
                if (!g.blank && !g.picture && g.have_field)
                    field_draw(&g.field, scr, now); /* returns after its state updates (weather palette flashes) */
            }
        } else {
            update_cursor(&g, now);
            if (g_uilog_on)
                uilog_reset();
            game_draw(&g, scr, now);
            g_opt_on = g_opt != NULL;
        }
        Uint32 fm_c = SDL_GetTicks();
        PROF_LAP(1);
        trace_frame(&g, now);
        PROF_LAP(2);
        if (g_opt)
            options_draw(g_opt, scr, now);
        if (g_qdlg && !farland_nodraw)
            w95_dialog_draw(scr, UI_D_CONFIRM, g.game == 2 ? UI_D_QUIT_FS2 : UI_D_QUIT, g_qfocus, g_qpressed);
        if (g_ninp)
            input_shots(now - t0, scr);
        {   /* test aid FARLAND_FRAMEMS=1: frame time statistics (ms per frame, once a second) */
            static Uint32 fm_t0, fm_n, fm_max, fm_last;
            if (fm_on) {
                Uint32 tn = SDL_GetTicks();
                if (fm_last) {
                    Uint32 d = tn - fm_last;
                    fm_n++;
                    if (d > fm_max)
                        fm_max = d;
                }
                fm_last = tn;
                if (tn - fm_t0 >= 1000) {
                    fprintf(stderr, "frames %u in %u ms, max frame %u ms\n", fm_n, tn - fm_t0, fm_max);
                    fm_t0 = tn;
                    fm_n = fm_max = 0;
                }
            }
        }
        PROF_LAP(3);
        Uint32 fm_d = SDL_GetTicks();
        if (g_dl_on)
            dl_frame(now);
        video_present(g.scene ? 256 : g.brightness); /* scenes fade themselves */
        Uint32 fm_e = SDL_GetTicks();
        PROF_LAP(4);
        audio_update();
        PROF_LAP(5);
        if (fm_on && SDL_GetTicks() - fm_a > 60)
            fprintf(stderr, "slow frame: update %u draw %u present %u audio %u (ms)\n", fm_b - fm_a, fm_c - fm_b, fm_e - fm_d, SDL_GetTicks() - fm_e);
        farland_clock_advance(FARLAND_TURBO_STEP_MS); /* turbo: one fixed frame per iteration */
        if (g_ctl) {
            int q = 0;
            ctl_frame(&g, scr, farland_ticks(), &q);
            if (q)
                g_quit = 1;
        }
        if (shots_dir && (Sint32)(now - next_shot) >= 0 && (SDL_getenv("FS2_SHOT_FROM") && now - t0 < (Uint32)atoi(SDL_getenv("FS2_SHOT_FROM")))) {
            next_shot = now + (Uint32)shots_ms;
            shot_no++; /* test aid FS2_SHOT_FROM=ms: frames before that time are not written (numbering continues) */
        } else if (shots_dir && (Sint32)(now - next_shot) >= 0) {
            char path[512];
            snprintf(path, sizeof(path), "%s/ev_%04d.bmp", shots_dir, shot_no++);
            /* bake brightness into the saved frame; scenes fade themselves (video_present gets 256), so the script
             * brightness left by the FADE_OUT before STAFF_ROLL must not black out the scene frames */
            if (g.brightness < 256 && !g.scene) {
                SDL_Surface *tmp = SDL_ConvertSurface(scr, scr->format, 0);
                SDL_Surface *black = SDL_CreateRGBSurfaceWithFormat(0, scr->w, scr->h, 32, SDL_PIXELFORMAT_ARGB8888);
                SDL_FillRect(black, NULL, SDL_MapRGBA(black->format, 0, 0, 0, (Uint8)(255 - SDL_min(255, g.brightness))));
                SDL_SetSurfaceBlendMode(black, SDL_BLENDMODE_BLEND);
                SDL_BlitSurface(black, NULL, tmp, NULL);
                SDL_SaveBMP(tmp, path);
                SDL_FreeSurface(black);
                SDL_FreeSurface(tmp);
            } else {
                SDL_SaveBMP(scr, path);
            }
            if (g_pshot) { /* --present-shot with --shots: the composed window too, as ev_NNNN_win.bmp */
                snprintf(path, sizeof(path), "%s/ev_%04d_win.bmp", shots_dir, shot_no - 1);
                video_save_window(path);
            }
            next_shot = now + (Uint32)shots_ms;
        }
        if (g.quit_request) {
            g_quit = 1;
            break;
        }
        if (g_endturn) { /* test aid --end-turn: F10 + Enter in the first stable player phase, quit in the next one */
            static Uint32 pp_since, key_at;
            static int pressed, turn0;
            if (g.mode == 1 && g.battle.state == BS_PLAYER && !g.ui_screen) {
                if (!pp_since) {
                    pp_since = now ? now : 1;
                    if (!pressed)
                        turn0 = g.battle.turn;
                }
                if (!pressed && now - pp_since > 1500) {
                    pressed = 1;
                    key_at = now;
                    SDL_Event k = {0};
                    k.type = SDL_KEYDOWN;
                    k.key.keysym.sym = SDLK_F10;
                    SDL_PushEvent(&k);
                } else if (pressed == 1 && now - key_at > 300) {
                    pressed = 2;
                    SDL_Event k = {0};
                    k.type = SDL_KEYDOWN;
                    k.key.keysym.sym = SDLK_RETURN;
                    SDL_PushEvent(&k);
                } else if (pressed == 2 && g.battle.turn > turn0 && now - pp_since > 1500) {
                    fprintf(stderr, "end-turn test: turn %d reached\n", g.battle.turn);
                    break;
                }
            } else
                pp_since = 0;
        }
        if (g.finished && !g.ui_screen) {
            fprintf(stderr, "event %d finished: %s (%u ms)\n", event_no, g.status, now - t0);
            break;
        }
        if (max_ms > 0 && now - t0 > (Uint32)max_ms) {
            fprintf(stderr, "event %d: time limit at pc=%d wait=%d\n", event_no, g.pc, g.wait);
            break;
        }
    }
    if (g_prof) {
        const char *nm[] = {"update+events", "draw", "trace", "overlay/shots", "present", "audio", "loop-head"};
        double f = 1000.0 / (double)SDL_GetPerformanceFrequency();
        for (int i = 0; i < 7; i++)
            fprintf(stderr, "[prof] %-14s %9.1f ms\n", nm[i], g_prof_acc[i] * f);
    }
    game_shutdown(&g);
}

/* ---- --selftest-input host: the sweep (selftest_input.c) drives the very same event dispatch and frame order as run_event ---- */
static int g_selftest_input;

void st_frame(Game *g)
{
    SDL_Surface *scr = video_screen();
    SDL_Event e;
    while (SDL_PollEvent(&e))
        dispatch_event(g, e);
    Uint32 now = SDL_GetTicks();
    if (g_opt) {
        int r = 0;
        options_update(g_opt, now);
        if (options_done(g_opt, &r)) {
            options_close(g_opt);
            g_opt = NULL;
        }
    } else if (!g_qdlg)
        game_update(g, now);
    update_cursor(g, now);
    bui_test_clear();
    game_draw(g, scr, now);
    if (g_opt)
        options_draw(g_opt, scr, now);
    if (g_qdlg)
        w95_dialog_draw(scr, UI_D_CONFIRM, g->game == 2 ? UI_D_QUIT_FS2 : UI_D_QUIT, g_qfocus, g_qpressed);
    farland_clock_advance(FARLAND_TURBO_STEP_MS);
}

void st_mouse(const char *cmd, int x, int y)
{
    int q = 0;
    ev_push(cmd, "L", x, y, &q);
}

void st_key(SDL_Keycode k)
{
    int q = 0;
    ev_push("key", SDL_GetKeyName(k), 0, 0, &q);
}

unsigned st_host_sig(void) { return (unsigned)(g_qdlg * 1 + g_qfocus * 2 + (g_qpressed + 1) * 4 + (g_opt != NULL) * 16 + g_quit * 32); }
int st_quit_flag(void) { return g_quit; }
void st_quit_reset(void)
{
    g_quit = 0;
    g_qdlg = 0;
    g_qpressed = -1;
}
void st_opt_open(void)
{
    if (!g_opt)
        g_opt = options_open(&g_cfg, NULL, apply_cfg, NULL);
}
int st_opt_is_open(void) { return g_opt != NULL; }
int st_qdlg_is_open(void) { return g_qdlg; }

static void pump(void)
{
    farland_clock_advance(FARLAND_TURBO_STEP_MS);
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        video_map_event(&e);
        if (e.type == SDL_QUIT)
            g_quit = 1;
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_F12)
            g_quit = 1;
    }
}

/* Fade in a full-screen image, hold, fade out. */
static void show_image(const char *relpath, int hold_ms)
{
    SDL_Surface *raw = video_load_bmp(relpath);
    if (!raw) {
        fprintf(stderr, "cannot load %s: %s\n", relpath, SDL_GetError());
        return;
    }
    SDL_Surface *img = video_to_argb(raw, -1);
    SDL_FreeSurface(raw);
    SDL_Surface *scr = video_screen();
    SDL_FillRect(scr, NULL, 0xFF000000);
    SDL_Rect dst = {(SCREEN_W - img->w) / 2, (SCREEN_H - img->h) / 2, 0, 0};
    SDL_SetSurfaceBlendMode(img, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(img, NULL, scr, &dst);
    SDL_FreeSurface(img);

    const int fade_ms = 500;
    Uint32 t0 = SDL_GetTicks();
    for (;;) {
        pump();
        if (g_quit)
            return;
        Uint32 t = SDL_GetTicks() - t0;
        int b;
        if (t < (Uint32)fade_ms)
            b = (int)(t * 256 / fade_ms);
        else if (t < (Uint32)(fade_ms + hold_ms))
            b = 256;
        else if (t < (Uint32)(2 * fade_ms + hold_ms))
            b = 256 - (int)((t - fade_ms - hold_ms) * 256 / fade_ms);
        else
            break;
        video_present(b);
        if (g_shot && b == 256) {
            video_save(g_shot);
            if (g_pshot)
                video_save_window(g_pshot);
            g_quit = 1;
            return;
        }
    }
}

static void run_stage_viewer(int map_no, int stage_no)
{
    Field f;
    if (SDL_getenv("FARLAND_STAGE_FRAMES")) { /* test aid: the animated maps need the palette state (flashes, keyed bg sheets) */
        palfx_on = 1;
        palfx_reset(0);
    }
    if (field_load(&f, map_no, stage_no) != 0)
        return;
    fprintf(stderr, "map %02d: %dx%d, %d sheets, %d cells, world %dx%d, %d units\n", map_no, f.map->w, f.map->h,
            f.map->nsheets, f.map->ncells, f.map->world_w, f.map->world_h, f.stage.nunits);
    SDL_Surface *scr = video_screen();
    int dragging = 0;
    /* test aid: FARLAND_STAGE_FRAMES=N draws N frames 50 ms of virtual time apart before the --shot (animated backgrounds) */
    const char *nf_env = SDL_getenv("FARLAND_STAGE_FRAMES");
    int nframes = nf_env ? atoi(nf_env) : 1, frame = 0;
    const char *sc_env = SDL_getenv("FARLAND_STAGE_SCROLL"); /* test aid: "x,y" = the camera (a script LOAD_MAP starts at 0,0) */
    if (sc_env) {
        int sx = 0, sy = 0;
        if (sscanf(sc_env, "%d,%d", &sx, &sy) == 2) {
            f.scroll_x = sx;
            f.scroll_y = sy;
        }
    }
    const char *every = SDL_getenv("FARLAND_STAGE_EVERY"); /* test aid: write every frame as <prefix>_NNN.bmp */
    Uint32 t0 = SDL_GetTicks();

    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            video_map_event(&e);
            if (e.type == SDL_QUIT)
                g_quit = 1;
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
                g_quit = 1;
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
                dragging = 1;
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT)
                dragging = 0;
            else if (e.type == SDL_MOUSEMOTION && dragging) {
                f.scroll_x -= e.motion.xrel;
                f.scroll_y -= e.motion.yrel;
            }
        }
        const Uint8 *ks = SDL_GetKeyboardState(NULL);
        int sp = 8;
        if (ks[SDL_SCANCODE_LEFT]) f.scroll_x -= sp;
        if (ks[SDL_SCANCODE_RIGHT]) f.scroll_x += sp;
        if (ks[SDL_SCANCODE_UP]) f.scroll_y -= sp;
        if (ks[SDL_SCANCODE_DOWN]) f.scroll_y += sp;
        map_clamp_scroll(f.map, &f.scroll_x, &f.scroll_y);

        Uint32 now = nf_env ? t0 + 50u * (Uint32)frame : SDL_GetTicks();
        field_update(&f, now);
        SDL_FillRect(scr, NULL, 0xFF000000);
        field_draw(&f, scr, now);
        video_present(256);
        farland_clock_advance(FARLAND_TURBO_STEP_MS);
        if (every) {
            char fn[512];
            snprintf(fn, sizeof fn, "%s_%03d.bmp", every, frame);
            video_save(fn);
        }
        if (++frame < nframes)
            continue;
        if (g_shot) {
            video_save(g_shot);
            if (g_pshot)
                video_save_window(g_pshot);
            break;
        }
    }
    field_free(&f);
}

const char farland_ident[] = FARLAND_IDENT;

int main(int argc, char **argv)
{
    tables_set_name_filter(text_cp950_blank);
    u8_args(&argc, &argv); /* file names are UTF-8 from here on (src/u8file.h) */
    const char *game_dir = NULL;
    int stage = -1, units = -1, decode_game = 0;
    int turbo = 0, event = -1, autoplay = 0, game_no = 1, shots_ms = 500, max_ms = 0;
    const char *label = "begin", *shots_dir = NULL, *cue = NULL;
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--version") == 0) {
            printf("%s\n", farland_ident);
            return 0;
        }
    }
    fprintf(stderr, "%s\n", farland_ident);
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--event") == 0 && a + 1 < argc) {
            event = atoi(argv[++a]);
            continue;
        }
        if (strcmp(argv[a], "--label") == 0 && a + 1 < argc) {
            label = argv[++a];
            continue;
        }
        if (strcmp(argv[a], "--ffwd") == 0 && a + 1 < argc) {
            g_ffwd = atoi(argv[++a]);
            continue;
        }
        if (a == 1 && SDL_getenv("FARLAND_DL") && !g_dl_on)
            dl_open(SDL_getenv("FARLAND_DL")); /* the same log without a command line flag (scripts that cannot add one) */
        if (strcmp(argv[a], "--dl") == 0 && a + 1 < argc) {
            dl_open(argv[++a]); /* display-list log (docs/testing/display-list.md) */
            continue;
        }
        if (strcmp(argv[a], "--trace") == 0 && a + 1 < argc) {
            trace_open(argv[++a]); /* state trace JSONL (docs/testing/state-trace.md) */
            continue;
        }
        if (strcmp(argv[a], "--hook") == 0 && a + 1 < argc) {
            g_hook_label = argv[++a];
            continue;
        }
        if (strcmp(argv[a], "--force-win") == 0) {
            g_force_win = 1;
            continue;
        }
        if (strcmp(argv[a], "--force-lose") == 0) {
            g_force_lose = 1;
            continue;
        }
        if (strcmp(argv[a], "--end-turn-once") == 0) {
            g_end_turn_once = 1;
            SDL_setenv("FARLAND_NO_BANNER", "1", 1); /* the scripted key presses must not be eaten by the turn banner's modal wait */
            continue;
        }
        if (strcmp(argv[a], "--nodraw") == 0 || strcmp(argv[a], "--headless-fast") == 0) {
            farland_nodraw = 1;
            continue;
        }
        if (strcmp(argv[a], "--ro-data") == 0) {
            g_ro_data = 1;
            continue;
        }
        if (strcmp(argv[a], "--max-battles") == 0 && a + 1 < argc) {
            g_max_battles = atoi(argv[++a]);
            continue;
        }
        if (strcmp(argv[a], "--prof") == 0) {
            g_prof = 1;
            continue;
        }
        if (strcmp(argv[a], "--vclock") == 0) { /* verification: real-time game logic on a virtual clock (docs/testing/vclock.md) */
            farland_vclock = 1;
            continue;
        }
        if (strcmp(argv[a], "--turbo") == 0) {
            turbo = 1;
            continue;
        }
        if (strcmp(argv[a], "--selftest-input") == 0) { /* test aid: in-process input sweep (src/selftest_input.c); needs FARLAND_SAVE_DIR */
            g_selftest_input = 1;
            turbo = 1;
            continue;
        }
        if (strcmp(argv[a], "--see") == 0) { /* test aid: FS2 see-through option on */
            g_see_flag = 1;
            continue;
        }
        if (strcmp(argv[a], "--autoplay") == 0) {
            autoplay = 1;
            continue;
        }
        if (strcmp(argv[a], "--load") == 0 && a + 1 < argc) {
            g_load = atoi(argv[++a]);
            g_play = 1;
            if (event < 0)
                event = 0;
            continue;
        }
        if (strcmp(argv[a], "--end-turn") == 0) {
            g_endturn = 1;
            SDL_setenv("FARLAND_NO_BANNER", "1", 1);
            continue;
        }
        if (strcmp(argv[a], "--save-at-start") == 0 && a + 1 < argc) {
            g_save_at_start = atoi(argv[++a]);
            continue;
        }
        if (strcmp(argv[a], "--play") == 0) {
            g_play = 1;
            continue;
        }
        if (strcmp(argv[a], "--autobattle") == 0) {
            g_autobattle = 1;
            g_play = 1;
            continue;
        }
        if (strcmp(argv[a], "--fs2") == 0) {
            game_no = 2;
            continue;
        }
        if (strcmp(argv[a], "--cd") == 0 && a + 1 < argc) {
            cue = argv[++a];
            continue;
        }
        if (strcmp(argv[a], "--max-ms") == 0 && a + 1 < argc) {
            max_ms = atoi(argv[++a]);
            continue;
        }
        if (strcmp(argv[a], "--ctl") == 0) { /* test aid: stdin / stdout driver (tools/uiflow) */
            g_ctl = 1;
            continue;
        }
        if (strcmp(argv[a], "--input") == 0 && a + 1 < argc) {
            g_input_file = argv[++a];
            continue;
        }
        if (strcmp(argv[a], "--shots") == 0 && a + 2 < argc) {
            shots_dir = argv[++a];
            g_shot_dir = shots_dir;
            shots_ms = atoi(argv[++a]);
            continue;
        }
        if (strcmp(argv[a], "--launch") == 0) {
            g_launch = 1;
            continue;
        }
        if (strcmp(argv[a], "--present-shot") == 0 && a + 1 < argc)
            g_pshot = argv[++a];
        else if (strcmp(argv[a], "--window") == 0 && a + 1 < argc)
            sscanf(argv[++a], "%dx%d", &g_win_w, &g_win_h);
        else if (strcmp(argv[a], "--shot") == 0 && a + 1 < argc)
            g_shot = argv[++a];
        else if (strcmp(argv[a], "--stage") == 0 && a + 1 < argc)
            stage = atoi(argv[++a]);
        else if (strcmp(argv[a], "--units") == 0 && a + 1 < argc)
            units = atoi(argv[++a]);
        else if (strcmp(argv[a], "--decode-all") == 0 && a + 1 < argc)
            decode_game = atoi(argv[++a]);
        else
            game_dir = argv[a];
    }
    /* settings: farland.cfg next to the exe, auto-detected game dir and CD
     * image; command-line arguments override */
    config_load(&g_cfg, config_default_path());
    if (g_see_flag)
        g_cfg.see_through = 1;
    config_resolve(&g_cfg, game_no == 2 ? 2 : 0, game_dir, cue);
    game_no = g_cfg.game;
    weather_set_game(game_no);
    game_dir = g_cfg.game_dir[0] ? g_cfg.game_dir : ".";
    if (res_init(game_dir) != 0) {
        fprintf(stderr, "bad game dir\n");
        return 1;
    }
    save_set_root(game_dir);
    if (g_ro_data && ro_data_setup() != 0)
        return 1;
    save_set_fs2(game_no == 2);
    if (decode_game) {
        /* test: decode every event script, print instruction counts */
        int tot = 0, garbage_total = 0;
        for (int n = 0; n < 100; n++) {
            Script *s = script_load(n, decode_game);
            if (!s)
                continue;
            tot++;
            int garbage = 0;
            for (int i = 0; i < s->ninsts; i++)
                garbage += s->insts[i].op == OP_GARBAGE;
            garbage_total += garbage;
            printf("event%02d insts=%d labels=%d garbage=%d end=0x%x/0x%zx\n", n, s->ninsts, s->nlabels, garbage,
                   s->ninsts ? s->insts[s->ninsts - 1].offset : 0, s->size);
            script_free(s);
        }
        printf("files=%d garbage=%d\n", tot, garbage_total);
        return 0;
    }
    if (g_input_file)
        input_load(g_input_file);
    farland_turbo_init(turbo);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) { /* audio separately (audio_init): no sound device must not stop the game */
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (video_init(game_no == 2 ? "Farland Saga 2" : "Farland Saga", g_cfg.window_scale) != 0) {
        fprintf(stderr, "video_init: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    exe_set_game(game_no);
    tables_load(game_no);
    if (text_init(g_cfg.font[0] ? g_cfg.font : NULL) != 0) {
        /* no CJK font: the game would run with every line of text blank; say so instead */
        fprintf(stderr, "text: %s\n", SDL_GetError());
        if (!farland_virtual_time())
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, game_no == 2 ? "Farland Saga 2" : "Farland Saga",
                                     "No Chinese font was found, so the game text cannot be shown.\n"
                                     "Install a Traditional Chinese font (Microsoft JhengHei, MingLiU or Noto Sans CJK TC),\n"
                                     "or set font=<path to a .ttf / .ttc file> in farland.cfg.",
                                     NULL);
    }
    text_init_ui(g_cfg.ui_font);
    if (farland_virtual_time())
        audio_init_offline(); /* silent; mixer position follows the virtual clock (audio_update) */
    else if (audio_init() != 0 && audio_init_offline() == 0)
        /* no sound device: a silent mixer on the real clock, so every wait on a voice / sound / BGM keeps its length */
        fprintf(stderr, "audio: no output device, running silent (sound lengths kept)\n");
    apd_sound_cb = audio_play_battle_se; /* the "(n)" sound events of the APD scripts: footsteps, attacks, falls, hit marks */
    apply_cfg(&g_cfg, NULL);
    if (g_win_w > 0 && g_win_h > 0)
        video_set_window_size(g_win_w, g_win_h);
    SDL_PumpEvents();
    g_shift_start = (SDL_GetModState() & KMOD_SHIFT) != 0 || SDL_getenv("FS2_TEST_SHIFT") != NULL; /* test aid FS2_TEST_SHIFT */

    if (g_selftest_input) {
        int fails = selftest_input_run(game_no);
        trace_close();
        dl_close();
        audio_shutdown();
        text_shutdown();
        video_shutdown();
        SDL_Quit();
        return fails ? 1 : 0;
    }
    if (event >= 0) {
        run_event(game_no, event, label, autoplay, shots_dir, shots_ms, max_ms);
    } else if (stage >= 0) {
        run_stage_viewer(stage, units >= 0 ? units : stage);
    } else {
        /* normal play: logo, title, then a new game from EVENT01 `begin`
         * (the load/new-game slot dialog replaces this step once ui.c lands) */
        {
            /* a wrong / empty game folder: say so plainly instead of sitting on a blank title screen */
            size_t probe_n = 0;
            uint8_t *probe = res_load("BMP/TITLE.BMP", &probe_n);
            if (!probe) {
                char msg[2048];
                snprintf(msg, sizeof msg,
                         "\xE6\x89\xBE\xE4\xB8\x8D\xE5\x88\xB0\xE9\x81\x8A\xE6\x88\xB2\xE8\xB3\x87\xE6\x96\x99"
                         "\xEF\xBC\x88\xE7\xBC\xBA\xE5\xB0\x91 BMP/TITLE.BMP\xEF\xBC\x89\xE3\x80\x82\xE8\xAB"
                         "\x8B\xE6\x8A\x8A farland.exe \xE6\x8C\x87\xE5\x90\x91\xE4\xBD\xA0\xE8\x87\xAA\xE5"
                         "\xB7\xB1\xE7\x9A\x84\xE5\x8E\x9F\xE7\x89\x88\xE9\x81\x8A\xE6\x88\xB2\xE8\xB3\x87\xE6"
                         "\x96\x99\xE5\xA4\xBE\xEF\xBC\x88\xE5\x90\xAB FS.EXE \xE6\x88\x96 FS2.EXE \xE8\x88"
                         "\x87 DATA \xE7\x9A\x84\xE9\x82\xA3\xE5\x80\x8B\xEF\xBC\x89\xEF\xBC\x8C\xE4\xBE\x8B"
                         "\xE5\xA6\x82 farland.exe \"D:\\Games\\TGL\\FS\"\xEF\xBC\x8C\xE6\x88\x96\xE5\x9C\xA8"
                         " farland.cfg \xE8\xA8\xAD\xE5\xAE\x9A game_dir\xE3\x80\x82\n\nPoint farland.exe a"
                         "t your own copy of the original game folder (the one with FS.EXE or FS2.EXE and D"
                         "ATA), e.g. farland.exe \"D:\\Games\\TGL\\FS\", or set game_dir in farland.cfg.");
                fprintf(stderr, "%s\n", msg);
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Farland Saga", msg, NULL);
                SDL_Quit();
                return 1;
            }
            free(probe);
        }
        /* FS.EXE shows its launch settings dialog (156) on every start; the port does so when started without
         * arguments (a double-click), or with --launch. 取消 ends the program, as in the original. */
        if (g_launch || argc == 1 || SDL_getenv("FARLAND_LAUNCH_SHOT")) {
            if (!launch_dialog(&g_cfg, game_no)) {
                trace_close();
                dl_close();
                audio_shutdown();
                text_shutdown();
                video_shutdown();
                SDL_Quit();
                return 0;
            }
            config_sanitize(&g_cfg);
            if (!g_ro_data)
                config_save(&g_cfg, config_default_path());
            apply_cfg(&g_cfg, NULL);
            if (SDL_getenv("FARLAND_LAUNCH_SHOT"))
                g_quit = 1;
        }
        while (!g_quit) {
            show_image("BMP/TGLLOGO.BMP", 1500);
            if (!g_quit)
                show_image("BMP/TITLE.BMP", 2500);
            if (g_quit)
                break;
            g_play = 1;
            run_event(game_no, (autoplay && !g_shift_start) ? (game_no == 2 ? 0 : 1) : -1, "begin", autoplay, shots_dir, shots_ms, max_ms);
            if (max_ms > 0)
                break; /* tests never loop back to the title */
        }
    }

    trace_close();
    dl_close();
    audio_shutdown();
    text_shutdown();
    video_shutdown();
    SDL_Quit();
    return 0;
}
