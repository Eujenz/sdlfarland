/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Layout of the item / magic description boxes (the roster 裝備 / 道具 pages and the shop), shared by src/ui.c and tests/desc_fit_test.c.
 * Intentional difference from the original (README): the text keeps clear of the frame; the original's ink starts 1 px below and 2 px right of it.
 * Frames are in 640 x 480 screen pixels for the roster; the shop boxes are relative to the shop page origin (cx, cy).
 * Text areas are relative to the frame's top-left corner. */
#ifndef FARLAND_DESC_BOX_H
#define FARLAND_DESC_BOX_H

/* roster pages: frame 249 wide, 1 px (grey top / left, white bottom / right); the text is the 12 px face on a 13 px pitch, five lines */
#define DESC_ROSTER_X 332
#define DESC_ROSTER_Y 327
#define DESC_ROSTER_W 249
#define DESC_ROSTER_H 72 /* the original's 70; two rows more for the padding (the buttons start at y 404 / 408) */
#define DESC_ROSTER_TX 5 /* text origin inside the frame */
#define DESC_ROSTER_TY 4
#define DESC_ROSTER_TW 239
#define DESC_ROSTER_PITCH 13
#define DESC_ROSTER_SIZE 12
#define DESC_LINES 5

/* shop page: FS1 286 x 94 (16 px on a 16 px pitch), FS2 250 x 93 (13 px on a 14 px pitch) */
#define DESC_SHOP_TX 4
#define DESC_SHOP_TY 4
#define DESC_SHOP_FS1_W 286
#define DESC_SHOP_FS1_H 94
#define DESC_SHOP_FS1_PITCH 16
#define DESC_SHOP_FS1_SIZE 16
#define DESC_SHOP_FS2_W 250
#define DESC_SHOP_FS2_H 93
#define DESC_SHOP_FS2_PITCH 14
#define DESC_SHOP_FS2_SIZE 13

#endif
