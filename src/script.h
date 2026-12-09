/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Event script byte-code (DATA/EVENTnn.DAT). See docs/formats/event.md.
 * The file is pre-decoded into an instruction array; labels map to indices. */
#ifndef FARLAND_SCRIPT_H
#define FARLAND_SCRIPT_H

#include <stdint.h>

#define SCRIPT_MAX_ARGS 32

enum {
    OP_SYS = 0x00, OP_WAIT = 0x01, OP_FADE_IN = 0x02, OP_FADE_OUT = 0x03, OP_FACE_TOP = 0x04,
    OP_FACE_BOTTOM = 0x05, OP_SAY = 0x06, OP_SET_VARIANT = 0x07, OP_ANIM = 0x08, OP_WAIT_FX = 0x09,
    OP_LOAD_MAP = 0x0A, OP_LOAD_UNITS = 0x0B, OP_SCROLL_TILE = 0x0C, OP_SCROLL_UNIT = 0x0D, OP_BGM = 0x0E,
    OP_BGM_FADE = 0x0F, OP_WAVE = 0x10, OP_WAIT_UNIT = 0x11, OP_CAM_PAN = 0x12, OP_SPAWN = 0x13,
    OP_PLACE = 0x14, OP_REMOVE = 0x15, OP_16 = 0x16, OP_17 = 0x17, OP_HOURGLASS = 0x18, OP_PATH = 0x19,
    OP_NOP = 0x1A, OP_BGM_STOP = 0x1B, OP_TELEPORT = 0x1C, OP_PLAYER_PHASE = 0x1D, OP_RESET = 0x1E,
    OP_FACING = 0x1F, OP_GOTO = 0x20, OP_RELOAD_SPRITE = 0x21, OP_WAIT_PAN = 0x22, OP_CLEAR_SCENE = 0x23,
    OP_END24 = 0x24, OP_COPY_POS = 0x25, OP_SPR_OFFSET = 0x26, OP_IF_EQ = 0x27, OP_IF_LT = 0x28,
    OP_VAR_SET = 0x29, OP_VAR_ADD = 0x2A, OP_VAR_SUB = 0x2B, OP_VAR_CMP = 0x2C, OP_VARS_CLEAR = 0x2D,
    OP_CALL = 0x2E, OP_RETURN = 0x2F, OP_FIELD_UI = 0x30, OP_PARTY_SELECT = 0x31, OP_PICTURE = 0x32,
    OP_PICTURE_END = 0x33, OP_STAFF_ROLL = 0x34, OP_AUTOSAVE = 0x35, OP_36 = 0x36, OP_FS2_37 = 0x37, OP_FS2_38 = 0x38, OP_FS2_39 = 0x39,
    OP_FS2_3A = 0x3A, OP_FS2_TITLE = 0x3B, OP_FS2_3C = 0x3C, OP_FS2_SPEAKER = 0x3D, OP_FS2_OBJECTIVE = 0x3E,
    OP_FS2_3F = 0x3F, OP_END = 0xFF, OP_GARBAGE = 0x100
};

typedef struct {
    uint32_t offset;
    uint16_t op;
    int16_t sub;  /* SYS sub-command */
    int8_t nargs; /* ints */
    int8_t nstrs;
    int32_t args[SCRIPT_MAX_ARGS];
    const char *strs[2]; /* NUL-terminated, point into the file buffer */
} Inst;

typedef struct {
    char name[32];
    int inst;
} Label;

typedef struct {
    uint8_t *buf;
    size_t size;
    int game; /* 1 = FS1, 2 = FS2 */
    int ninsts;
    Inst *insts;
    int nlabels;
    Label *labels;
} Script;

/* Load EVENT file `no` (FS1: EVENTnn.DAT, FS2: eventnn.dat). game: 1 or 2. */
Script *script_load(int no, int game);
void script_free(Script *s);
int script_find_label(const Script *s, const char *name); /* instruction index or -1 */

#endif
