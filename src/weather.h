/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Map weather: the animated overlays the original draws on a few maps (docs/engine/battle.md "Battle weather").
 *
 *  FS1 (FS.EXE 0x41adb0 [mode 0x45cfb8 = map number]): snow on maps 8 12 13 14 28 78, rain on map 16; 60 sprites
 *    of MAP/SNOW.BMP / MAP/RAIN.BMP drawn over the finished frame, stepped every >= 50 ms; gated by the option
 *    DisableEffectAnime.
 *  FS2 (FS.EXE 0x420aea case 4 = 0x4211b5..0x4213a2, 0x4213a7..0x4215a6): maps 35 36 37 78 have a storm sky behind
 *    the map tiles: 11 scrolling cloud strips (MAP/ST35B.BMP) and a lightning bolt (MAP/ST35C.BMP) at a random x;
 *    in a battle (mode word 1) every strike also swaps the map palette entries 0x20..0x8f for the bolt image's palette
 *    and fades back to the master colours at 2 ms / step.
 *
 * The original draws the random numbers from the same generator as the battle (0x43d0c8 / 0x445218); the port uses a
 * private one so the battle RNG stream (and thus the regression results) stays independent of the frame timing. */
#ifndef FARLAND_WEATHER_H
#define FARLAND_WEATHER_H

#include <SDL.h>

#include "map.h"

void weather_set_game(int game_no);  /* 1 = FS1, 2 = FS2 */
void weather_set_disabled(int off);  /* option DisableEffectAnime (FS1 snow / rain only) */
void weather_set_star_speed(int v);  /* SYS 40: fall rate of the map-76 star field (0x46d274) */
void weather_set_scroll(int sx, int sy); /* camera of the field about to be drawn (FS1 map 30 / 31 / 32 sprites sit on map tiles) */
void weather_set_event(int event_no); /* current EVENT number (0x45cf8c): FS1 maps 30..32 flash only in events 40..49 (0x41a787) */
void weather_set_map(int map_no);    /* map (re)loaded: selects the weather of that map, or none */
void weather_clear(void);

/* once per drawn frame, before drawing: steps the animation (>= 50 ms apart); `battle` = the original's mode word 1 */
void weather_update(Uint32 now, int battle);
/* FS1 palette animations (0x419766 cases 0 / 2): once per frame after weather_update, with the loaded map */
void weather_update_map(Map *m, Uint32 now);
/* FS2: the sky behind the map tiles (call before map_draw; fills the screen black first) */
void weather_draw_back(SDL_Surface *dst, int bgx, int bgy); /* (bgx, bgy) = origin of the parallax background (map_bg_origin) */
/* FS1: the particles over the finished frame */
void weather_draw_front(SDL_Surface *dst);
int  weather_bg_shift(int w);              /* FS2 maps 23 / 26 / 52: columns the bg picture of width w is rotated to the left */
void weather_draw_stars(SDL_Surface *dst); /* map_draw hook: after the background, before tiles and sprites */
void weather_sat_backdrop(SDL_Surface *dst, int map_no); /* FS1 whole-map view, maps 30..32: the fill colour */
void weather_sat_sprites(SDL_Surface *dst, const Map *m, int x0, int y0, int cw, int ch); /* ... and the two sprites */
/* FS2 whole-map view: the backdrop of maps 26 35..37 42 52 54 57 69 into out (client at (0, 0), cw x ch); returns 1 when the
 * map's background picture is not drawn again under the map pages (maps 26 52 54 69) */
int  weather_sat_fs2(SDL_Surface *out, const Map *m, int map_no, int cw, int ch);
/* the background picture at the world origin (as rotated now), for the FS2 whole-map view */
void weather_sat_bg(SDL_Surface *dst, const Map *m);

#endif
