/* Credits renderer demo (headless). Build, from the port/ directory in an MSYS2 UCRT64 shell:
 *   gcc -std=c99 -Wall -Wextra -Isrc tests/credits_demo.c src/credits.c src/text.c src/res.c -o out/credits_demo.exe $(pkg-config --cflags --libs sdl2 SDL2_ttf)
 * Run: timeout 60 out/credits_demo.exe [GAME_DIR] [file ...]
 *   GAME_DIR default: ../extracted/TGL/FS ; files default: DATA/OPENING.TXT DATA/ENDING.TXT DATA/STAFFLST.TXT
 * Writes out/credits_<NAME>_<k>.bmp, 6 frames spread across each file's duration, and prints the
 * line count, scroll distance, duration and "/M" mark times. */
#include "credits.h"
#include "res.h"
#include "text.h"
#include "video.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *game = argc > 1 ? argv[1] : "../extracted/TGL/FS";
    const char *def[] = {"DATA/OPENING.TXT", "DATA/ENDING.TXT", "DATA/STAFFLST.TXT"};
    const char **files = def;
    int nfiles = 3, f, k;
    SDL_Surface *scr;

    if (argc > 2) { files = (const char **)(argv + 2); nfiles = argc - 2; }
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (res_init(game) != 0) { fprintf(stderr, "res_init(%s) failed\n", game); return 1; }
    if (text_init(NULL) != 0) { fprintf(stderr, "text_init: %s\n", SDL_GetError()); return 1; }
    scr = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!scr) return 1;

    for (f = 0; f < nfiles; f++) {
        Credits *c = credits_load(files[f]);
        const char *base = strrchr(files[f], '/');
        char name[64], path[200];
        Uint32 marks[16], dur;
        int nm;
        size_t i;
        if (!c) { fprintf(stderr, "cannot load %s\n", files[f]); continue; }
        base = base ? base + 1 : files[f];
        snprintf(name, sizeof name, "%s", base);
        for (i = 0; name[i]; i++) if (name[i] == '.') name[i] = '_';
        dur = credits_duration(c);
        nm = credits_marks(c, marks, 16);
        printf("%s: %d lines, scroll %d px, %u ms, %d marks", files[f], credits_line_count(c),
               credits_scroll_distance(c), (unsigned)dur, nm);
        for (k = 0; k < nm && k < 16; k++) printf(" @%ums", (unsigned)marks[k]);
        printf("\n");
        for (k = 0; k < 6; k++) {
            Uint32 t = (Uint32)((double)dur * (k + 0.5) / 6.0);
            int y, finished;
            for (y = 0; y < SCREEN_H; y++) {   /* dark blue vertical gradient backdrop */
                SDL_Rect r = {0, y, SCREEN_W, 1};
                SDL_FillRect(scr, &r, SDL_MapRGB(scr->format, 8, 12, (Uint8)(30 + y / 6)));
            }
            finished = credits_draw(c, scr, t);
            snprintf(path, sizeof path, "out/credits_%s_%d.bmp", name, k);
            SDL_SaveBMP(scr, path);
            printf("  t=%u finished=%d -> %s\n", (unsigned)t, finished, path);
        }
        printf("  t=dur finished=%d\n", credits_draw(c, scr, dur));
        credits_free(c);
    }
    text_shutdown();
    SDL_Quit();
    return 0;
}
