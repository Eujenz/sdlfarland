/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Farland Saga 2 (時空道標) runtime differences: SYS sub-command table,
 * FS2-only opcodes (36 town map, 37/3A flags, 3B title, 3C jump, 3E
 * objective, 3F) and the town-map mode. Called from game.c. */
#ifndef FARLAND_FS2_H
#define FARLAND_FS2_H

#include <SDL.h>

#include "save.h"
#include "script.h"

struct Game;
void fs2_test_battle_save(struct Game *g); /* test-only (V1): copy SAVE30 to SAVE/VB_<n>.DAT when FS2_TEST_SAVE_DIR is set */
void fs2_complete(struct Game *g); /* SYS 19 / 55: ending reached (CompleteFlag) */

/* SYS (op 0) for FS2. */
void fs2_sys(struct Game *g, const Inst *in, Uint32 now);
/* FS2-only opcodes; returns 1 if handled. May set g->wait or switch modes. */
int fs2_op(struct Game *g, const Inst *in, Uint32 now);
/* Town-map mode (op 36): input, update, draw while active. */
int fs2_town_active(const struct Game *g);
/* The pointer the open FS2 screen wants: -1 = the town map's own (it sets it), FS2_CUR_SYSTEM = a Windows dialog (confirm 126 / 163,
 * EXP split 162: the system arrow), FS2_CUR_WAIT = the message wait 0x44690e (the two wait cursors, timer 0x64 every 600 ms). */
enum { FS2_CUR_SYSTEM = 1, FS2_CUR_WAIT = 2 };
int fs2_modal_cursor(Uint32 now, int *frame_b);
int fs2_test_run(struct Game *g, int ev, const char *label);
/* State for `farland --trace` (docs/testing/state-trace.md): mode 1 = town map, 2 message, 3 confirm, 4 episode title. */
typedef struct {
    int mode, enabled, show_all, phase, lamp, hover;
} Fs2TownTrace;
int fs2_trace_town(const struct Game *g, Fs2TownTrace *t); /* 1 while the town block exists (any FS2 game) */
/* state trace: the open right-click popup's items and rectangles as JSON (bui.c w95_popup_dump), 0 when none is open */
int fs2_trace_popup(char *buf, size_t cap);
/* --selftest-input hooks: the town's open right-click popup (or NULL), a hash of the town's modal state, and the yes / no box */
struct W95Popup *fs2_test_popup(void);
unsigned fs2_test_sig(void);
void fs2_test_ask(struct Game *g, int small, int focus_yes);
void fs2_preset_chain_start(void); /* test harness: state a chained run has entering episode N>=2 */
int fs2_town_event(struct Game *g, const SDL_Event *e);
void fs2_town_update(struct Game *g, Uint32 now);
void fs2_town_draw(struct Game *g, SDL_Surface *dst, Uint32 now);

/* Exact FS2 SYS argument shape for sub 1..57 (I int, U unit id int, S string), NULL if unknown.
 * script.c can use it instead of its boundary heuristic (docs/engine/fs2.md section 2). */
const char *fs2_sys_shape(int sub);

/* Save/load: town block, title, hub-vs-battle stage (FS2 header layout in save.c). */
void fs2_test_tick(struct Game *g, Uint32 now); /* test-only: FS2_TEST_SEQ scripted input */
int fs2_test_seq_active(void);
void fs2_new_game(struct Game *g); /* title -> new game: clear the town block */
void fs2_save_state(struct Game *g, SaveGame *s);
void fs2_load_state(struct Game *g, const SaveGame *s);
/* Speaker name shown above a portrait (FS2 table 0x45fb0c; face 14 = name set by op 3D; face >= 30 = that unit's name), or NULL. */
const char *fs2_speaker_name(struct Game *g, int face_id);

/* Text of the last OBJECTIVE op (the stage's victory condition, shown by the battle popup 過關條件). */
const char *fs2_objective(void);

#endif
