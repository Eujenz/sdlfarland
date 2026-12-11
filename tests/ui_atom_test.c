/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* UI atom profiles (coverage audit G3).  tests/data/ui_atoms.txt holds compact geometry extracted ONCE from the original's captures by
 * tools/extract_ui_profiles.py (solid chrome rectangles by colour class, text bands, bar runs).  This test renders the same atoms with the
 * port's own draw functions, offscreen, in-process (the whole engine is linked, only main.c is not), runs the same extraction on the
 * result and compares: every expected rectangle must exist exactly, the port may have no other chrome rectangle in the atom's cut-out, and
 * every text band must sit exactly where the original's does.  Differences the README documents are named exceptions in the data file
 * (`except` lines); each prints when it applies.  Atoms without an original capture are listed, not invented.
 * Run (from the checkout root): ui_atom_test GAMEDATA_ROOT [DATA_FILE]
 * Build: ninja -C build ui_atom_test (sources: CMakeLists.txt). */
#define SDL_MAIN_HANDLED
#include <SDL.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0777)
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apd.h"
#include "battle.h"
#include "bui.h"
#include "exe.h"
#include "game.h"
#include "palfx.h"
#include "res.h"
#include "save.h"
#include "rules.h"
#include "text.h"
#include "ui.h"
#include "ui_strings.h"
#include "video.h"

#define MINSIDE 8
#define MAXR 600
#define MAXT 80
#define MAXI 24
#define MAXX 16

typedef struct { char c; int x, y, w, h; } Rc;
typedef struct { int x0, y0, x1, y1; } Band;
typedef struct { int x, y, w, h; } Zone;
typedef struct { char kind[24]; char name[32]; Zone z; char note[160]; int used; } Except;
typedef struct {
    char name[40], src[64];
    int game;
    Zone cut;
    Zone ign[MAXI], kign[MAXI], mask[MAXI];
    int nign, nkign, nmask;
    Rc rc[MAXR];
    int nrc;
    Band tb[MAXT];
    int tbz[MAXT]; /* zone of each band */
    int ntb;
    Zone tz[MAXI];
    int ntz;
    Except ex[MAXX];
    int nex;
    int has_bar, bx, by, blen, brows;
    Zone pz[16]; /* exact pixel probes: the class of every pixel of a small region, rows joined by '/' ('.' = not compared) */
    char *pr[16];
    int npr;
    int base_miss, base_extra, has_base; /* ratchet: reported differences that are not yet resolved (the list goes to out/ui_atom/) */
    FILE *detail;
} Atom;

static int fails, checks, g_cases;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------- extraction (mirrors tools/extract_ui_profiles.py) ---------- */

static char classify(uint32_t p)
{
    int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
    int grey = abs(r - g) <= 6 && abs(g - b) <= 6;
    if (grey && r <= 0x30) return 'K';
    if (grey && r >= 0x70 && r <= 0x90) return 'D';
    if (grey && r >= 0xB8 && r <= 0xC8) return 'L';
    if (grey && r >= 0xF0) return 'W';
    if (r <= 0x20 && g <= 0x20 && b >= 0x70 && b <= 0xD0) return 'N';
    return '.';
}

static char *classes_of(SDL_Surface *s, const Zone *z, const Atom *a)
{
    char *c = malloc((size_t)z->w * z->h);
    for (int y = 0; y < z->h; y++)
        for (int x = 0; x < z->w; x++) {
            int sx = z->x + x, sy = z->y + y;
            c[y * z->w + x] = sx >= 0 && sx < s->w && sy >= 0 && sy < s->h ? classify(((uint32_t *)((uint8_t *)s->pixels + sy * s->pitch))[sx]) : '.';
        }
    if (a)
        for (int m = 0; m < a->nmask; m++)
            for (int y = a->mask[m].y; y < a->mask[m].y + a->mask[m].h; y++)
                for (int x = a->mask[m].x; x < a->mask[m].x + a->mask[m].w; x++)
                    if (x >= z->x && x < z->x + z->w && y >= z->y && y < z->y + z->h) c[(y - z->y) * z->w + (x - z->x)] = '.';
    return c;
}

static int in_ignore(const Atom *a, const Rc *r)
{
    for (int i = 0; i < a->nign; i++) {
        const Zone *z = &a->ign[i];
        if (r->x >= z->x && r->y >= z->y && r->x + r->w <= z->x + z->w && r->y + r->h <= z->y + z->h) return 1;
    }
    if (r->c == 'K')
        for (int i = 0; i < a->nkign; i++) {
            const Zone *z = &a->kign[i];
            if (r->x >= z->x && r->y >= z->y && r->x + r->w <= z->x + z->w && r->y + r->h <= z->y + z->h) return 1;
        }
    return 0;
}

static int cmp_rc(const void *pa, const void *pb)
{
    const Rc *a = pa, *b = pb;
    if (a->y != b->y) return a->y - b->y;
    if (a->x != b->x) return a->x - b->x;
    return (int)a->c - (int)b->c;
}

/* rows of runs >= MINSIDE merged vertically, then uncovered vertical lines >= MINSIDE, then the ignore zones removed, sorted (y, x, class) */
static int extract_rects(const Atom *a, const char *cls, Rc *out)
{
    const int w = a->cut.w, h = a->cut.h;
    static Rc open_r[MAXR];
    static int open_live[MAXR];
    int nopen = 0, n = 0;
    Rc all[MAXR * 2];
    int nall = 0;
    memset(open_live, 0, sizeof open_live);
    for (int y = 0; y < h; y++) {
        int seen[MAXR] = { 0 };
        int x = 0;
        while (x < w) {
            char c = cls[y * w + x];
            if (strchr("KDWN", c) && c != '.') {
                int e = x;
                while (e < w && cls[y * w + e] == c) e++;
                int ln = e - x;
                if (ln >= MINSIDE) {
                    int k;
                    for (k = 0; k < nopen; k++)
                        if (open_live[k] && open_r[k].x == x && open_r[k].w == ln && open_r[k].c == c) break;
                    if (k < nopen) { open_r[k].h++; seen[k] = 1; }
                    else if (nopen < MAXR) {
                        open_r[nopen] = (Rc){ c, x, y, ln, 1 };
                        open_live[nopen] = 1;
                        seen[nopen] = 1;
                        nopen++;
                    }
                }
                x = e;
            } else x++;
        }
        for (int k = 0; k < nopen; k++)
            if (open_live[k] && !seen[k]) { if (nall < MAXR * 2) all[nall++] = open_r[k]; open_live[k] = 0; }
    }
    for (int k = 0; k < nopen; k++)
        if (open_live[k] && nall < MAXR * 2) all[nall++] = open_r[k];
    char *cov = calloc((size_t)w * h, 1);
    for (int i = 0; i < nall; i++)
        for (int y = 0; y < all[i].h; y++)
            for (int x = 0; x < all[i].w; x++) cov[(all[i].y + y) * w + all[i].x + x] = 1;
    for (int x = 0; x < w; x++) {
        int y = 0;
        while (y < h) {
            char c = cls[y * w + x];
            if (strchr("KDWN", c) && c != '.' && !cov[y * w + x]) {
                int e = y;
                while (e < h && cls[e * w + x] == c && !cov[e * w + x]) e++;
                if (e - y >= MINSIDE && nall < MAXR * 2) all[nall++] = (Rc){ c, x, y, 1, e - y };
                y = e > y ? e : y + 1;
            } else y++;
        }
    }
    free(cov);
    for (int i = 0; i < nall; i++) {
        Rc r = all[i];
        r.x += a->cut.x; r.y += a->cut.y;
        if (!in_ignore(a, &r) && n < MAXR) out[n++] = r;
    }
    qsort(out, (size_t)n, sizeof out[0], cmp_rc);
    return n;
}

/* ink (K / D) rows inside a zone grouped into bands (an empty row separates them) */
static int text_bands(SDL_Surface *s, const Zone *z, Band *out, int cap, const Atom *a)
{
    char *cls = classes_of(s, z, a);
    int n = 0, y = 0;
    while (y < z->h) {
        int rowhas = 0;
        for (int x = 0; x < z->w; x++) rowhas |= cls[y * z->w + x] == 'K' || cls[y * z->w + x] == 'D';
        if (!rowhas) { y++; continue; }
        int e = y, x0 = z->w, x1 = -1;
        for (;; e++) {
            int has = 0;
            if (e >= z->h) break;
            for (int x = 0; x < z->w; x++)
                if (cls[e * z->w + x] == 'K' || cls[e * z->w + x] == 'D') { has = 1; if (x < x0) x0 = x; if (x > x1) x1 = x; }
            if (!has) break;
        }
        if (n < cap) out[n++] = (Band){ z->x + x0, z->y + y, z->x + x1, z->y + e - 1 };
        y = e;
    }
    free(cls);
    return n;
}

/* ---------- the data file ---------- */

static Atom *atoms;
static int natoms;

static int load_atoms(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[4096];
    if (!f) return -1;
    atoms = calloc(64, sizeof *atoms);
    Atom *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (!strncmp(line, "atom ", 5)) {
            cur = &atoms[natoms++];
            sscanf(line, "atom %39s %d %63s %d %d %d %d", cur->name, &cur->game, cur->src, &cur->cut.x, &cur->cut.y, &cur->cut.w, &cur->cut.h);
        } else if (!cur) continue;
        else if (!strncmp(line, "mask ", 5) && cur->nmask < MAXI) {
            Zone *z = &cur->mask[cur->nmask++];
            sscanf(line, "mask %d %d %d %d", &z->x, &z->y, &z->w, &z->h);
        } else if (!strncmp(line, "kignore ", 8) && cur->nkign < MAXI) {
            Zone *z = &cur->kign[cur->nkign++];
            sscanf(line, "kignore %d %d %d %d", &z->x, &z->y, &z->w, &z->h);
        } else if (!strncmp(line, "ignore ", 7) && cur->nign < MAXI) {
            Zone *z = &cur->ign[cur->nign++];
            sscanf(line, "ignore %d %d %d %d", &z->x, &z->y, &z->w, &z->h);
        } else if (!strncmp(line, "rect ", 5) && cur->nrc < MAXR) {
            Rc *r = &cur->rc[cur->nrc++];
            char c;
            sscanf(line, "rect %c %d %d %d %d", &c, &r->x, &r->y, &r->w, &r->h);
            r->c = c;
        } else if (!strncmp(line, "tzone ", 6) && cur->ntz < MAXI) {
            Zone *z = &cur->tz[cur->ntz++];
            sscanf(line, "tzone %d %d %d %d", &z->x, &z->y, &z->w, &z->h);
        } else if (!strncmp(line, "text ", 5) && cur->ntb < MAXT) {
            cur->tbz[cur->ntb] = cur->ntz - 1;
            Band *b = &cur->tb[cur->ntb++];
            sscanf(line, "text %d %d %d %d", &b->x0, &b->y0, &b->x1, &b->y1);
        } else if (!strncmp(line, "probe ", 6) && cur->npr < 16) {
            Zone *z = &cur->pz[cur->npr];
            char rows[2048];
            if (sscanf(line, "probe %d %d %d %d %2047s", &z->x, &z->y, &z->w, &z->h, rows) == 5) cur->pr[cur->npr++] = strdup(rows);
        } else if (!strncmp(line, "bar hp ", 7)) {
            cur->has_bar = 1;
            sscanf(line, "bar hp %d %d %d %d", &cur->bx, &cur->by, &cur->blen, &cur->brows);
        } else if (!strncmp(line, "except ", 7) && cur->nex < MAXX) {
            Except *e = &cur->ex[cur->nex++];
            char *p = strstr(line, " | ");
            sscanf(line, "except %23s %31s %d %d %d %d", e->kind, e->name, &e->z.x, &e->z.y, &e->z.w, &e->z.h);
            if (p) { snprintf(e->note, sizeof e->note, "%s", p + 3); e->note[strcspn(e->note, "\r\n")] = 0; }
        }
    }
    fclose(f);
    return natoms;
}

/* tests/data/ui_atoms_exceptions.txt: `except ATOM KIND NAME x y w h | note`, KIND = rect (an original rectangle the port lacks) / extra (a port
 * rectangle the original lacks) / text.  Each is a named, documented difference; the note says where it comes from. */
static void load_exceptions(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[512], an[40];
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "except ", 7) && strncmp(line, "baseline ", 9)) continue;
        char *p = strstr(line, " | ");
        Except e;
        memset(&e, 0, sizeof e);
        if (!strncmp(line, "baseline ", 9)) {
            int bm = 0, be = 0;
            if (sscanf(line, "baseline %39s %d %d", an, &bm, &be) == 3)
                for (int i = 0; i < natoms; i++)
                    if (!strcmp(atoms[i].name, an)) { atoms[i].base_miss = bm; atoms[i].base_extra = be; atoms[i].has_base = 1; }
            continue;
        }
        if (sscanf(line, "except %39s %23s %31s %d %d %d %d", an, e.kind, e.name, &e.z.x, &e.z.y, &e.z.w, &e.z.h) != 7) continue;
        if (p) { snprintf(e.note, sizeof e.note, "%s", p + 3); e.note[strcspn(e.note, "\r\n")] = 0; }
        for (int i = 0; i < natoms; i++)
            if (!strcmp(atoms[i].name, an) && atoms[i].nex < MAXX) atoms[i].ex[atoms[i].nex++] = e;
    }
    fclose(f);
}

/* ---------- port atoms ---------- */

static SDL_Surface *blank(void)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(s, NULL, 0xFFFF00FF); /* magenta: class '.', so only what the atom draws counts */
    return s;
}

/* the F8 popup of the capture: a player unit's "action" row, items, the 地圖 rows and the 系統 sub-menu (battle.c popup_open) */
static SDL_Surface *draw_popup_f8(void)
{
    SDL_Surface *s = blank();
    W95Popup *p = w95_popup_new();
    w95_popup_add(p, 0, "\xa8\xa4\xa6\xe2\xa4\x40" UI_P_ACT, "(HP:37/37)", 1, 0, 0); /* 3 characters + 的行動, as 拉魯福的行動 (the geometry needs only the width) */
    w95_popup_add(p, 0, UI_P_ITEMS "(&U)", NULL, 0, 0, 2);
    w95_popup_add(p, 0, "", NULL, 0, W95_SEP, 0);
    w95_popup_add(p, 0, UI_P_ROSTER "(&L)", "F2", 2, 0, 0);
    w95_popup_add(p, 0, UI_P_MAP "(V)", "F3", 3, 0, 0);
    w95_popup_add(p, 0, UI_P_ENDTURN "(&T)", "F10", 4, 0, 0);
    w95_popup_add(p, 0, UI_P_FULL "(&F)", "F4", 5, W95_CHECK | W95_GREY, 0);
    w95_popup_add(p, 0, UI_P_OBJ "(&C)", NULL, 6, 0, 0);
    w95_popup_add(p, 0, "", NULL, 0, W95_SEP, 0);
    w95_popup_add(p, 0, UI_P_SYSTEM "(&S)", NULL, 0, 0, 3);
    w95_popup_add(p, 3, UI_P_LOAD "(&L)", "F1", 7, 0, 0);
    w95_popup_open(p, 320, 240);
    w95_popup_draw(p, s);
    w95_popup_free(p);
    return s;
}

static Game g_game; /* tentative: the shared game state of the roster / shop / popup atoms, defined below */
static int g_game_ready;
/* the FS2 F8 popup of the capture (艾魯, 39 / 39 HP, nothing in the pack): built by the game's own popup_open through a test hook */
static SDL_Surface *draw_popup_fs2(void)
{
    SDL_Surface *s = blank();
    if (!g_game_ready) {
        game_init(&g_game, 2);
        g_game_ready = 1;
    }
    static Unit u;
    memset(&u, 0, sizeof u);
    u.used = 1; u.id = 2; u.race = 2; u.level = 2; u.hp = u.maxhp = 39; u.mp = u.maxmp = 0;
    memset(g_game.inv, 0, sizeof g_game.inv);
    W95Popup *p = battle_test_popup(&g_game, &u, 320, 240);
    w95_popup_draw(p, s);
    return s;
}

/* Every enabled leaf item of the game's own battle popup is reachable by the mouse: hover its parent row (sub-menus), click the
 * item, the popup reports that item's command.  (FS2's 表示 sub-menu is list 4; the hit test once looked at lists 0..3 only and
 * every click there dismissed the popup.) */
static int g_fs2; /* --fs2: the FS2 atoms (the other game's data and tables are loaded for the whole process) */
static void check_popup_clicks(void)
{
    if (!g_game_ready) {
        game_init(&g_game, g_fs2 ? 2 : 1);
        g_game_ready = 1;
    }
    static Unit u;
    memset(&u, 0, sizeof u);
    u.used = 1; u.id = 2; u.race = 2; u.level = 2; u.hp = u.maxhp = 39;
    W95Popup *p = battle_test_popup(&g_game, &u, 320, 240);
    W95TestItem it[64];
    int n = w95_popup_items(p, it, 64), leaves = 0;
    for (int i = 0; i < n; i++) {
        if (it[i].sub > 0 || it[i].grey || it[i].id == 0)
            continue;
        w95_popup_open(p, 320, 240);
        n = w95_popup_items(p, it, 64); /* the rectangles after the re-layout */
        int id = -1, rc;
        if (it[i].list > 0) {
            SDL_Rect pr;
            CHECK(w95_popup_parent_rect(p, it[i].list, &pr), "popup item %d: no parent row for list %d", it[i].id, it[i].list);
            w95_popup_mouse(p, pr.x + pr.w / 2, pr.y + pr.h / 2, 0, &id);
        }
        rc = w95_popup_mouse(p, it[i].rect.x + it[i].rect.w / 2, it[i].rect.y + it[i].rect.h / 2, 1, &id);
        CHECK(rc == 2 && id == it[i].id, "popup item %d (list %d): a click returned %d / id %d", it[i].id, it[i].list, rc, id);
        leaves++;
    }
    CHECK(leaves >= 6, "only %d clickable popup items", leaves);
    printf("popup clicks: %d leaf items, list 0..4\n", leaves);
}

/* the unit panel on the right (tile x <= 320): a unit with 37 / 37 HP, as the F8 capture's 拉魯福 */
static SDL_Surface *draw_hud_right(void)
{
    SDL_Surface *s = blank();
    static Unit u;
    memset(&u, 0, sizeof u);
    u.id = generic_id();
    u.race = 1;
    u.hp = u.maxhp = 37;
    u.mp = u.maxmp = 9;
    bui_unit_panel(s, &u, 0, 300);
    return s;
}

static SDL_Surface *draw_yesno_endturn(void)
{
    SDL_Surface *s = blank();
    w95_dialog_draw(s, UI_D_CONFIRM, UI_D_ENDTURN, 0, -1);
    return s;
}

/* ---- the F2 roster (ui.c) on a game state with the stage 1 party; page 0 stats, 1 equipment, 2 skills, 3 items; the third unit selected ---- */
static Game g_game;
static int g_game_ready;
static void click(UiScreen *u, int x, int y)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.x = x; e.motion.y = y;
    ui_event(u, &g_game, &e);
    e.type = SDL_MOUSEBUTTONDOWN; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; e.button.state = SDL_PRESSED;
    ui_event(u, &g_game, &e);
    e.type = SDL_MOUSEBUTTONUP; e.button.state = SDL_RELEASED;
    ui_event(u, &g_game, &e);
}
static int g_roster_noclick; /* 1: no click on the third unit (the freshly opened F2 roster, first unit selected, as captured) */
static SDL_Surface *draw_roster_page(int page)
{
    SDL_Surface *s = blank();
    if (!g_game_ready) {
        game_init(&g_game, g_fs2 ? 2 : 1);
        if (g_fs2) { /* a two-unit party as the FS2 town capture (卡羚, 艾魯); the unit rows themselves are not compared */
            palfx_reset(0); /* the roster is shown after the opening fade-in: the sprites graded at full colour, not black */
            for (int k = 0; k < 2; k++) {
                Unit *pu = &g_game.field.stage.units[k];
                memset(pu, 0, sizeof *pu);
                pu->used = 1; pu->id = k + 1; pu->race = k + 1; pu->level = 2; pu->hp = pu->maxhp = 27; pu->mp = pu->maxmp = 27;
            }
        } else {
            g_game.field.script_mode = 1;
            if (field_load(&g_game.field, 1, 1) == 0) g_game.have_field = 1;
        }
        g_game_ready = 1;
    }
    UiScreen *u = ui_roster_open(&g_game);
    if (!g_fs2 && !g_roster_noclick) click(u, 100, 235);
    static const int tabx[4] = { 352, 410, 472, 538 };
    click(u, tabx[page], 45);
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.x = 639; e.motion.y = 479; /* the pointer is not drawn; keep hover off the page */
    ui_event(u, &g_game, &e);
    ui_update(u, &g_game, 5000);
    ui_draw(u, &g_game, s, 5000);
    ui_close(u);
    return s;
}
static SDL_Surface *draw_slots_save(void)
{
    SDL_Surface *s = blank();
    static int init;
    if (!init) {
        init = 1;
        game_init(&g_game, g_fs2 ? 2 : 1);
        if (g_fs2) save_set_fs2(1);
        save_set_root("out/ui_atom/no_saves"); /* a folder without SAVE: every slot empty (未登錄), as in the capture */
    }
    UiScreen *u = ui_slots_open(&g_game, 1);
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.x = 639; e.motion.y = 479;
    ui_event(u, &g_game, &e);
    ui_update(u, &g_game, 5000);
    ui_draw(u, &g_game, s, 5000);
    ui_close(u);
    return s;
}
/* the save list with used slots as the capture: three FS1 saves made here (header fields only, no game data), row 3 selected. The list shows
 * only "NN: StageNN:TurnNNN <title from FS.EXE> mm/dd hh:mm", so a 0x194-byte header with event, turn and the SYSTEMTIME at +0x3a and zeroed
 * unit records is enough; the gate no longer depends on gamedata/FS/SAVE (its autosave slots 30 / 31 change whenever a battle runs). */
static void write_fake_save(const char *path, int event, int turn, int mon, int day, int hour, int min)
{
    static unsigned char buf[0x194 + 50 * 0x7c];
    memset(buf, 0, sizeof buf);
    buf[0] = 0x94; buf[1] = 0x01; /* header size 0x194 */
    buf[4] = (unsigned char)event; buf[6] = (unsigned char)turn;
    const int t[8] = {2026, mon, 0, day, hour, min, 0, 0};
    for (int k = 0; k < 8; k++) { buf[0x3a + 2 * k] = (unsigned char)t[k]; buf[0x3b + 2 * k] = (unsigned char)(t[k] >> 8); }
    FILE *o = fopen(path, "wb");
    if (o) { fwrite(buf, 1, sizeof buf, o); fclose(o); }
}
static SDL_Surface *draw_slots_used(int save_mode)
{
    SDL_Surface *s = blank();
    (void)MKDIR("out/ui_atom/used_saves");
    (void)MKDIR("out/ui_atom/used_saves/SAVE");
    write_fake_save("out/ui_atom/used_saves/SAVE/SAVE02.DAT", 3, 0, 12, 2, 1, 8);
    write_fake_save("out/ui_atom/used_saves/SAVE/SAVE30.DAT", 25, 0, 12, 10, 5, 36);
    write_fake_save("out/ui_atom/used_saves/SAVE/SAVE31.DAT", 25, 0, 12, 10, 5, 36);
    game_init(&g_game, 1);
    save_set_root("out/ui_atom/used_saves");
    UiScreen *u = ui_slots_open(&g_game, save_mode);
    SDL_Event e;
    memset(&e, 0, sizeof e);
    for (int k = 0; k < (save_mode ? 2 : 0); k++) { /* the save list: row 3 selected; the load list opens on the newest save */
        e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_DOWN; e.key.state = SDL_PRESSED;
        ui_event(u, &g_game, &e);
        e.type = SDL_KEYUP; e.key.state = SDL_RELEASED;
        ui_event(u, &g_game, &e);
    }
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.x = 639; e.motion.y = 479;
    ui_event(u, &g_game, &e);
    ui_update(u, &g_game, 5000);
    ui_draw(u, &g_game, s, 5000);
    ui_close(u);
    save_set_root("out/ui_atom/no_saves");
    return s;
}
static SDL_Surface *draw_slots_save_used(void) { return draw_slots_used(1); }
static SDL_Surface *draw_slots_load_used(void) { return draw_slots_used(0); }
static SDL_Surface *draw_yesno_overwrite(void)
{
    SDL_Surface *s = blank();
    w95_dialog_draw(s, UI_D_CONFIRM, UI_OVERWRITE, 1, -1); /* the ask opens with 否 focused (captured) */
    return s;
}
static SDL_Surface *draw_roster_stats(void) { return draw_roster_page(0); }
static SDL_Surface *draw_roster_open(void) { g_roster_noclick = 1; SDL_Surface *s = draw_roster_page(0); g_roster_noclick = 0; return s; }
static SDL_Surface *draw_roster_stats_fs2(void) { return draw_roster_page(0); }
static SDL_Surface *draw_slots_save_fs2(void) { return draw_slots_save(); }
static SDL_Surface *draw_roster_equip(void) { return draw_roster_page(1); }
static SDL_Surface *draw_roster_skill(void) { return draw_roster_page(2); }
static SDL_Surface *draw_roster_items(void) { return draw_roster_page(3); }

/* ---- the FS1 shop (EVENT03 begin: 18 items) as captured: the list opens on row 0; the quantity box is opened with Enter ---- */
static SDL_Surface *draw_shop(int gold, int qty)
{
    SDL_Surface *s = blank();
    if (!g_game_ready) {
        game_init(&g_game, g_fs2 ? 2 : 1);
        g_game_ready = 1;
    }
    static const int items[18] = {1, 3, 7, 10, 11, 12, 20, 21, 22, 40, 41, 42, 60, 61, 62, 100, 101, 102};
    g_game.gold = gold;
    UiScreen *u = ui_shop_open(&g_game, items, 18);
    SDL_Event e;
    memset(&e, 0, sizeof e);
    if (qty) {
        e.type = SDL_KEYDOWN; e.key.keysym.sym = SDLK_RETURN; e.key.state = SDL_PRESSED;
        ui_event(u, &g_game, &e);
        e.type = SDL_KEYUP; e.key.state = SDL_RELEASED;
        ui_event(u, &g_game, &e);
    }
    memset(&e, 0, sizeof e);
    e.type = SDL_MOUSEMOTION; e.motion.x = 639; e.motion.y = 479;
    ui_event(u, &g_game, &e);
    ui_update(u, &g_game, 5000);
    ui_draw(u, &g_game, s, 5000);
    ui_close(u);
    return s;
}
static SDL_Surface *draw_shop_fs1_list(void) { return draw_shop(170, 0); }
static SDL_Surface *draw_shop_fs1_qty(void) { return draw_shop(200, 1); }

typedef struct { const char *name; SDL_Surface *(*draw)(void); } AtomDraw;
static const AtomDraw draws[] = {
    { "popup_f8", draw_popup_f8 },
    { "yesno_endturn", draw_yesno_endturn },
    { "hud_panel_right", draw_hud_right },
    { "slots_save", draw_slots_save },
    { "slots_save_used", draw_slots_save_used },
    { "slots_load_used", draw_slots_load_used },
    { "yesno_overwrite", draw_yesno_overwrite },
    { "yesno_endturn_fs2", draw_yesno_endturn },
    { "popup_f8_fs2", draw_popup_fs2 },
    { "roster_stats", draw_roster_stats },
    { "roster_open", draw_roster_open },
    { "roster_equip", draw_roster_equip },
    { "roster_skill", draw_roster_skill },
    { "roster_items", draw_roster_items },
    { "roster_stats_fs2", draw_roster_stats_fs2 },
    { "slots_save_fs2", draw_slots_save_fs2 },
    { "shop_fs1_list", draw_shop_fs1_list },
    { "shop_fs1_qty", draw_shop_fs1_qty },
};

/* ---------- compare ---------- */

static int is_excused(Atom *a, const char *kind, int x, int y, int w, int h, const char **note)
{
    for (int i = 0; i < a->nex; i++) {
        Except *e = &a->ex[i];
        if (strcmp(e->kind, kind)) continue;
        if (x >= e->z.x && y >= e->z.y && x + w <= e->z.x + e->z.w && y + h <= e->z.y + e->z.h) {
            e->used++;
            *note = e->note;
            return 1;
        }
    }
    return 0;
}

/* a difference: failing at once for atoms without a baseline, else to out/ui_atom/<atom>.txt and counted against the baseline */
static void report(Atom *a, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (!a->has_base) { checks++; fails++; printf("FAIL: [%s] %s\n", a->name, buf); return; }
    if (!a->detail) {
        char fp[128];
        snprintf(fp, sizeof fp, "out/ui_atom/%s.txt", a->name);
        a->detail = fopen(fp, "w");
    }
    if (a->detail) fprintf(a->detail, "%s\n", buf);
}

static void compare_atom(Atom *a, SDL_Surface *s)
{
    static Rc got[MAXR];
    static Band gb[MAXT];
    char *cls = classes_of(s, &a->cut, a);
    int ng = extract_rects(a, cls, got), exp_n = a->nrc;
    free(cls);
    int miss = 0, extra = 0, excused = 0;
    for (int i = 0; i < exp_n; i++) {
        const Rc *e = &a->rc[i];
        int found = 0;
        for (int k = 0; k < ng && !found; k++) found = got[k].c == e->c && got[k].x == e->x && got[k].y == e->y && got[k].w == e->w && got[k].h == e->h;
        g_cases++;
        if (found) { checks++; continue; }
        const char *note;
        if (is_excused(a, "rect", e->x, e->y, e->w, e->h, &note)) { excused++; checks++; continue; }
        miss++;
        report(a, "original rect %c %d,%d %dx%d is missing in the port", e->c, e->x, e->y, e->w, e->h);
    }
    for (int k = 0; k < ng; k++) {
        int found = 0;
        for (int i = 0; i < exp_n && !found; i++) found = got[k].c == a->rc[i].c && got[k].x == a->rc[i].x && got[k].y == a->rc[i].y && got[k].w == a->rc[i].w && got[k].h == a->rc[i].h;
        g_cases++;
        if (found) { checks++; continue; }
        const char *note;
        if (is_excused(a, "extra", got[k].x, got[k].y, got[k].w, got[k].h, &note)) { excused++; checks++; continue; }
        extra++;
        report(a, "port has a rect %c %d,%d %dx%d the original does not", got[k].c, got[k].x, got[k].y, got[k].w, got[k].h);
    }
    /* exact pixel probes (window corners, scroll-bar arrows and dither, face grey edges): every compared pixel must have the original's class */
    for (int k = 0; k < a->npr; k++) {
        const Zone *z = &a->pz[k];
        const char *row = a->pr[k];
        int bad = 0, first_x = 0, first_y = 0;
        char want = 0, gotc = 0;
        for (int y = 0; y < z->h; y++, row = strchr(row, '/') ? strchr(row, '/') + 1 : row)
            for (int x = 0; x < z->w; x++) {
                char e = row[x];
                if (e == '.' || e == '/' || e == 0) continue;
                int sx = z->x + x, sy = z->y + y;
                char g = sx >= 0 && sx < s->w && sy >= 0 && sy < s->h ? classify(((uint32_t *)((uint8_t *)s->pixels + sy * s->pitch))[sx]) : '.';
                if (g != e && !bad++) { first_x = sx; first_y = sy; want = e; gotc = g; }
            }
        g_cases++;
        CHECK(bad == 0, "[%s] pixel probe %d,%d %dx%d: %d pixels differ from the original (first at %d,%d: original %c, port %c)", a->name, z->x, z->y, z->w, z->h, bad, first_x, first_y, want, gotc);
    }
    /* text bands per text zone: same band count, each within 1 px */
    int nb = a->ntb, tbad = 0;
    for (int z = 0; z < a->ntz; z++) {
        int ngb = text_bands(s, &a->tz[z], gb, MAXT, a), ne = 0;
        for (int i = 0; i < nb; i++) {
            if (a->tbz[i] != z) continue;
            ne++;
            int best = -1, bd = 1 << 30;
            for (int k = 0; k < ngb; k++) {
                int d = abs(gb[k].y0 - a->tb[i].y0) + abs(gb[k].y1 - a->tb[i].y1);
                if (d < bd) { bd = d; best = k; }
            }
            g_cases++;
            if (best >= 0 && abs(gb[best].x0 - a->tb[i].x0) <= 0 && abs(gb[best].x1 - a->tb[i].x1) <= 0 && abs(gb[best].y0 - a->tb[i].y0) <= 0 && abs(gb[best].y1 - a->tb[i].y1) <= 0) {
                checks++;
                continue;
            }
            const char *note;
            if (is_excused(a, "text", a->tb[i].x0, a->tb[i].y0, a->tb[i].x1 - a->tb[i].x0 + 1, a->tb[i].y1 - a->tb[i].y0 + 1, &note)) { excused++; checks++; continue; }
            tbad++;
            CHECK(0, "[%s] text band x %d..%d y %d..%d of the original; port nearest x %d..%d y %d..%d", a->name, a->tb[i].x0, a->tb[i].x1, a->tb[i].y0, a->tb[i].y1,
                  best >= 0 ? gb[best].x0 : -1, best >= 0 ? gb[best].x1 : -1, best >= 0 ? gb[best].y0 : -1, best >= 0 ? gb[best].y1 : -1);
        }
        g_cases++;
        CHECK(ngb == ne, "[%s] text zone %d: %d bands in the original, %d in the port", a->name, z, ne, ngb);
    }
    if (a->has_bar) { /* the HP bar: first column / row of the green fill, its length and the rows that carry it */
        int fx = -1, fy = -1, fl = 0, rows = 0;
        for (int y = a->cut.y; y < a->cut.y + a->cut.h; y++) {
            for (int x = a->cut.x; x < a->cut.x + a->cut.w;) {
                uint32_t px = ((uint32_t *)((uint8_t *)s->pixels + y * s->pitch))[x];
                int r = (px >> 16) & 255, g = (px >> 8) & 255, b = px & 255;
                if (g > r + 40 && g > b + 40) {
                    int e = x;
                    while (e < a->cut.x + a->cut.w) {
                        uint32_t q = ((uint32_t *)((uint8_t *)s->pixels + y * s->pitch))[e];
                        if (!(((q >> 8) & 255) > ((q >> 16) & 255) + 40 && ((q >> 8) & 255) > (q & 255) + 40)) break;
                        e++;
                    }
                    if (e - x >= 12) {
                        if (fx < 0) { fx = x; fy = y; fl = e - x; }
                        if (x == fx && e - x == fl) rows++;
                    }
                    x = e;
                } else x++;
            }
        }
        g_cases++;
        CHECK(fx == a->bx && fy == a->by && fl == a->blen && rows == a->brows, "[%s] HP bar: original x %d y %d len %d rows %d, port x %d y %d len %d rows %d", a->name, a->bx, a->by, a->blen,
              a->brows, fx, fy, fl, rows);
    }
    if (a->has_base) {
        g_cases++;
        CHECK(miss <= a->base_miss && extra <= a->base_extra, "[%s] differences grew: %d missing / %d extra, baseline %d / %d (list: out/ui_atom/%s.txt)", a->name, miss, extra, a->base_miss, a->base_extra, a->name);
        if (miss < a->base_miss || extra < a->base_extra) printf("       baseline can be tightened: %d / %d now\n", miss, extra);
        if (a->detail) { fclose(a->detail); a->detail = NULL; }
    }
    printf("  %-16s FS%d  %3d rects, %d text bands: %d missing, %d extra, %d text off, %d excused exceptions (capture %s)\n", a->name, a->game, exp_n, nb, miss, extra,
           tbad, excused, a->src);
    for (int i = 0; i < a->nex; i++)
        if (a->ex[i].used) printf("       exception %s %s x%d: %s\n", a->ex[i].kind, a->ex[i].name, a->ex[i].used, a->ex[i].note);
}

int main(int argc, char **argv)
{
    const char *root, *data;
    SDL_setenv("FARLAND_SAVE_DIR", "out/ui_atom/no_saves", 1); /* the slot list reads only the empty test folder, never the data folder's SAVE */
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--fs2")) {
            g_fs2 = 1;
            memmove(argv + i, argv + i + 1, (size_t)(argc - i) * sizeof *argv);
            argc--;
            i--;
        }
    root = argc > 1 ? argv[1] : "../gamedata";
    data = argc > 2 ? argv[2] : "tests/data/ui_atoms.txt";
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", root, g_fs2 ? "FS2" : "FS");
    char exc[1024];
    (void)MKDIR("out");
    (void)MKDIR("out/ui_atom");
    snprintf(exc, sizeof exc, "%.*s_exceptions.txt", (int)(strlen(data) - 4), data);
    if (load_atoms(data) <= 0) { printf("ui_atom_test: cannot read %s\n", data); return 1; }
    load_exceptions(exc);
    if (res_init(p) != 0) { printf("ui_atom_test: no game data at %s\n", p); return 1; }
    SDL_Init(SDL_INIT_VIDEO);
    if (video_init("ui_atom_test", 1) != 0) { printf("ui_atom_test: SKIP (no video: %s)\n", SDL_GetError()); return 0; }
    exe_set_game(g_fs2 ? 2 : 1);
    tables_load(g_fs2 ? 2 : 1);
    if (text_init(NULL) != 0 || !text_init_ui("auto")) { printf("ui_atom_test: SKIP (no CJK / MingLiU face)\n"); return 0; }
    if (SDL_getenv("UI_ATOM_WIDTHS")) printf("widths: paren %d Y %d N %d close %d\n", w95_text_w("("), w95_text_w("Y"), w95_text_w("N"), w95_text_w(")"));
    for (int i = 0; i < natoms; i++) {
        if ((atoms[i].game == 2) != (g_fs2 != 0))
            continue;
        const AtomDraw *d = NULL;
        for (size_t k = 0; k < sizeof draws / sizeof draws[0]; k++)
            if (!strcmp(draws[k].name, atoms[i].name)) d = &draws[k];
        if (!d) { CHECK(0, "no port renderer for atom %s", atoms[i].name); continue; }
        SDL_Surface *s = d->draw();
        compare_atom(&atoms[i], s);
        if (SDL_getenv("UI_ATOM_DUMP")) { /* debugging aid: the port's render of each atom as a BMP in that folder */
            char fp[512];
            snprintf(fp, sizeof fp, "%s/%s.bmp", SDL_getenv("UI_ATOM_DUMP"), atoms[i].name);
            SDL_SaveBMP(s, fp);
        }
        SDL_FreeSurface(s);
    }
    check_popup_clicks();
    printf("ui_atom_test: %d atoms, %d cases, %d checks, %d failed: %s\n", natoms, g_cases, checks, fails, fails ? "FAIL" : "PASS");
    return fails != 0;
}
