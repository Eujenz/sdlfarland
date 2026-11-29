/* Story-scene renderer demo (headless). Build, from the port/ directory in an MSYS2 UCRT64 shell:
 *   gcc -std=c99 -Wall -Wextra -Isrc tests/scenes_demo.c src/scenes.c src/credits.c src/text.c src/res.c src/video.c src/apd.c src/audio.c -o out/scenes_demo.exe $(pkg-config --cflags --libs sdl2 SDL2_ttf) -lwinmm
 * Run: timeout 120 out/scenes_demo.exe [GAME_DIR] [n ...] [-d]
 *   GAME_DIR default ../extracted/TGL/FS (a first argument that is not a number); n default 0..11
 *   -d : dense mode, 24 frames per scene instead of 12.
 *   -t<ms> : (repeatable) also write a frame at exactly <ms>, e.g. -t139500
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

int main(int argc, char **argv)
{
    const char *game = "../extracted/TGL/FS";
    int list[12], nl = 0, dense = 0, i, k, nx = 0;
    Uint32 extra[16];
    SDL_Surface *scr;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d")) dense = 1;
        else if (!strncmp(argv[i], "-t", 2) && nx < 16) extra[nx++] = (Uint32)atoi(argv[i] + 2);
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
        Scene *s = scene_open(n);
        if (!s) { fprintf(stderr, "scene_open(%d) failed\n", n); continue; }
        if (n == 9) scene_set_assumed_bgm_length(s, 143000);
        for (t = 0; t < 400000; t += 100)
            if (scene_draw(s, NULL, t)) { dur = t; break; }
        printf("n=%d finishes at ~%u ms\n", n, (unsigned)dur);
        scene_free(s);
        for (f = 0; f < nframes + 2 + nx; f++) {
            char path[128];
            Uint32 at;
            s = f == 0 ? NULL : s;
            if (f == 0 || !s) {
                s = scene_open(n);
                if (n == 9) scene_set_assumed_bgm_length(s, 143000);
            }
            if (f == 0) at = 600;
            else if (f == 1) at = 1800;
            else if (f < nframes + 2) at = (Uint32)((double)dur * (f - 2 + 0.5) / nframes);
            else at = extra[f - nframes - 2];
            at -= at % 100;
            scene_draw(s, scr, at);
            snprintf(path, sizeof path, "out/scene_%d_%u.bmp", n, (unsigned)at);
            SDL_SaveBMP(scr, path);
        }
        scene_free(s);
    }
    return 0;
}
