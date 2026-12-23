/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Enemy AI (FS1), transcribed from FS.EXE 0x40a800 (tile/action evaluator),
 * 0x40a4a3 (one unit step) and 0x40a320 (phase driver). See docs/engine/battle.md 8.x.
 * Pure logic: it only reads the stage and returns a plan, nothing is moved or paid. */
#ifndef FARLAND_AI_H
#define FARLAND_AI_H

#include "map.h"
#include "stage.h"

typedef struct {
    int dest_x, dest_y;     /* tile to move to (== current if staying) */
    int action;             /* -1 none, 0 weapon, 1..89 magic id, >=1000 item (never produced by the AI) */
    int target_x, target_y; /* tile to attack/cast at (valid when action >= 0) */
    int face;               /* facing to take if no action (dir code 0..3) */
} AiPlan;

/* One call of 0x40a4a3 for unit u: evaluate the 21x21 window, pick the destination, then the action.
 * Returns 0 on success, -1 if u is not an AI-controllable unit (empty, mode 1/7, disabled).
 * The exe runs a unit repeatedly while only one of its two flags changed (see ai_rerun_needed):
 * a plan is therefore ONE step. Reads u->moved / u->acted exactly like the exe (+0x5c / +0x60).
 * Notes: when the best tile needs a move and the best action is a spell, the exe only moves
 * (action = -1, face = direction to the cast tile) and casts on the next step from the new tile. */
int ai_plan(const Map *m, Stage *st, Unit *u, AiPlan *out);

/* Enemy-phase driver filter (0x40a320): unit is non-empty, mode != 1, != 7 and hostile to slot 0. */
int ai_unit_eligible(const Stage *st, const Unit *u);

/* AI class used by the evaluator: mode (0 = charmed party unit -> 4); 5 if already acted or disabled (except mode 6). */
int ai_type(const Unit *u);

/* 0x40a320 replay rule: after a step, the same unit is run again iff exactly one of the two flags
 * changed and the other is still clear. Pass the flags before the step and the unit after it. */
int ai_rerun_needed(int moved_before, int acted_before, const Unit *after);

#endif
