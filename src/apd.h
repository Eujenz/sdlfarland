/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* APD sprite/animation files (SPRITE/NAME.APD). See docs/formats/apd.md.
 * Frames are rects cut from 1-2 sheet BMPs; patterns composite several frames;
 * anims are named scripts ("F.STAND", "B.RUN1", ...) of S/P/M commands. */
#ifndef FARLAND_APD_H
#define FARLAND_APD_H

#include <SDL.h>
#include <stdint.h>

#include "palfx.h"

#define APD_MAX_SHEETS 16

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
enum { APD_OP_DELAY, APD_OP_PATTERN, APD_OP_MOVE, APD_OP_PAD };
typedef struct {
    uint8_t op;
    int16_t a, b; /* DELAY: a=n; PATTERN: a=index; MOVE: a=dx, b=dy */
    uint8_t flip; /* PATTERN: H/V letters of the script (bit 0 = H, bit 1 = V), see apd_hv() */
} ApdOp;

/* Compiled script (FS.EXE compiler 0x42dd21): every pattern is an entry with
 * the current S delay (ms, default 200); an M line closes a step whose sprite
 * offset moves linearly by (dx,dy) over the step's total duration. */
typedef struct {
    uint16_t pattern;
    uint16_t delay;
    uint8_t snd; /* "(n)" in the script: when this entry is shown the exe plays WAVE\BATTLEnn.WAV (0 = none), see docs/engine/audio.md */
    uint8_t flip; /* "HP0-2", "PH18": the entry is mirrored (bit 0 = H, bit 1 = V; FS2 0x4361f2 entry byte +0x504) */
} ApdEntry;

typedef struct {
    int first, count; /* range in the anim's entries */
    int dx, dy;
    int duration;     /* sum of entry delays */
} ApdStep;

typedef struct {
    char name[33];
    int nentries, nsteps;
    ApdEntry *entries;
    ApdStep *steps;
} ApdAnim;

typedef struct {
    char name[64];
    int nsheets;
    SDL_Surface *sheets[APD_MAX_SHEETS]; /* 8-bit originals; key set per frame at draw time */
    PalSurf ps[APD_MAX_SHEETS];          /* palette of the sheets as graded by palfx */
    SDL_Color cyc_base[16];              /* SYSTEM.APD: master colours of the cycled entries 0x5a..0x69 */
    int cyc_init, cyc_phase;
    SDL_Color *own[APD_MAX_SHEETS];      /* the sheets' own palettes, kept once objects show the map's shared palette */
    unsigned map_gen;                    /* generation of the shared map palette in ps[].orig (0 = own palette) */
    int nframes, npatterns, nanims;
    ApdFrame *frames;
    ApdPattern *patterns;
    ApdAnim *anims;
    uint16_t *pattern_pool;
    ApdEntry *entry_pool;
    ApdStep *step_pool;
} Apd;

/* Load SPRITE/<name>.APD (name without extension). Cached; do not free. */
Apd *apd_get(const char *name);

int apd_find_anim(const Apd *a, const char *anim_name);

/* Draw pattern `p` with its origin at screen (x,y). flip bit 0 mirrors horizontally, bit 1 vertically, about the origin
 * (FS2 0x43c70e: frame offsets -(ox + w) / -(oy + h)). The pattern's h2 lift is applied. */
void apd_draw_pattern(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip);

/* FS2: grade the sheets for the shared-palette range `sp` (the sprite class) at the current palette state. */
void apd_regrade(Apd *a, const PalSpec *sp);
/* The sheets' own colours again, whatever a story scene graded them to last. */
void apd_ungrade(Apd *a);
/* Objects (sprite id 1000..3999) are relocated to 0x20.. without writing the palette, so they show the map's shared
 * palette (docs/formats/map-palette.md): rewrite entries 0x0a..0x8f of every sheet with it (cheap when unchanged). */
void apd_use_map_palette(Apd *a);
/* The sheets' own master colours again: a character sheet that a script also spawned as an object keeps no map colours. */
void apd_use_own_palette(Apd *a);
/* SYSTEM.APD tile highlights: the original rotates the 16 palette entries 0x5a..0x69 of the sheet (two groups of 8:
 * the "move" blues and the "attack" reds) one step every >= 60 ms while a battle phase 1/2/3/4/7 is shown
 * (FS.EXE 0x41b873 / FS1 0x414986). Sets the rotation to `phase` steps (entry i shows the colour of entry i-phase
 * of its group). */
void apd_hl_cycle(Apd *a, int phase);
/* Dissolve level 0..8 (0x43c70e): 0 = normal, 8 = nothing; 1..7 skip the pixels whose bit is set in the 4x4 word
 * table 0x45fac0 (mask byte = (word >> (col + 4 * row)) & 1, counted from the top-left of each frame). */
void apd_draw_pattern_lvl(const Apd *a, int p, SDL_Surface *dst, int x, int y, int flip, int level);

/* Play flags (FS.EXE): */
#define APD_RUN 0x01
#define APD_LOOP 0x02
#define APD_HFLIP 0x10
#define APD_STILL 0x80 /* ignore the anim's M (move) steps: FS2 SYS 26 effect anims stay on the unit's tile */
#define APD_KEEP_OFFSET 0x40
#define APD_MUTE 0x100 /* previews / read-outs: do not fire the "(n)" sound events */
#define APD_STEPMOVE 0x200 /* effect sprites: the M move advances once per entry (dx * entries shown / count), not with the time (V37) */

/* The "(n)" sound events of the scripts (FS.EXE 0x425613 / 0x423b2c): called with n when an entry that carries one becomes the
 * current entry (also entry 0 at apd_play and again at every loop of a looping anim).  Set by main.c to the audio module. */
extern void (*apd_sound_cb)(int n);

typedef struct {
    const Apd *apd;
    int anim;
    int flags;
    int step, entry;     /* current step / entry index within the step */
    Uint32 step_start;   /* time the step started */
    Uint32 entry_start;  /* time the entry started */
    int cdx, cdy;        /* committed offset (sum of finished steps) */
    int finished;
    int fixed_delay;     /* > 0: every entry lasts this long (composite steps built with a delay, FS.EXE 0x42fb59); set after apd_play */
    int fix_pat;         /* > 0: no anim, pattern fix_pat - 1 of apd stays drawn (an object whose anim name was missing keeps its pattern number, V37) */
} ApdPlayer;

void apd_play(ApdPlayer *pl, const Apd *a, int anim, int flags, Uint32 now);
void apd_update(ApdPlayer *pl, Uint32 now);
/* Current pattern, or -1. */
int apd_player_pattern(const ApdPlayer *pl);
/* Mirror bits of the current entry (script H / V letters) xor the player's APD_HFLIP (FS2 0x43c5fc). */
int apd_player_flip(const ApdPlayer *pl);
void apd_player_draw(const ApdPlayer *pl, Uint32 now, SDL_Surface *dst, int x, int y);
void apd_player_draw_lvl(const ApdPlayer *pl, Uint32 now, SDL_Surface *dst, int x, int y, int level);
/* Current sprite offset of the anim (committed M steps + linear progress). */
void apd_player_offset(const ApdPlayer *pl, Uint32 now, int *ox, int *oy);
/* Keep the current frame but cancel the accumulated offset (unit reached its tile). */
void apd_player_zero_offset(ApdPlayer *pl, Uint32 now);

#endif
