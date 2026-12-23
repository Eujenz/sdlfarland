/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* In-game replacements for the original's Windows dialogs (docs/engine/system-ui.md sections 2.2, 4, 5):
 * shop (op 0x31), unit roster (F2) and the 32-slot load/save list (F1 / F5 / title).
 *
 * Each screen is modal: while one is open, route every SDL event to ui_event(), call ui_update()
 * once per frame, draw it on top of the game with ui_draw() (it dims what is below), and close it
 * with ui_close() once ui_done() reports 1. Logical size 640x480; mouse coordinates must already
 * be in logical pixels. Needs res_init(), tables_load(), text_init(), apd (SYSTEM.APD) and, for
 * sounds, audio_init(). */
#ifndef FARLAND_UI_H
#define FARLAND_UI_H

#include <SDL.h>
#include "stage.h"

struct Game;
typedef struct UiScreen UiScreen;

/* Op 31: buy list. `items` = ITEM indices (entries <= 0 or >= item_count() are skipped; at most
 * 64). Buying changes g->gold, g->inv[] and the party units' pack[]. Done when the player
 * leaves the shop (after the yes/no box). */
UiScreen *ui_shop_open(struct Game *g, const int *items, int n);

/* F2 roster: tabs 能力/裝備/特技/道具. Equip / unequip / sell (price/2) / give use the party
 * units in g->field.stage.units[0..9]; the 道具 tab sells inventory stacks at full price.
 * Closed by 關閉, Esc or right click (result 0). */
UiScreen *ui_roster_open(struct Game *g);

/* Unit detail dialog (FS.EXE 0x43c777: left click on a hostile unit; dialog 144 for generic units and ids >= 30, 145
 * for named units): a modal Win95 dialog with a 關閉 button, closed by it, Enter, Space, Esc or C. */
UiScreen *ui_unit_open(struct Game *g, Unit *u);

/* mode 0 = load list (32 slots, empty ones disabled; buttons 確定/重新開始/取消),
 * mode 1 = save list (slots 0..29; buttons 儲存/取消). A save is written by ui itself through
 * game_save() and the screen closes ~0.7 s later ("已經儲存了"). A load is NOT performed: the
 * caller reads the result and calls game_load(). */
UiScreen *ui_slots_open(struct Game *g, int mode);

/* FS2 BGM chooser (episode = 0, dialog 0xa0) and episode chooser (episode = 1, dialog 0x7c). BGM: result 1 = OK,
 * 0 = cancel; picking a track plays it and sets g->bgm at once, cancel restores the opening track. Episode: result =
 * the episode number 1..17, 0 = cancel. */
UiScreen *ui_list_open(struct Game *g, int episode);

/* Returns 1 if the event was consumed (all keyboard and mouse events are, while open). */
int  ui_event(UiScreen *s, struct Game *g, const SDL_Event *e);
void ui_update(UiScreen *s, struct Game *g, Uint32 now);
/* Draw onto a 32-bit ARGB surface (the 640x480 screen), dimming what is already there. */
void ui_draw(UiScreen *s, struct Game *g, SDL_Surface *dst_argb, Uint32 now);
/* 1 when finished. result: shop/roster 0; slots: slot number >= 0, -1 cancel/quit, -2 new game. */
/* the "saved" message after a save: the time it came up, 0 = none is up */
Uint32 ui_saved_since(const UiScreen *s);
int  ui_done(const UiScreen *s, int *result);
void ui_close(UiScreen *s);

/* --selftest-input hooks (src/selftest_input.c): the buttons registered by the last ui_draw, a hash of the screen's logical
 * state (no pointer position, no clock), and a way to raise the save list's 確認 box (1 overwrite, 2 save failed / retry). */
int ui_test_buttons(const UiScreen *s, SDL_Rect *out, int max);
unsigned ui_test_sig(const UiScreen *s);
void ui_test_force_ask(UiScreen *s, int ask);

#endif
