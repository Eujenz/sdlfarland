/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Read-only access to the user's original FS.EXE for small data tables that
 * live only in the executable (e.g. speaker names). Nothing is copied into
 * this project's sources; absent tables just degrade gracefully. */
#ifndef FARLAND_EXE_H
#define FARLAND_EXE_H

#include <stddef.h>
#include <stdint.h>

int exe_load(void); /* loads FS.EXE from the game dir; 0 on success */
/* The game being run (1 / 2). exe_va() and the string tables only answer for the known build of that game (FS1 / FS2 as
 * released, linked 2001-04-24): another FS.EXE (another release, the other game's exe) would put other bytes at the fixed
 * addresses, so the callers' built-in texts are used instead. Resources (cursors) are looked up by id and still come from it. */
void exe_set_game(int game);

/* Pointer to the bytes at virtual address va (NULL if unmapped). */
const uint8_t *exe_va(uint32_t va, size_t *avail);

/* Resource of the PE (type: 1 RT_CURSOR, 12 RT_GROUP_CURSOR, ...; id = the numeric resource id); NULL if absent. */
const uint8_t *exe_resource(int type, int id, size_t *size);

/* NUL-terminated string at the address stored in the u32 at `table_va + 4*i`. */
const char *exe_string_table(uint32_t table_va, int i);

/* Speaker name for a face id (FS1 table 0x44e65c), or NULL. */
const char *exe_speaker_name(int face_id);

#endif
