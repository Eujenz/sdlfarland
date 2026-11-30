/* Farland Saga 2 (時空道標) runtime differences: SYS sub-command table,
 * FS2-only opcodes (36 town map, 37/3A flags, 3B title, 3C jump, 3E
 * objective, 3F) and the town-map mode. Called from game.c. */
#ifndef FARLAND_FS2_H
#define FARLAND_FS2_H

#include <SDL.h>

#include "save.h"
#include "script.h"

struct Game;

/* SYS (op 0) for FS2. */
void fs2_sys(struct Game *g, const Inst *in, Uint32 now);
void fs2_tint_release(struct Game *g, int speed, Uint32 now); /* FADE_IN: palette grades / flashes ease back to normal */
void fs2_scene_tint(struct Game *g, SDL_Surface *dst, Uint32 now); /* colour grade of the scene (SYS 25 29 45 49 53 54) */
/* FS2-only opcodes; returns 1 if handled. May set g->wait or switch modes. */
int fs2_op(struct Game *g, const Inst *in, Uint32 now);
/* Town-map mode (op 36): input, update, draw while active. */
int fs2_town_active(const struct Game *g);
void fs2_preset_chain_start(void); /* test harness: state a chained run has entering episode N>=2 */
int fs2_town_event(struct Game *g, const SDL_Event *e);
void fs2_town_update(struct Game *g, Uint32 now);
void fs2_town_draw(struct Game *g, SDL_Surface *dst, Uint32 now);

/* Exact FS2 SYS argument shape for sub 1..57 (I int, U unit id int, S string), NULL if unknown.
 * script.c can use it instead of its boundary heuristic (docs/fs2.md section 2). */
const char *fs2_sys_shape(int sub);

/* Save/load: town block, title, hub-vs-battle stage (FS2 header layout in save.c). */
void fs2_test_tick(struct Game *g, Uint32 now); /* test-only: FS2_TEST_SEQ scripted input */
int fs2_test_seq_active(void);
void fs2_new_game(struct Game *g); /* title -> new game: clear the town block */
void fs2_save_state(struct Game *g, SaveGame *s);
void fs2_load_state(struct Game *g, const SaveGame *s);
/* Speaker name shown above a portrait (FS2 table 0x45fb0c; face 14 = name set by op 3D; face >= 30 = that unit's name), or NULL. */
const char *fs2_speaker_name(struct Game *g, int face_id);

#endif
