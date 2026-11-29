/* Video: the original runs at 640x480, 8-bit paletted (DirectDraw).
 * We keep an 8-bit back buffer + palette and upscale through an SDL texture. */
#ifndef FARLAND_VIDEO_H
#define FARLAND_VIDEO_H

#include <SDL.h>

#define SCREEN_W 640
#define SCREEN_H 480

int video_init(const char *title, int scale);
void video_shutdown(void);

/* 8-bit indexed screen surface the game draws into. */
SDL_Surface *video_screen(void);

/* Load a BMP (from the game dir, SZDD-aware) as an 8-bit surface. */
SDL_Surface *video_load_bmp(const char *relpath);

/* Copy a surface's palette to the screen palette. */
void video_set_palette_from(SDL_Surface *s);

/* Present the screen (brightness 0..256, 256 = normal) for fades. */
void video_present(int brightness);

#endif
