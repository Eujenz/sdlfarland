/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* The game's own mouse cursors: the RT_CURSOR resources of FS.EXE (groups 102 105 132 141 148 149, FS2 also 161),
 * turned into SDL cursors at run time (nothing is copied into the sources). Without the exe or without a cursor
 * the system arrow is used. */
#ifndef FARLAND_CURSORS_H
#define FARLAND_CURSORS_H

/* Resource group ids as FS.EXE passes them to LoadCursor. CUR_SYSTEM = the plain system arrow (dialogs, menus);
 * CUR_BUSY = the system cursor 0x7f81 the exe sets in script mode and while loading (arrow with a small hourglass);
 * the port shows the plain arrow for it (see cursors.c). */
enum {
    CUR_SYSTEM = 0,
    CUR_BUSY = 0x7f81,
    CUR_ARROW = 102,  /* 0x66: the normal pointer on the battle map */
    CUR_PAN = 105,    /* 0x69: open hand, Shift held or map being dragged */
    CUR_WAIT_A = 132, /* 0x84: "press to continue" (script hourglass), frame A */
    CUR_WAIT_B = 141, /* 0x8d: frame B (600 ms later) */
    CUR_NO = 148,     /* 0x94: whole-map view, pointer outside the map */
    CUR_CROSS = 149,  /* 0x95: whole-map view, pointer inside the map */
    CUR_TOWN = 161    /* 0xa1: FS2 town map, over a place */
};

/* Make `id` the current cursor (cached: a repeated call with the same id does nothing). */
void cursor_set(int id);

/* Enlarge every cursor `scale` times (1..10; config `cursor_scale`). Re-applies the current cursor. */
void cursor_set_scale(int scale);

/* The id last passed to cursor_set (-1 before the first call): the probe of tools/uiflow reads it. */
int cursor_current(void);

#endif
