#include "video.h"

#include <stdlib.h>

#include "res.h"

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static SDL_Surface *g_screen; /* 8-bit indexed */
static SDL_Surface *g_rgb;    /* 32-bit staging */

int video_init(const char *title, int scale)
{
    if (scale < 1)
        scale = 1;
    g_window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                SCREEN_W * scale, SCREEN_H * scale, SDL_WINDOW_RESIZABLE);
    if (!g_window)
        return -1;
    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_renderer)
        g_renderer = SDL_CreateRenderer(g_window, -1, 0);
    if (!g_renderer)
        return -1;
    SDL_RenderSetLogicalSize(g_renderer, SCREEN_W, SCREEN_H);
    g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  SCREEN_W, SCREEN_H);
    g_screen = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 8, SDL_PIXELFORMAT_INDEX8);
    g_rgb = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!g_texture || !g_screen || !g_rgb)
        return -1;
    return 0;
}

void video_shutdown(void)
{
    SDL_FreeSurface(g_rgb);
    SDL_FreeSurface(g_screen);
    SDL_DestroyTexture(g_texture);
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
}

SDL_Surface *video_screen(void)
{
    return g_screen;
}

SDL_Surface *video_load_bmp(const char *relpath)
{
    size_t sz = 0;
    uint8_t *buf = res_load(relpath, &sz);
    if (!buf)
        return NULL;
    SDL_RWops *rw = SDL_RWFromConstMem(buf, (int)sz);
    SDL_Surface *s = SDL_LoadBMP_RW(rw, 1);
    free(buf);
    return s;
}

void video_set_palette_from(SDL_Surface *s)
{
    if (s && s->format->palette)
        SDL_SetPaletteColors(g_screen->format->palette, s->format->palette->colors, 0,
                             s->format->palette->ncolors);
}

void video_present(int brightness)
{
    SDL_Palette *pal = g_screen->format->palette;
    SDL_Color saved[256];
    int fade = brightness < 256;
    if (fade) {
        SDL_memcpy(saved, pal->colors, sizeof(saved));
        SDL_Color tmp[256];
        for (int i = 0; i < 256; i++) {
            tmp[i].r = (Uint8)(saved[i].r * brightness / 256);
            tmp[i].g = (Uint8)(saved[i].g * brightness / 256);
            tmp[i].b = (Uint8)(saved[i].b * brightness / 256);
            tmp[i].a = 255;
        }
        SDL_SetPaletteColors(pal, tmp, 0, 256);
    }
    SDL_BlitSurface(g_screen, NULL, g_rgb, NULL);
    if (fade)
        SDL_SetPaletteColors(pal, saved, 0, 256);
    SDL_UpdateTexture(g_texture, NULL, g_rgb->pixels, g_rgb->pitch);
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
    SDL_RenderPresent(g_renderer);
}
