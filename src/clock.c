/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "clock.h"

#include <stdlib.h>
#undef SDL_GetTicks

int farland_turbo;
int farland_nodraw;
int farland_vclock;
static Uint32 g_virt;
static Uint64 g_virt_us; /* vclock: microseconds, one frame = FARLAND_VCLOCK_FRAME_US (60 Hz), so the frame spacing is the real vsync's 16 / 17 ms */
static Uint64 g_frame_us = FARLAND_VCLOCK_FRAME_US; /* FARLAND_VCLOCK_HZ: another display rate (frame-rate independence test) */

void farland_turbo_init(int flag)
{
    const char *e = getenv("FARLAND_TURBO");
    farland_turbo = flag || (e && e[0] && e[0] != '0');
    e = getenv("FARLAND_VCLOCK");
    if (e && e[0] && e[0] != '0')
        farland_vclock = 1;
    if (farland_turbo)
        farland_vclock = 0; /* turbo wins: its own (shortened) game logic */
    if (farland_vclock) {
        const char *d = getenv("FARLAND_VCLOCK_DRAW"); /* 1 = still render + present (screenshots) */
        if (!(d && d[0] && d[0] != '0'))
            farland_nodraw = 1;
    }
    g_virt = 0;
    g_virt_us = 0;
    e = getenv("FARLAND_VCLOCK_HZ");
    if (e && atoi(e) >= 10 && atoi(e) <= 1000)
        g_frame_us = 1000000u / (unsigned)atoi(e);
}

Uint32 farland_ticks(void)
{
    return (farland_turbo || farland_vclock) ? g_virt : SDL_GetTicks();
}

void farland_clock_advance(Uint32 ms)
{
    if (farland_turbo)
        g_virt += ms;
    else if (farland_vclock) {
        g_virt_us += (Uint64)ms * g_frame_us / FARLAND_TURBO_STEP_MS;
        g_virt = (Uint32)(g_virt_us / 1000);
    }
}

int farland_virtual_time(void)
{
    return farland_turbo || farland_vclock;
}
