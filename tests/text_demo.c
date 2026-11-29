/* Text module demo. Build (from the port/ directory, MSYS2 UCRT64 shell):
 *   gcc -std=c99 -Wall -Wextra -Isrc tests/text_demo.c src/text.c -o out/text_demo.exe $(pkg-config --cflags --libs sdl2 SDL2_ttf)
 * Run:  out/text_demo.exe [DATA_DIR]   (default: ../gamedata/FS/DATA)  ->  out/text_demo.bmp
 * Pulls real SAY lines (FF 06 <text> 00) out of EVENT01.DAT / EVENT08.DAT. */
#include "text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *p; int len; } Str;

static uint8_t *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    b = (uint8_t *)malloc((size_t)*n);
    if (b && fread(b, 1, (size_t)*n, f) != (size_t)*n) { free(b); b = NULL; }
    fclose(f);
    return b;
}

/* collect SAY strings; returns count */
static int collect(const uint8_t *d, long n, Str *out, int cap)
{
    int k = 0;
    for (long i = 0; i + 2 < n && k < cap; i++) {
        if (d[i] == 0xFF && d[i + 1] == 0x06) {
            long e = i + 2;
            while (e < n && d[e]) e++;
            out[k].p = d + i + 2; out[k].len = (int)(e - i - 2); k++;
            i = e;
        }
    }
    return k;
}

static int has(Str s, const char *needle)
{
    size_t m = strlen(needle);
    for (int i = 0; i + (int)m <= s.len; i++) if (!memcmp(s.p + i, needle, m)) return 1;
    return 0;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "../gamedata/FS/DATA";
    char path[600];
    long n1 = 0, n8 = 0;
    uint8_t *d1, *d8;
    Str l1[200], l8[200];
    int c1, c8;
    SDL_Surface *scr;

    snprintf(path, sizeof path, "%s/EVENT01.DAT", dir);
    d1 = slurp(path, &n1);
    snprintf(path, sizeof path, "%s/EVENT08.DAT", dir);
    d8 = slurp(path, &n8);
    if (!d1) { fprintf(stderr, "cannot read EVENT01.DAT in %s\n", dir); return 1; }
    c1 = collect(d1, n1, l1, 200);
    c8 = d8 ? collect(d8, n8, l8, 200) : 0;

    if (SDL_Init(0) != 0) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    if (text_init(NULL) != 0) { fprintf(stderr, "text_init: %s\n", SDL_GetError()); return 1; }
    printf("font: %s\n", text_font_path());

    scr = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(scr, NULL, 0xFF203060);
    SDL_Rect box = { 16, 16, 608, 260 };
    SDL_FillRect(scr, &box, 0xFF101830);

    TextStyle st = text_style_default();
    int y = 24;
    /* first lines of EVENT01 */
    for (int i = 0; i < 6 && i < c1; i++) { text_draw(scr, 28, y, l1[i].p, l1[i].len, &st); y += 22; }
    /* the [S24] line */
    for (int i = 0; i < c1; i++) if (has(l1[i], "[S24]")) {
        text_draw(scr, 28, y, l1[i].p, l1[i].len, &st); y += 34; break;
    }
    /* a [C205] line from EVENT08 (colour guess) */
    for (int i = 0; i < c8; i++) if (has(l8[i], "[C205]")) {
        text_draw(scr, 28, y, l8[i].p, l8[i].len, &st); y += 34; break;
    }
    /* outline style, plain style */
    TextStyle ol = st; ol.effect = TEXT_OUTLINE; ol.color = 0xFFFF80; ol.effect_color = 0x000000;
    if (c1 > 10) text_draw(scr, 28, y, l1[10].p, l1[10].len, &ol);
    y += 22;
    TextStyle pl = st; pl.effect = TEXT_PLAIN;
    if (c1 > 11) text_draw(scr, 28, y, l1[11].p, l1[11].len, &pl);

    /* word-wrap: join several lines into one paragraph, wrap at 300 px */
    {
        uint8_t para[2048]; int plen = 0;
        TextLine lines[32];
        for (int i = 12; i < 18 && i < c1; i++) { memcpy(para + plen, l1[i].p, (size_t)l1[i].len); plen += l1[i].len; }
        int nl = text_wrap(para, plen, 300, &st, lines, 32);
        SDL_Rect wb = { 16, 292, 308, 100 };
        SDL_FillRect(scr, &wb, 0xFF101830);
        for (int i = 0; i < nl; i++) {
            text_draw(scr, 20, 296 + i * 20, para + lines[i].start, lines[i].len, &lines[i].style);
            SDL_Rect r = { 20 + lines[i].width, 296 + i * 20, 1, 16 };
            SDL_FillRect(scr, &r, 0xFFFF0000);
        }
        printf("wrapped into %d lines\n", nl);
    }
    /* decode check + sizes */
    {
        uint32_t cps[64];
        int k = text_decode_game(l1[0].p, l1[0].len, cps, 64);
        printf("line0: %d codepoints, first U+%04X, last U+%04X; measure=%d px\n", k, cps[0], cps[k - 1],
               text_measure(l1[0].p, l1[0].len, &st, NULL));
    }

    SDL_SaveBMP(scr, "out/text_demo.bmp");
    SDL_FreeSurface(scr);
    text_shutdown();
    free(d1); free(d8);
    SDL_Quit();
    return 0;
}
