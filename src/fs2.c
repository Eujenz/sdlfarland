/* PLACEHOLDER - FS2 runtime (see fs2.h). To be implemented. */
#include "fs2.h"

#include "game.h"

void fs2_sys(struct Game *g, const Inst *in, Uint32 now)
{
    (void)g;
    (void)in;
    (void)now;
}

int fs2_op(struct Game *g, const Inst *in, Uint32 now)
{
    (void)g;
    (void)in;
    (void)now;
    return 0;
}

int fs2_town_active(const struct Game *g)
{
    (void)g;
    return 0;
}

int fs2_town_event(struct Game *g, const SDL_Event *e)
{
    (void)g;
    (void)e;
    return 0;
}

void fs2_town_update(struct Game *g, Uint32 now)
{
    (void)g;
    (void)now;
}

void fs2_town_draw(struct Game *g, SDL_Surface *dst, Uint32 now)
{
    (void)g;
    (void)dst;
    (void)now;
}
