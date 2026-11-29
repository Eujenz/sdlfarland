/* Headless test of src/config.c + src/options.c. Build from port/ in MSYS2 UCRT64:
 *   gcc -std=c99 -Wall -Wextra -Isrc -DSDL_MAIN_HANDLED tests/options_demo.c src/options.c src/config.c src/res.c src/apd.c src/text.c src/exe.c src/tables.c src/video.c $(pkg-config --cflags --libs sdl2 SDL2_ttf) -lwinmm -o out/options_demo.exe
 * (add whatever res.c/apd.c need; see ui_demo.c). Run: timeout 60 out/options_demo.exe [GAME_DIR]
 * Writes out/options_*.bmp and out/options_test.cfg. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apd.h"
#include "config.h"
#include "options.h"
#include "res.h"
#include "text.h"

static int g_bad;
#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) { g_bad++; printf("  !! FAIL line %d: %s\n", __LINE__, #c); } \
        else printf("  ok  %s\n", #c);                            \
    } while (0)

static SDL_Surface *scr;
static int napply;

static void on_apply(const Config *c, void *ud)
{
    (void)c;
    (void)ud;
    napply++;
}

static void key(OptionsScreen *s, SDL_Keycode k)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = k;
    options_event(s, &e);
}

static void mouse(OptionsScreen *s, int type, int x, int y, int btn)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = type;
    if (type == SDL_MOUSEMOTION) { e.motion.x = x; e.motion.y = y; }
    else { e.button.x = x; e.button.y = y; e.button.button = (Uint8)btn; }
    options_event(s, &e);
}

static void shot(OptionsScreen *s, const char *name)
{
    SDL_FillRect(scr, NULL, 0xFF204020u);
    for (int y = 0; y < 480; y += 32)
        for (int x = 0; x < 640; x += 32)
            if (((x + y) / 32) & 1) {
                SDL_Rect r = {x, y, 32, 32};
                SDL_FillRect(scr, &r, 0xFF305030u);
            }
    options_update(s, 1000);
    options_draw(s, scr, 1000);
    char p[128];
    snprintf(p, sizeof p, "out/options_%s.bmp", name);
    SDL_SaveBMP(scr, p);
    printf("  wrote %s\n", p);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "C:/Users/USER/Documents/Farland Saga/extracted/TGL/FS";
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        return 2;
    scr = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    CHECK(res_init(dir) == 0);
    CHECK(text_init(NULL) == 0);
    (void)system("mkdir out 2>nul");

    /* config round trip + parsing */
    const char *path = "out/options_test.cfg";
    remove(path);
    Config c;
    CHECK(config_load(&c, path) == -1);
    CHECK(c.window_scale == 2 && c.sfx == 1 && c.game == 1);
    CHECK(config_autodetect(&c) == 0 || c.game_dir[0]); /* cwd is port/: may or may not find */
    snprintf(c.game_dir, sizeof c.game_dir, "%s", dir);
    CHECK(config_autodetect(&c) == 1);
    printf("  cd_image='%s' music=%d\n", c.cd_image, c.music);

    Config o = c;
    OptionsScreen *s = options_open(&o, path, on_apply, NULL);
    CHECK(s != NULL);
    shot(s, "0_initial");
    /* music: cycle to next, sfx off, master volume -20, fullscreen on, scale 3 */
    key(s, SDLK_RIGHT);                       /* music */
    CHECK(o.music != c.music);
    key(s, SDLK_DOWN); key(s, SDLK_SPACE);    /* sfx */
    CHECK(o.sfx == 0);
    key(s, SDLK_DOWN);
    for (int i = 0; i < 4; i++) key(s, SDLK_LEFT);
    CHECK(o.master_volume == 80);
    key(s, SDLK_DOWN); key(s, SDLK_DOWN); key(s, SDLK_DOWN); key(s, SDLK_DOWN); /* fullscreen */
    key(s, SDLK_RETURN);
    CHECK(o.fullscreen == 1);
    key(s, SDLK_DOWN); key(s, SDLK_RIGHT); key(s, SDLK_RIGHT);
    CHECK(o.window_scale == 4);
    key(s, SDLK_DOWN); key(s, SDLK_RETURN);   /* swap mouse */
    CHECK(o.swap_mouse == 1);
    shot(s, "1_changed");
    /* mouse: drag bgm slider to ~40, toggle skip-enemy by click */
    mouse(s, SDL_MOUSEBUTTONDOWN, 340 + 10, 58 + 3 * 24 + 12, SDL_BUTTON_LEFT);
    mouse(s, SDL_MOUSEMOTION, 340 + 48, 58 + 3 * 24 + 12, 0);
    mouse(s, SDL_MOUSEBUTTONUP, 340 + 48, 58 + 3 * 24 + 12, SDL_BUTTON_LEFT);
    printf("  bgm=%d\n", o.bgm_volume);
    CHECK(o.bgm_volume >= 35 && o.bgm_volume <= 45);
    mouse(s, SDL_MOUSEBUTTONDOWN, 300, 58 + 13 * 24 + 12, SDL_BUTTON_LEFT);
    CHECK(o.skip_battle_anim_enemy == 1);
    shot(s, "2_mouse");
    CHECK(napply >= 8);
    int r = -1;
    CHECK(!options_done(s, &r));
    mouse(s, SDL_MOUSEBUTTONDOWN, 96 + 90 + 50, 58 + 14 * 24 + 6 + 14, SDL_BUTTON_LEFT); /* OK */
    CHECK(options_done(s, &r) && r == 1);
    options_close(s);

    Config back;
    CHECK(config_load(&back, path) == 0);
    CHECK(memcmp(&back.music, &o.music, sizeof(int)) == 0);
    CHECK(back.music == o.music && back.sfx == 0 && back.master_volume == 80 && back.fullscreen == 1 &&
          back.window_scale == 4 && back.swap_mouse == 1 && back.skip_battle_anim_enemy == 1 &&
          back.bgm_volume == o.bgm_volume);
    CHECK(strcmp(back.game_dir, o.game_dir) == 0 && strcmp(back.cd_image, o.cd_image) == 0);

    /* cancel restores */
    Config o2 = back;
    s = options_open(&o2, path, on_apply, NULL);
    key(s, SDLK_DOWN); key(s, SDLK_RETURN);
    CHECK(o2.sfx == 1);
    key(s, SDLK_ESCAPE);
    CHECK(options_done(s, &r) && r == 0);
    CHECK(o2.sfx == 0);
    shot(s, "3_cancelled");
    options_close(s);

    text_shutdown();
    printf(g_bad ? "FAILED %d\n" : "ALL OK\n", g_bad);
    return g_bad ? 1 : 0;
}
