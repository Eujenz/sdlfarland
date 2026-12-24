/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* UTF-8 file names on every platform.  See u8file.h. */
#include "u8file.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <shellapi.h>
#include <sys/stat.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef _WIN32
/* NULL when `s` is not valid in code page `cp` (UTF-8 is checked strictly). */
static wchar_t *widen(const char *s, UINT cp)
{
    DWORD fl = cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    int n = MultiByteToWideChar(cp, fl, s, -1, NULL, 0);
    if (n <= 0)
        return NULL;
    wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w && MultiByteToWideChar(cp, fl, s, -1, w, n) <= 0) {
        free(w);
        w = NULL;
    }
    return w;
}

/* UTF-8 first, then the ANSI code page. */
static wchar_t *wpath(const char *s)
{
    wchar_t *w = widen(s, CP_UTF8);
    return w ? w : widen(s, CP_ACP);
}

static char *narrow(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = n > 0 ? (char *)malloc((size_t)n) : NULL;
    if (s && WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) <= 0) {
        free(s);
        s = NULL;
    }
    return s;
}
#endif

FILE *u8_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *wp = wpath(path), *wm = widen(mode, CP_ACP);
    FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
    free(wp);
    free(wm);
    return f;
#else
    return fopen(path, mode);
#endif
}

/* Data on the disk before the rename: otherwise a power cut could leave the new name on an empty file. */
static int flush_disk(FILE *f)
{
    if (fflush(f) != 0)
        return -1;
#ifdef _WIN32
    return _commit(_fileno(f));
#else
    return fsync(fileno(f));
#endif
}

static int replace_file(const char *from, const char *to)
{
#ifdef _WIN32
    wchar_t *wf = wpath(from), *wt = wpath(to);
    int ok = wf && wt && MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    free(wf);
    free(wt);
    return ok ? 0 : -1;
#else
    return rename(from, to);
#endif
}

static void remove_file(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = wpath(path);
    if (wp)
        DeleteFileW(wp);
    free(wp);
#else
    remove(path);
#endif
}

int u8_write_file(const char *path, const void *data, size_t n)
{
    size_t l = strlen(path);
    char *tmp = (char *)malloc(l + 5);
    if (!tmp)
        return -1;
    memcpy(tmp, path, l);
    memcpy(tmp + l, ".tmp", 5);
    FILE *f = u8_fopen(tmp, "wb");
    int ok = f && fwrite(data, 1, n, f) == n && flush_disk(f) == 0;
    if (f && fclose(f) != 0)
        ok = 0;
    if (ok && replace_file(tmp, path) != 0)
        ok = 0;
    if (f && !ok)
        remove_file(tmp);
    free(tmp);
    return ok ? 0 : -1;
}

int u8_kind(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = wpath(path);
    DWORD a = wp ? GetFileAttributesW(wp) : INVALID_FILE_ATTRIBUTES;
    free(wp);
    if (a == INVALID_FILE_ATTRIBUTES)
        return 0;
    return (a & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
#else
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return S_ISDIR(st.st_mode) ? 2 : S_ISREG(st.st_mode) ? 1 : 0;
#endif
}

int u8_mkdir(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = wpath(path);
    if (wp) {
        CreateDirectoryW(wp, NULL);
        free(wp);
    }
#else
    mkdir(path, 0755);
#endif
    return u8_kind(path) == 2 ? 0 : -1;
}

int u8_each_entry(const char *dir, int (*fn)(const char *name, int is_dir, void *ud), void *ud)
{
#ifdef _WIN32
    size_t l = strlen(dir);
    char *pat = (char *)malloc(l + 4);
    if (!pat)
        return 0;
    if (!l)
        strcpy(pat, ".\\*");
    else
        sprintf(pat, "%s%s*", dir, (dir[l - 1] == '/' || dir[l - 1] == '\\') ? "" : "\\");
    wchar_t *wp = wpath(pat);
    free(pat);
    if (!wp)
        return 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    int r = 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
            continue;
        char *name = narrow(fd.cFileName);
        if (name) {
            r = fn(name, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, ud);
            free(name);
        }
    } while (!r && FindNextFileW(h, &fd));
    FindClose(h);
    return r;
#else
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d)
        return 0;
    struct dirent *e;
    int r = 0;
    while (!r && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char p[2048];
        snprintf(p, sizeof p, "%s/%s", dir[0] ? dir : ".", e->d_name);
        r = fn(e->d_name, u8_kind(p) == 2, ud);
    }
    closedir(d);
    return r;
#endif
}

void u8_args(int *argc, char ***argv)
{
#ifdef _WIN32
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w || n != *argc) { /* parsed differently from the C runtime: keep its argv */
        if (w)
            LocalFree(w);
        return;
    }
    char **a = (char **)calloc((size_t)n + 1, sizeof(char *));
    for (int i = 0; a && i < n; i++)
        if (!(a[i] = narrow(w[i])))
            a[i] = (*argv)[i];
    LocalFree(w);
    if (a)
        *argv = a; /* kept for the life of the program */
#else
    (void)argc;
    (void)argv;
#endif
}
