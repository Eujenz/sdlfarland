/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Who made this engine, kept in the executable: printed by --version and written at the top of the log. */
#ifndef FARLAND_VERSION_H
#define FARLAND_VERSION_H

#include "farland_version.h" /* FARLAND_VERSION, made at build time by cmake/version.cmake from `git describe` */

#define FARLAND_PROJECT "sdlfarland"
#define FARLAND_COPYRIGHT "Copyright (C) 2026 Eujenz"
#define FARLAND_URL "https://github.com/Eujenz/sdlfarland"
#define FARLAND_LICENSE "GPL-3.0-or-later"
#define FARLAND_IDENT                                                                                                  \
    FARLAND_PROJECT " " FARLAND_VERSION " - Farland Saga engine reimplementation - " FARLAND_COPYRIGHT " - "          \
    FARLAND_LICENSE " - " FARLAND_URL

extern const char farland_ident[];

#endif
