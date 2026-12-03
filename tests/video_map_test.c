/* SPDX-License-Identifier: GPL-3.0-or-later */
/* video_map_event_with / video_layout_rect: a real SDL mouse event (windowID != 0) is mapped from window to 640x480 game coordinates, an injected
 * event (windowID 0) is left alone. A fake layout stands in for the renderer, so no window or video driver is needed.
 *   gcc -std=c99 -Wall -Isrc -include clock.h -o out/video_map_test.exe tests/video_map_test.c src/video.c src/res.c src/clock.c $(pkg-config --cflags --libs sdl2) */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "video.h"

static int fails, total;
#define CHECK(c, ...) do { total++; if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define WID 7u

static SDL_Event mv(Uint32 wid, int x, int y, int xr, int yr)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION;
    e.motion.windowID = wid;
    e.motion.x = x;
    e.motion.y = y;
    e.motion.xrel = xr;
    e.motion.yrel = yr;
    return e;
}

static SDL_Event btn(Uint32 type, Uint32 wid, int x, int y)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.button.windowID = wid;
    e.button.x = x;
    e.button.y = y;
    return e;
}

/* ow x oh output, ww x wh window, keep = bars */
static int map(int ow, int oh, int ww, int wh, int keep, int wx, int wy, int *gx, int *gy)
{
    SDL_Rect d;
    video_layout_rect(&d, ow, oh, keep);
    SDL_Event e = btn(SDL_MOUSEBUTTONDOWN, WID, wx, wy);
    int r = video_map_event_with(&e, WID, &d, ow, oh, ww, wh);
    *gx = e.button.x;
    *gy = e.button.y;
    return r;
}

int main(int argc, char **argv)
{
    SDL_Rect d;
    int gx, gy;
    (void)argc;
    (void)argv;

    /* layout */
    video_layout_rect(&d, 1280, 960, 1);
    CHECK(d.x == 0 && d.y == 0 && d.w == 1280 && d.h == 960, "4:3 fills a 4:3 window: %d %d %d %d", d.x, d.y, d.w, d.h);
    video_layout_rect(&d, 1600, 900, 1);
    CHECK(d.w == 1200 && d.h == 900 && d.x == 200 && d.y == 0, "wide window: side bars: %d %d %d %d", d.x, d.y, d.w, d.h);
    video_layout_rect(&d, 800, 800, 1);
    CHECK(d.w == 800 && d.h == 600 && d.x == 0 && d.y == 100, "square window: bars above and below: %d %d %d %d", d.x, d.y, d.w, d.h);
    video_layout_rect(&d, 1600, 900, 0);
    CHECK(d.x == 0 && d.y == 0 && d.w == 1600 && d.h == 900, "stretch: whole output");

    /* 640x480 window, 1:1 */
    CHECK(map(640, 480, 640, 480, 1, 0, 0, &gx, &gy) && gx == 0 && gy == 0, "1:1 origin %d,%d", gx, gy);
    CHECK(map(640, 480, 640, 480, 1, 639, 479, &gx, &gy) && gx == 639 && gy == 479, "1:1 corner %d,%d", gx, gy);
    CHECK(map(640, 480, 640, 480, 1, 320, 240, &gx, &gy) && gx == 320 && gy == 240, "1:1 centre %d,%d", gx, gy);

    /* 2x window */
    map(1280, 960, 1280, 960, 1, 640, 480, &gx, &gy);
    CHECK(gx == 320 && gy == 240, "2x centre %d,%d", gx, gy);
    map(1280, 960, 1280, 960, 1, 1279, 959, &gx, &gy);
    CHECK(gx == 639 && gy == 479, "2x corner %d,%d", gx, gy);

    /* wide window 1600 x 900 with side bars (frame 1200 x 900 at x = 200) */
    map(1600, 900, 1600, 900, 1, 800, 450, &gx, &gy);
    CHECK(gx == 320 && gy == 240, "bars centre %d,%d", gx, gy);
    map(1600, 900, 1600, 900, 1, 200, 0, &gx, &gy);
    CHECK(gx == 0 && gy == 0, "bars: frame corner %d,%d", gx, gy);
    map(1600, 900, 1600, 900, 1, 1000, 225, &gx, &gy);
    CHECK(gx == 426 && gy == 120, "bars: inside %d,%d", gx, gy);

    /* border clamp: the bars land on the frame edge */
    map(1600, 900, 1600, 900, 1, 5, 450, &gx, &gy);
    CHECK(gx == 0 && gy == 240, "left bar clamps to x 0: %d,%d", gx, gy);
    map(1600, 900, 1600, 900, 1, 1599, 450, &gx, &gy);
    CHECK(gx == 639 && gy == 240, "right bar clamps to x 639: %d,%d", gx, gy);
    map(800, 800, 800, 800, 1, 400, 10, &gx, &gy);
    CHECK(gx == 320 && gy == 0, "top bar clamps to y 0: %d,%d", gx, gy);
    map(800, 800, 800, 800, 1, 400, 790, &gx, &gy);
    CHECK(gx == 320 && gy == 479, "bottom bar clamps to y 479: %d,%d", gx, gy);
    map(640, 480, 640, 480, 1, -20, 900, &gx, &gy);
    CHECK(gx == 0 && gy == 479, "outside the window clamps: %d,%d", gx, gy);

    /* high DPI: window 800 x 600 points, output 1600 x 1200 pixels (ratio 2) */
    map(1600, 1200, 800, 600, 1, 400, 300, &gx, &gy);
    CHECK(gx == 320 && gy == 240, "hidpi centre %d,%d", gx, gy);
    map(1600, 1200, 800, 600, 1, 799, 599, &gx, &gy);
    CHECK(gx == 639 && gy == 479, "hidpi corner %d,%d", gx, gy);
    /* high DPI with bars: window 1000 x 500 points, output 2000 x 1000: frame 1333 x 1000 at x = 333 */
    map(2000, 1000, 1000, 500, 1, 500, 250, &gx, &gy);
    CHECK(gx == 320 && gy == 240, "hidpi + bars centre %d,%d", gx, gy);
    map(2000, 1000, 1000, 500, 1, 100, 250, &gx, &gy);
    CHECK(gx == 0 && gy == 240, "hidpi + bars: left bar clamps %d,%d", gx, gy);

    /* stretched (keep = 0) non-4:3 window: each axis has its own scale */
    map(1280, 480, 1280, 480, 0, 640, 240, &gx, &gy);
    CHECK(gx == 320 && gy == 240, "stretch centre %d,%d", gx, gy);

    /* relative motion follows the same scale */
    video_layout_rect(&d, 1280, 960, 1);
    SDL_Event e = mv(WID, 640, 480, 10, -6);
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 1, "motion mapped");
    CHECK(e.motion.x == 320 && e.motion.y == 240 && e.motion.xrel == 5 && e.motion.yrel == -3, "motion %d,%d rel %d,%d", e.motion.x, e.motion.y, e.motion.xrel, e.motion.yrel);
    video_layout_rect(&d, 2000, 1000, 1); /* hidpi + bars: frame 1333 wide for 640 -> 2.083 px per game px, window points x 2 */
    e = mv(WID, 500, 250, 4, 2);
    video_map_event_with(&e, WID, &d, 2000, 1000, 1000, 500);
    CHECK(e.motion.xrel == (int)(4 * 2.0 * 640 / 1333) && e.motion.yrel == (int)(2 * 2.0 * 480 / 1000), "hidpi relative %d,%d", e.motion.xrel, e.motion.yrel);

    /* mouse up maps too */
    video_layout_rect(&d, 1280, 960, 1);
    e = btn(SDL_MOUSEBUTTONUP, WID, 1280, 960);
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 1 && e.button.x == 639 && e.button.y == 479, "button up clamps %d,%d", e.button.x, e.button.y);

    /* injected events (windowID 0) stay untouched, so do events of another window and other event types */
    e = btn(SDL_MOUSEBUTTONDOWN, 0, 123, 321);
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 0 && e.button.x == 123 && e.button.y == 321, "injected click untouched");
    e = mv(0, 55, 66, 7, 8);
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 0 && e.motion.x == 55 && e.motion.y == 66 && e.motion.xrel == 7 && e.motion.yrel == 8,
          "injected motion untouched");
    e = btn(SDL_MOUSEBUTTONDOWN, WID + 1, 900, 900);
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 0 && e.button.x == 900, "other window untouched");
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    CHECK(video_map_event_with(&e, WID, &d, 1280, 960, 1280, 960) == 0, "key event ignored");

    printf("video_map_test: %d / %d checks passed\n", total - fails, total);
    return fails ? 1 : 0;
}
