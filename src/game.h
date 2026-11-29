/* Event-scene runtime: runs an EVENT script against a Field, with dialogue,
 * fades, camera, sound. Semantics: docs/script-semantics.md (FS.EXE 0x40c3b1). */
#ifndef FARLAND_GAME_H
#define FARLAND_GAME_H

#include <SDL.h>

#include "battle.h"
#include "field.h"
#include "script.h"

enum { WAIT_NONE, WAIT_TIME, WAIT_FX, WAIT_UNIT, WAIT_CLICK, WAIT_PAN, WAIT_FRAME };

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

    int wait;
    Uint32 wait_until;
    int wait_unit;

    /* fade: brightness lerps from fade_from to fade_to over fade_ms */
    int brightness, fade_from, fade_to;
    Uint32 fade_start, fade_ms;

    /* CAM_PAN (op 12): (dx,dy) px every pan_period ms; 0 = inactive */
    int pan_dx, pan_dy, pan_period;
    int pan_has_target, pan_tx, pan_ty;
    long pan_prev_d2;
    Uint32 pan_last;

    /* dialogue: one ARGB UI layer (colour 0 = transparent), as the original */
    SDL_Surface *ui;
    int cur_face, cur_top, line;
    int text_x_mode; /* 34 no portrait, 20 with portrait */
    SDL_Surface *picture; /* op 32 full-screen picture */

    int mode;       /* 0 script, 1 battle */
    Battle battle;
    int autobattle; /* testing: party AI-controlled */
    int chain;      /* follow RESET/END into the next event, battle -> complete */

    int fast;     /* Ctrl held: skip waits, auto-advance */
    int autoplay; /* auto-advance clicks (testing) */
    Uint32 click_since;
    int finished;
    int reset_flag; /* op 1E: next event's begin after END */
    char status[128];
} Game;

int game_init(Game *g, int game_no);
void game_shutdown(Game *g);
int game_run_event(Game *g, int no, const char *label);
void game_update(Game *g, Uint32 now);
void game_draw(Game *g, SDL_Surface *dst, Uint32 now);
void game_click(Game *g); /* any key / mouse button */

#endif
