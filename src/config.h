/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* User settings stored in farland.cfg (key=value, next to the executable).
 * Command-line flags are applied by main AFTER config_load() and override it. */
#ifndef FARLAND_CONFIG_H
#define FARLAND_CONFIG_H

enum { MUSIC_CD = 0, MUSIC_MIDI = 1, MUSIC_OFF = 2 };

typedef struct Config {
    char game_dir[512];   /* folder holding FS.EXE + DATA ("" = not found) */
    int  game;            /* 1 or 2 */
    char cd_image[512];   /* CUE path for CD-DA music ("" = none) */
    int  music;           /* MUSIC_CD / MUSIC_MIDI / MUSIC_OFF */
    int  fullscreen;
    int  window_scale;    /* 1..4 */
    int  cursor_scale;    /* mouse cursor size 1..10 (port option) */
    int  keep_aspect;     /* 1 = keep 4:3 (bars), 0 = stretch to fill */
    int  scale_filter;    /* VIDEO_SHARP / VIDEO_NEAREST / VIDEO_LINEAR (video.h values: 0 / 1 / 2) */
    int  border;          /* VIDEO_BORDER_BLUR (0) / VIDEO_BORDER_BLACK (1) */
    int  sfx;             /* 1 = on */
    int  master_volume, bgm_volume, voice_volume, sfx_volume; /* 0..100 */
    int  swap_mouse;      /* original ExchangeButton */
    int  disable_zoom;    /* DisableZoom */
    int  skip_battle_anim_friend, skip_battle_anim_enemy;
    int  disable_palette_fx, disable_effect_anim;
    int  quick_save;      /* port convenience option (not in the original): F6 quick save / F9 quick load, SAVE/QUICK.DAT */
    int  hero_leon;       /* port option (not in the original), FS1: the hero's name 雷龍 is shown as 里昂 */
    int  exp_double;      /* port convenience option (not in the original): battle EXP x2 */
    int  see_through;     /* FS2 `EnablePermiation`: front map parts over units are drawn dithered (0x41b51a flag 4) */
    char font[512];       /* TTF path ("" = built-in search) */
    char ui_font[512];    /* Win95 UI face: "" / "auto" = MingLiU from the system (Windows), "off" = game font, or a TTF/TTC path */
    int  music_explicit;  /* internal: "music" key was present */
} Config;

void config_defaults(Config *c);
/* Full path of farland.cfg next to the executable (SDL_GetBasePath); static buffer. */
const char *config_default_path(void);
/* Reads `path` over the defaults. Returns 0 if the file was read, -1 if missing (c = defaults). */
int  config_load(Config *c, const char *path);
/* Writes every key. Returns 0 on success. */
int  config_save(const Config *c, const char *path);
/* Fills game_dir (and game if only FS2.EXE) when empty / invalid, and cd_image when empty.
 * Returns 1 if game_dir is usable afterwards. Sets music=CD when an image is found and the
 * file did not choose a device. */
int  config_autodetect(Config *c);
/* Command line + saved settings -> final game_dir / game / cd_image. cli_game: 2 for --fs2 else 0;
 * cli_dir / cli_cue: NULL when not given. A valid game folder decides the game by its EXE (FS2.EXE = 2,
 * FS.EXE = 1); with no folder the requested game (--fs2, then saved `game`, then 1) picks the folder, and
 * a saved folder or CUE of the other game is re-detected. Returns 1 if game_dir is usable. */
int  config_resolve(Config *c, int cli_game, const char *cli_dir, const char *cli_cue);
/* Test hook: use `base` (with trailing slash) instead of SDL_GetBasePath() when searching; NULL = off. */
void config_set_base_override(const char *base);
/* Clamp every field into range. */
void config_sanitize(Config *c);
/* 1 when music source m (MUSIC_*) can play: CD needs a found .cue, MIDI a midi folder in game_dir; OFF always. */
int config_music_ok(const Config *c, int m);

#endif
