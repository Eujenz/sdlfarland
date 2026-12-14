/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* farland.cfg load / save / auto-detection. See config.h. */
#include "config.h"
#include "cue.h"
#include "u8file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void config_defaults(Config *c)
{
    memset(c, 0, sizeof *c);
    c->game = 1;
    c->music = MUSIC_MIDI;
    c->window_scale = 2;
    c->cursor_scale = 1;
    c->keep_aspect = 1; /* scale_filter 0 = sharp, border 0 = blur */
    c->sfx = 1;
    c->master_volume = 100;
    c->bgm_volume = 80;
    c->voice_volume = 100;
    c->sfx_volume = 100;
}

void config_sanitize(Config *c)
{
    c->game = c->game == 2 ? 2 : 1;
    c->music = clampi(c->music, MUSIC_CD, MUSIC_OFF);
    c->window_scale = clampi(c->window_scale, 1, 4);
    c->cursor_scale = clampi(c->cursor_scale, 1, 10);
    c->keep_aspect = !!c->keep_aspect;
    c->scale_filter = clampi(c->scale_filter, 0, 2);
    c->border = clampi(c->border, 0, 1);
    c->master_volume = clampi(c->master_volume, 0, 100);
    c->bgm_volume = clampi(c->bgm_volume, 0, 100);
    c->voice_volume = clampi(c->voice_volume, 0, 100);
    c->sfx_volume = clampi(c->sfx_volume, 0, 100);
    c->fullscreen = !!c->fullscreen;
    c->sfx = !!c->sfx;
    c->swap_mouse = !!c->swap_mouse;
    c->disable_zoom = !!c->disable_zoom;
    c->skip_battle_anim_friend = !!c->skip_battle_anim_friend;
    c->skip_battle_anim_enemy = !!c->skip_battle_anim_enemy;
    c->disable_palette_fx = !!c->disable_palette_fx;
    c->disable_effect_anim = !!c->disable_effect_anim;
    c->see_through = !!c->see_through;
    c->quick_save = !!c->quick_save;
    c->exp_double = !!c->exp_double;
    c->hero_leon = !!c->hero_leon;
}

const char *config_default_path(void)
{
    static char p[1024];
    char *base = SDL_GetBasePath();
    snprintf(p, sizeof p, "%sfarland.cfg", base ? base : "");
    if (base)
        SDL_free(base);
    return p;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
        *--e = 0;
    return s;
}

static int parse_bool(const char *v)
{
    if (!SDL_strcasecmp(v, "on") || !SDL_strcasecmp(v, "true") || !SDL_strcasecmp(v, "yes"))
        return 1;
    if (!SDL_strcasecmp(v, "off") || !SDL_strcasecmp(v, "false") || !SDL_strcasecmp(v, "no"))
        return 0;
    return atoi(v) != 0;
}

static void copy_str(char *dst, size_t n, const char *v)
{
    snprintf(dst, n, "%s", v);
}

int config_load(Config *c, const char *path)
{
    config_defaults(c);
    FILE *f = u8_fopen(path, "r");
    if (!f)
        return -1;
    char line[1200];
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (!*s || *s == '#' || *s == ';')
            continue;
        char *eq = strchr(s, '=');
        if (!eq)
            continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        if (!strcmp(k, "game_dir")) copy_str(c->game_dir, sizeof c->game_dir, v);
        else if (!strcmp(k, "game")) c->game = atoi(v);
        else if (!strcmp(k, "cd_image")) copy_str(c->cd_image, sizeof c->cd_image, v);
        else if (!strcmp(k, "music")) {
            c->music = !SDL_strcasecmp(v, "cd") ? MUSIC_CD : !SDL_strcasecmp(v, "off") ? MUSIC_OFF : MUSIC_MIDI;
            c->music_explicit = 1;
        }
        else if (!strcmp(k, "fullscreen")) c->fullscreen = parse_bool(v);
        else if (!strcmp(k, "window_scale")) c->window_scale = atoi(v);
        else if (!strcmp(k, "cursor_scale")) c->cursor_scale = atoi(v);
        else if (!strcmp(k, "keep_aspect")) c->keep_aspect = parse_bool(v);
        else if (!strcmp(k, "scale_filter"))
            c->scale_filter = !SDL_strcasecmp(v, "nearest") ? 1 : !SDL_strcasecmp(v, "linear") ? 2 : 0;
        else if (!strcmp(k, "border")) c->border = !SDL_strcasecmp(v, "black") ? 1 : 0;
        else if (!strcmp(k, "sfx")) c->sfx = parse_bool(v);
        else if (!strcmp(k, "master_volume")) c->master_volume = atoi(v);
        else if (!strcmp(k, "bgm_volume")) c->bgm_volume = atoi(v);
        else if (!strcmp(k, "voice_volume")) c->voice_volume = atoi(v);
        else if (!strcmp(k, "sfx_volume")) c->sfx_volume = atoi(v);
        else if (!strcmp(k, "swap_mouse")) c->swap_mouse = parse_bool(v);
        else if (!strcmp(k, "disable_zoom")) c->disable_zoom = parse_bool(v);
        else if (!strcmp(k, "skip_battle_anim_friend")) c->skip_battle_anim_friend = parse_bool(v);
        else if (!strcmp(k, "skip_battle_anim_enemy")) c->skip_battle_anim_enemy = parse_bool(v);
        else if (!strcmp(k, "disable_palette_fx")) c->disable_palette_fx = parse_bool(v);
        else if (!strcmp(k, "disable_effect_anim")) c->disable_effect_anim = parse_bool(v);
        else if (!strcmp(k, "see_through")) c->see_through = parse_bool(v);
        else if (!strcmp(k, "quick_save")) c->quick_save = parse_bool(v);
        else if (!strcmp(k, "exp_double")) c->exp_double = parse_bool(v);
        else if (!strcmp(k, "hero_leon")) c->hero_leon = parse_bool(v);
        else if (!strcmp(k, "font")) copy_str(c->font, sizeof c->font, v);
        else if (!strcmp(k, "ui_font")) copy_str(c->ui_font, sizeof c->ui_font, v);
    }
    fclose(f);
    config_sanitize(c);
    return 0;
}

int config_save(const Config *c, const char *path)
{
    FILE *f = u8_fopen(path, "w");
    if (!f)
        return -1;
    static const char *mus[3] = {"cd", "midi", "off"};
    fprintf(f, "# Farland Saga settings (key=value)\n");
    fprintf(f, "game_dir=%s\ngame=%d\ncd_image=%s\nmusic=%s\n", c->game_dir, c->game, c->cd_image,
            mus[clampi(c->music, 0, 2)]);
    fprintf(f, "fullscreen=%d\nwindow_scale=%d\nsfx=%s\n", c->fullscreen, c->window_scale, c->sfx ? "on" : "off");
    fprintf(f, "master_volume=%d\nbgm_volume=%d\nvoice_volume=%d\nsfx_volume=%d\n", c->master_volume,
            c->bgm_volume, c->voice_volume, c->sfx_volume);
    fprintf(f, "swap_mouse=%d\ndisable_zoom=%d\nskip_battle_anim_friend=%d\nskip_battle_anim_enemy=%d\n",
            c->swap_mouse, c->disable_zoom, c->skip_battle_anim_friend, c->skip_battle_anim_enemy);
    fprintf(f, "disable_palette_fx=%d\ndisable_effect_anim=%d\nsee_through=%d\nfont=%s\n", c->disable_palette_fx,
            c->disable_effect_anim, c->see_through, c->font);
    fprintf(f, "ui_font=%s\ncursor_scale=%d\n", c->ui_font, c->cursor_scale);
    fprintf(f, "quick_save=%d\nexp_double=%d\nhero_leon=%d\n", c->quick_save, c->exp_double, c->hero_leon);
    static const char *flt[3] = {"sharp", "nearest", "linear"};
    fprintf(f, "keep_aspect=%d\nscale_filter=%s\nborder=%s\n", c->keep_aspect, flt[clampi(c->scale_filter, 0, 2)],
            c->border ? "black" : "blur");
    return fclose(f) == 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ detection */

static int is_dir(const char *p) { return u8_kind(p) == 2; }

static int is_file(const char *p) { return u8_kind(p) == 1; }

/* True when the last path component of `dir` is "FS2" (the real FS2 install ships its exe as FS.EXE). */
static int dir_named_fs2(const char *dir)
{
    size_t n = strlen(dir);
    while (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == 0x5c))
        n--;
    size_t s = n;
    while (s > 0 && dir[s - 1] != '/' && dir[s - 1] != 0x5c)
        s--;
    return n - s == 3 && !SDL_strncasecmp(dir + s, "FS2", 3);
}

/* Returns 1 (FS.EXE), 2 (FS2.EXE, or FS.EXE inside a folder named FS2) or 0 when `dir` is not a game folder. */
static int game_dir_kind(const char *dir)
{
    static const char *exes1[] = {"FS.EXE", "fs.exe", "Fs.exe"};
    static const char *exes2[] = {"FS2.EXE", "fs2.exe", "Fs2.exe"};
    static const char *datas[] = {"DATA", "data", "Data"};
    char p[1100];
    int has_data = 0, kind = 0;
    for (int i = 0; i < 3 && !has_data; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, datas[i]);
        has_data = is_dir(p);
    }
    if (!has_data)
        return 0;
    for (int i = 0; i < 3 && !kind; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, exes1[i]);
        if (is_file(p))
            kind = 1;
    }
    for (int i = 0; i < 3 && !kind; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, exes2[i]);
        if (is_file(p))
            kind = 2;
    }
    if (kind == 1) {
        /* Both real installs ship their exe as FS.EXE, so look at the data: only FS2 has DATA/STAFF.LST and
         * DATA/EVENT00.DAT (FS1 has DATA/ENDING.TXT instead). The folder name FS2 is the last resort. */
        static const char *marks2[] = {"STAFF.LST", "staff.lst", "Staff.lst", "EVENT00.DAT", "event00.dat", "Event00.dat"};
        for (int d = 0; d < 3 && kind == 1; d++)
            for (int i = 0; i < 6 && kind == 1; i++) {
                snprintf(p, sizeof p, "%s/%s/%s", dir, datas[d], marks2[i]);
                if (is_file(p))
                    kind = 2;
            }
        if (kind == 1 && dir_named_fs2(dir))
            kind = 2;
    }
    return kind;
}

static const char *g_base_override; /* test hook: replaces SDL_GetBasePath() in detection */

void config_set_base_override(const char *base) { g_base_override = base; }

/* How well a CUE file name fits `game`: 2 = matches (FS2 / FS_), 1 = neutral (no "FS" in the name),
 * 0 = belongs to the other game. Only the file name counts, not the folders above it. */
static int cue_fit(const char *name, int game)
{
    const char *s = strrchr(name, '/');
    const char *b = strrchr(name, 0x5c); /* backslash */
    if (b && (!s || b > s))
        s = b;
    name = s ? s + 1 : name;
    int has_fs2 = 0, has_fs = 0;
    for (const char *p = name; *p; p++) {
        if (!SDL_strncasecmp(p, "FS2", 3))
            has_fs2 = 1;
        if (!SDL_strncasecmp(p, "FS", 2))
            has_fs = 1;
    }
    if (game == 2)
        return has_fs2 ? 2 : has_fs ? 0 : 1;
    return has_fs2 ? 0 : has_fs ? 2 : 1;
}

typedef struct {
    int game, need, best;
    char name[512];
} CuePick;

static int cue_pick_fn(const char *name, int folder, void *ud)
{
    CuePick *p = (CuePick *)ud;
    size_t l = strlen(name);
    if (!folder && l > 4 && !SDL_strcasecmp(name + l - 4, ".cue")) {
        int f = cue_fit(name, p->game);
        if (f > p->best && f >= p->need) {
            p->best = f;
            snprintf(p->name, sizeof p->name, "%s", name);
        }
    }
    return 0;
}

/* Picks a .cue in `dir`. need = 2: only a name that matches `game`; need = 0: any .cue
 * (best fitting one first). */
static int find_cue_in(const char *dir, int game, int need, char *out, size_t n)
{
    CuePick p = {game, need ? need : 0, -1, ""};
    u8_each_entry(dir, cue_pick_fn, &p);
    if (p.best < 0)
        return 0;
    snprintf(out, n, "%s/%s", dir, p.name);
    return 1;
}

/* Searches the usual places for a game folder. want 1/2 = only that game, 0 = any.
 * Returns the kind found (0 = none) and fills c->game_dir. */
static int detect_dir(Config *c, int want)
{
    static const char *rel[] = {".", "./FS", "../FS", "TGL/FS", "./fs", "../fs", "TGL/fs", "./Fs", "../Fs",
                                "./tgl/fs", "./FS2", "../FS2", "TGL/FS2", "./fs2", "../fs2"};
    char *sdl_base = g_base_override ? NULL : SDL_GetBasePath();
    const char *base = g_base_override ? g_base_override : sdl_base;
    int found = 0;
    for (int pass = 0; pass < 2 && !found; pass++) {
        for (size_t i = 0; i < sizeof rel / sizeof rel[0] && !found; i++) {
            char p[500];
            if (pass == 0)
                snprintf(p, sizeof p, "%s", rel[i]);
            else if (base)
                snprintf(p, sizeof p, "%s%s", base, rel[i]);
            else
                break;
            int k = game_dir_kind(p);
            if (k && (!want || k == want)) {
                snprintf(c->game_dir, sizeof c->game_dir, "%s", p);
                found = k;
            }
        }
    }
    if (sdl_base)
        SDL_free(sdl_base);
    return found;
}

static void find_cue(Config *c)
{
    const char *sub[] = {"", "/ISO", "/iso", "/../ISO", "/../iso", "/.."};
    char d[1100];
    c->cd_image[0] = 0;
    if (!c->game_dir[0])
        return;
    for (int need = 2; need >= 0 && !c->cd_image[0]; need -= 2)
        for (int i = 0; i < 6 && !c->cd_image[0]; i++) {
            snprintf(d, sizeof d, "%s%s", c->game_dir, sub[i]);
            find_cue_in(d, c->game, need, c->cd_image, sizeof c->cd_image);
        }
}

/* A "midi" folder (any case) in the game folder. */
static int midi_fn(const char *name, int folder, void *ud)
{
    (void)ud;
    return folder && !SDL_strcasecmp(name, "midi");
}

static int has_midi_dir(const char *game_dir)
{
    return game_dir[0] && u8_each_entry(game_dir, midi_fn, NULL);
}

/* A CD image counts only when its CUE can be read and names a data file that exists (a broken CUE used to leave CD selectable
 * while the BGM silently fell back to MIDI).  Cached: the launch dialog and F11 ask on every frame. */
static int cue_usable(const char *path)
{
    static char last[sizeof ((Config *)0)->cd_image];
    static long last_size = -2;
    static int last_ok;
    if (!path[0])
        return 0;
    long size = -1; /* the CUE's size is part of the key: a CUE fixed or replaced while the game runs is read again */
    FILE *f = u8_fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fclose(f);
    }
    if (strcmp(last, path) || size != last_size) {
        static CueSheet cs;
        char why[1200];
        snprintf(last, sizeof last, "%s", path);
        last_size = size;
        last_ok = cue_parse(path, &cs, why, sizeof why) == 0;
        if (!last_ok)
            fprintf(stderr, "farland: CD image not usable (%s): %s\n", why, path);
    }
    return last_ok;
}

int config_music_ok(const Config *c, int m)
{
    if (m == MUSIC_CD)
        return cue_usable(c->cd_image);
    if (m == MUSIC_MIDI)
        return has_midi_dir(c->game_dir);
    return m == MUSIC_OFF;
}

/* The port's own rule: a music source is kept only when its files exist. (FS.EXE's launch dialog 0x4217e1 only tries: its
 * GetDriveTypeA check enables control 1071, which dialog 156 does not have, so nothing is ever greyed.) */
static void fit_music(Config *c)
{
    if (config_music_ok(c, c->music))
        return;
    c->music = config_music_ok(c, MUSIC_MIDI) ? MUSIC_MIDI : config_music_ok(c, MUSIC_CD) ? MUSIC_CD : MUSIC_OFF;
}

/* The current folder, then the exe's own folder, when either holds a game. */
static int here_dir(Config *c)
{
    char *sdl_base = g_base_override ? NULL : SDL_GetBasePath();
    const char *base = g_base_override ? g_base_override : sdl_base;
    int k = game_dir_kind(".");
    if (k)
        snprintf(c->game_dir, sizeof c->game_dir, ".");
    else if (base && (k = game_dir_kind(base)) != 0)
        snprintf(c->game_dir, sizeof c->game_dir, "%s", base);
    if (sdl_base)
        SDL_free(sdl_base);
    return k;
}

/* c->game is the requested game. A valid game_dir decides the game by its kind. */
static int autodetect(Config *c, int cd_explicit, int cli2)
{
    int k = c->game_dir[0] ? game_dir_kind(c->game_dir) : 0;
    if (!k) {
        c->game_dir[0] = 0;
        /* the folder farland.exe runs in comes first, whatever game it holds: a game folder next to it (../FS) must
         * not win over the one it was copied into */
        k = here_dir(c);
        if (k && cli2 && k != 2) /* --fs2 beside an FS1 install: search on */
            k = 0, c->game_dir[0] = 0;
    }
    if (!k) {
        k = detect_dir(c, c->game);
        if (!k)
            k = detect_dir(c, 0);
    }
    if (k)
        c->game = k;
    if (!cd_explicit && c->cd_image[0] && cue_usable(c->cd_image) && cue_fit(c->cd_image, c->game) == 0)
        c->cd_image[0] = 0; /* stale: the saved image belongs to the other game */
    if (!c->cd_image[0] || !cue_usable(c->cd_image)) {
        find_cue(c);
        if (c->cd_image[0] && !c->music_explicit)
            c->music = MUSIC_CD;
    }
    if (c->game_dir[0])
        fit_music(c);
    return c->game_dir[0] != 0;
}

int config_autodetect(Config *c) { return autodetect(c, 0, 0); }

int config_resolve(Config *c, int cli_game, const char *cli_dir, const char *cli_cue)
{
    int want = cli_game == 2 ? 2 : c->game; /* --fs2 beats the saved game, which beats the default 1 */
    if (cli_dir) {
        snprintf(c->game_dir, sizeof c->game_dir, "%s", cli_dir);
        int k = game_dir_kind(c->game_dir);
        if (k && cli_game == 2 && k == 1)
            fprintf(stderr, "farland: --fs2 ignored, %s holds Farland Saga 1\n", c->game_dir);
        if (k)
            want = k;
    } else if (c->game_dir[0]) {
        /* a saved folder that holds a game decides the game (farland.exe copied into FS2 with game_dir=. keeps FS2);
         * only --fs2 against an FS1 folder, or a folder without a game, sends the search elsewhere */
        int k = game_dir_kind(c->game_dir);
        if (!k || (cli_game == 2 && k != 2))
            c->game_dir[0] = 0;
        else
            want = k;
    }
    c->game = want;
    if (cli_cue) {
        snprintf(c->cd_image, sizeof c->cd_image, "%s", cli_cue);
        c->music = MUSIC_CD;
    }
    return autodetect(c, cli_cue != NULL, cli_game == 2);
}
