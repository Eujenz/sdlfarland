/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* File names are UTF-8 everywhere in the engine (SDL_GetBasePath, farland.cfg, the command line after u8_args).
 * On Windows the C library's fopen / stat / opendir / mkdir take the ANSI code page instead, so a game folder
 * named in Chinese or Japanese breaks them: every file-system call goes through these.  A path that is not valid
 * UTF-8 (a farland.cfg written by an older build in the ANSI code page) falls back to the ANSI call.
 * tools/lint_repo.py rejects the plain calls anywhere else in src/. */
#ifndef FARLAND_U8FILE_H
#define FARLAND_U8FILE_H

#include <stdio.h>

FILE *u8_fopen(const char *path, const char *mode);
/* Writes the whole file through "<path>.tmp" and then replaces `path`, so an interrupted write keeps the old file.
 * 0 = written; -1 = failed, `path` is unchanged. */
int u8_write_file(const char *path, const void *data, size_t n);
/* 0 = missing, 1 = file, 2 = folder */
int u8_kind(const char *path);
/* 0 when the folder exists afterwards */
int u8_mkdir(const char *path);
/* Calls fn(name, is_dir, ud) for every entry of `dir` ("" = current folder), names in UTF-8, without "." and "..",
 * until fn returns non-zero; returns that value (0 when the folder cannot be read). */
int u8_each_entry(const char *dir, int (*fn)(const char *name, int is_dir, void *ud), void *ud);
/* Windows: replaces argv with the UTF-8 command line (the C runtime's argv is in the ANSI code page). */
void u8_args(int *argc, char ***argv);

#endif
