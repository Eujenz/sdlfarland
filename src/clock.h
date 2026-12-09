/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Virtual clock (test-only TURBO mode).  Force-included into every game source by CMake, so existing
 * SDL_GetTicks() call sites read farland_ticks() without any edits.  In normal mode this is the real
 * SDL tick counter; in turbo mode (--turbo / FARLAND_TURBO=1) time only moves when the main loop calls
 * farland_clock_advance(), one fixed step per frame, so games run as fast as the CPU allows while the
 * game logic sees exactly the frame deltas of a real-time run. */
#ifndef FARLAND_CLOCK_H
#define FARLAND_CLOCK_H
#include <SDL.h>

extern int farland_turbo; /* 1 = fixed-step virtual time */
extern int farland_nodraw; /* 1 = --nodraw / --headless-fast (soak mode): no window, no rendering, no present; game state identical */
extern int farland_vclock; /* 1 = virtual-time verification mode (--vclock / FARLAND_VCLOCK=1): real-time game logic, virtual clock + audio, no waiting */
#define FARLAND_VCLOCK_FRAME_US 16667 /* one main-loop frame of the 60 Hz vsync, in microseconds */
#define FARLAND_TURBO_STEP_MS 16
#define FARLAND_TURBO_PRESENT_EVERY 16 /* present one frame in K */

Uint32 farland_ticks(void);
void farland_clock_advance(Uint32 ms);
int farland_virtual_time(void); /* turbo or vclock */
void farland_turbo_init(int flag); /* flag from the command line; FARLAND_TURBO=1 in the env also enables */

#define SDL_GetTicks farland_ticks
#endif
