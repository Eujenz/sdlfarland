/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* FS2 SYS sub-command argument shapes, split out of fs2.c so that tests can parse event scripts without the whole town / UI runtime. */
#include "fs2.h"


/* ------------------------------------------------------------------------ */
/* SYS argument shapes (FS2 exe table 0x414d66, validated against all 20 event files) */
/* ------------------------------------------------------------------------ */

static const char *const SYS_SHAPE[58] = {
    [1] = "", [2] = "UI", [3] = "UI", [4] = "II", [5] = "U", [6] = "I", [7] = "I", [8] = "S", [9] = "II",
    [10] = "I", [11] = "U", [12] = "", [13] = "UI", [14] = "UI", [15] = "UI", [16] = "U", [17] = "U",
    [18] = "I", [19] = "", [20] = "", [21] = "", [22] = "I", [23] = "I", [24] = "I", [25] = "I",
    [26] = "US", [27] = "", [28] = "I", [29] = "II", [30] = "I", [31] = "U", [32] = "", [33] = "UI",
    [34] = "I", [35] = "", [36] = "U", [37] = "UI", [38] = "I", [39] = "", [40] = "", [41] = "", [42] = "",
    [43] = "U", [44] = "I", [45] = "I", [46] = "U", [47] = "U", [48] = "U", [49] = "I", [50] = "",
    [51] = "I", [52] = "I", [53] = "", [54] = "", [55] = "", [56] = "", [57] = "",
};

const char *fs2_sys_shape(int sub)
{
    return sub >= 1 && sub <= 57 ? SYS_SHAPE[sub] : NULL;
}
