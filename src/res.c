/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#endif
#include "res.h"
#include "u8file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#include <strings.h>
#endif

static char g_root[1024];
static char g_save_overlay[1024]; /* "" = none; else directory that stands in for <root>/SAVE */

int res_set_save_overlay(const char *dir)
{
    size_t n = dir ? strlen(dir) : 0;
    if (n == 0 || n >= sizeof(g_save_overlay) - 2)
        return -1;
    memcpy(g_save_overlay, dir, n + 1);
    while (n > 1 && (g_save_overlay[n - 1] == '/' || g_save_overlay[n - 1] == '\\'))
        g_save_overlay[--n] = '\0';
    return 0;
}

int res_path_in_data(const char *path)
{
    size_t n = strlen(g_root);
    if (n == 0 || strlen(path) < n)
        return 0;
    for (size_t i = 0; i < n; i++) {
        char a = path[i], b = g_root[i];
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b)
            return 0;
    }
    return 1;
}

int res_init(const char *game_dir)
{
    size_t n = strlen(game_dir);
    if (n == 0 || n >= sizeof(g_root) - 2)
        return -1;
    memcpy(g_root, game_dir, n + 1);
    if (g_root[n - 1] != '/' && g_root[n - 1] != '\\') {
        g_root[n] = '/';
        g_root[n + 1] = '\0';
    }
    return 0;
}

static const uint8_t SZDD_MAGIC[8] = {'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33};

uint8_t *res_szdd_decompress(const uint8_t *in, size_t in_size, size_t *out_size)
{
    if (in_size < 14 || memcmp(in, SZDD_MAGIC, 8) != 0)
        return NULL;
    uint32_t len = (uint32_t)in[10] | ((uint32_t)in[11] << 8) |
                   ((uint32_t)in[12] << 16) | ((uint32_t)in[13] << 24);
    uint8_t *out = malloc(len ? len : 1);
    if (!out)
        return NULL;
    uint8_t window[4096];
    memset(window, ' ', sizeof(window));
    unsigned wpos = 4096 - 16;
    size_t i = 14, o = 0;
    while (i < in_size && o < len) {
        uint8_t flags = in[i++];
        for (int bit = 0; bit < 8 && i < in_size && o < len; bit++) {
            if (flags & (1u << bit)) {
                uint8_t c = in[i++];
                out[o++] = c;
                window[wpos] = c;
                wpos = (wpos + 1) & 0xFFF;
            } else {
                if (i + 1 >= in_size) {
                    i = in_size;
                    break;
                }
                unsigned pos = in[i] | ((in[i + 1] & 0xF0u) << 4);
                unsigned cnt = (in[i + 1] & 0x0Fu) + 3;
                i += 2;
                for (unsigned k = 0; k < cnt && o < len; k++) {
                    uint8_t c = window[(pos + k) & 0xFFF];
                    out[o++] = c;
                    window[wpos] = c;
                    wpos = (wpos + 1) & 0xFFF;
                }
            }
        }
    }
    *out_size = o;
    return out;
}

/* Case-insensitive path resolution, one component at a time (needed on
 * case-sensitive filesystems; the original data uses upper-case 8.3 names). */
#ifndef _WIN32
typedef struct {
    const char *want;
    char found[256];
} CiFind;

static int ci_find_fn(const char *name, int is_dir, void *ud)
{
    CiFind *c = (CiFind *)ud;
    (void)is_dir;
    if (strcasecmp(name, c->want))
        return 0;
    snprintf(c->found, sizeof c->found, "%s", name);
    return 1;
}
#endif

int res_resolve(const char *relpath, char *out, size_t out_cap)
{
    if (g_save_overlay[0] && (strncmp(relpath, "SAVE", 4) == 0) && (relpath[4] == '\0' || relpath[4] == '/')) {
        /* read-only data mode: SAVE/* lives in the per-run overlay directory */
        int n = snprintf(out, out_cap, "%s%s", g_save_overlay, relpath + 4);
        return (n > 0 && (size_t)n < out_cap) ? 0 : -1;
    }
#ifdef _WIN32
    int n = snprintf(out, out_cap, "%s%s", g_root, relpath);
    return (n > 0 && (size_t)n < out_cap) ? 0 : -1;
#else
    char cur[1024];
    snprintf(cur, sizeof(cur), "%s", g_root);
    const char *p = relpath;
    while (*p) {
        const char *slash = strchr(p, '/');
        size_t clen = slash ? (size_t)(slash - p) : strlen(p);
        char comp[256];
        if (clen >= sizeof(comp))
            return -1;
        memcpy(comp, p, clen);
        comp[clen] = '\0';
        CiFind cf = {comp, ""};
        int hit = u8_each_entry(cur, ci_find_fn, &cf);
        size_t L = strlen(cur);
        snprintf(cur + L, sizeof(cur) - L, "%s%s", hit ? cf.found : comp, slash ? "/" : "");
        p = slash ? slash + 1 : p + clen;
    }
    snprintf(out, out_cap, "%s", cur);
    return 0;
#endif
}

uint8_t *res_load(const char *relpath, size_t *out_size)
{
    char path[1280];
    if (res_resolve(relpath, path, sizeof(path)) != 0)
        return NULL;
    FILE *f = u8_fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    uint8_t *buf = malloc((size_t)sz + 1);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    if ((size_t)sz >= 8 && memcmp(buf, SZDD_MAGIC, 8) == 0) {
        size_t dsz = 0;
        uint8_t *d = res_szdd_decompress(buf, (size_t)sz, &dsz);
        free(buf);
        if (!d)
            return NULL;
        *out_size = dsz;
        return d;
    }
    *out_size = (size_t)sz;
    return buf;
}
