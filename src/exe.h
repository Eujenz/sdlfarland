/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Read-only access to the user's original FS.EXE for small data tables that
 * live only in the executable (e.g. speaker names). Nothing is copied into
 * this project's sources; absent tables just degrade gracefully. */
#ifndef FARLAND_EXE_H
#define FARLAND_EXE_H

#include <stddef.h>
#include <stdint.h>

int exe_load(void); /* loads FS.EXE from the game dir; 0 on success */

/* Pointer to the bytes at virtual address va (NULL if unmapped). */
const uint8_t *exe_va(uint32_t va, size_t *avail);

/* Resource of the PE (type: 1 RT_CURSOR, 12 RT_GROUP_CURSOR, ...; id = the numeric resource id); NULL if absent. */
const uint8_t *exe_resource(int type, int id, size_t *size);

/* NUL-terminated string at the address stored in the u32 at `table_va + 4*i`. */
const char *exe_string_table(uint32_t table_va, int i);

/* Speaker name for a face id (FS1 table 0x44e65c), or NULL. */
const char *exe_speaker_name(int face_id);

#endif
