/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Event-scene runtime: runs an EVENT script against a Field, with dialogue,
 * fades, camera, sound. Semantics: docs/engine/script-semantics.md (FS.EXE 0x40c3b1). */
#ifndef FARLAND_GAME_H
#define FARLAND_GAME_H

#include <SDL.h>

#include "battle.h"
#include "field.h"
#include "script.h"

enum { WAIT_NONE, WAIT_TIME, WAIT_FX, WAIT_UNIT, WAIT_CLICK, WAIT_PAN, WAIT_FRAME, WAIT_UI, WAIT_SCENE };

/* modal system screens (ui.c) */
enum { UIK_SHOP, UIK_ROSTER, UIK_SAVE, UIK_LOAD, UIK_TITLE, UIK_BGM, UIK_EPISODE, UIK_UNIT };

typedef struct Game {
    int game; /* 1 = FS1, 2 = FS2 */
    Field field;
    int have_field;
    Script *script;
    int event_no;
    int pc;
    int stack[8];
    int sp;
    int16_t vars[26];
    int flag_eq, flag_lt;
    int gold;
    int bgm; /* current BGM number (saved) */
    /* BGM fade (op 0F, FS.EXE 0x42c74c): 32 equal steps, one per max(a/50,10) ms; bgm_fade_b = last target (0x453e6c) */
    int bgm_fade_on, bgm_fade_b;
    char last_sprite[32]; /* 0x4542f8: sprite of the last op 13 (survives CLEAR_SCENE); op 14 clones it */
    int msg_box, msg_quit, titlecard, sys40; /* FS1 SYS 51 / 47 / 55 message frame, SYS 42 card (1) / FS2 day card (2), SYS 40 value */
    SDL_Rect msg_rect;
    Uint32 sys_stamp; /* FS1 SYS 44 timeGetTime stamp (0x453e78) */
    Uint32 bgm_fade_t0, bgm_fade_iv;
    float bgm_fade_from, bgm_fade_to, bgm_fade_cur;

    int wait;
    Uint32 wait_until;
    int wait_unit;

    /* fade: brightness lerps from fade_from to fade_to over fade_ms */
    int brightness, fade_from, fade_to;
    int fs1_palblack; /* FS1: a palette SYS op after a FADE_OUT moved the black from `brightness` into the palette */
    int blank; /* FS2 SYS 21/24/30: backdrop (picture / map) hidden, only the dialogue UI shows, until the next FADE_IN */
    int hg_timed;      /* FS2 HOURGLASS I > 0 (0x411d51): the click wait also ends at hg_until */
    Uint32 hg_until;
    int shake; /* FS2 SYS 23 (0x413caa): earthquake amplitude, 0 = still */
    int face_prev[2]; /* FS1 0x453e08 / 0x4542dc (FS2 alike): face of the top / bottom box, set when its portrait loads */
    int quit_after_fx; /* SYS 47: quit once the closing fade is done */
    int no_map; /* LOAD_MAP -1 (game over): nothing repaints the screen, the last picture stays after PICTURE_END */
    int blank_idx; /* palette entry of the fill colour (SYS 24: 0x10, SYS 21 / 30: 0) */
    Uint32 fade_start, fade_ms;

    /* CAM_PAN (op 12): (dx,dy) px every pan_period ms; 0 = inactive */
    int pan_dx, pan_dy, pan_period;
    int pan_has_target, pan_tx, pan_ty;
    long pan_prev_d2;
    Uint32 pan_last;

    /* dialogue: one ARGB UI layer (colour 0 = transparent), as the original */
    SDL_Surface *ui;
    int cur_face, cur_top, line;
    int say_y, say_size, say_color; /* FS2 dialogue: next line y (0x465db0), text setter size / colour globals */
    int text_x_mode; /* 34 no portrait, 20 with portrait */
    SDL_Surface *picture; /* op 32 full-screen picture */
    SDL_Surface *picture_raw; /* FS2: its 8-bit source, re-graded through palfx */
    PalSurf picture_ps;
    /* FS2: the two dialogue portraits are separate layers (their palette range 0x90..0xd0 is graded on its own) */
    struct {
        SDL_Surface *raw, *argb;
        PalSurf ps;
        int x, y;
    } face[2]; /* [0] top, [1] bottom */
    SDL_Surface *ui_tmp;

    int mode;       /* 0 script, 1 battle */
    int from_1d;     /* battle_start called by op 0x1D (the exe's 0x40db3d modal wait follows); not by a load / AUTOSAVE;END */
    int keep_camera; /* first player phase entered through AUTOSAVE;END: no scroll to the first unit */
    int sys47_save; /* FS1 SYS 47: 1 save dialog open, 2 closed (show the end message) */
    int resume_battle; /* loaded a battle save: Restart END re-enters the battle */
    int resume_turn;
    struct Scene *scene; /* op 34 story sequence or NULL */
    Uint32 scene_t0;
    struct UiScreen *ui_screen; /* open modal screen or NULL */
    int ui_kind;
    int quit_request; /* title: 取消 */
    int hook_return; /* script was started from battle (battleNN/beatNN): END returns there */
    Script *hook_script; /* the battle's own script while a hook of another EVENT file runs (FS2 levelupNN of EVENT00) */
    int hook_pc;
    int game_over; /* episode 0 (FS2 SYS 20: defeat script, ending): the next END returns to the title (V2) */
    Unit *req_tgt[8], *req_killer[8]; /* test harness only: SYS 46 revived req_tgt[i] because the killer was not req_killer[i] */
    int req_n;
    Unit *hook_target; /* FS2 [0x4810a4]: the unit the running beatNN/afterNN hook is about (SYS 41/42/46 act on it) */
    struct {
        int16_t item, count;
    } inv[80]; /* party inventory (0x462c98) */
    Battle battle;
    int autobattle; /* testing: party AI-controlled */
    int chain;      /* follow RESET/END into the next event, battle -> complete */

    int fast;     /* Ctrl held: skip waits, auto-advance */
    int autoplay; /* auto-advance clicks (testing) */
    Uint32 click_since;
    int finished;
    int reset_flag; /* op 1E: next event's begin after END */
    char status[128];
    int say_fresh;
    char last_say[512]; /* text of the last SAY op (state trace) */
} Game;

int game_init(Game *g, int game_no);
void game_shutdown(Game *g);
int game_run_event(Game *g, int no, const char *label);
int game_bgm_loops(const Game *g, int n); /* PlayBGM's loop flag for BGM n */
void game_update(Game *g, Uint32 now);
void game_draw(Game *g, SDL_Surface *dst, Uint32 now);
void game_click(Game *g); /* any key / mouse button */
/* FS1 stage title card text (0x40f9fa) into the UI layer; see game.c. */
void game_fs1_title_text(Game *g);

/* Run label of the current EVENT as a battle hook; returns 1 if it exists. */
int game_hook(Game *g, const char *label);
int game_hook_event(Game *g, int no, const char *label);
/* Inventory: add `count` of item (cap 99 each); remove one consumable. */
int game_inventory_add(Game *g, int item, int count);
int game_inventory_add_to(Game *g, Unit *u, int item, int count);
void game_inventory_take(Game *g, int item);
void game_inventory_remove(Game *g, int item, int count);

/* Save/load in the original SAVE/saveNN.dat format (docs/formats/save.md). */
int game_save(Game *g, int slot);
void game_clear_faces(Game *g); /* FS2: drop the two dialogue portrait layers */
int game_load(Game *g, int slot); /* then runs label Restart of the saved event */
/* Port option quick_save (not in the original): F6 saves and F9 loads SAVE/QUICK.DAT wherever F5 / F1 work.
 * Returns 1 when the key was used. */
void game_set_quick_save(int on);
int game_quick_key(Game *g, int key);

/* Open a modal system screen (UIK_*); shops pass the item list. */
void game_open_ui(Game *g, int kind, const int *items, int n);
/* The unit detail dialog of a (hostile) unit on the battle map. */
void game_open_unit_info(Game *g, Unit *u);
/* New game: clear units, gold 200, EVENT01 (FS2: event 0) begin. */
int game_new(Game *g);
/* FS2 episode chooser result (Shift at start, CompleteFlag): like game_new but runs EVENT<ep> label `fraud`
 * (RunEvent(ep, "fraud") 0x429a37: loads the party, Flag[0] := ep-1, then jumps to `begin`). */
int game_start_episode(Game *g, int ep);

#endif
