/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Save/load in the original FS.EXE format (docs/formats/save.md).
 * File = 0x194-byte header + 50 x 0x7c unit records, "<root>/SAVE/SAVExx.DAT". */
#ifndef FARLAND_SAVE_H
#define FARLAND_SAVE_H

#include <stdint.h>

#include "stage.h"

#define SAVE_SLOTS 32          /* 0..29 manual, 30 = script autosave (op 0x35), 31 = per-turn autosave */
#define SAVE_SLOT_AUTO_SCRIPT 30
#define SAVE_SLOT_AUTO_TURN 31
#define SAVE_SLOT_QUICK 99     /* port option: SAVE/QUICK.DAT (F6 / F9), never listed in the slot dialogs */
#define SAVE_NUM_VARS 25       /* script variables a..y: the exe saves only 0x32 bytes of 0x46d240 */
#define SAVE_INV_SLOTS 80      /* inventory entries at 0x462c98 */
#define SAVE_MAX_COUNT 99
#define SAVE_FS2_TOWN 180      /* FS2 town block 0x45fce8, written after the unit table */
#define SAVE_NUM_UNITS 50      /* BATTLE_SLOTS */

typedef struct {
    uint16_t event;            /* current EVENT number (0x45cf8c); on load the label "Restart" of it runs */
    uint16_t turn;             /* battle turn counter (0x45cf90), 0-based; menu shows turn+1 */
    int16_t vars[SAVE_NUM_VARS];
    uint16_t time[8];          /* SYSTEMTIME of the save: year, month, dow, day, hour, min, sec, ms */
    int16_t bgm;               /* BGM track (0x44d4f0); > 0 is restarted after load */
    int32_t gold;              /* 0x44eb94, max 999999 */
    int16_t inv_item[SAVE_INV_SLOTS];   /* ITEM index, 0 = free entry */
    int16_t inv_count[SAVE_INV_SLOTS];  /* 1..99 */
    uint8_t blob_tail[4];      /* 4 unused bytes after the inventory, kept raw */
    /* FS2 layout (header 0x1d4, FS2 FS.EXE SaveGame 0x444417 / LoadGame 0x4445e2); `fs2` is set by save_read when
     * the file has it, and save_write produces it when set. The episode number is `event`; `turn` has no field in
     * the original header and is kept in the first two bytes of blob_tail. */
    int fs2;
    int16_t stage;             /* 0x45e6d4: battle turn counter (0-based, shown +1 in the slot list), -1 = none (town hub): load runs EVENT00 `restart` */
    char title[0x20];          /* header +6: the Episode title string (0x481100), Big5 */
    uint8_t town[SAVE_FS2_TOWN]; /* town block 0x45fce8 (size dword, show-all, enabled[16] at +0x58, night/lamp/dark) */
    Unit units[SAVE_NUM_UNITS]; /* only the on-disk fields are meaningful; see save.c */
} SaveGame;

/* Set the game data root (directory containing SAVE/). Call once before anything else.
 * Independent of res_init(), but both should normally get the same directory. */
void save_set_root(const char *dir);

/* Write slot 0..31 (stamps the current local time). Returns 0 on success, -1 on error. */
int save_write(int slot, const SaveGame *s);

/* Read slot. Returns 0 on success, -1 if the file is missing, empty or malformed. */
int save_read(int slot, SaveGame *s);

/* Menu text like the original list: "NN: StageNN:TurnNNN  <title>  mm/dd hh:mm" (title is
 * Big5, taken from FS.EXE if exe_load() succeeded). Returns 1 if the slot holds a save,
 * 0 if it is empty (desc = "NN:   <empty>"), -1 on bad slot / read error. */
int save_slot_info(int slot, char *desc, int cap);
uint64_t save_slot_time(int slot); /* sortable save time, 0 = empty slot */
/* FS2 registry value main/CompleteFlag (set by the ending, SYS 55): kept as SAVE/COMPLETE.FLG. set != 0 writes it;
 * returns whether the flag is set. */
int save_complete_flag(int set);
/* FS2 mode: empty slots read as in the FS2 dialog. FS2 lines are "left	date" (split at the TAB). */
void save_set_fs2(int on);

#endif
