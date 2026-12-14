/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Battle-map UI as drawn by the original FS.EXE (docs/system-ui.md "Battle HUD"): the hint box (top left), the unit
 * information panel (bottom left / right), the EXP dialog, the facing arrows, and the Win95 widgets the original gets
 * from Windows itself (right-click popup menu with sub-menus, yes/no dialog with the WHAT.BMP mascot). */
#ifndef FARLAND_BUI_H
#define FARLAND_BUI_H

#include <SDL.h>

#include "field.h"



/* Ornate frame of the dialogue box (SYSTEM.BMP 9-slice; FS.EXE 0x41598a); wcells x hcells interior cells. */
void game_draw_frame(SDL_Surface *dst, int x, int y, int wcells, int hcells);
/* The same in the master colours, for a layer that is graded through the live palette when it is drawn. */
void game_draw_frame_ungraded(SDL_Surface *dst, int x, int y, int wcells, int hcells);

/* Hint box in the top left corner (0x418018..0x418074): frame (len/2 + 1) x 1 cells (fixed_cells > 0 overrides),
 * text at (16, 20). */
void bui_hint(SDL_Surface *dst, const char *text, int fixed_cells);
/* Centred message frame (0x43e614, frame at y 210). */
void bui_message(SDL_Surface *dst, const char *text);
const char *bui_unit_name(const Unit *u);
const char *bui_state_name(int st); /* status name as the running game's exe spells it */
/* The unit's front stand pose with its feet at (x, y) (sprite from field_unit_sheet). */
void bui_unit_sprite(SDL_Surface *dst, const Field *f, const Unit *u, int x, int y);
/* Unit information panel (0x436d31): the side depends on the screen x of the cursor tile (arg 0): x <= 320 -> bottom
 * right (frame at 348,376), otherwise bottom left, whatever the unit's team (the original F8 capture: player unit on the
 * left half has its panel at the right). */
void bui_unit_panel(SDL_Surface *dst, const Unit *u, Uint32 now, int tile_screen_x);
/* EXP dialog (0x403d9e): frame 19 x 4 cells at (160, 300), text, 300 px meter; pct_* are the exp percent 0..100 of the
 * level before / after the gain, t in 0..1 the meter progress; lvl > 0 adds the "level raised to" line. */
void bui_exp_dialog(SDL_Surface *dst, int gain, int pct_from, int pct_to, float t, int lvl);
/* The four TURN_* arrows around screen point (cx, cy); `sel` (0 south, 1 east, 2 west, 3 north, 4 none) is drawn as
 * the S.TURN_* variant (0x417709). */
void bui_turn_arrows(SDL_Surface *dst, Field *f, int cx, int cy, int sel);

/* ---- Win95 look ------------------------------------------------------------------------------------------ */
typedef struct W95Popup W95Popup;

enum { W95_GREY = 1, W95_CHECK = 2, W95_SEP = 4 };
/* list 0 = the popup itself, lists 1..3 = sub-menus an item of list 0 opens (item.sub = list index). */
W95Popup *w95_popup_new(void);
void w95_popup_free(W95Popup *p);
void w95_popup_add(W95Popup *p, int list, const char *text, const char *accel, int id, int flags, int sub);
/* Show at (x, y) = the mouse position, shifted to stay on screen. */
void w95_popup_open(W95Popup *p, int x, int y);
/* The top left corner of the open popup. */
void w95_popup_origin(const W95Popup *p, int *x, int *y);
/* Minimum width of the main list in pixels (default 150, the action popup; 0 = by text). Call before w95_popup_open. */
void w95_popup_set_minw(W95Popup *p, int w);
/* Returns 0 = nothing happened, 1 = consumed, 2 = an item was chosen (*id), 3 = dismissed. */
int w95_popup_mouse(W95Popup *p, int x, int y, int button /* 0 move, 1 left down, 3 right down */, int *id);
int w95_popup_key(W95Popup *p, SDL_Keycode key, int *id);
void w95_popup_draw(const W95Popup *p, SDL_Surface *dst);
/* Locate the item with command `id` (non-zero): its list and screen rectangle; the row of a sub-menu's parent item. Test/script aids. */
int w95_popup_find(const W95Popup *p, int id, int *list, SDL_Rect *r);
int w95_popup_parent_rect(const W95Popup *p, int list, SDL_Rect *r);
/* --selftest-input: every non-separator item of every list (lists 1..3 are the sub-menus), with its row rectangle */
typedef struct {
    int list, grey, sub, id;
    SDL_Rect rect;
    char text[64];
} W95TestItem;
int w95_popup_items(const W95Popup *p, W95TestItem *out, int max);
unsigned w95_popup_sig(const W95Popup *p); /* open sub-menu + focused list (not the hot row) */
/* --selftest-input: the buttons of the Yes / No box drawn since the last bui_test_clear() (0 = none, else 2 rectangles) */
void bui_test_clear(void);
int bui_test_dialog_buttons(SDL_Rect out[2]);
/* test hook (tools/uiflow): items + hit rectangles as JSON, returns the length */
int w95_popup_dump(const W95Popup *p, char *buf, size_t cap);

/* Yes/No dialog (resource 126): returns the rects of the two buttons for hit testing; draws with the focus on `focus`. */
SDL_Rect w95_dialog_button(int which);
void w95_dialog_draw(SDL_Surface *dst, const char *title, const char *text, int focus, int pressed);
/* the same with `small` = FS2's dialog 163 (the '+' questions: smaller, no icon) */
SDL_Rect w95_dialog_button_k(int small, int which);
void w95_dialog_draw_k(SDL_Surface *dst, const char *title, const char *text, int focus, int pressed, int small);

/* Windows-95 dialog frame + title bar, client area grey; used by the roster. Returns the client origin. */
void w95_window(SDL_Surface *dst, SDL_Rect outer, const char *title);
/* Same with the caption font size and weight (dialog 143's caption is the 12 px regular face). */
void w95_window_cap(SDL_Surface *dst, SDL_Rect outer, const char *title, int size, int bold);
void w95_bevel(SDL_Surface *dst, SDL_Rect r, int sunken);
/* 12 px black text used by every Win95 control. */
int w95_text(SDL_Surface *dst, int x, int y, uint32_t rgb, const char *s);
int w95_text_w(const char *s);
/* WALL.BMP tiled into r (list backgrounds). */
void w95_wall(SDL_Surface *dst, SDL_Rect r);
void w95_wall_at(SDL_Surface *d, SDL_Rect r, int oy);
void w95_wall_sel_at(SDL_Surface *d, SDL_Rect r, int oy);
void w95_wall_sel(SDL_Surface *dst, SDL_Rect r);
/* piece of the WALL.BMP sheet (colour key applied) */
void w95_sheet_blit(SDL_Surface *dst, SDL_Rect src, int x, int y);
/* 16 x 16 item icon from the WALL.BMP sheet: FS.EXE 0x43890c (FS2 0x440660) picks the cell, 0x4395d8 draws it
 * (cell i at x = 16 * (i % 20), y = 224 + 16 * (i / 20)). */
void w95_item_icon(SDL_Surface *dst, int item, int fs2, int x, int y);
/* status bars: kind 0 HP green, 1 HP lost (red), 2 MP, 3 EXP meter fill; 12 rows high */
void bui_bar(SDL_Surface *dst, int x, int y, int w, int kind);

#endif
