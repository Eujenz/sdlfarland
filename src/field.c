#include "field.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"
#include "video.h"

/* RACE.DAT: 0x56-byte records; word at +0x38 = shadow size class. */
static uint8_t *g_race;
static size_t g_race_size;

static int race_count(void)
{
    return (int)(g_race_size / 0x56);
}

static int race_word(int race, int off)
{
    if (!g_race || race < 0 || race >= race_count())
        return 0;
    const uint8_t *p = g_race + race * 0x56 + off;
    return (int16_t)(p[0] | (p[1] << 8));
}

static const char *facing_prefix(int facing)
{
    return (facing == 2 || facing == 3 || facing == 4) ? "B." : "F.";
}

static int facing_flip(int facing)
{
    return facing == 1 || facing == 2;
}

static void unit_setup(Field *f, Unit *u, Uint32 now)
{
    u->apd = NULL;
    if (u->race == 68 || u->race >= race_count() || (u->state == 10 && u->mode != 7))
        return; /* invisible placeholder */
    char name[32];
    snprintf(name, sizeof(name), "CHAR_%02dA", u->race);
    u->apd = apd_get(name);
    if (!u->apd)
        return;
    u->facing = u->side; /* STAGE word 3 is the facing code */
    const char *state = "STAND";
    if (u->state == 10)
        state = "HIDE";
    else if (u->state == 4)
        state = "S/DAMAGE";
    else if (u->state == 5)
        state = "A/DAMAGE";
    else if (u->state == 1 || u->state == 2 || u->state == 3 || u->state == 8 || u->state == 9)
        state = "DOWN_DAMAGE";
    char anim[48];
    snprintf(anim, sizeof(anim), "%s%s", facing_prefix(u->facing), state);
    int ai = apd_find_anim(u->apd, anim);
    if (ai < 0)
        ai = apd_find_anim(u->apd, state);
    if (ai < 0) {
        snprintf(anim, sizeof(anim), "%sSTAND", facing_prefix(u->facing));
        ai = apd_find_anim(u->apd, anim);
    }
    int flags = APD_RUN | APD_LOOP | (facing_flip(u->facing) ? APD_HFLIP : 0);
    apd_play(&u->anim, u->apd, ai, flags, now);
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "unit id=%d race=%d at (%d,%d) %s anim=%s(%d) steps=%d pattern=%d\n", u->id, u->race, u->x,
                u->y, name, anim, ai, ai >= 0 ? u->apd->anims[ai].nsteps : -1, apd_player_pattern(&u->anim));
    (void)f;
}

int field_load(Field *f, int map_no, int stage_no)
{
    memset(f, 0, sizeof(*f));
    if (!g_race)
        g_race = res_load("DATA/RACE.DAT", &g_race_size);
    f->map = map_load(map_no);
    if (!f->map)
        return -1;
    f->system = apd_get("SYSTEM");
    if (stage_no >= 0 && stage_load_units(&f->stage, stage_no) < 0)
        fprintf(stderr, "field: no units for stage %d\n", stage_no);
    Uint32 now = SDL_GetTicks();
    for (int k = 0; k < f->stage.nunits; k++)
        unit_setup(f, &f->stage.units[k], now);
    /* default camera: first party unit, else map centre */
    if (f->stage.nunits > 0)
        field_center_on(f, f->stage.units[0].x, f->stage.units[0].y);
    else {
        f->scroll_x = (f->map->world_w - SCREEN_W) / 2;
        f->scroll_y = (f->map->world_h - SCREEN_H) / 2;
    }
    return 0;
}

void field_free(Field *f)
{
    map_free(f->map);
    f->map = NULL;
}

void field_center_on(Field *f, int x, int y)
{
    int wx, wy;
    map_tile_world(f->map, x, y, &wx, &wy);
    f->scroll_x = wx - SCREEN_W / 2;
    f->scroll_y = wy - SCREEN_H / 2;
    map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
}

void field_update(Field *f, Uint32 now)
{
    for (int k = 0; k < f->stage.nunits; k++)
        if (f->stage.units[k].apd)
            apd_update(&f->stage.units[k].anim, now);
}

typedef struct {
    Field *f;
    Uint32 now;
} DrawCtx;

static void shadow_draw(Field *f, const Unit *u, SDL_Surface *dst, int x, int y)
{
    static const char *names[] = {NULL, "SMALL", "MIDDLE", "LARGE", "HUGE"};
    if (!f->system || u->state == 10)
        return;
    int s = race_word(u->race, 0x38);
    if (s <= 0)
        return;
    if (s > 4)
        s = 4;
    int ai = apd_find_anim(f->system, names[s]);
    if (ai < 0 || f->system->anims[ai].nentries == 0)
        return;
    apd_draw_pattern(f->system, f->system->anims[ai].entries[0].pattern, dst, x, y, 0);
}

/* Sprites with x+y == diagonal: shadow (priority 2) then body (4). */
static void draw_sprites(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy)
{
    DrawCtx *c = ud;
    Field *f = c->f;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->apd || u->x + u->y != diagonal)
                continue;
            int wx, wy;
            map_tile_world(f->map, u->x, u->y, &wx, &wy);
            if (pass == 0)
                shadow_draw(f, u, dst, wx - sx, wy - sy);
            else
                apd_player_draw(&u->anim, c->now, dst, wx - sx, wy - sy);
        }
}

void field_draw(Field *f, SDL_Surface *dst, Uint32 now)
{
    DrawCtx c = {f, now};
    map_draw(f->map, dst, f->scroll_x, f->scroll_y, draw_sprites, &c);
}
