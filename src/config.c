/* SPDX-License-Identifier: GPL-3.0-or-later */
/* farland.cfg load / save / auto-detection. See config.h. */
#include "config.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL.h>

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void config_defaults(Config *c)
{
    memset(c, 0, sizeof *c);
    c->game = 1;
    c->music = MUSIC_MIDI;
    c->window_scale = 2;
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
    FILE *f = fopen(path, "r");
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
        else if (!strcmp(k, "font")) copy_str(c->font, sizeof c->font, v);
        else if (!strcmp(k, "ui_font")) copy_str(c->ui_font, sizeof c->ui_font, v);
    }
    fclose(f);
    config_sanitize(c);
    return 0;
}

int config_save(const Config *c, const char *path)
{
    FILE *f = fopen(path, "w");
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
    fprintf(f, "ui_font=%s\n", c->ui_font);
    static const char *flt[3] = {"sharp", "nearest", "linear"};
    fprintf(f, "keep_aspect=%d\nscale_filter=%s\nborder=%s\n", c->keep_aspect, flt[clampi(c->scale_filter, 0, 2)],
            c->border ? "black" : "blur");
    return fclose(f) == 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ detection */

static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && (st.st_mode & S_IFDIR);
}

static int is_file(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && (st.st_mode & S_IFREG);
}

/* Returns 1 (FS.EXE), 2 (FS2.EXE) or 0 when `dir` is not a game folder. */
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
    return kind;
}

static int find_cue_in(const char *dir, char *out, size_t n)
{
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !SDL_strcasecmp(e->d_name + l - 4, ".cue")) {
            snprintf(out, n, "%s/%s", dir, e->d_name);
            ok = 1;
        }
    }
    closedir(d);
    return ok;
}

int config_autodetect(Config *c)
{
    if (!c->game_dir[0] || !game_dir_kind(c->game_dir)) {
        static const char *rel[] = {".", "./FS", "../FS", "TGL/FS", "./fs", "../fs", "TGL/fs", "./Fs", "../Fs",
                                    "./tgl/fs", "./FS2", "../FS2", "TGL/FS2", "./fs2", "../fs2"};
        char *base = SDL_GetBasePath();
        c->game_dir[0] = 0;
        for (int pass = 0; pass < 2 && !c->game_dir[0]; pass++) {
            for (size_t i = 0; i < sizeof rel / sizeof rel[0] && !c->game_dir[0]; i++) {
                char p[500];
                if (pass == 0)
                    snprintf(p, sizeof p, "%s", rel[i]);
                else if (base)
                    snprintf(p, sizeof p, "%s%s", base, rel[i]);
                else
                    break;
                int k = game_dir_kind(p);
                if (k) {
                    snprintf(c->game_dir, sizeof c->game_dir, "%s", p);
                    if (k == 2)
                        c->game = 2;
                }
            }
        }
        if (base)
            SDL_free(base);
    }
    if (!c->cd_image[0] || !is_file(c->cd_image)) {
        c->cd_image[0] = 0;
        if (c->game_dir[0]) {
            char d[1100];
            const char *sub[] = {"", "/ISO", "/iso", "/../ISO", "/../iso", "/.."};
            for (int i = 0; i < 6 && !c->cd_image[0]; i++) {
                snprintf(d, sizeof d, "%s%s", c->game_dir, sub[i]);
                find_cue_in(d, c->cd_image, sizeof c->cd_image);
            }
        }
        if (c->cd_image[0] && !c->music_explicit)
            c->music = MUSIC_CD;
    }
    if (!c->cd_image[0] && c->music == MUSIC_CD)
        c->music = MUSIC_MIDI;
    return c->game_dir[0] != 0;
}
