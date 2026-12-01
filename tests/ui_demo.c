/* Headless test of src/ui.c (shop, roster, save slots). No window: SDL dummy video driver + a
 * software ARGB surface. Build, from port/ in an MSYS2 UCRT64 shell (PATH=/c/msys64/ucrt64/bin:$PATH):
 *   gcc -std=c99 -Wall -Wextra -Isrc -DSDL_MAIN_HANDLED tests/ui_demo.c src/ui.c src/game.c src/res.c src/video.c src/map.c src/apd.c src/stage.c src/field.c src/script.c src/exe.c src/tables.c src/rules.c src/battle.c src/save.c src/ai.c src/audio.c src/text.c src/fs2.c -o out/ui_demo.exe $(pkg-config --cflags --libs sdl2 SDL2_ttf) -lwinmm
 * Run: timeout 60 out/ui_demo.exe [GAME_DIR]
 * Writes out/ui_*.bmp and saves only below out/ui_savetest/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "exe.h"
#include "game.h"
#include "res.h"
#include "rules.h"
#include "save.h"
#include "text.h"
#include "ui.h"

static int g_bad;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            g_bad++;                                                     \
            printf("  !! FAIL line %d: %s\n", __LINE__, #c);             \
        } else                                                           \
            printf("  ok  %s\n", #c);                                    \
    } while (0)

static SDL_Surface *scr;
static Uint32 now = 1000;

static void key(UiScreen *s, Game *g, SDL_Keycode k, int mod)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = k;
    e.key.keysym.mod = (Uint16)mod;
    ui_event(s, g, &e);
}

static void click(UiScreen *s, Game *g, int x, int y, int button, int clicks)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION;
    e.motion.x = x;
    e.motion.y = y;
    ui_event(s, g, &e);
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEBUTTONDOWN;
    e.button.button = (Uint8)button;
    e.button.clicks = (Uint8)clicks;
    e.button.x = x;
    e.button.y = y;
    ui_event(s, g, &e);
}


/* minimal PNG writer (stored deflate) so shots can be viewed without extra libraries */
static unsigned crc_tab[256];
static unsigned crc32b(unsigned crc, const unsigned char *p, size_t n)
{
    if (!crc_tab[1])
        for (unsigned i = 0; i < 256; i++) {
            unsigned c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            crc_tab[i] = c;
        }
    crc = ~crc;
    while (n--)
        crc = crc_tab[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}
static void be32(unsigned char *p, unsigned v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const unsigned char *d, unsigned n)
{
    unsigned char h[8];
    be32(h, n);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    if (n)
        fwrite(d, 1, n, f);
    unsigned c = crc32b(0, (const unsigned char *)type, 4);
    c = crc32b(c, d, n);
    unsigned char t[4];
    be32(t, c);
    fwrite(t, 1, 4, f);
}
static void save_png(SDL_Surface *s, const char *path)
{
    size_t rawn = (size_t)s->h * (1 + 3 * (size_t)s->w);
    unsigned char *raw = malloc(rawn), *q = raw;
    for (int y = 0; y < s->h; y++) {
        *q++ = 0;
        const Uint32 *row = (const Uint32 *)((const Uint8 *)s->pixels + (size_t)y * s->pitch);
        for (int x = 0; x < s->w; x++) {
            *q++ = (row[x] >> 16) & 255;
            *q++ = (row[x] >> 8) & 255;
            *q++ = row[x] & 255;
        }
    }
    size_t nblk = (rawn + 65534) / 65535;
    unsigned char *z = malloc(rawn + nblk * 5 + 6), *zp = z;
    *zp++ = 0x78; *zp++ = 1;
    unsigned a = 1, b = 0;
    for (size_t i = 0; i < rawn; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    for (size_t o = 0; o < rawn; o += 65535) {
        unsigned n = rawn - o > 65535 ? 65535 : (unsigned)(rawn - o);
        *zp++ = o + n >= rawn;
        *zp++ = n & 255; *zp++ = n >> 8; *zp++ = ~n & 255; *zp++ = (~n >> 8) & 255;
        memcpy(zp, raw + o, n);
        zp += n;
    }
    be32(zp, (b << 16) | a);
    zp += 4;
    FILE *f = fopen(path, "wb");
    if (f) {
        unsigned char ih[13];
        be32(ih, s->w); be32(ih + 4, s->h);
        ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
        fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
        chunk(f, "IHDR", ih, 13);
        chunk(f, "IDAT", z, (unsigned)(zp - z));
        chunk(f, "IEND", NULL, 0);
        fclose(f);
    }
    free(raw);
    free(z);
}

static void shot(UiScreen *s, Game *g, const char *name)
{
    SDL_FillRect(scr, NULL, 0xFF204020u); /* stand-in for the game picture */
    for (int y = 0; y < 480; y += 32)
        for (int x = 0; x < 640; x += 32)
            if (((x + y) / 32) & 1) {
                SDL_Rect r = {x, y, 32, 32};
                SDL_FillRect(scr, &r, 0xFF305030u);
            }
    now += 50;
    ui_update(s, g, now);
    ui_draw(s, g, scr, now);
    char p[128];
    snprintf(p, sizeof p, "out/ui_%s.bmp", name);
    SDL_SaveBMP(scr, p);
    snprintf(p, sizeof p, "out/ui_%s.png", name);
    save_png(scr, p);
    printf("  wrote %s\n", p);
}

static int find_item(int cls, int maxprice, int unit_id, int *list, int n)
{
    for (int i = 0; i < n; i++) {
        int it = list[i];
        if (item_w(it, 0x2E) != cls || item_w(it, 0x14) > maxprice)
            continue;
        int m = item_w(it, 0x36);
        if (unit_id && m && !((m >> (unit_id - 1)) & 1))
            continue;
        return i;
    }
    return -1;
}

static void goto_row(UiScreen *s, Game *g, int from, int to)
{
    for (int i = from; i < to; i++)
        key(s, g, SDLK_DOWN, 0);
    for (int i = from; i > to; i--)
        key(s, g, SDLK_UP, 0);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "C:/Users/USER/Documents/Farland Saga/extracted/TGL/FS";
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        printf("SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    scr = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    CHECK(res_init(dir) == 0);
    CHECK(tables_load(1) == 0);
    CHECK(text_init(NULL) == 0);
    text_init_ui("auto"); /* the Win95 chrome uses the MingLiU bitmaps like the game (config ui_font) */
    audio_init_offline();
    exe_load();
    (void)system("mkdir out 2>nul");
    (void)system("mkdir out\\ui_savetest 2>nul");
    save_set_root("out/ui_savetest");

    static Game g;
    memset(&g, 0, sizeof g);
    g.game = 1;
    g.have_field = 1;
    stage_clear(&g.field.stage);
    CHECK(stage_load_units(&g.field.stage, 1) > 0);
    g.gold = 500;
    g.event_no = 3;
    Unit *pl[10];
    int np = 0;
    for (int k = 0; k < PARTY_SLOTS; k++)
        if (g.field.stage.units[k].used && g.field.stage.units[k].mode == 0)
            pl[np++] = &g.field.stage.units[k];
    printf("party units: %d\n", np);
    for (int k = 0; k < np; k++)
        printf("  slot unit id=%d race=%d lv=%d equip=%d,%d\n", pl[k]->id, pl[k]->race, pl[k]->level, pl[k]->equip[0],
               pl[k]->equip[1]);
    CHECK(np >= 3);
    g.inv[0].item = 1; g.inv[0].count = 5;   /* herbs */
    g.inv[1].item = 3; g.inv[1].count = 2;
    pl[0]->pack[3] = 0;

    /* ------------------------------------------------------------ shop */
    printf("== shop\n");
    int list[] = {1, 3, 7, 10, 11, 12, 20, 21, 22, 40, 41, 42, 60, 61, 62, 100, 101, 102};
    int nl = (int)(sizeof list / sizeof list[0]);
    for (int i = 0; i < nl; i++)
        printf("  [%d] %s cls=%d price=%d mask=%d\n", i, item_name(list[i]), item_w(list[i], 0x2E),
               item_w(list[i], 0x14), item_w(list[i], 0x36));
    UiScreen *s = ui_shop_open(&g, list, nl);
    CHECK(s != NULL);
    shot(s, &g, "shop_0");
    int sw = find_item(0, 400, pl[0]->id, list, nl);
    int herb = find_item(3, 100, 0, list, nl);
    printf("  sword idx %d (%s), herb-like idx %d (%s)\n", sw, sw >= 0 ? item_name(list[sw]) : "-", herb,
           herb >= 0 ? item_name(list[herb]) : "-");
    CHECK(sw >= 0 && herb >= 0);
    int gold0 = g.gold, price = item_w(list[sw], 0x14);
    goto_row(s, &g, 0, sw);
    shot(s, &g, "shop_sword");
    key(s, &g, SDLK_RETURN, 0); /* who buys */
    shot(s, &g, "shop_who");
    key(s, &g, SDLK_RETURN, 0); /* first party unit */
    CHECK(pl[0]->pack[0] == list[sw] || pl[0]->pack[1] == list[sw] || pl[0]->pack[2] == list[sw] ||
          pl[0]->pack[3] == list[sw]);
    CHECK(g.gold == gold0 - price);
    /* fill unit 1's pack: then the row for it must be disabled and Enter skips to nothing */
    for (int k = 0; k < 4; k++)
        if (!pl[0]->pack[k])
            pl[0]->pack[k] = 99;
    gold0 = g.gold;
    key(s, &g, SDLK_RETURN, 0);
    click(s, &g, 100, 166, SDL_BUTTON_LEFT, 1); /* first row (disabled): nothing happens */
    shot(s, &g, "shop_who_full");
    CHECK(g.gold == gold0);
    key(s, &g, SDLK_ESCAPE, 0);
    for (int k = 0; k < 4; k++)
        if (pl[0]->pack[k] == 99)
            pl[0]->pack[k] = 0;
    /* herbs: quantity 3 */
    goto_row(s, &g, sw, herb);
    gold0 = g.gold;
    price = item_w(list[herb], 0x14);
    int owned0 = 0;
    for (int k = 0; k < 80; k++)
        if (g.inv[k].item == list[herb])
            owned0 = g.inv[k].count;
    key(s, &g, SDLK_RETURN, 0);
    key(s, &g, SDLK_RIGHT, 0);
    key(s, &g, SDLK_RIGHT, 0);
    shot(s, &g, "shop_qty");
    key(s, &g, SDLK_RETURN, 0);
    int owned1 = 0;
    for (int k = 0; k < 80; k++)
        if (g.inv[k].item == list[herb])
            owned1 = g.inv[k].count;
    CHECK(owned1 == owned0 + 3);
    CHECK(g.gold == gold0 - 3 * price);
    /* too expensive: last row */
    gold0 = g.gold;
    goto_row(s, &g, herb, nl - 1);
    shot(s, &g, "shop_expensive");
    key(s, &g, SDLK_RETURN, 0);
    shot(s, &g, "shop_notenough");
    CHECK(g.gold == gold0);
    /* mouse: hover + double-click first row buys herb 1 qty dialog; cancel with right click */
    click(s, &g, 200, 64, SDL_BUTTON_LEFT, 2);
    click(s, &g, 300, 300, SDL_BUTTON_RIGHT, 1); /* back out of the quantity box */
    key(s, &g, SDLK_ESCAPE, 0);
    shot(s, &g, "shop_leave");
    key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_UP, 0);
    int res = 99;
    CHECK(!ui_done(s, &res));
    key(s, &g, SDLK_RETURN, 0); /* yes */
    CHECK(ui_done(s, &res) && res == 0);
    ui_close(s);
    /* gold clamp */
    g.gold = 999999;
    int one[] = {1};
    s = ui_shop_open(&g, one, 1);
    shot(s, &g, "shop_rich");
    ui_close(s);
    g.gold = 500;

    /* ------------------------------------------------------------ roster */
    printf("== roster\n");
    Unit *u = pl[0];
    int wp = find_item(0, 9999, u->id, list, nl);
    CHECK(wp >= 0);
    u->pack[0] = (int16_t)list[wp]; /* weapon to equip */
    u->pack[1] = (int16_t)list[find_item(0, 9999, 0, list, nl)];
    int old_w = u->equip[0];
    s = ui_roster_open(&g);
    shot(s, &g, "roster_stats");
    key(s, &g, SDLK_TAB, 0);
    shot(s, &g, "roster_equip");
    key(s, &g, SDLK_DOWN, 0); key(s, &g, SDLK_DOWN, 0); key(s, &g, SDLK_DOWN, 0); key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_RETURN, 0); /* popup on pack[0] */
    shot(s, &g, "roster_popup");
    key(s, &g, SDLK_RETURN, 0); /* equip */
    CHECK(u->equip[0] == list[wp]);
    CHECK(u->pack[0] == old_w);
    /* sell pack[1] at price/2 */
    key(s, &g, SDLK_DOWN, 0);
    gold0 = g.gold;
    int sold_price = item_w(u->pack[1], 0x14) / 2;
    key(s, &g, SDLK_RETURN, 0);
    key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_RETURN, 0);
    CHECK(u->pack[1] == 0);
    CHECK(g.gold == gold0 + sold_price);
    /* unequip weapon */
    key(s, &g, SDLK_UP, 0); key(s, &g, SDLK_UP, 0); key(s, &g, SDLK_UP, 0); key(s, &g, SDLK_UP, 0); key(s, &g, SDLK_UP, 0);
    key(s, &g, SDLK_RETURN, 0);
    key(s, &g, SDLK_RETURN, 0);
    CHECK(u->equip[0] == 0);
    int have = 0;
    for (int k = 0; k < 4; k++)
        if (u->pack[k] == list[wp])
            have = 1;
    CHECK(have);
    /* give pack item to unit 2 */
    int give_item = 0, gk = 0;
    for (int k = 0; k < 4; k++)
        if (u->pack[k]) { give_item = u->pack[k]; gk = k; break; }
    /* cursor is on row 0 now; move to pack row gk */
    for (int k = 0; k < 4 + gk; k++) key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_RETURN, 0);
    key(s, &g, SDLK_DOWN, 0); key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_RETURN, 0);
    shot(s, &g, "roster_give");
    key(s, &g, SDLK_RETURN, 0);
    CHECK(u->pack[gk] == 0);
    int got = 0;
    for (int k = 0; k < 4; k++)
        if (pl[1]->pack[k] == give_item)
            got = 1;
    CHECK(got);
    /* skills tab, other unit */
    key(s, &g, SDLK_TAB, 0);
    key(s, &g, SDLK_RIGHT, 0);
    shot(s, &g, "roster_skill");
    /* items tab, sell 2 herbs at full price */
    key(s, &g, SDLK_TAB, 0);
    shot(s, &g, "roster_items");
    gold0 = g.gold;
    int hcount = g.inv[0].count, hid = g.inv[0].item;
    key(s, &g, SDLK_RETURN, 0);
    key(s, &g, SDLK_RIGHT, 0);
    shot(s, &g, "roster_sellqty");
    key(s, &g, SDLK_RETURN, 0);
    CHECK(g.inv[0].count == hcount - 2);
    CHECK(g.gold == gold0 + 2 * item_w(hid, 0x14));
    /* mouse: click the stats tab, then the unit row, close button */
    click(s, &g, 270, 36, SDL_BUTTON_LEFT, 1);
    click(s, &g, 100, 36 + 2 * 30, SDL_BUTTON_LEFT, 1);
    shot(s, &g, "roster_stats2");
    click(s, &g, 560, 438, SDL_BUTTON_LEFT, 1);
    CHECK(ui_done(s, &res));
    ui_close(s);

    /* ------------------------------------------------------------ slots */
    printf("== slots\n");
    s = ui_slots_open(&g, 1);
    shot(s, &g, "slots_save_empty");
    key(s, &g, SDLK_DOWN, 0); key(s, &g, SDLK_DOWN, 0); /* slot 2 */
    key(s, &g, SDLK_RETURN, 0);
    CHECK(!ui_done(s, &res));
    now += 1000;
    ui_update(s, &g, now);
    CHECK(ui_done(s, &res) && res == 2);
    shot(s, &g, "slots_saved");
    ui_close(s);
    {
        FILE *f = fopen("out/ui_savetest/SAVE/SAVE02.DAT", "rb");
        CHECK(f != NULL);
        if (f)
            fclose(f);
    }
    s = ui_slots_open(&g, 0);
    shot(s, &g, "slots_load");
    /* load reads through res_init's root (the original SAVE dir), so find an empty and a used slot */
    int empty = -1, used = -1;
    for (int i = 0; i < SAVE_SLOTS; i++) {
        char dsc[160];
        int r = save_slot_info(i, dsc, sizeof dsc);
        if (r == 0 && empty < 0) empty = i;
        if (r == 1 && used < 0) used = i;
    }
    printf("  first empty slot %d, first used slot %d\n", empty, used);
    key(s, &g, SDLK_END, 0);
    shot(s, &g, "slots_load_end");
    key(s, &g, SDLK_HOME, 0);
    if (empty >= 0) {
        for (int i = 0; i < empty; i++) key(s, &g, SDLK_DOWN, 0);
        key(s, &g, SDLK_RETURN, 0); /* empty slot: refused */
        CHECK(!ui_done(s, &res));
        key(s, &g, SDLK_HOME, 0);
    }
    for (int i = 0; i < used; i++) key(s, &g, SDLK_DOWN, 0);
    key(s, &g, SDLK_RETURN, 0);
    CHECK(ui_done(s, &res) && res == used);
    ui_close(s);
    s = ui_slots_open(&g, 0);
    click(s, &g, 260 + 60, 425, SDL_BUTTON_LEFT, 1); /* 重新開始 */
    CHECK(ui_done(s, &res) && res == -2);
    ui_close(s);
    s = ui_slots_open(&g, 0);
    key(s, &g, SDLK_ESCAPE, 0);
    CHECK(ui_done(s, &res) && res == -1);
    ui_close(s);

    /* save -> load round trip: point both roots at the temp dir (SAVE/SAVE02.DAT written above) */
    res_init("out/ui_savetest");
    s = ui_slots_open(&g, 0);
    shot(s, &g, "slots_load_saved");
    {
        char dsc[160];
        CHECK(save_slot_info(2, dsc, sizeof dsc) == 1);
        printf("  slot 2: %s\n", dsc);
    }
    CHECK(s != NULL);
    key(s, &g, SDLK_RETURN, 0); /* cursor starts on the first used slot = 2 */
    CHECK(ui_done(s, &res) && res == 2);
    ui_close(s);

    printf(g_bad ? "FAILED: %d\n" : "ALL OK\n", g_bad);
    text_shutdown();
    SDL_Quit();
    return g_bad ? 1 : 0;
}
