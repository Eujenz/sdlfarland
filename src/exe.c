#include "exe.h"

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
    /* FS1 build: linked 2001-04-24, .text size 0x49d80 */
    g_is_fs1 = g_nsec > 0 && g_sec[0].vsize == 0x49d80;
    return 0;
}

void exe_free(void)
{
    free(g_exe);
    g_exe = NULL;
}

const uint8_t *exe_va(uint32_t va, size_t *avail)
{
    if (!g_exe || va < g_base)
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
