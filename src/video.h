/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Video: the original runs at 640x480, 8-bit paletted (DirectDraw), remapping
 * each asset's palette into one hardware palette. We instead compose in 32-bit
 * ARGB (every 8-bit asset keeps its own palette) and upscale via an SDL texture. */
#ifndef FARLAND_VIDEO_H
#define FARLAND_VIDEO_H

#include <SDL.h>

#define SCREEN_W 640
#define SCREEN_H 480

int video_init(const char *title, int scale);
void video_shutdown(void);
void video_set_fullscreen(int on);
int video_is_fullscreen(void);
void video_set_scale(int scale);
/* How the 640x480 frame is shown (farland.cfg keep_aspect / scale_filter / border). */
enum { VIDEO_SHARP = 0, VIDEO_NEAREST = 1, VIDEO_LINEAR = 2 };
enum { VIDEO_BORDER_BLUR = 0, VIDEO_BORDER_BLACK = 1 };
void video_set_display(int keep_aspect, int filter, int border);
void video_set_window_size(int w, int h); /* test aid (--window WxH): also turns the windowed 4:3 snap off */
void video_resize_like_user(int w, int h); /* test aid */
void video_window_size(int *w, int *h);   /* test aid */
int video_save_window(const char *path);  /* test aid: save the composed window (bars, blur, scaling) as BMP */
/* Pointer position in 640 x 480 game coordinates (accounts for window scaling / letterboxing) and the reverse warp
 * (SetCursorPos in the original). */
void video_mouse_pos(int *x, int *y);
void video_map_event(SDL_Event *e); /* real mouse events: window -> game coordinates */
void video_layout_rect(SDL_Rect *dst, int w, int h, int keep); /* the frame inside a w x h output (keep = 4:3 with bars) */
int  video_map_event_with(SDL_Event *e, Uint32 wid, const SDL_Rect *d, int ow, int oh, int ww, int wh); /* pure part, for tests */
void video_warp_mouse(int x, int y);
void video_virtual_mouse(int x, int y); /* test aid: the pointer position follows injected mouse events */
void video_pointer(int *x, int *y, int *warps); /* test aid: pointer position + number of warps so far */

/* 32-bit ARGB screen surface the game draws into. */
SDL_Surface *video_screen(void);

/* Load a BMP (from the game dir, SZDD-aware) as-is (usually 8-bit indexed). */
SDL_Surface *video_load_bmp(const char *relpath);

/* Convert an 8-bit surface to ARGB, making palette index `key` transparent
 * (key < 0: opaque). Does not free the source. */
SDL_Surface *video_to_argb(SDL_Surface *src, int key);

/* Nearest-pixel (rounded) stretch of src rect s onto dst rect d, clipped to dst's clip rect; both 32-bit ARGB. keyed: source
 * pixels with alpha 0 are skipped (a colour-keyed DirectDraw Blt), else the copy is opaque. */
void video_stretch(SDL_Surface *src, SDL_Rect s, SDL_Surface *dst, SDL_Rect d, int keyed);

/* Re-render an ARGB surface made by video_to_argb from its (re-graded) 8-bit source. */
void video_bake_argb(SDL_Surface *dst, SDL_Surface *src, int key);

/* Present the screen. brightness 0..256 (256 = normal) for fades. */
void video_present(int brightness);

/* Save the current screen to a BMP file (testing aid). */
int video_save(const char *path);

#endif
