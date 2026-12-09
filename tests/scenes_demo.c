/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Story-scene renderer demo (headless). Build, from the port/ directory in an MSYS2 UCRT64 shell:
 *   gcc -std=c99 -Wall -Wextra -Isrc tests/scenes_demo.c src/scenes.c src/credits.c src/text.c src/res.c src/video.c src/apd.c src/audio.c -o out/scenes_demo.exe $(pkg-config --cflags --libs sdl2 SDL2_ttf) -lwinmm
 * Run: timeout 120 out/scenes_demo.exe [GAME_DIR] [n ...] [-d]
 *   GAME_DIR default ../extracted/TGL/FS (a first argument that is not a number); n default 0..11
 *   -d : dense mode, 24 frames per scene instead of 12.
 *   -s<ms> : write every frame at that spacing instead of the evenly spaced ones
 *   -t<ms> : (repeatable, up to 64) also write a frame at exactly <ms>, e.g. -t139500
 * For every scene n it first finds the finish time (stepping scene_draw), then writes
 * out/scene_<n>_<ms>.bmp at evenly spaced timestamps (plus two early frames) and prints the duration. */
#include "audio.h"
#include "res.h"
#include "scenes.h"
#include "text.h"
#include "video.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* out/scene_<n>_<ms>.bmp (built by hand: the SDL-wrapped snprintf of this toolchain truncates the name) */
static void mkpath(char *p, int n, Uint32 ms)
{
    char a[16], b[16];
    int i = 0, j = 0;
    unsigned v;
    v = (unsigned)n;
    do { a[i++] = (char)('0' + v % 10); v /= 10; } while (v);
    v = ms;
    do { b[j++] = (char)('0' + v % 10); v /= 10; } while (v);
    strcpy(p, "out/scene_");
    p += strlen(p);
    while (i) *p++ = a[--i];
    *p++ = 0x5f;
    while (j) *p++ = b[--j];
    strcpy(p, ".bmp");
}

/* 24-bit BMP of an ARGB surface (the SDL_SaveBMP of the sdl2-compat layer mangles / empties files in this toolchain) */
static void save_bmp(SDL_Surface *su, const char *path)
{
    FILE *fo = fopen(path, "wb");
    int w = su->w, h = su->h, y, x, stride = (w * 3 + 3) & ~3;
    unsigned char hd[54] = {'B', 'M'}, *row = (unsigned char *)calloc(1, (size_t)stride);
    unsigned long sz = 54ul + (unsigned long)stride * (unsigned long)h;
    if (!fo || !row) { if (fo) fclose(fo); free(row); return; }
    hd[2] = (unsigned char)sz; hd[3] = (unsigned char)(sz >> 8); hd[4] = (unsigned char)(sz >> 16); hd[5] = (unsigned char)(sz >> 24);
    hd[10] = 54; hd[14] = 40; hd[18] = (unsigned char)w; hd[19] = (unsigned char)(w >> 8); hd[22] = (unsigned char)h; hd[23] = (unsigned char)(h >> 8);
    hd[26] = 1; hd[28] = 24;
    fwrite(hd, 1, 54, fo);
    for (y = h - 1; y >= 0; y--) {
        const Uint32 *sp = (const Uint32 *)((const Uint8 *)su->pixels + (size_t)y * su->pitch);
        for (x = 0; x < w; x++) { row[x * 3] = (unsigned char)sp[x]; row[x * 3 + 1] = (unsigned char)(sp[x] >> 8); row[x * 3 + 2] = (unsigned char)(sp[x] >> 16); }
        fwrite(row, 1, (size_t)stride, fo);
    }
    fclose(fo);
    free(row);
}

int main(int argc, char **argv)
{
    const char *game = "../extracted/TGL/FS";
    int list[12], nl = 0, dense = 0, i, k, nx = 0, step = 0;
    Uint32 extra[64];
    SDL_Surface *scr;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d")) dense = 1;
        else if (!strncmp(argv[i], "-s", 2)) step = atoi(argv[i] + 2);
        else if (!strncmp(argv[i], "-t", 2) && nx < 64) extra[nx++] = (Uint32)atoi(argv[i] + 2);
        else if (isdigit((unsigned char)argv[i][0]) && nl < 12) list[nl++] = atoi(argv[i]);
        else game = argv[i];
    }
    if (!nl) for (i = 0; i < 12; i++) list[nl++] = i;

    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (res_init(game) != 0) { fprintf(stderr, "res_init(%s) failed\n", game); return 1; }
    if (text_init(NULL) != 0) fprintf(stderr, "text_init: %s (text crawls will be blank)\n", SDL_GetError());
    audio_init_offline();
    scr = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!scr) return 1;

    for (k = 0; k < nl; k++) {
        int n = list[k], nframes = dense ? 24 : 12, f;
        Uint32 t, dur = 0;
        Scene *s = scene_open(strstr(game, "FS2") ? 2 : 1, n);
        if (!s) { fprintf(stderr, "scene_open(%d) failed\n", n); continue; }
        if (n == 9) scene_set_assumed_bgm_length(s, 143000);
        for (t = 0; t < 400000; t += 10)
            if (scene_draw(s, NULL, t)) { dur = t; break; }
        printf("n=%d finishes at ~%u ms\n", n, (unsigned)dur);
        scene_free(s);
        if (step > 0) { /* -s<ms>: every frame at <ms> spacing (scene 0 .. its end) */
            s = scene_open(strstr(game, "FS2") ? 2 : 1, n);
            for (t = 0; t <= dur; t += (Uint32)step) {
                char path[128];
                scene_draw(s, scr, t);
                mkpath(path, n, t);
                save_bmp(scr, path);
            }
            scene_free(s);
            continue;
        }
        for (f = 0; f < nframes + 2 + nx; f++) {
            char path[128];
            Uint32 at;
            s = f == 0 ? NULL : s;
            if (f == 0 || !s) {
                s = scene_open(strstr(game, "FS2") ? 2 : 1, n);
                if (n == 9) scene_set_assumed_bgm_length(s, 143000);
            }
            if (f == 0) at = 600;
            else if (f == 1) at = 1800;
            else if (f < nframes + 2) at = (Uint32)((double)dur * (f - 2 + 0.5) / nframes);
            else at = extra[f - nframes - 2];
            if (f < nframes + 2) at -= at % 100;
            scene_draw(s, scr, at);
            mkpath(path, n, at);
            save_bmp(scr, path);
        }
        scene_free(s);
    }
    return 0;
}
