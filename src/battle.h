/* Battle mode: phases, player input, action pipeline, enemy phase.
 * Rules live in rules.c (docs/battle.md), AI in ai.c; this file is flow + UI. */
#ifndef FARLAND_BATTLE_H
#define FARLAND_BATTLE_H

#include <SDL.h>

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

typedef struct {
    int state;
    int turn;
    int auto_party; /* testing: party is AI-controlled */
    Unit *sel;
    Reach reach;
    int sel_ox, sel_oy; /* original tile of the selected unit (cancel) */

    /* menu */
    int menu_n, menu_sel, menu_kind; /* kind 0 action menu, 1 spells, 2 items */
    char menu_text[MENU_MAX][64];
    int menu_id[MENU_MAX];
    int menu_ok[MENU_MAX];
    int pending_action;              /* action being targeted */
    int pending_face;                /* AI move-only step: facing to take after the move */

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
        int dash;      /* straight run of >= 3 steps into the target: crit (docs/battle.md 6.2) */
        /* attack presentation: tagged impact frames of the ATTACKn anim (A/B/C/D modifiers) */
        int hit_n, hit_i;
        int hit_t[16], hit_tag[16];
        /* cast presentation: CASTnA once, then CASTnB held while the effects play */
        int cast_phase;     /* 0 no cast pose, 1 'A' pose playing, 2 effects running */
        int cast_loop;
        char cast_b[8];
        int cast_snd;
        Uint32 fx_t0;       /* effect clock start */
        int levelup;        /* LEVEL_UP anim playing */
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
    } pops[24];
    int npops;
    /* spell effect sprites (SPRITE/<MAGIC anim id>.APD), drawn on target tiles */
    struct {
        int x, y;       /* tile, or screen pixels when screen != 0 */
        int screen;     /* scattered full-screen effects (QUAKE rocks, ELICIA stars) */
        int layer;      /* 0 behind units (B.EFFECT), 1 in front (F.EFFECT) */
        int delay;      /* ms after the effect clock start */
        int started;
        const Apd *apd;
        int anim;
        ApdPlayer pl;
    } fx[128];
    int nfx;
    char msg[96];
    Uint32 msg_until;
    int result; /* 1 won, -1 lost */
} Battle;

void battle_start(struct Game *g, Uint32 now);
void battle_update(struct Game *g, Uint32 now);
void battle_draw(struct Game *g, SDL_Surface *dst, Uint32 now);
/* Input: key = SDL keycode; mouse button 1 left, 3 right. */
void battle_key(struct Game *g, SDL_Keycode key, Uint32 now);
void battle_mouse(struct Game *g, int x, int y, int button, Uint32 now);
void battle_motion(struct Game *g, int x, int y);

#endif
