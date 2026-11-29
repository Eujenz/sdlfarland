#include "field.h"

#include <ctype.h>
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

int path_dir(char c, int *dx, int *dy)
{
    /* screen compass: n = up-right (-y), e = down-right (+x),
     * s = down-left (+y), w = up-left (-x)  -- see script-semantics.md */
    switch (tolower((unsigned char)c)) {
    case 'n': *dx = 0; *dy = -1; return 3;
    case 'e': *dx = 1; *dy = 0; return 1;
    case 's': *dx = 0; *dy = 1; return 0;
    case 'w': *dx = -1; *dy = 0; return 2;
    default: *dx = *dy = 0; return -1;
    }
}

void unit_play(Unit *u, const char *base, int flags, Uint32 now)
{
    if (!u->apd)
        return;
    char name[48];
    snprintf(name, sizeof(name), "%s%s", facing_prefix(u->facing), base);
    int ai = apd_find_anim(u->apd, name);
    if (ai < 0)
        ai = apd_find_anim(u->apd, base);
    if (ai < 0)
        return; /* keep current anim */
    if (facing_flip(u->facing) && apd_find_anim(u->apd, base) != ai)
        flags |= APD_HFLIP;
    snprintf(u->anim_base, sizeof(u->anim_base), "%s", base);
    apd_play(&u->anim, u->apd, ai, flags, now);
}

static const char *state_anim(const Unit *u)
{
    if (u->state == 10)
        return "HIDE";
    if (u->state == 4)
        return "S/DAMAGE";
    if (u->state == 5)
        return "A/DAMAGE";
    if (u->state == 1 || u->state == 2 || u->state == 3 || u->state == 8 || u->state == 9)
        return "DOWN_DAMAGE";
    return "STAND";
}

static void unit_idle(Unit *u, Uint32 now)
{
    /* in script mode named sprites rest on SET when they have one */
    if (u->is_char && u->variant == 'V') {
        if (u->apd) {
            char nm[16];
            snprintf(nm, sizeof(nm), "%sSET", facing_prefix(u->facing));
            if (apd_find_anim(u->apd, nm) >= 0) {
                unit_play(u, "SET", APD_RUN | APD_LOOP, now);
                return;
            }
        }
    }
    unit_play(u, state_anim(u), APD_RUN | APD_LOOP, now);
}

void unit_set_facing(Unit *u, int facing, Uint32 now)
{
    u->facing = facing;
    if (u->anim_base[0]) {
        char base[32];
        snprintf(base, sizeof(base), "%s", u->anim_base);
        unit_play(u, base, APD_RUN | APD_LOOP, now);
    }
}

static void load_char_sprite(Unit *u, char letter)
{
    char name[32];
    snprintf(name, sizeof(name), "CHAR_%02d%c", u->race, toupper((unsigned char)letter));
    Apd *a = apd_get(name);
    if (!a && letter != 'A') {
        snprintf(name, sizeof(name), "CHAR_%02dA", u->race);
        a = apd_get(name);
        letter = 'A';
    }
    u->apd = a;
    u->variant = (char)toupper((unsigned char)letter);
    snprintf(u->sprite, sizeof(u->sprite), "%s", name);
}

void unit_set_variant(Field *f, Unit *u, char letter, Uint32 now)
{
    (void)f;
    if (!u->is_char)
        return;
    load_char_sprite(u, letter);
    unit_idle(u, now);
}

static void unit_setup(Field *f, Unit *u, Uint32 now)
{
    u->apd = NULL;
    u->is_char = 0;
    if (u->race == 68 || u->race >= race_count() || (u->state == 10 && u->mode != 7)) {
        u->hidden = 1; /* invisible placeholder */
        return;
    }
    u->is_char = 1;
    char letter = 'A';
    if (f->script_mode && u->id != 10 && u->id < 30 && u->race != 66 && u->race != 71 && u->race != 72)
        letter = 'V';
    load_char_sprite(u, letter);
    if (!u->apd)
        return;
    unit_idle(u, now);
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "unit id=%d race=%d at (%d,%d) %s anim=%s\n", u->id, u->race, u->x, u->y, u->sprite,
                u->anim_base);
}

void unit_start_path(Unit *u, const char *action, const char *path, Uint32 now)
{
    snprintf(u->action, sizeof(u->action), "%s", action);
    snprintf(u->path, sizeof(u->path), "%s", path);
    u->path_len = (int)strlen(u->path);
    u->path_pos = 0;
    u->walk_phase = 0;
    u->moving = u->path_len > 0;
    (void)now;
}

int unit_busy(const Unit *u)
{
    return u->moving || (u->apd && !u->anim.finished && !(u->anim.flags & APD_LOOP));
}

/* Map a path action to the APD anim base for one tile. */
static void action_anim(const Unit *u, int phase, char *out, size_t cap)
{
    const char *a = u->action;
    if (!SDL_strcasecmp(a, "walk"))
        snprintf(out, cap, "WALK%d", 1 + (phase & 1));
    else if (!SDL_strcasecmp(a, "run"))
        snprintf(out, cap, "RUN%d", 1 + (phase & 1));
    else {
        /* other actions are anim names themselves (walka, fly, roll, dragged...) */
        snprintf(out, cap, "%s", a);
        for (char *p = out; *p; p++)
            *p = (char)toupper((unsigned char)*p);
    }
}

static void path_begin_step(Unit *u, Uint32 now)
{
    int dx, dy;
    int fc = path_dir(u->path[u->path_pos], &dx, &dy);
    if (fc >= 0)
        u->facing = fc;
    char base[32];
    action_anim(u, u->walk_phase, base, sizeof(base));
    unit_play(u, base, APD_RUN, now);
}

static void path_update(Unit *u, Uint32 now)
{
    if (!u->moving)
        return;
    if (u->anim.anim < 0 || u->anim.flags & APD_LOOP) {
        /* not started yet (or idle loop): start the first step */
        path_begin_step(u, now);
        if (u->anim.anim < 0 || (u->anim.flags & APD_LOOP)) {
            /* no walk anim available: teleport tile by tile */
            int dx, dy;
            path_dir(u->path[u->path_pos], &dx, &dy);
            u->x += dx;
            u->y += dy;
            if (++u->path_pos >= u->path_len) {
                u->moving = 0;
                unit_idle(u, now);
            }
            return;
        }
        return;
    }
    if (!u->anim.finished)
        return;
    /* step done: commit the tile move, reset the sprite offset */
    int dx, dy;
    path_dir(u->path[u->path_pos], &dx, &dy);
    u->x += dx;
    u->y += dy;
    u->walk_phase++;
    if (++u->path_pos >= u->path_len) {
        u->moving = 0;
        unit_idle(u, now);
        return;
    }
    path_begin_step(u, now);
}

int field_load_map(Field *f, int map_no)
{
    Map *m = map_load(map_no);
    if (!m)
        return -1;
    map_free(f->map);
    f->map = m;
    return 0;
}

int field_load_units(Field *f, int stage_no)
{
    if (stage_load_units(&f->stage, stage_no) < 0) {
        fprintf(stderr, "field: no units for stage %d\n", stage_no);
        return -1;
    }
    Uint32 now = SDL_GetTicks();
    for (int k = 0; k < f->stage.nunits; k++)
        unit_setup(f, &f->stage.units[k], now);
    return 0;
}

int field_load(Field *f, int map_no, int stage_no)
{
    int sm = f->script_mode;
    memset(f, 0, sizeof(*f));
    f->script_mode = sm;
    if (!g_race)
        g_race = res_load("DATA/RACE.DAT", &g_race_size);
    f->system = apd_get("SYSTEM");
    if (field_load_map(f, map_no) != 0)
        return -1;
    if (stage_no >= 0)
        field_load_units(f, stage_no);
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
    if (!f->map)
        return;
    int wx, wy;
    map_tile_world(f->map, x, y, &wx, &wy);
    f->scroll_x = wx - SCREEN_W / 2;
    f->scroll_y = wy - SCREEN_H / 2;
    map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
}

Unit *field_unit(Field *f, int id)
{
    for (int k = 0; k < f->stage.nunits; k++)
        if (f->stage.units[k].used && f->stage.units[k].id == id)
            return &f->stage.units[k];
    return NULL;
}

Unit *field_spawn(Field *f, const char *sprite, int id, int x, int y)
{
    Unit *u = field_unit(f, id);
    if (!u) {
        if (f->stage.nunits >= MAX_UNITS)
            return NULL;
        u = &f->stage.units[f->stage.nunits++];
    }
    memset(u, 0, sizeof(*u));
    u->used = 1;
    u->id = (int16_t)id;
    u->race = -1;
    u->x = x;
    u->y = y;
    snprintf(u->sprite, sizeof(u->sprite), "%s", sprite);
    u->apd = apd_get(sprite);
    unit_play(u, "STAND", APD_RUN | APD_LOOP, SDL_GetTicks());
    if (u->anim.anim < 0 && u->apd && u->apd->nanims > 0)
        apd_play(&u->anim, u->apd, 0, APD_RUN | APD_LOOP, SDL_GetTicks());
    return u;
}

void field_remove(Field *f, int id)
{
    Unit *u = field_unit(f, id);
    if (u)
        u->used = 0;
}

void field_update(Field *f, Uint32 now)
{
    for (int k = 0; k < f->stage.nunits; k++) {
        Unit *u = &f->stage.units[k];
        if (!u->used || !u->apd)
            continue;
        apd_update(&u->anim, now);
        path_update(u, now);
    }
}

typedef struct {
    Field *f;
    Uint32 now;
} DrawCtx;

static void shadow_draw(Field *f, const Unit *u, SDL_Surface *dst, int x, int y)
{
    static const char *names[] = {NULL, "SMALL", "MIDDLE", "LARGE", "HUGE"};
    if (!f->system || u->state == 10 || !u->is_char)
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

/* Sprites with x+y == diagonal: shadows (priority 2) then bodies (4). */
static void draw_sprites(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy)
{
    DrawCtx *c = ud;
    Field *f = c->f;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used || !u->apd || u->hidden || u->x + u->y != diagonal)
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
    if (!f->map)
        return;
    DrawCtx c = {f, now};
    map_draw(f->map, dst, f->scroll_x, f->scroll_y, draw_sprites, &c);
}
