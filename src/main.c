/* Farland Saga engine reimplementation — entry point.
 *
 *   farland <game_dir> [--stage N [--units M]] [--shot out.bmp]
 *
 * Without --stage: logo + title screens (milestone 0).
 * With --stage N: map viewer for MAP/STAGEnn.MAP (milestone 1); arrow keys or
 * right-mouse drag scroll. --shot renders one frame to a BMP and exits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "field.h"
#include "map.h"
#include "res.h"
#include "video.h"

static int g_quit;
static const char *g_shot;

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
    SDL_Surface *raw = video_load_bmp(relpath);
    if (!raw) {
        fprintf(stderr, "cannot load %s: %s\n", relpath, SDL_GetError());
        return;
    }
    SDL_Surface *img = video_to_argb(raw, -1);
    SDL_FreeSurface(raw);
    SDL_Surface *scr = video_screen();
    SDL_FillRect(scr, NULL, 0xFF000000);
    SDL_Rect dst = {(SCREEN_W - img->w) / 2, (SCREEN_H - img->h) / 2, 0, 0};
    SDL_SetSurfaceBlendMode(img, SDL_BLENDMODE_NONE);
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
            video_save(g_shot);
            g_quit = 1;
            return;
        }
    }
}

static void run_stage_viewer(int map_no, int stage_no)
{
    Field f;
    if (field_load(&f, map_no, stage_no) != 0)
        return;
    fprintf(stderr, "map %02d: %dx%d, %d sheets, %d cells, world %dx%d, %d units\n", map_no, f.map->w, f.map->h,
            f.map->nsheets, f.map->ncells, f.map->world_w, f.map->world_h, f.stage.nunits);
    SDL_Surface *scr = video_screen();
    int dragging = 0;

    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT)
                g_quit = 1;
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
                g_quit = 1;
            else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
                dragging = 1;
            else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT)
                dragging = 0;
            else if (e.type == SDL_MOUSEMOTION && dragging) {
                f.scroll_x -= e.motion.xrel;
                f.scroll_y -= e.motion.yrel;
            }
        }
        const Uint8 *ks = SDL_GetKeyboardState(NULL);
        int sp = 8;
        if (ks[SDL_SCANCODE_LEFT]) f.scroll_x -= sp;
        if (ks[SDL_SCANCODE_RIGHT]) f.scroll_x += sp;
        if (ks[SDL_SCANCODE_UP]) f.scroll_y -= sp;
        if (ks[SDL_SCANCODE_DOWN]) f.scroll_y += sp;
        map_clamp_scroll(f.map, &f.scroll_x, &f.scroll_y);

        Uint32 now = SDL_GetTicks();
        field_update(&f, now);
        SDL_FillRect(scr, NULL, 0xFF000000);
        field_draw(&f, scr, now);
        video_present(256);
        if (g_shot) {
            video_save(g_shot);
            break;
        }
    }
    field_free(&f);
}

int main(int argc, char **argv)
{
    const char *game_dir = ".";
    int stage = -1, units = -1;
    for (int a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--shot") == 0 && a + 1 < argc)
            g_shot = argv[++a];
        else if (strcmp(argv[a], "--stage") == 0 && a + 1 < argc)
            stage = atoi(argv[++a]);
        else if (strcmp(argv[a], "--units") == 0 && a + 1 < argc)
            units = atoi(argv[++a]);
        else
            game_dir = argv[a];
    }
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

    if (stage >= 0) {
        run_stage_viewer(stage, units >= 0 ? units : stage);
    } else {
        show_image("BMP/TGLLOGO.BMP", 1500);
        if (!g_quit)
            show_image("BMP/TITLE.BMP", 3000);
    }

    video_shutdown();
    SDL_Quit();
    return 0;
}
