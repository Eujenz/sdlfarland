/* CUE sheet reader for the CD-DA music image.  See cue.h. */
#include "cue.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <strings.h>
#endif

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

#ifdef _WIN32
static wchar_t *widen(const char *s, UINT cp)
{
    int n = MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, s, -1, NULL, 0);
    if (n <= 0)
        return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w && MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, s, -1, w, n) <= 0) {
        free(w);
        w = NULL;
    }
    return w;
}
#endif

FILE *cue_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    FILE *f = NULL;
    wchar_t *wp = widen(path, CP_UTF8), *wm = widen(mode, CP_UTF8);
    if (wp && wm)
        f = _wfopen(wp, wm);
    free(wp);
    free(wm);
    return f ? f : fopen(path, mode); /* not UTF-8 (an ANSI path from an old config): the plain call */
#else
    return fopen(path, mode);
#endif
}

/* Calls fn(name, ud) for every entry of `dir` (UTF-8 names on Windows) until it returns non-zero. */
static int each_entry(const char *dir, int (*fn)(const char *, void *), void *ud)
{
#ifdef _WIN32
    char pat[1100];
    snprintf(pat, sizeof pat, "%s\\*", dir[0] ? dir : ".");
    wchar_t *wp = widen(pat, CP_UTF8);
    if (!wp)
        wp = widen(pat, CP_ACP);
    if (!wp)
        return 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    int r = 0;
    do {
        char name[1024];
        if (WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL) > 0 && !(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            r = fn(name, ud);
    } while (!r && FindNextFileW(h, &fd));
    FindClose(h);
    return r;
#else
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d)
        return 0;
    struct dirent *e;
    int r = 0;
    while (!r && (e = readdir(d)))
        r = fn(e->d_name, ud);
    closedir(d);
    return r;
#endif
}

typedef struct {
    const char *want; /* case-insensitive name to find, or NULL = count .bin files */
    char found[1024];
    int nbin;
} Look;

static int look_fn(const char *name, void *ud)
{
    Look *l = (Look *)ud;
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
    FILE *f = cue_fopen(path, "rb");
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
    if (each_entry(d, look_fn, &l)) {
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
    if (each_entry(d, look_fn, &a)) {
        snprintf(out, n, "%s%s", dir, a.found);
        return 1;
    }
    Look c = {NULL, "", 0};
    each_entry(d, look_fn, &c);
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
    FILE *f = cue_fopen(cue_path, "rb");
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
