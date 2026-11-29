/* Event-scene runtime: runs an EVENT script against a Field, with dialogue,
 * fades, camera, sound. Semantics: docs/formats/event.md and
 * docs/script-semantics.md. */
#ifndef FARLAND_GAME_H
#define FARLAND_GAME_H

#include <SDL.h>

#include "field.h"
#include "script.h"

#define DLG_MAX_LINES 6

enum { WAIT_NONE, WAIT_TIME, WAIT_FX, WAIT_UNIT, WAIT_CLICK, WAIT_PAN, WAIT_PHASE, WAIT_END };

typedef struct {
    int face_id;              /* 0 = hidden */
    char letter;
    SDL_Surface *face;        /* ARGB portrait */
} DlgSlot;

typedef struct {
    DlgSlot slot[2];          /* 0 top, 1 bottom */
    int active;               /* slot receiving SAY lines */
    int nlines;
    const char *lines[DLG_MAX_LINES];
    char speaker[64];         /* FS2 op 3D */
} Dialog;

typedef struct {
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

    int wait;
    Uint32 wait_until;
    int wait_unit;

    /* fade: brightness 0..256, moving toward target by speed per 10 ms */
    int brightness, fade_target, fade_speed;

    /* camera pan (op 12): px per tick, remaining ticks */
    int pan_dx, pan_dy, pan_ticks;
    Uint32 pan_last;

    Dialog dlg;
    SDL_Surface *picture; /* op 32 full-screen picture */

    int fast;     /* skip waits (testing) */
    int autoplay; /* auto-advance clicks */
    Uint32 click_since;
    int finished;
    char status[128]; /* why the script stopped (PLAYER_PHASE etc.) */
} Game;

int game_init(Game *g, int game_no);
void game_shutdown(Game *g);

/* Load EVENT`no` and start at `label` ("begin"). */
int game_run_event(Game *g, int no, const char *label);

/* One frame: input already handled via game_click(). */
void game_update(Game *g, Uint32 now);
void game_draw(Game *g, SDL_Surface *dst, Uint32 now);
void game_click(Game *g);

#endif
