/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "video.h"

#include <stdlib.h>

#include "clock.h"
#include "res.h"

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static SDL_Surface *g_screen; /* 32-bit ARGB */

int video_init(const char *title, int scale)
{
    if (scale < 1)
        scale = 1;
    if (farland_nodraw) { /* soak mode: only the software back buffer the game draws into (kept: some code reads it) */
        g_screen = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
        return g_screen ? 0 : -1;
    }
    g_window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                SCREEN_W * scale, SCREEN_H * scale, SDL_WINDOW_RESIZABLE);
    if (!g_window)
        return -1;
    /* turbo (test) mode: no vsync wait */
    g_renderer = SDL_CreateRenderer(g_window, -1,
                                    SDL_RENDERER_ACCELERATED | (farland_turbo ? 0 : SDL_RENDERER_PRESENTVSYNC));
    if (!g_renderer)
        g_renderer = SDL_CreateRenderer(g_window, -1, 0);
    if (!g_renderer)
        return -1;
    SDL_RenderSetLogicalSize(g_renderer, SCREEN_W, SCREEN_H);
    g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                  SCREEN_W, SCREEN_H);
    g_screen = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!g_texture || !g_screen)
        return -1;
    return 0;
}

void video_set_fullscreen(int on)
{
    if (g_window)
        SDL_SetWindowFullscreen(g_window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

int video_is_fullscreen(void)
{
    return g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
}

void video_set_scale(int scale)
{
    if (!g_window || scale < 1)
        return;
    if (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP)
        return;
    SDL_SetWindowSize(g_window, SCREEN_W * scale, SCREEN_H * scale);
    SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

/* test aid (--ctl / --input): injected mouse events do not move the real pointer, so the pointer position the UI code
 * reads (video_mouse_pos) follows the injected position, and video_warp_mouse moves it and is counted (probe "ptr") */
static int g_vm_on, g_vmx, g_vmy, g_warp_n;
void video_virtual_mouse(int x, int y)
{
    g_vm_on = 1;
    g_vmx = x;
    g_vmy = y;
}

void video_pointer(int *x, int *y, int *warps)
{
    video_mouse_pos(x, y);
    *warps = g_warp_n;
}

void video_mouse_pos(int *x, int *y)
{
    int wx, wy;
    float lx = 0, ly = 0;
    if (g_vm_on) {
        *x = g_vmx;
        *y = g_vmy;
        return;
    }
    SDL_GetMouseState(&wx, &wy);
    if (g_renderer)
        SDL_RenderWindowToLogical(g_renderer, wx, wy, &lx, &ly);
    *x = (int)lx;
    *y = (int)ly;
}

void video_warp_mouse(int x, int y)
{
    float wx = (float)x, wy = (float)y;
    int ix, iy;
    g_warp_n++;
    if (g_vm_on) {
        g_vmx = x;
        g_vmy = y;
    }
    if (!g_window)
        return;
    if (g_renderer)
        SDL_RenderLogicalToWindow(g_renderer, (float)x, (float)y, &ix, &iy);
    else {
        ix = (int)wx;
        iy = (int)wy;
    }
    SDL_WarpMouseInWindow(g_window, ix, iy);
}

void video_shutdown(void)
{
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
    /* BMP palettes store a reserved byte that SDL may read as alpha; the
     * original treats every entry as opaque. */
    if (s && s->format->palette) {
        SDL_Palette *p = s->format->palette;
        SDL_Color c[256];
        int n = p->ncolors < 256 ? p->ncolors : 256;
        for (int i = 0; i < n; i++) {
            c[i] = p->colors[i];
            c[i].a = 255;
        }
        SDL_SetPaletteColors(p, c, 0, n);
    }
    return s;
}

SDL_Surface *video_to_argb(SDL_Surface *src, int key)
{
    if (!src)
        return NULL;
    if (key >= 0 && src->format->palette)
        SDL_SetColorKey(src, SDL_TRUE, (Uint32)key);
    else
        SDL_SetColorKey(src, SDL_FALSE, 0);
    SDL_Surface *dst = SDL_CreateRGBSurfaceWithFormat(0, src->w, src->h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!dst)
        return NULL;
    SDL_FillRect(dst, NULL, 0x00000000);
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(src, NULL, dst, NULL);
    SDL_SetSurfaceBlendMode(dst, SDL_BLENDMODE_BLEND);
    return dst;
}

void video_bake_argb(SDL_Surface *dst, SDL_Surface *src, int key)
{
    if (key >= 0 && src->format->palette)
        SDL_SetColorKey(src, SDL_TRUE, (Uint32)key);
    else
        SDL_SetColorKey(src, SDL_FALSE, 0);
    SDL_SetSurfaceBlendMode(dst, SDL_BLENDMODE_NONE);
    SDL_FillRect(dst, NULL, 0x00000000);
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(src, NULL, dst, NULL);
    SDL_SetSurfaceBlendMode(dst, SDL_BLENDMODE_BLEND);
}

void video_present(int brightness)
{
    if (farland_nodraw)
        return;
    if (farland_turbo) {
        /* render one frame in K: GPU work is the slow part and nobody watches the screen */
        static unsigned n;
        if (n++ % FARLAND_TURBO_PRESENT_EVERY)
            return;
    }
    if (brightness < 0)
        brightness = 0;
    if (brightness > 256)
        brightness = 256;
    Uint8 m = (Uint8)(brightness >= 256 ? 255 : brightness);
    SDL_UpdateTexture(g_texture, NULL, g_screen->pixels, g_screen->pitch);
    SDL_SetTextureColorMod(g_texture, m, m, m);
    SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
    SDL_RenderPresent(g_renderer);
}

int video_save(const char *path)
{
    return SDL_SaveBMP(g_screen, path);
}

/* The FS2 palette emulation lives in video.c's translation unit so that tests linking video.c (rules_test) resolve it. */
#include "palfx.c"
