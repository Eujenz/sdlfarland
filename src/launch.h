/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Launch settings dialog (FS.EXE dialog 156, WinMain 0x421bbe, proc 0x4217e1; docs/engine/system-ui.md 2.1). */
#ifndef FARLAND_LAUNCH_H
#define FARLAND_LAUNCH_H

#include "config.h"

/* Modal: draws the dialog on the game screen until OK (returns 1, *c updated) or Cancel / Esc / window close
 * (returns 0; the original exits the program then). `game` 1 or 2 picks the title and the exe's hint strings.
 * A music source that config_music_ok() rejects is greyed out, as the original greys out what it cannot use. */
int launch_dialog(Config *c, int game);

#endif
