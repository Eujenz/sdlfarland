/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "clock.h"

#include <stdlib.h>
#undef SDL_GetTicks

int farland_turbo;
int farland_nodraw;
static Uint32 g_virt;

void farland_turbo_init(int flag)
{
    const char *e = getenv("FARLAND_TURBO");
    farland_turbo = flag || (e && e[0] && e[0] != '0');
    g_virt = 0;
}

Uint32 farland_ticks(void)
{
    return farland_turbo ? g_virt : SDL_GetTicks();
}

void farland_clock_advance(Uint32 ms)
{
    if (farland_turbo)
        g_virt += ms;
}
