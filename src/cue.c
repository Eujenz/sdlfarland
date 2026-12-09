/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* CUE sheet reader for the CD-DA music image.  See cue.h. */
#include "cue.h"
#include "u8file.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int ci_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
}

static int ci_suffix(const char *s, const char *suf)
{
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && ci_eq(s + ls - lf, suf);
}

typedef struct {
    const char *want; /* case-insensitive name to find, or NULL = count .bin files */
    char found[1024];
    int nbin;
} Look;

static int look_fn(const char *name, int is_dir, void *ud)
{
    Look *l = (Look *)ud;
    if (is_dir)
        return 0;
    if (l->want) {
        if (ci_eq(name, l->want)) {
            snprintf(l->found, sizeof l->found, "%s", name);
            return 1;
        }
        return 0;
    }
    if (ci_suffix(name, ".bin")) {
        if (!l->nbin++)
            snprintf(l->found, sizeof l->found, "%s", name);
    }
    return 0;
}

static long long file_sectors(const char *path)
{
    FILE *f = u8_fopen(path, "rb");
    if (!f)
        return -1;
#ifdef _WIN32
    _fseeki64(f, 0, SEEK_END);
    long long n = _ftelli64(f);
#else
    fseeko(f, 0, SEEK_END);
    long long n = (long long)ftello(f);
#endif
    fclose(f);
    return n < 0 ? -1 : n / CUE_SECTOR;
}

/* Finds the data file `name` (as written in the CUE) next to the CUE.  dir ends with a separator or is empty. */
static int resolve(const char *dir, const char *cue_base, const char *name, char *out, size_t n)
{
    const char *b1 = strrchr(name, '/'), *b2 = strrchr(name, '\\');
    const char *base = b1 > b2 ? b1 + 1 : b2 ? b2 + 1 : name;
    char d[1024];
    snprintf(d, sizeof d, "%s", dir);
    if (d[0] && (d[strlen(d) - 1] == '/' || d[strlen(d) - 1] == '\\'))
        d[strlen(d) - 1] = 0;
    /* 1. as written, next to the CUE; 2. its base name in any case */
    snprintf(out, n, "%s%s", dir, base);
    if (file_sectors(out) >= 0)
        return 1;
    Look l = {base, "", 0};
    if (u8_each_entry(d, look_fn, &l)) {
        snprintf(out, n, "%s%s", dir, l.found);
        return 1;
    }
    /* 3. renamed image: <cue name>.bin, then the only .bin in the folder */
    char stem[1024];
    snprintf(stem, sizeof stem, "%s", cue_base);
    char *dot = strrchr(stem, '.');
    if (dot)
        *dot = 0;
    char alt[1100];
    snprintf(alt, sizeof alt, "%s.bin", stem);
    Look a = {alt, "", 0};
    if (u8_each_entry(d, look_fn, &a)) {
        snprintf(out, n, "%s%s", dir, a.found);
        return 1;
    }
    Look c = {NULL, "", 0};
    u8_each_entry(d, look_fn, &c);
    if (c.nbin == 1) {
        snprintf(out, n, "%s%s", dir, c.found);
        return 1;
    }
    return 0;
}

int cue_parse(const char *cue_path, CueSheet *cs, char *why, size_t why_n)
{
    char dummy[8];
    if (!why) {
        why = dummy;
        why_n = sizeof dummy;
    }
    why[0] = 0;
    memset(cs, 0, sizeof *cs);
    for (int i = 0; i < CUE_MAX_TRACKS + 2; i++)
        cs->file[i] = -1;
    FILE *f = u8_fopen(cue_path, "rb");
    if (!f) {
        snprintf(why, why_n, "cannot open CUE");
        return -1;
    }
    const char *s1 = strrchr(cue_path, '/'), *s2 = strrchr(cue_path, '\\');
    const char *sl = s1 > s2 ? s1 : s2;
    char dir[1024];
    snprintf(dir, sizeof dir, "%.*s", sl ? (int)(sl - cue_path + 1) : 0, cue_path);
    const char *cue_base = sl ? sl + 1 : cue_path;

    char line[1200];
    int cur = 0, curfile = -1, first = 1, missing = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        if (first && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
            p += 3; /* UTF-8 BOM (a CUE saved by Notepad) */
        first = 0;
        size_t l = strlen(p);
        while (l && (p[l - 1] == '\n' || p[l - 1] == '\r' || p[l - 1] == ' ' || p[l - 1] == '\t'))
            p[--l] = 0;
        while (*p == ' ' || *p == '\t')
            p++;
        if (!strncmp(p, "FILE", 4) && (p[4] == ' ' || p[4] == '\t')) {
            char name[1024] = "";
            char *a = p + 4;
            while (*a == ' ' || *a == '\t')
                a++;
            if (*a == '"') {
                char *b = strchr(a + 1, '"');
                if (b)
                    snprintf(name, sizeof name, "%.*s", (int)(b - a - 1), a + 1);
            } else {
                /* unquoted: everything up to the last word (the file type: BINARY, WAVE, ...) */
                char *t = strrchr(a, ' ');
                char *t2 = strrchr(a, '\t');
                if (t2 > t)
                    t = t2;
                snprintf(name, sizeof name, "%.*s", t ? (int)(t - a) : (int)strlen(a), a);
                l = strlen(name);
                while (l && (name[l - 1] == ' ' || name[l - 1] == '\t'))
                    name[--l] = 0;
            }
            curfile = -1;
            if (name[0] && cs->nfiles < CUE_MAX_FILES) {
                char *out = cs->path[cs->nfiles];
                if (resolve(dir, cue_base, name, out, sizeof cs->path[0])) {
                    cs->sectors[cs->nfiles] = file_sectors(out);
                    curfile = cs->nfiles++;
                } else {
                    missing++;
                    if (!why[0])
                        snprintf(why, why_n, "data file not found: %s", name);
                }
            }
        } else if (!strncmp(p, "TRACK", 5)) {
            int t;
            if (sscanf(p + 5, "%d", &t) == 1 && t >= 1 && t <= CUE_MAX_TRACKS) {
                cur = t;
                if (t > cs->ntracks)
                    cs->ntracks = t;
            }
        } else if (!strncmp(p, "INDEX", 5) && cur && curfile >= 0) {
            int idx, m, s, fr;
            if (sscanf(p + 5, "%d %d:%d:%d", &idx, &m, &s, &fr) == 4 && idx == 1) {
                cs->lba[cur] = (m * 60 + s) * 75 + fr;
                cs->file[cur] = curfile;
            }
        }
    }
    fclose(f);
    int ok = 0;
    for (int t = 1; t <= cs->ntracks; t++)
        if (cs->file[t] >= 0)
            ok++;
    if (!ok) {
        if (!why[0])
            snprintf(why, why_n, cs->ntracks ? "no usable track" : "no TRACK / FILE lines");
        return -1;
    }
    (void)missing;
    return 0;
}
