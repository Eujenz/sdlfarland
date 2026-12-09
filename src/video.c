/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "video.h"

#include <stdio.h>
#include <stdlib.h>

#include "clock.h"
#include "res.h"

static SDL_Window *g_window;
static SDL_Renderer *g_renderer;
static SDL_Texture *g_texture;
static SDL_Surface *g_screen; /* 32-bit ARGB */

/* presentation: the 640x480 frame is placed by hand (no SDL logical size, which would clip the blurred border) */
enum { BLUR_N = 4 };
static int g_keep = 1, g_filter = VIDEO_SHARP, g_border = VIDEO_BORDER_BLUR;
static int g_snap_off;      /* test aid (--window): keep the requested window size */
static SDL_Texture *g_rt;   /* sharp scaling target: 640k x 480k */
static int g_rt_k;
static SDL_Texture *g_blur[BLUR_N]; /* 160x120, 80x60 (accumulates over time), 40x30, 20x15 */
static int g_blur_state;    /* 0 = not tried, 1 = ok, -1 = unavailable */
static int g_acc_fresh;     /* the accumulation target must take the next frame as is */
static int g_snap_w, g_snap_h; /* pending window snap (0 = none) */
static int g_snap_tw, g_snap_th; /* last snap target we asked for (anti feedback loop) */
static int g_last_w, g_last_h;

/* Windowed 4:3 snap: remember the size the user dragged to; video_present applies the snap on the main thread. */
static int window_free(void)
{
    Uint32 f = SDL_GetWindowFlags(g_window);
    return !(f & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED));
}

static int SDLCALL window_watch(void *ud, SDL_Event *e)
{
    (void)ud;
    if (e->type != SDL_WINDOWEVENT || e->window.event != SDL_WINDOWEVENT_SIZE_CHANGED || !g_window ||
        e->window.windowID != SDL_GetWindowID(g_window))
        return 0;
    int w = e->window.data1, h = e->window.data2;
    int pw = g_last_w, ph = g_last_h;
    g_last_w = w;
    g_last_h = h;
    if (!g_keep || g_snap_off || !window_free() || w < 64 || h < 48)
        return 0;
    if (w * 3 == h * 4) {
        g_snap_w = g_snap_h = 0;
        return 0;
    }
    /* follow whichever edge the user moved more (relative to the old size) */
    int dw = abs(w - pw), dh = abs(h - ph);
    int tw, th;
    if (dw * ph >= dh * pw || !pw) {
        tw = w & ~3;
        th = tw * 3 / 4;
    } else {
        th = h & ~3;
        tw = th * 4 / 3;
    }
    if (tw == w && th == h)
        return 0;
    if (tw == g_snap_tw && th == g_snap_th) /* we already asked for this and the window refused: do not loop */
        return 0;
    g_snap_w = tw;
    g_snap_h = th;
    return 0;
}

static void apply_snap(void)
{
    if (!g_snap_w || !g_window)
        return;
    int tw = g_snap_w, th = g_snap_h;
    g_snap_w = g_snap_h = 0;
    if (!window_free())
        return;
    SDL_Rect ub;
    if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(g_window), &ub) == 0 && ub.h > 0 && (th > ub.h || tw > ub.w)) {
        th = ub.h & ~3;
        tw = th * 4 / 3;
        if (tw > ub.w) {
            tw = ub.w & ~3;
            th = tw * 3 / 4;
        }
    }
    g_snap_tw = tw;
    g_snap_th = th;
    SDL_SetWindowSize(g_window, tw, th);
}

/* the largest scale <= `scale` whose window (frame included) fits the display's usable area: at window_scale 2 (1280x960) a 1366x768
 * laptop or a 1080p screen at 150 % (1280x720 for a DPI-unaware program) had the title bar or the bottom off the screen */
static int fit_scale(int scale)
{
    SDL_Rect ub;
    int top = 0, left = 0, bottom = 0, right = 0;
    if (!g_window || g_snap_off || SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(g_window), &ub) != 0 || ub.w <= 0 || ub.h <= 0)
        return scale;
    if (SDL_GetWindowBordersSize(g_window, &top, &left, &bottom, &right) != 0)
        top = 32, left = right = bottom = 8; /* not known before the window is shown: a typical Windows frame */
    int want = scale;
    while (scale > 1 && (SCREEN_W * scale + left + right > ub.w || SCREEN_H * scale + top + bottom > ub.h))
        scale--;
    if (scale != want)
        fprintf(stderr, "video: window scale %d does not fit the usable %dx%d desktop, using %d\n", want, ub.w, ub.h, scale);
    return scale;
}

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
    int fit = fit_scale(scale);
    if (fit != scale) {
        SDL_SetWindowSize(g_window, SCREEN_W * fit, SCREEN_H * fit);
        SDL_SetWindowPosition(g_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    /* turbo (test) mode: no vsync wait */
    g_renderer = SDL_CreateRenderer(g_window, -1,
                                    SDL_RENDERER_ACCELERATED | (farland_virtual_time() ? 0 : SDL_RENDERER_PRESENTVSYNC));
    if (!g_renderer)
        g_renderer = SDL_CreateRenderer(g_window, -1, 0);
    if (!g_renderer)
        return -1;
    /* XRGB: the alpha byte of the back buffer is irrelevant, which keeps the blur accumulation (alpha blend) exact */
    g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                  SCREEN_W, SCREEN_H);
    g_screen = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!g_texture || !g_screen)
        return -1;
    SDL_GetWindowSize(g_window, &g_last_w, &g_last_h);
    SDL_AddEventWatch(window_watch, NULL);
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
    scale = fit_scale(scale);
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

/* The frame's rectangle inside an output of w x h pixels: the whole output, or with `keep` the largest 4:3 rectangle centred in it (bars). */
void video_layout_rect(SDL_Rect *dst, int w, int h, int keep)
{
    if (!keep) {
        *dst = (SDL_Rect){0, 0, w, h};
    } else if ((long)w * SCREEN_H <= (long)h * SCREEN_W) {
        dst->w = w;
        dst->h = w * SCREEN_H / SCREEN_W;
    } else {
        dst->h = h;
        dst->w = h * SCREEN_W / SCREEN_H;
    }
    if (keep) {
        dst->x = (w - dst->w) / 2;
        dst->y = (h - dst->h) / 2;
    }
    if (dst->w < 1)
        dst->w = 1;
    if (dst->h < 1)
        dst->h = 1;
}

/* destination rectangle of the frame in renderer output pixels (high-DPI aware), plus the output / window sizes */
static void layout(SDL_Rect *dst, int *ow, int *oh, int *ww, int *wh)
{
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(g_renderer, &w, &h);
    SDL_GetWindowSize(g_window, ww, wh);
    if (w < 1 || h < 1) {
        w = *ww;
        h = *wh;
    }
    *ow = w;
    *oh = h;
    video_layout_rect(dst, w, h, g_keep);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void video_mouse_pos(int *x, int *y)
{
    int wx, wy;
    if (g_vm_on) {
        *x = g_vmx;
        *y = g_vmy;
        return;
    }
    *x = *y = 0;
    if (!g_renderer || !g_window)
        return;
    SDL_GetMouseState(&wx, &wy);
    SDL_Rect d;
    int ow, oh, ww, wh;
    layout(&d, &ow, &oh, &ww, &wh);
    double px = (double)wx * ow / (ww > 0 ? ww : 1), py = (double)wy * oh / (wh > 0 ? wh : 1);
    *x = clampi((int)((px - d.x) * SCREEN_W / d.w), 0, SCREEN_W - 1); /* clicks in the border land on the frame edge */
    *y = clampi((int)((py - d.y) * SCREEN_H / d.h), 0, SCREEN_H - 1);
}

/* Real mouse events carry window coordinates; SDL_RenderSetLogicalSize used to convert them to 640x480 for us.
 * Events injected by the test drivers and the FS2 hotkeys (SDL_PushEvent, windowID 0) are already in game
 * coordinates and are left alone, exactly as SDL's own renderer watch did. */
/* Pure part of video_map_event (tests/video_map_test.c): `e` is a mouse event that belongs to window `wid`; its window coordinates become game
 * coordinates for a frame at `d` inside an output of ow x oh pixels, shown in a window of ww x wh points (ow / ww = the high-DPI ratio).
 * windowID 0 (events pushed by the test drivers and the hotkeys) or another window: untouched. Returns 1 when the event was mapped. */
int video_map_event_with(SDL_Event *e, Uint32 wid, const SDL_Rect *d, int ow, int oh, int ww, int wh)
{
    int *px, *py, *rx = NULL, *ry = NULL;
    Uint32 evid;
    if (e->type == SDL_MOUSEMOTION) {
        evid = e->motion.windowID;
        px = &e->motion.x;
        py = &e->motion.y;
        rx = &e->motion.xrel;
        ry = &e->motion.yrel;
    } else if (e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP) {
        evid = e->button.windowID;
        px = &e->button.x;
        py = &e->button.y;
    } else
        return 0;
    if (evid == 0 || evid != wid)
        return 0;
    double sx = (double)ow / (ww > 0 ? ww : 1) * SCREEN_W / d->w, sy = (double)oh / (wh > 0 ? wh : 1) * SCREEN_H / d->h;
    double fx = (double)*px * ow / (ww > 0 ? ww : 1), fy = (double)*py * oh / (wh > 0 ? wh : 1);
    *px = clampi((int)((fx - d->x) * SCREEN_W / d->w), 0, SCREEN_W - 1); /* clicks in the border land on the frame edge */
    *py = clampi((int)((fy - d->y) * SCREEN_H / d->h), 0, SCREEN_H - 1);
    if (rx) {
        *rx = (int)(*rx * sx);
        *ry = (int)(*ry * sy);
    }
    return 1;
}

void video_map_event(SDL_Event *e)
{
    if (!g_renderer || !g_window)
        return;
    SDL_Rect d;
    int ow, oh, ww, wh;
    layout(&d, &ow, &oh, &ww, &wh);
    video_map_event_with(e, SDL_GetWindowID(g_window), &d, ow, oh, ww, wh);
}

void video_warp_mouse(int x, int y)
{
    g_warp_n++;
    if (g_vm_on) {
        g_vmx = x;
        g_vmy = y;
    }
    if (!g_window)
        return;
    int ix = x, iy = y;
    if (g_renderer) {
        SDL_Rect d;
        int ow, oh, ww, wh;
        layout(&d, &ow, &oh, &ww, &wh);
        double px = d.x + (x + 0.5) * d.w / SCREEN_W, py = d.y + (y + 0.5) * d.h / SCREEN_H; /* centre of the game pixel */
        ix = (int)(px * ww / ow);
        iy = (int)(py * wh / oh);
    }
    SDL_WarpMouseInWindow(g_window, ix, iy);
}

void video_shutdown(void)
{
    SDL_DelEventWatch(window_watch, NULL);
    SDL_DestroyTexture(g_rt);
    for (int i = 0; i < BLUR_N; i++)
        SDL_DestroyTexture(g_blur[i]);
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

void video_set_display(int keep_aspect, int filter, int border)
{
    g_keep = !!keep_aspect;
    g_filter = clampi(filter, VIDEO_SHARP, VIDEO_LINEAR);
    g_border = border == VIDEO_BORDER_BLACK ? VIDEO_BORDER_BLACK : VIDEO_BORDER_BLUR;
    g_snap_w = g_snap_h = 0;
    g_snap_tw = g_snap_th = 0;
}

void video_set_window_size(int w, int h)
{
    g_snap_off = 1;
    if (g_window && w > 0 && h > 0)
        SDL_SetWindowSize(g_window, w, h);
}

static SDL_Texture *make_target(int w, int h, SDL_ScaleMode mode)
{
    SDL_Texture *t = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, w, h);
    if (t)
        SDL_SetTextureScaleMode(t, mode);
    return t;
}

/* copy `src` over the whole of the current target through `mode` */
static void blit_to(SDL_Texture *dst, SDL_Texture *src, SDL_ScaleMode mode)
{
    SDL_SetRenderTarget(g_renderer, dst);
    SDL_SetTextureScaleMode(src, mode);
    SDL_RenderCopy(g_renderer, src, NULL, NULL);
}

static int blur_ready(void)
{
    if (g_blur_state)
        return g_blur_state > 0;
    static const int sz[BLUR_N][2] = {{160, 120}, {80, 60}, {40, 30}, {20, 15}};
    g_blur_state = 1;
    if (!SDL_RenderTargetSupported(g_renderer))
        g_blur_state = -1;
    for (int i = 0; i < BLUR_N && g_blur_state > 0; i++) {
        g_blur[i] = make_target(sz[i][0], sz[i][1], SDL_ScaleModeLinear);
        if (!g_blur[i])
            g_blur_state = -1;
    }
    if (g_blur_state < 0) {
        for (int i = 0; i < BLUR_N; i++) {
            SDL_DestroyTexture(g_blur[i]);
            g_blur[i] = NULL;
        }
    }
    g_acc_fresh = 1;
    return g_blur_state > 0;
}

/* Blur chain: frame -> 160x120 -> 80x60 (low-alpha accumulation, so a full-screen flash does not strobe the border) -> 40x30 -> 20x15 */
static void blur_update(int fresh)
{
    SDL_SetTextureColorMod(g_texture, 255, 255, 255);
    blit_to(g_blur[0], g_texture, SDL_ScaleModeLinear);
    SDL_SetRenderTarget(g_renderer, g_blur[1]);
    SDL_SetTextureScaleMode(g_blur[0], SDL_ScaleModeLinear);
    if (fresh || g_acc_fresh) {
        SDL_SetTextureBlendMode(g_blur[0], SDL_BLENDMODE_NONE);
        SDL_RenderCopy(g_renderer, g_blur[0], NULL, NULL);
        g_acc_fresh = 0;
    } else {
        SDL_SetTextureBlendMode(g_blur[0], SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(g_blur[0], 40);
        SDL_RenderCopy(g_renderer, g_blur[0], NULL, NULL);
        SDL_SetTextureBlendMode(g_blur[0], SDL_BLENDMODE_NONE);
    }
    blit_to(g_blur[2], g_blur[1], SDL_ScaleModeLinear);
    blit_to(g_blur[3], g_blur[2], SDL_ScaleModeLinear);
    SDL_SetRenderTarget(g_renderer, NULL);
}

/* compose one window frame (not presented yet); fresh = the border takes this frame as is (screenshots) */
static void compose(int brightness, int fresh)
{
    if (brightness < 0)
        brightness = 0;
    if (brightness > 256)
        brightness = 256;
    Uint8 m = (Uint8)(brightness >= 256 ? 255 : brightness);
    SDL_UpdateTexture(g_texture, NULL, g_screen->pixels, g_screen->pitch);
    SDL_Rect d;
    int ow, oh, ww, wh;
    layout(&d, &ow, &oh, &ww, &wh);
    int bars = d.x > 0 || d.y > 0 || d.w < ow || d.h < oh;
    int rt_ok = SDL_RenderTargetSupported(g_renderer);

    SDL_SetRenderTarget(g_renderer, NULL);
    SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_renderer);

    if (bars && g_border == VIDEO_BORDER_BLUR && rt_ok && blur_ready()) {
        blur_update(fresh);
        /* cover the whole window with the 4:3 blur (it overshoots the viewport on one axis) */
        SDL_Rect c = {0, 0, ow, oh};
        if ((long)ow * SCREEN_H >= (long)oh * SCREEN_W) {
            c.h = ow * SCREEN_H / SCREEN_W;
            c.y = (oh - c.h) / 2;
        } else {
            c.w = oh * SCREEN_W / SCREEN_H;
            c.x = (ow - c.w) / 2;
        }
        Uint8 bm = (Uint8)(m * 36 / 100); /* darkened; follows the fade */
        SDL_SetTextureScaleMode(g_blur[3], SDL_ScaleModeLinear);
        SDL_SetTextureColorMod(g_blur[3], bm, bm, bm);
        SDL_RenderCopy(g_renderer, g_blur[3], NULL, &c);
        SDL_SetTextureColorMod(g_blur[3], 255, 255, 255);
    }

    /* sharp: nearest into an integer-multiple target, then linear down/up into the destination */
    int sharp = g_filter == VIDEO_SHARP && rt_ok;
    if (sharp) {
        int need = (d.w + SCREEN_W - 1) / SCREEN_W, needh = (d.h + SCREEN_H - 1) / SCREEN_H;
        int k = clampi(need > needh ? need : needh, 1, 5);
        if (k != g_rt_k || !g_rt) {
            SDL_DestroyTexture(g_rt);
            g_rt = make_target(SCREEN_W * k, SCREEN_H * k, SDL_ScaleModeLinear);
            g_rt_k = k;
        }
        if (g_rt) {
            SDL_SetTextureColorMod(g_texture, 255, 255, 255);
            blit_to(g_rt, g_texture, SDL_ScaleModeNearest);
            SDL_SetRenderTarget(g_renderer, NULL);
            SDL_SetTextureScaleMode(g_rt, SDL_ScaleModeLinear);
            SDL_SetTextureColorMod(g_rt, m, m, m);
            SDL_RenderCopy(g_renderer, g_rt, NULL, &d);
            return;
        }
    }
    SDL_SetTextureScaleMode(g_texture, g_filter == VIDEO_NEAREST ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    SDL_SetTextureColorMod(g_texture, m, m, m);
    SDL_RenderCopy(g_renderer, g_texture, NULL, &d);
    SDL_SetTextureColorMod(g_texture, 255, 255, 255);
}

void video_present(int brightness)
{
    if (farland_nodraw)
        return;
    apply_snap();
    if (farland_turbo) {
        /* render one frame in K: GPU work is the slow part and nobody watches the screen */
        static unsigned n;
        if (n++ % FARLAND_TURBO_PRESENT_EVERY)
            return;
    }
    compose(brightness, 0);
    SDL_RenderPresent(g_renderer);
}

/* test aid: compose the current back buffer into the window and save the window's pixels (BMP) */
void video_resize_like_user(int w, int h) /* test aid: unlike video_set_window_size the 4:3 snap stays on */
{
    if (g_window)
        SDL_SetWindowSize(g_window, w, h);
}

void video_window_size(int *w, int *h)
{
    *w = *h = 0;
    if (g_window)
        SDL_GetWindowSize(g_window, w, h);
}

int video_save_window(const char *path)
{
    if (!g_renderer)
        return -1;
    int ow, oh, ww, wh;
    SDL_Rect d;
    layout(&d, &ow, &oh, &ww, &wh);
    compose(256, 1);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s)
        return -1;
    int r = SDL_RenderReadPixels(g_renderer, NULL, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    if (r == 0)
        r = SDL_SaveBMP(s, path);
    SDL_FreeSurface(s);
    SDL_RenderPresent(g_renderer); /* keep the double buffer in step with what the game draws next */
    return r;
}

int video_save(const char *path)
{
    return SDL_SaveBMP(g_screen, path);
}

void video_stretch(SDL_Surface *src, SDL_Rect s, SDL_Surface *dst, SDL_Rect d, int keyed)
{
    if (!src || !dst || s.w <= 0 || s.h <= 0 || d.w <= 0 || d.h <= 0)
        return;
    const SDL_Rect *c = &dst->clip_rect;
    for (int y = 0; y < d.h; y++) {
        int dy = d.y + y;
        int sy = s.y + (y * s.h + d.h / 2) / d.h; /* rounded: the closest to the originals' stretch (FS2 map 49) */
        if (dy < c->y || dy >= c->y + c->h || sy < 0 || sy >= src->h)
            continue;
        const Uint32 *sp = (const Uint32 *)((const Uint8 *)src->pixels + sy * src->pitch);
        Uint32 *dp = (Uint32 *)((Uint8 *)dst->pixels + dy * dst->pitch);
        for (int x = 0; x < d.w; x++) {
            int dx = d.x + x, sx = s.x + (x * s.w + d.w / 2) / d.w;
            if (dx < c->x || dx >= c->x + c->w || sx < 0 || sx >= src->w)
                continue;
            Uint32 v = sp[sx];
            if (!keyed || (v >> 24))
                dp[dx] = v | 0xFF000000u;
        }
    }
}

/* The FS2 palette emulation lives in video.c's translation unit so that tests linking video.c (rules_test) resolve it. */
#include "palfx.c"
