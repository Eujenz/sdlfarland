/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* link stub for the scenesdump target (text.c reports drawn text to the UI log that trace.c implements in the game) */
int g_uilog_on;
void uilog_text(int x, int y, int w, int h, const char *s, int len, int ui) { (void)x; (void)y; (void)w; (void)h; (void)s; (void)len; (void)ui; }

/* apd.c asks map.c for the shared map palette (no map in this tool: no shared palette) */
unsigned map_shared_palette_gen(void) { return 0; }
int map_shared_palette_mapno(void) { return -1; }
int map_shared_palette_apply(void *c, int n) { (void)c; (void)n; return 0; }
