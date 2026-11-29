/* Farland Saga engine reimplementation — entry point.
 * Milestone 0: show the logo and title screens from the user's game data. */
#include <stdio.h>
#include <string.h>

#include <SDL.h>

#include "res.h"
#include "video.h"

static int g_quit;
static const char *g_shot; /* --shot <file.bmp>: save first full frame and quit (testing) */

static void pump(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            g_quit = 1;
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
            g_quit = 1;
    }
}

/* Fade in a full-screen image, hold, fade out. */
static void show_image(const char *relpath, int hold_ms)
{
    SDL_Surface *img = video_load_bmp(relpath);
    if (!img) {
        fprintf(stderr, "cannot load %s: %s\n", relpath, SDL_GetError());
        return;
    }
    SDL_Surface *scr = video_screen();
    SDL_FillRect(scr, NULL, 0);
    video_set_palette_from(img);
    SDL_Rect dst = {(SCREEN_W - img->w) / 2, (SCREEN_H - img->h) / 2, 0, 0};
    SDL_BlitSurface(img, NULL, scr, &dst);
    SDL_FreeSurface(img);

    const int fade_ms = 500;
    Uint32 t0 = SDL_GetTicks();
    for (;;) {
        pump();
        if (g_quit)
            return;
        Uint32 t = SDL_GetTicks() - t0;
        int b;
        if (t < (Uint32)fade_ms)
            b = (int)(t * 256 / fade_ms);
        else if (t < (Uint32)(fade_ms + hold_ms))
            b = 256;
        else if (t < (Uint32)(2 * fade_ms + hold_ms))
            b = 256 - (int)((t - fade_ms - hold_ms) * 256 / fade_ms);
        else
            break;
        video_present(b);
        if (g_shot && b == 256) {
            SDL_SaveBMP(scr, g_shot);
            g_quit = 1;
            return;
        }
    }
}

int main(int argc, char **argv)
{
    const char *game_dir = argc > 1 ? argv[1] : ".";
    if (argc > 3 && strcmp(argv[2], "--shot") == 0)
        g_shot = argv[3];
    if (res_init(game_dir) != 0) {
        fprintf(stderr, "bad game dir\n");
        return 1;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (video_init("Farland Saga", 2) != 0) {
        fprintf(stderr, "video_init: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    show_image("BMP/TGLLOGO.BMP", 1500);
    if (!g_quit)
        show_image("BMP/TITLE.BMP", 3000);

    video_shutdown();
    SDL_Quit();
    return 0;
}
