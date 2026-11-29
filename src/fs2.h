/* Farland Saga 2 (時空道標) runtime differences: SYS sub-command table,
 * FS2-only opcodes (36 town map, 37/3A flags, 3B title, 3C jump, 3E
 * objective, 3F) and the town-map mode. Called from game.c. */
#ifndef FARLAND_FS2_H
#define FARLAND_FS2_H

#include <SDL.h>

#include "script.h"

struct Game;

/* SYS (op 0) for FS2. */
void fs2_sys(struct Game *g, const Inst *in, Uint32 now);
/* FS2-only opcodes; returns 1 if handled. May set g->wait or switch modes. */
int fs2_op(struct Game *g, const Inst *in, Uint32 now);
/* Town-map mode (op 36): input, update, draw while active. */
int fs2_town_active(const struct Game *g);
int fs2_town_event(struct Game *g, const SDL_Event *e);
void fs2_town_update(struct Game *g, Uint32 now);
void fs2_town_draw(struct Game *g, SDL_Surface *dst, Uint32 now);

#endif
