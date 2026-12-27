/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Battle mode: phases, player input, action pipeline, enemy phase.
 * Rules live in rules.c (docs/engine/battle.md), AI in ai.c; this file is flow + UI. */
#ifndef FARLAND_BATTLE_H
#define FARLAND_BATTLE_H

#include <SDL.h>

#include "apd.h"
#include "bui.h"
#include "rules.h"

struct Game;

enum {
    BS_OFF,
    BS_PLAYER,      /* free cursor */
    BS_RANGE,       /* unit selected: reach + targets shown */
    BS_MENU,        /* action menu */
    BS_TARGET,      /* choosing an attack / spell / item target */
    BS_SUBLIST,     /* spell or item list */
    BS_FACING,      /* choose facing (Wait) */
    BS_ACTING,      /* action pipeline running */
    BS_ENEMY,       /* enemy phase */
    BS_DONE         /* won or lost: handed back to the script */
};

#define MENU_MAX 16

/* A sprite of a scripted spell sequence (FS.EXE 0x41b6c0 setup / 0x41d5b3 runner state machines). */
typedef struct {
    int on;    /* drawn */
    int layer; /* 0 behind the units, 1 in front */
    int tile;  /* x,y are tile coordinates (else screen pixels) */
    int x, y;
    int dx, dy; /* extra screen offset (tile mode) */
    int a, b;  /* per-sprite data (star target offsets) */
    int c;     /* V24: more per-sprite data (FS2 83 anim index) */
    ApdPlayer pl;
    Uint32 tplay; /* real time the anim started */
    int kmil;     /* playback speed in 1/1000 (0 = normal): V18, FS1 spell 29's angel descends slower than its APD delays */
    int lvl;      /* FS2 dither level 0 (opaque) .. 8 (gone), 0x43bc13 / 0x43bc6b */
    int kill_end; /* V37: the sprite goes away when its anim ends (HITMARK: 7 x 50 ms, gone at 350 - 414 ms in the wpn display lists) */
} SpSprite;

typedef struct {
    int state;
    int dimmed; /* the map palette range 0x20..0x90 is at 80 % (facing choice, phase 2) */
    int turn;
    int auto_party; /* testing: party is AI-controlled */
    Unit *sel;
    Reach reach;
    int sel_ox, sel_oy; /* original tile of the selected unit (cancel) */

    /* right-click popup (FS.EXE 0x4186b0) and modal dialogs */
    W95Popup *pop;
    Unit *pop_unit;                  /* unit the popup's action / magic / item entries belong to */
    int dlg;                         /* 0 none, 1 end-turn confirm, 2 objective message, 3 "no unit" message */
    int dlg_focus, dlg_pressed;
    int satellite;                   /* whole-map view (F3) */
    int fdir;                        /* facing choice under the mouse: 0 south, 1 east, 2 west, 3 north, 4 none */
    int vmoved, vx, vy;              /* the selected unit was moved virtually (the walk runs when the action is committed) */
    int v_prev_moved;
    char vdirs[64];
    int vnd;
    int sel_face;                    /* facing before the choice (restored on cancel) */
    char hint[96];                   /* hint box text, "" none */
    /* unit panel (0x436d31 / FS2 0x43ea2e): drawn into a HUD overlay that keeps it until the next write.  pan_u = the last
     * unit shown (0x45d010; a selection wipes the overlay but keeps it), pan_draw / pan_x = what the overlay holds,
     * pan_tx / pan_ty = the last cursor tile of the mouse handler (0x45d008 / 0x45d00c) */
    Unit *pan_u, *pan_draw;
    int pan_x, pan_tx, pan_ty;
    int f8_next;                     /* F8 cycles from this slot */
    int mx, my;                      /* last mouse position */
    int pending_action;              /* action being targeted */
    int pending_face;                /* AI move-only step: facing to take after the move */
    int shift;                       /* a Shift key is down (key events; the live modifier state counts too) */
    int drag, drag_mx, drag_my;      /* map drag scrolling (FS.EXE 0x4171b6): active, last mouse position */
    int cast_pop;                    /* the cast confirmation popup (menu 103 "魔法1" / "魔法2") is up */
    int cast_x, cast_y, cast_face, cast_n; /* chosen target tile, facing before, 1 = the cast can be confirmed */
    int hint_cells;                  /* fixed hint box width in cells (0 = by text length) */

    /* action pipeline */
    struct {
        Unit *u;
        char dirs[64];
        int ndirs;
        int action;
        int tx, ty;
        int stage;
        Uint32 t;
        Result res[MAX_TARGETS];
        int nres;
        int from_ai;
        Unit *targets[MAX_TARGETS];
        int ntargets;
        int hook_done; /* battleNN checked */
        int hook_idx;  /* next result for beatNN/afterNN */
        int ox, oy;    /* tile the unit started the action from (dash test) */
        int dash;      /* straight run of >= 3 steps into the target: crit (docs/engine/battle.md 6.2) */
        int dash_pres; /* its presentation: 0 none (plain ATTACKn), 1 ground leap, 2 flyer */
        /* dash presentation (FS1 0x426488 / FS2 0x43136c): the walk stops 2 tiles short, DASH_ATTACK1 leaps along a 32 px arc to
         * the end tile, DASH_ATTACK1C strikes there; three silent afterimages follow; the screen zooms in (0x414a62 / 0x41abaa) */
        int dash_ex, dash_ey;       /* end tile of the path (the leap lands here) */
        int dash_ph;                /* 0 none, 1 DASH_ATTACK1 on the arc, 2 DASH_ATTACK1C, 3 over */
        Uint32 dash_t0;             /* leap start */
        int dash_dx, dash_dy;       /* screen delta start tile -> end tile */
        int dash_n, dash_d1;        /* arc points N (= entries of DASH_ATTACK1) and that anim's duration */
        int dash_px[65], dash_py[65], dash_pt[65];
        int dash_a1, dash_a2, dash_flags;
        int ghost_kind;             /* afterimages: 0 none, 1 of the dash leap, 2 of a critical / charged ATTACKn (0x4275e4), 3 of the flyer's 1B */
        int ghost_delay;            /* fixed entry delay of the afterimages (kind 3) */
        /* flyer dash (FS1 0x42912d, FS2 0x431068): the whole path is flown as a list of segments; offsets from the end tile */
        int fly, nfseg, fseg_i, fseg_1b; /* fly: 1 flyer dash, 2 ordinary flight (move) */
        struct {
            int anim, flags, fixed, loop, dur;
            Uint32 t0;
            int x0, y0, x1, y1, gy0, gy1;  /* sprite and ground (shadow) offsets at the start / end, linear */
            int tx, ty, face;              /* ordinary flight: the depth tile the offsets are relative to and the facing (tx -1: keep) */
        } fseg[64];
        struct {
            int on, done, ph;
            Uint32 t0;
            ApdPlayer pl;
        } ghost[3];
        int zoom_on;                /* screen zoom of the dash (DisableZoom keeps it off) */
        Uint32 zoom_t0;
        /* attack presentation: tagged impact frames of the ATTACKn anim (A/B/C/D modifiers) */
        int hit_n, hit_i;
        int hit_t[32], hit_tag[32];
        /* FS1 bow (weapon class 3, 0x4279a0): the arrow flies on from the first hit tag; the hits wait for its landing */
        int bow_on, bow_n, bow_kind, bow_miss, bow_si, bow_sx, bow_sy;
        int no_anim; /* V37: the ATTACKn name is missing: no swing, no hit event */
        Uint32 bow_t0;
        int16_t bow_px[260], bow_py[260];
        /* cast presentation: CASTnA once, then CASTnB held while the effects play */
        int cast_phase;     /* 0 no cast pose, 1 'A' pose playing, 2 effects running */
        int cast_loop;
        char cast_b[8];
        int cast_snd;
        Uint32 fx_t0;       /* effect clock start */
        Uint32 pose_end_t;  /* V35: game ms at which the A pose ended (cast_phase 1 -> 2), 0 = none */
        int ws_i;           /* V35: next entry of the measured wave schedule (fx_wave_sched) */
        Uint32 wave_idle;   /* V28: game ms since which the spell wave is no longer playing (0 = playing / not yet) */
        int wave_seen;      /* V28: the spell wave has been audible during this action */
        int wave_pat;       /* sounds started by the caster's pose: FS1 61 on a wave pattern (0x41e274), FS2 78 the last pattern seen */
        Uint32 load_t;      /* V28: game ms at which the cast-pose load pause started (0 = not yet) */
        int load_done;      /* V28: the load pause is over */
        Uint32 s2_t;        /* V34: game ms of the first frame of STAGE 2 (the cast question closed / the action starts; 0 = not yet) */
        int set_logged;     /* V34: the FXT line for the original's buffer-set equivalent was printed */
        int levelup;        /* LEVEL_UP anim playing */
        int lvl_ms;         /* LEVEL_UP hold time = FS.EXE EXP meter duration (0x403226) */
        int lvl_hook;       /* FS2: `levelupNN` is still to run */
        int lvl_over;       /* the pose is over, only the hold time remains */
        int modal;          /* EXP was paid out: the 4 s modal wait (FS.EXE 0x43e614) follows the meter */
        int skip;           /* click / key during that wait */
        int chk_hp[MAX_TARGETS]; /* test aid FARLAND_CHECKHP: the target's HP right after the resolve (item 7) */
    } act;
    int enemy_slot;
    Unit *ai_unit;      /* unit whose step is running (re-run rule) */
    int ai_m0, ai_a0, ai_steps;

    /* floating numbers / messages */
    struct {
        Unit *u;
        char txt[24];
        Uint32 t0;
        uint32_t col;
        int ndig;            /* > 0: damage number drawn with NUMBER.APD digits */
        ApdPlayer dig[5];
        int dig_anim[5];     /* NUMBER.APD anim of each digit; a higher digit starts later (see add_num_pop) */
        unsigned char dig_on[5];
    } pops[24];
    int npops;
    /* spell effect sprites (SPRITE/<MAGIC anim id>.APD), drawn on target tiles */
    struct {
        int x, y;       /* tile, or screen pixels when screen != 0 */
        int screen;     /* scattered full-screen effects (QUAKE rocks, ELICIA stars) */
        int layer;      /* 0 behind units (B.EFFECT), 1 in front (F.EFFECT) */
        int delay;      /* ms after the effect clock start */
        int started;
        int hit;        /* reaction already triggered (spell 80 impact) */
        const Apd *apd;
        int anim;
        int kmil;       /* V24: playback speed in 1/1000 (0 = normal) */
        Uint32 tplay;
        ApdPlayer pl;
    } fx[128];
    int nfx;
    /* scripted spell sequences: one running at a time */
    struct {
        int kind;       /* spell id (0 none) */
        int stage;
        int cnt;
        int step_dx;    /* FS1 38 OSTRICH: x step per count, +-128 by the caster's facing */
        int flip;
        int dir;
        Uint32 t0, st0; /* sequence / stage start */
        const Apd *apd;
        SpSprite s[104];
        int ns;
        int bx, by;     /* base screen position */
        int wx, wy, wpos, wn, wphase; /* walking effect sprite: tile, path index, steps, step parity */
        char wpath[12];
        int hit_done[MAX_TARGETS];
        int done;
        Uint32 pt;      /* previous frame time (delta driven runners: 12, 64) */
        int bg;         /* full-screen picture replacing the field: 0 none, 1 SHINE, 2 MOON, 3 QUAKE ripple */
        int bg_until;   /* bg shown while ms < bg_until (0 = whole sequence) */
        SDL_Surface *snap; /* screen snapshot for the diagonal split (61) */
        int tail_on;    /* V19: the sequence is over, a palette fade tail (blocking fades of the exe) is running */
        Uint32 tail_t0;
        int impact;     /* 29: impact reached */
        int cx0, cy0;   /* 61: cut position (screen) */
        int qr_s;       /* 35: ripple tick counter (FS.EXE stage variable 0x45d440) */
        unsigned char qr_r[91], qr_g[91]; /* 35: ripple palette entries 0..90 (red, green) */
    } sq;
    struct {
        Uint32 end;     /* QUAKE shake: amplitude min((end - now) / 100, 6) (FS.EXE 0x4205ec) */
        int on;
    } shake;
    /* screen palette effects (white flash / dim / R,G halving), alpha 0..255, linear fade */
    struct {
        Uint32 t0;
        int ms;
        int from[4], to[4]; /* [0] white, [1] black, [2] FS1 spell 9 hold (red (v + 192) / 2, green and blue halved); [3] unused (the red bump below) */
        Uint32 t3; /* V31: FS1 spell 9 end bump, its own timeline: red lifted once more, (r + 192) * lvl3 / 256 weight, decaying linearly to 0 over ms3 */
        int ms3, lvl3;
    } pal;
    /* EXP dialog (0x403d9e): shown while the meter runs */
    struct {
        int on, gain, from, to, lvl;
        Uint32 t0;
        int ms;
        Unit *u;
        int rem, tick, cum, lvl_snd; /* sound ticks of the meter (state 7 of 0x402f51): pool left, 20 ms ticks done, points moved, level-up sound played */
    } exp;
    char msg[96];
    Uint32 msg_until;
    int new_phase; /* begin_player_phase called at the end of an enemy phase (the turn banner follows), not from battle_start */
    char msg_next[64]; /* a second modal message queued behind the running one (pickup: item taken, then "can't carry") */
    int title_card; /* FS1 op 0x1D: the stage title card is up and the map range 0x20..0xf0 is at 60 % until the wait ends */
    int banner; /* the modal wait of FS.EXE 0x43e614 at a player phase start: a key / click ends it (item 2) */
    int result; /* 1 won, -1 lost */
} Battle;

void battle_start(struct Game *g, Uint32 now);
/* SYS 6 (beat99 hooks): remove every live generic / scripted enemy so the battle is won. */
void battle_purge_generic(Stage *st);
void battle_update(struct Game *g, Uint32 now);
void battle_draw(struct Game *g, SDL_Surface *dst, Uint32 now);
void battle_fx_hook(void *ud, int diagonal, int layer, SDL_Surface *dst, int sx, int sy, Uint32 now); /* field_set_fx_hook: tile effects inside the map sweep */
/* Input: key = SDL keycode; mouse button 1 left, 3 right. */
void battle_key(struct Game *g, SDL_Keycode key, Uint32 now);
void battle_mouse(struct Game *g, int x, int y, int button, Uint32 now);
void battle_motion(struct Game *g, int x, int y);
void battle_mouse_up(struct Game *g, int x, int y, int button, Uint32 now);
/* Shift key down / up (map drag mode: hand cursor, a click starts the drag). */
void battle_set_shift(struct Game *g, int down);
void battle_set_zoom_enabled(int on); /* option DisableZoom (不執行縮放處理) */
void battle_select_unit(struct Game *g, Unit *u); /* port extra: the roster's 移動 also selects the unit */
void battle_set_exp_double(int on);  /* port option exp_double */
/* The cursor FS.EXE shows now (CUR_* of cursors.h). */
int battle_cursor(struct Game *g);
/* test aid (--ctl "plan SLOT"): the harness party player's move / action / target / facing for a party slot; -1 when not in battle */
int battle_suggest(struct Game *g, int slot, int out[6]);
/* test aid: the F8 popup of a unit (NULL: none) built as in the game (tests/ui_atom_test.c) */
W95Popup *battle_test_popup(struct Game *g, Unit *u, int x, int y);

#endif
