/* APD sprite/animation files (SPRITE/NAME.APD). See docs/formats/apd.md.
 * Frames are rects cut from 1-2 sheet BMPs; patterns composite several frames;
 * anims are named scripts ("F.STAND", "B.RUN1", ...) of S/P/M commands. */
#ifndef FARLAND_APD_H
#define FARLAND_APD_H

#include <SDL.h>
#include <stdint.h>

typedef struct {
    uint8_t sheet, key;
    uint16_t x, y, w, h;
    int16_t ox, oy;
} ApdFrame;

typedef struct {
    int16_t h1;
    uint16_t h2;
    uint16_t count;
    uint16_t *frames;
} ApdPattern;

/* One script op. */
enum { APD_OP_DELAY, APD_OP_PATTERN, APD_OP_MOVE };
typedef struct {
    uint8_t op;
    int16_t a, b; /* DELAY: a=n; PATTERN: a=index; MOVE: a=dx, b=dy */
} ApdOp;

typedef struct {
    char name[33];
    int nops;
    ApdOp *ops;
} ApdAnim;

typedef struct {
    char name[64];
    int nsheets;
    SDL_Surface *sheets[2]; /* 8-bit originals; key set per frame at draw time */
    int nframes, npatterns, nanims;
    ApdFrame *frames;
    ApdPattern *patterns;
    ApdAnim *anims;
    uint16_t *pattern_pool;
    ApdOp *op_pool;
} Apd;

/* Load SPRITE/<name>.APD (name without extension). Cached; do not free. */
Apd *apd_get(const char *name);
void apd_cache_clear(void);

int apd_find_anim(const Apd *a, const char *anim_name);

/* Draw pattern `p` with its origin at screen (x,y). flip mirrors horizontally. */
void apd_draw_pattern(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip);

/* Playback state of one anim. */
typedef struct {
    const Apd *apd;
    int anim;
    int pc;           /* next op */
    int pattern;      /* pattern currently shown (-1 none) */
    int dx, dy;       /* accumulated M offset */
    int delay;        /* current S value */
    Uint32 next_tick; /* when to advance */
    int finished;
} ApdPlayer;

void apd_play(ApdPlayer *pl, const Apd *a, int anim, Uint32 now);
void apd_update(ApdPlayer *pl, Uint32 now, int loop);
void apd_player_draw(const ApdPlayer *pl, SDL_Surface *dst, int x, int y, int flip);

/* Milliseconds per unit of the S command (unit not yet confirmed). */
extern int g_apd_ms_per_tick;

#endif
