/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Display-list log: see dlog.h and docs/testing/display-list.md.  Buffered in memory, written at close (a scene is a few hundred KB). */
#include "dlog.h"
#include "u8file.h"

#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_dl_on;
static FILE *g_f;
static char *g_buf;
static size_t g_len, g_cap;
static unsigned g_frame;

static void put(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void put(const char *fmt, ...)
{
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (n >= (int)sizeof tmp)
        n = sizeof tmp - 1;
    if (g_len + (size_t)n + 1 > g_cap) {
        g_cap = g_cap ? g_cap * 2 : 1 << 16;
        g_buf = realloc(g_buf, g_cap);
        if (!g_buf)
            exit(2);
    }
    memcpy(g_buf + g_len, tmp, (size_t)n);
    g_len += (size_t)n;
}

int dl_open(const char *path)
{
    g_f = u8_fopen(path, "wb");
    if (!g_f)
        return -1;
    g_dl_on = 1;
    put("# dl1\n");
    return 0;
}

void dl_close(void)
{
    if (!g_f)
        return;
    g_dl_on = 0;
    fwrite(g_buf, 1, g_len, g_f);
    fclose(g_f);
    g_f = NULL;
    free(g_buf);
    g_buf = NULL;
    g_len = g_cap = 0;
}

void dl_frame(uint32_t now)
{
    put("F %u %u\n", g_frame++, (unsigned)now);
}

void dl_sprite(const char *apd, int nf, int np, int na, int pat, int x, int y, int flip, int level)
{
    put("S %d.%d.%d %s %d %d %d %d %d\n", nf, np, na, apd, pat, x, y, flip, level);
}

static int g_text_bias;
static int g_as_on, g_as_x, g_as_y, g_as_len;
static uint8_t g_as_s[96];

void dl_text_as(int x, int y, const uint8_t *s, int len)
{
    g_as_len = len > 95 ? 95 : len;
    memcpy(g_as_s, s, (size_t)g_as_len);
    g_as_x = x;
    g_as_y = y;
    g_as_on = 1;
}

void dl_text_bias(int dy)
{
    g_text_bias = dy;
}

void dl_text(int x, int y, const uint8_t *s, int len, int size, int ui)
{
    if (ui && !g_as_on) /* the Win95 face is the original's native dialogs / menus (no exe primitive), except the title card that dl_text_as marks */
        return;
    y += g_text_bias;
    if (g_as_on) {
        g_as_on = 0;
        x = g_as_x;
        y = g_as_y;
        s = g_as_s;
        len = g_as_len;
    }
    if (len > 96)
        len = 96;
    put("T %d %d %d ", x, y, size);
    for (int i = 0; i < len; i++)
        put("%02x", s[i]);
    put("\n");
}

void dl_face(int id, int letter, int top)
{
    put("P %d %c %d\n", id, letter ? letter : '-', top);
}

void dl_pal(int start, int count, int speed)
{
    put("C %d %d %d\n", start, count, speed);
}

void dl_bgm(int n)
{
    put("B %d\n", n);
}

static char g_last_se[96];
static unsigned g_last_se_frame;

void dl_se(const char *kind, const char *rel)
{
    if (rel && g_last_se_frame == g_frame && SDL_strcasecmp(g_last_se, rel) == 0 && g_last_se[0])
        return; /* the same wave twice in one frame is one event (turbo logs the first start of a spell wave besides the real call) */
    snprintf(g_last_se, sizeof g_last_se, "%s", rel ? rel : "");
    g_last_se_frame = g_frame;
    put("E %s %s\n", kind, rel ? rel : "-");
}

void dl_map(int map_no, int sx, int sy)
{
    put("M %d %d %d\n", map_no, sx, sy);
}

void dl_box(int x, int y, int wcells, int hcells)
{
    put("W %d %d %d %d\n", x, y, wcells, hcells);
}

void dl_panel(int tile_x)
{
    put("U %d\n", tile_x);
}

int dl_msg_new(const char *text)
{
    static char last[96];
    static unsigned last_frame = ~0u;
    int fresh = strcmp(last, text) != 0 || last_frame + 1 != g_frame;
    snprintf(last, sizeof last, "%s", text);
    last_frame = g_frame;
    return fresh;
}

void dl_se_unless_recent(const char *kind, const char *rel, unsigned frames)
{
    if (SDL_strcasecmp(g_last_se, rel ? rel : "") == 0 && g_frame - g_last_se_frame <= frames)
        return;
    dl_se(kind, rel);
}
