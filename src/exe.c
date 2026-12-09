/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "exe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "res.h"

static uint8_t *g_exe;
static size_t g_size;
static uint32_t g_base;
static int g_nsec;
static struct {
    uint32_t va, vsize, raw, rsize;
} g_sec[16];
static int g_is_fs1;
static int g_build; /* 1 / 2: the known FS1 / FS2 build; 0: another exe */
static int g_want;  /* exe_set_game */
static int g_va_ok = -1; /* -1 not decided yet */
static uint32_t g_rsrc_rva; /* resource directory RVA (data directory 2) */

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int exe_load(void)
{
    if (g_exe)
        return 0;
    g_exe = res_load("FS.EXE", &g_size);
    if (!g_exe || g_size < 0x200)
        return -1;
    uint32_t pe = rd32(g_exe + 0x3C);
    if (pe + 0xF8 > g_size || memcmp(g_exe + pe, "PE\0\0", 4) != 0)
        return -1;
    g_nsec = g_exe[pe + 6] | (g_exe[pe + 7] << 8);
    uint32_t opt = g_exe[pe + 20] | (g_exe[pe + 21] << 8);
    g_base = rd32(g_exe + pe + 24 + 28);
    uint32_t sec = pe + 24 + opt;
    if (g_nsec > 16)
        g_nsec = 16;
    for (int i = 0; i < g_nsec; i++) {
        const uint8_t *s = g_exe + sec + 40 * i;
        g_sec[i].vsize = rd32(s + 8);
        g_sec[i].va = rd32(s + 12);
        g_sec[i].rsize = rd32(s + 16);
        g_sec[i].raw = rd32(s + 20);
    }
    g_rsrc_rva = rd32(g_exe + pe + 24 + 96 + 16);
    /* the released builds, both linked 2001-04-24: FS1 .text size 0x49d80, FS2 0x5a3c2 */
    uint32_t stamp = rd32(g_exe + pe + 8);
    g_build = g_nsec > 0 && stamp == 0x3ae552f6u && g_sec[0].vsize == 0x49d80 ? 1
            : g_nsec > 0 && stamp == 0x3ae55a40u && g_sec[0].vsize == 0x5a3c2 ? 2 : 0;
    g_is_fs1 = g_build == 1;
    return 0;
}

void exe_set_game(int game)
{
    g_want = game;
    g_va_ok = -1;
}

static int va_ok(void)
{
    if (g_va_ok < 0) {
        g_va_ok = g_build && (!g_want || g_build == g_want);
        if (!g_va_ok)
            fprintf(stderr, "exe: FS.EXE is not the released FS%s build; texts kept in the exe use the port's own copies\n",
                    g_want == 2 ? "2" : g_want == 1 ? "1" : "1/FS2");
    }
    return g_va_ok;
}

const uint8_t *exe_va(uint32_t va, size_t *avail)
{
    if (!g_exe || va < g_base || !va_ok())
        return NULL;
    uint32_t rva = va - g_base;
    for (int i = 0; i < g_nsec; i++) {
        uint32_t len = g_sec[i].rsize;
        if (rva >= g_sec[i].va && rva < g_sec[i].va + len) {
            uint32_t off = rva - g_sec[i].va + g_sec[i].raw;
            if (off >= g_size)
                return NULL;
            if (avail)
                *avail = g_size - off;
            return g_exe + off;
        }
    }
    return NULL;
}

const char *exe_string_table(uint32_t table_va, int i)
{
    size_t n;
    const uint8_t *p = exe_va(table_va + 4u * (uint32_t)i, &n);
    if (!p || n < 4)
        return NULL;
    uint32_t sva = rd32(p);
    if (!sva)
        return NULL;
    const uint8_t *s = exe_va(sva, &n);
    if (!s || !memchr(s, 0, n < 64 ? n : 64))
        return NULL;
    return (const char *)s;
}

const char *exe_speaker_name(int face_id)
{
    if (exe_load() != 0 || !g_is_fs1 || face_id < 1 || face_id > 29)
        return NULL;
    return exe_string_table(0x44e65c, face_id);
}

static const uint8_t *rva_ptr(uint32_t rva, size_t need)
{
    for (int i = 0; i < g_nsec; i++) {
        uint32_t len = g_sec[i].rsize;
        if (rva >= g_sec[i].va && rva < g_sec[i].va + len) {
            uint32_t off = rva - g_sec[i].va + g_sec[i].raw;
            if ((size_t)off + need > g_size)
                return NULL;
            return g_exe + off;
        }
    }
    return NULL;
}

/* One level of the resource directory: the sub-entry whose id is `id` (-1 = the first entry). Returns the 32-bit
 * offset field (high bit set = another directory, relative to the resource section start), or 0xFFFFFFFF. */
static uint32_t rsrc_find(uint32_t dir_off, int id)
{
    const uint8_t *d = rva_ptr(g_rsrc_rva + dir_off, 16);
    if (!d)
        return 0xFFFFFFFFu;
    int nnamed = d[12] | (d[13] << 8), nid = d[14] | (d[15] << 8);
    for (int i = 0; i < nnamed + nid; i++) {
        const uint8_t *e = rva_ptr(g_rsrc_rva + dir_off + 16 + 8u * (uint32_t)i, 8);
        if (!e)
            return 0xFFFFFFFFu;
        uint32_t name = rd32(e);
        if (id < 0 || (!(name & 0x80000000u) && (int)name == id))
            return rd32(e + 4);
    }
    return 0xFFFFFFFFu;
}

const uint8_t *exe_resource(int type, int id, size_t *size)
{
    if (exe_load() != 0 || !g_rsrc_rva)
        return NULL;
    uint32_t t = rsrc_find(0, type);
    if (!(t & 0x80000000u))
        return NULL;
    uint32_t n = rsrc_find(t & 0x7FFFFFFFu, id);
    if (!(n & 0x80000000u))
        return NULL;
    uint32_t l = rsrc_find(n & 0x7FFFFFFFu, -1);
    if (l == 0xFFFFFFFFu || (l & 0x80000000u))
        return NULL;
    const uint8_t *de = rva_ptr(g_rsrc_rva + l, 16);
    if (!de)
        return NULL;
    uint32_t rva = rd32(de), sz = rd32(de + 4);
    const uint8_t *p = rva_ptr(rva, sz);
    if (p && size)
        *size = sz;
    return p;
}
