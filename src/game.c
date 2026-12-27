/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "game.h"
#include "weather.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "dlog.h"
#include "bui.h"
#include "autoplay_shop.h"
#include "exe.h"
#include "fs2.h"
#include "rules.h"
#include "save.h"
#include "scenes.h"
#include "ui.h"
#include "text.h"
#include "video.h"

static int g_trace;

/* ---------------------------------------------------------------------- */
/* Dialogue UI (script-semantics.md section 1)                            */
/* ---------------------------------------------------------------------- */

/* Runtime hardware-palette colours of the indices the text code uses. The BMP
 * palettes store other values for 16/26/30 (e.g. SYSTEM.BMP 30 = 170,170,153);
 * these were measured from an original in-game screenshot (Screenshots/). */
#define COL_TEXT 0xFCFCFCu   /* palette 30: dialogue text */
#define COL_NAME 0xFCDC98u   /* palette 26: speaker name */
#define COL_SHADOW 0x101010u /* palette 16: shadow */

static void face_free(Game *g, int i)
{
    SDL_FreeSurface(g->face[i].raw);
    SDL_FreeSurface(g->face[i].argb);
    memset(&g->face[i], 0, sizeof(g->face[i]));
}

void game_clear_faces(Game *g)
{
    face_free(g, 0);
    face_free(g, 1);
}

/* FS2 day card (fs2.c title_card): drawn onto the screen in the original, so the next redraw (FACE, PICTURE,
 * PICTURE_END, LOAD_MAP, FADE_IN) takes it away; a FADE_OUT fades it with the rest (0x416ff9 neither waits nor clears) */
static void titlecard_clear(Game *g)
{
    if (g->titlecard == 2) {
        SDL_FillRect(g->ui, NULL, 0);
        g->titlecard = 0;
    }
}

/* FS2 outside towns and battles: the UI layer is graded through the live palette when it is drawn (blit_ui_graded) */
static int ui_graded(Game *g)
{
    return g->game == 2 && g->mode == 0 && !fs2_town_active(g);
}

/* mirror a surface left to right in place (any pixel size) */
static void flip_h(SDL_Surface *s)
{
    int bpp = s->format->BytesPerPixel;
    if (SDL_MUSTLOCK(s))
        SDL_LockSurface(s);
    for (int y = 0; y < s->h; y++) {
        Uint8 *row = (Uint8 *)s->pixels + (size_t)y * s->pitch;
        for (int a = 0, b = s->w - 1; a < b; a++, b--)
            for (int k = 0; k < bpp; k++) {
                Uint8 t = row[a * bpp + k];
                row[a * bpp + k] = row[b * bpp + k];
                row[b * bpp + k] = t;
            }
    }
    if (SDL_MUSTLOCK(s))
        SDL_UnlockSurface(s);
}

static void face_op(Game *g, int top, int face, const char *letter, Uint32 now)
{
    SDL_Rect half = {0, top ? 0 : 240, SCREEN_W, 240};
    titlecard_clear(g);
    SDL_FillRect(g->ui, &half, 0);
    face_free(g, top ? 0 : 1);
    g->cur_top = top;
    g->cur_face = face;
    g->line = 0;
    /* FS2 0x410bae / 0x410d92: the text y restarts; a page without a speaker has no frame and starts at 80 / 344 */
    g->say_y = face == 0 ? (top ? 0x50 : 0x158) : 0;
    if (face == 0) {
        g->face_prev[top ? 0 : 1] = 0;
        return;
    }
    if (ui_graded(g))
        game_draw_frame_ungraded(g->ui, 8, top ? 0x14 : 0x144, 37, 7);
    else
        game_draw_frame(g->ui, 8, top ? 0x14 : 0x144, 37, 7);
    g->text_x_mode = g->game == 2 && top ? 35 : 34; /* FS2 0x410ba4: 0x23 at the top, 0x22 at the bottom */
    int expr = letter && letter[0] && letter[0] != '*' ? tolower((unsigned char)letter[0]) - 'a' : -1;
    if (expr >= 0 && (top || face < 30)) {
        char path[64];
        snprintf(path, sizeof(path), "BMP/FACE%02d%c.BMP", face, 'A' + expr);
        SDL_Surface *raw = video_load_bmp(path);
        if (raw) {
            if (g_dl_on)
                dl_face(face, 'a' + expr, top);
            g->face_prev[top ? 0 : 1] = face;
            /* FS2 0x410c8c: the top face is blitted with DDBLT_DDFX, DDBLTFX_MIRRORLEFTRIGHT (the only mirrored Blt of the
             * exe); the bottom face and FS1 are drawn as stored */
            if (g->game == 2 && top)
                flip_h(raw);
            SDL_Surface *p = video_to_argb(raw, raw->format->BitsPerPixel == 8 ? 255 : -1);
            if (g->game == 2 && raw->format->palette) {
                /* FS2: a separate layer, graded with the character palette range 0x90..0xd0 */
                int i = top ? 0 : 1;
                g->face[i].raw = raw;
                g->face[i].argb = p;
                g->face[i].x = top ? 16 : 384;
                g->face[i].y = top ? 0 : 304;
                palsurf_init(&g->face[i].ps, raw);
                /* 0x410c70 / 0x410e65: the face load restores the master palette of its range (0x408df0 speed 0):
                 * 0xd0..0xe0 (top) / 0xe0..0xf0 (bottom), and 0x90..0xd0 while a picture is shown */
                if (g->picture)
                    palfx_set_all(0x90, 0x40, palfx_op_master(), 0, now);
                palfx_set_all(top ? 0xd0 : 0xe0, 0x10, palfx_op_master(), 0, now);
            } else {
                SDL_Rect src = {0, 0, p->w, p->h > 16 ? p->h - 16 : p->h}; /* top 176 rows */
                SDL_Rect d = {top ? 16 : 384, top ? 0 : 304, 0, 0};
                SDL_BlitSurface(p, &src, g->ui, &d);
                SDL_FreeSurface(p);
                SDL_FreeSurface(raw);
            }
            g->text_x_mode = 20;
        }
    }
}

/* FS2 0x4457a4 returns the font's otmAscent (GetOutlineTextMetricsA) next to the run rectangle; for the 細明體 of the
 * dialogue it is round(0.8 * height) at every size the scripts use (12..48, measured with GDI) */
static int fs2_ascent(int size) { return (size * 8 + 5) / 10; }

/* The originals draw with TextOutA at the cell top (FS1 中黑體 bold, FS2 細明體); the port's CJK font puts its ink lower in
 * the cell by size * 3 / 16 (measured on original captures: 3 px at 16 px, 6 px at 32 px, name, bracket and text alike). */
static int say_draw(Game *g, int x, int y, const uint8_t *s, int n, const TextStyle *st)
{
    int r;
    dl_text_bias((st->size * 3 + 8) / 16); /* the display list records the y the exe passes, before this font compensation */
    r = text_draw(g->ui, x, y - (st->size * 3 + 8) / 16, s, n, st);
    dl_text_bias(0);
    return r;
}

static void say_op(Game *g, const char *text)
{
    if (g->say_fresh) { /* first line of a new page: the text of earlier pages is gone */
        g->last_say[0] = 0;
        g->say_fresh = 0;
    }
    if (g->last_say[0])
        strncat(g->last_say, "\n", sizeof g->last_say - strlen(g->last_say) - 1);
    strncat(g->last_say, text, sizeof g->last_say - strlen(g->last_say) - 1);
    int fs2 = g->game == 2;
    int x0 = g->cur_top ? (38 - g->text_x_mode) * 16 : 48;
    int base = g->cur_top ? 40 : 344;
    if (fs2 && g->cur_face == 0)
        x0 = 64; /* FS2 0x410f09: a line without a speaker starts at column 4 */
    TextStyle st = text_style_default();
    st.size = 16;
    st.color = COL_TEXT;
    st.effect = TEXT_SHADOW;
    st.effect_color = COL_SHADOW;
    if (fs2) { /* FS2: size and colour are globals of the text setter 0x445773; only the speaker name resets them */
        st.size = g->say_size ? g->say_size : 16;
        st.color = text_palette_color(g->say_color ? g->say_color : 30);
    }
    int y;
    if (g->cur_face != 0 && (fs2 ? g->say_y == 0 : g->line == 0)) {
        const char *name = fs2 ? fs2_speaker_name(g, g->cur_face) : exe_speaker_name(g->cur_face);
        TextStyle ns = st;
        ns.size = 16;
        ns.color = COL_NAME;
        if (name)
            say_draw(g, x0 - 18, base, (const uint8_t *)name, (int)strlen(name), &ns);
        g->line++;
        st.size = 16;
        st.color = COL_TEXT;
        if (fs2) {
            g->say_y = base + 21; /* 0x41105c: y + 1, then + 20 */
            g->say_color = 30;
        }
        static const uint8_t bracket[] = {0xA1, 0x75}; /* Big5 「 (FS.EXE string 0x44d348) */
        say_draw(g, x0 - 18, fs2 ? g->say_y : base + 20 * g->line, bracket, 2, &st);
    }
    y = fs2 ? g->say_y : base + 20 * g->line;
    {
        /* the originals draw the line with TextOutA in a CHINESEBIG5 face on code page 950 (FS1 0x43d871, FS2 0x40d3c9): the
         * Shift-JIS leftovers of the Japanese script are blank cells there, not kana (text_cp950_blank) */
        char shown[512];
        snprintf(shown, sizeof shown, "%s", text);
        text_cp950_blank(shown);
        /* FS.EXE 0x40cc55 / FS2 0x4110ad: the line is drawn run by run (a run ends at '[' or the end). A run's rectangle is
         * (x, y, x + cx + 3, y + cy + 3) with cy = the font height; the next run starts at right - 4. An [Snn] after a run
         * moves y so the runs line up: FS1 to bottom - nn - 2 (bottoms in line: [S32]哈哈[S12]咳咳), FS2 to top + ascent
         * + 3 - nn. FS2 then moves to the next line by the tallest ascent of the line + 5 (0x411308): big text pushes the
         * following lines down; FS1 keeps its 20 px pitch. */
        const uint8_t *s = (const uint8_t *)shown;
        int n = (int)strlen(shown), i = 0, x = x0, have = 0, rtop = 0, rasc = 0, maxasc = 0;
        while (i < n) {
            if (s[i] == '[') {
                int j = i + 1, v = 0;
                uint8_t letter = j < n ? s[j++] : 0;
                while (j < n && s[j] >= '0' && s[j] <= '9')
                    v = v * 10 + (s[j++] - '0');
                if (j < n && s[j] == ']') {
                    if (letter == 'S') {
                        st.size = v ? v : 16;
                        if (have)
                            y = fs2 ? rtop + rasc + 3 - st.size : rtop + rasc + 3 - st.size - 2;
                    } else if (letter == 'C') {
                        st.color = text_palette_color(v ? v : 30);
                        if (fs2)
                            g->say_color = v ? v : 30;
                    }
                    i = j + 1;
                    continue;
                }
            }
            /* the run ends at a '[' that starts a character: both originals step with CharNextA (FS1 0x40cd7c, FS2 0x4111da),
             * and a Big5 trail byte can be 0x5b (久 a4 5b, 加 a5 5b, 觀 c6 5b) */
            int e = i + (s[i] >= 0x81 && i + 1 < n ? 2 : 1);
            while (e < n && s[e] != '[')
                e += s[e] >= 0x81 && e + 1 < n ? 2 : 1;
            int w = say_draw(g, x, y, s + i, e - i, &st);
            have = 1;
            rtop = y;
            rasc = fs2 ? fs2_ascent(st.size) : st.size; /* FS1 uses the rectangle bottom: y + cy + 3 */
            if (rasc > maxasc)
                maxasc = rasc;
            x += w + 3 - 4;
            i = e;
        }
        if (fs2) {
            g->say_size = st.size;
            g->say_y = y + maxasc + 5;
        }
    }
    g->line++;
}

/* ---------------------------------------------------------------------- */

int game_init(Game *g, int game_no)
{
    memset(g, 0, sizeof(*g));
    g->game = game_no;
    g->gold = 200;
    g->brightness = g->fade_from = g->fade_to = 0;
    weather_set_game(game_no);
    palfx_on = 1; /* both games: the facing phase dims the map palette (FS1 0x4180ff), FS2 also fades */
    if (game_no == 2) {
        /* FS2: the fades are palette operations (palfx.h); the screen starts black as brightness 0 did */
        g->brightness = g->fade_from = g->fade_to = 256;
        palfx_reset(1);
    } else {
        palfx_reset(0); /* FS1 never fades through the palette: every entry shows its master colour */
    }
    g->ui = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_FillRect(g->ui, NULL, 0);
    SDL_SetSurfaceBlendMode(g->ui, SDL_BLENDMODE_BLEND);
    text_set_palette_color(30, COL_TEXT);
    text_set_palette_color(26, COL_NAME);
    text_set_palette_color(16, COL_SHADOW);
    g_trace = SDL_getenv("FARLAND_TRACE") != NULL;
    exe_load();
    return 0;
}

void game_shutdown(Game *g)
{
    SDL_FreeSurface(g->ui);
    SDL_FreeSurface(g->ui_tmp);
    SDL_FreeSurface(g->picture);
    SDL_FreeSurface(g->picture_raw);
    game_clear_faces(g);
    if (g->have_field)
        field_free(&g->field);
    script_free(g->script);
    script_free(g->hook_script);
}

/* PlayBGM's loop flag (CD track and MIDI song alike): FS1 loops all but BGM 21 (0x4160a0, 0x41b3c2); FS2 also plays BGM 0, 3 and 24
 * once (0x41d238, 0x41981c) */
int game_bgm_loops(const Game *g, int n)
{
    if (n == 21)
        return 0;
    return !(g->game == 2 && (n == 0 || n == 3 || n == 24));
}

int game_run_event(Game *g, int no, const char *label)
{
    Script *s = script_load(no, g->game);
    if (!s) {
        fprintf(stderr, "game: cannot load event %d\n", no);
        return -1;
    }
    int pc = script_find_label(s, label);
    if (pc < 0) {
        fprintf(stderr, "game: event %d has no label '%s'\n", no, label);
        script_free(s);
        return -1;
    }
    script_free(g->script);
    script_free(g->hook_script);
    g->hook_script = NULL;
    g->script = s;
    g->event_no = no;
    weather_set_event(no);
    g->pc = pc;
    g->sp = 0;
    g->wait = WAIT_NONE;
    g->finished = 0;
    g->reset_flag = 0;
    g->no_map = 0;
    g->shake = 0;
    g->hg_timed = 0;
    return 0;
}

static int var_index(int32_t v)
{
    if (v >= 'a' && v <= 'z')
        return v - 'a';
    if (v >= 'A' && v <= 'Z')
        return v - 'A';
    if (v >= 0 && v < 26)
        return v;
    return -1;
}

static void jump(Game *g, const char *label)
{
    int pc = script_find_label(g->script, label);
    if (pc >= 0)
        g->pc = pc;
    else
        fprintf(stderr, "game: missing label %s\n", label);
}

static void start_fade(Game *g, int to, int v, Uint32 now)
{
    if (g->game == 1 && g->fs1_palblack) {
        g->fs1_palblack = 0;
        if (to) { /* the black is in the palette now: FADE_IN fades the palette back to the master at speed v */
            palfx_set_all(0xa, 0xec, palfx_op_master(), v, now);
            g->brightness = g->fade_from = g->fade_to = 256;
            return;
        }
    }
    if (g->game == 2) {
        /* 0x40a53f: FADE_IN = master palette (0xa..0xf5), FADE_OUT = black, at speed v */
        palfx_set_all(0xa, 0xec, to ? palfx_op_master() : palfx_op_scale(0, 0, 0), v, now);
        return;
    }
    if (to) /* FADE_IN = master palette 0xa..0xf5: ends every SYS grade (0x40a53f) */
        palfx_set_all(0xa, 0xec, palfx_op_master(), 0, now);
    else if (g_dl_on)
        dl_pal(0xa, 0xec, v); /* FADE_OUT: the exe's 0x4087e6 call (the port fades a brightness instead) */
    g->fade_from = g->brightness;
    g->fade_to = to;
    g->fade_start = now;
    g->fade_ms = (Uint32)(v > 0 ? 128 * v : 0);
    if (!g->fade_ms)
        g->brightness = to;
}

static Unit *unit_of(Game *g, int id)
{
    return g->have_field ? field_unit(&g->field, id) : NULL;
}

static void camera_center_world(Game *g, int wx, int wy)
{
    g->field.scroll_x = wx - SCREEN_W / 2;
    g->field.scroll_y = wy - SCREEN_H / 2;
    map_clamp_scroll(g->field.map, &g->field.scroll_x, &g->field.scroll_y);
}

static void face_toward(Unit *a, Unit *b, Uint32 now)
{
    int dx = a->x - b->x, dy = a->y - b->y;
    int fc = abs(dx) > abs(dy) ? (dx < 0 ? 2 : 1) : (dy >= 0 ? 0 : 3);
    unit_set_facing(b, fc, now);
}

/* FS1 palette grades (FS.EXE 0x40fb30 cases 4 / 8 / 9 / 23 / 26 / 35-41): 0x43de63(start, count, pct, speed) and the
 * 0x4087e6(buf, start, count, speed) palette fades, expressed on the shared-palette emulation (palfx.h) */
static void fs1_grade_range(int start, int count, int pct, int speed, Uint32 now)
{
    palfx_set_all(start, count, palfx_op_scale(pct, pct, pct), speed, now);
}

/* SYS 9: entries 0x20..0xd0 graded, then 0x4087e6(buf + 0x10, 0x10, 0xe0): 0x10..0x20 and 0xd0..0xf0 are rewritten
 * from the master palette in the same call */
static void fs1_grade_scene(PalOp op, int speed, Uint32 now)
{
    PalOp ops[0xe0];
    for (int i = 0; i < 0xe0; i++) {
        int idx = 0x10 + i;
        ops[i] = idx >= 0x20 && idx < 0xd0 ? op : palfx_op_master();
    }
    palfx_set(0x10, 0xe0, ops, speed, now);
}

static void fs1_sweat(Game *g, Unit *u, Uint32 now) /* SYS 33 (0x4108c7): F./B.SWEAT of SYSTEM.APD over the unit */
{
    Apd *sys = g->have_field ? g->field.system : NULL;
    int ai = sys ? apd_find_anim(sys, (u->facing == 0 || u->facing == 1) ? "F.SWEAT" : "B.SWEAT") : -1;
    if (ai < 0)
        return;
    /* 0x410925: the 0x437477 mirror flag (facings 1 / 2) or 1 */
    apd_play(&u->fx_sweat_pl, sys, ai, APD_RUN | (u->facing == 1 || u->facing == 2 ? APD_HFLIP : 0), now);
    u->fx_sweat = 1;
}

/* 0x43414f / 0x434357: the sprite's dither level steps by one every `ms` (appear: 8 -> 0, vanish: current -> 8) */
static void fs1_dissolve(Unit *u, int appear, int ms, Uint32 now)
{
    int cur = unit_fx_level(u, now);
    u->fx_set = 1;
    u->fx_from = appear ? 8 : cur;
    u->fx_to = appear ? 0 : 8;
    u->fx_alpha = u->fx_from;
    u->fx_t0 = now;
    u->fx_ms = ms > 0 ? ms : 16;
}

/* 0x437477: the anim name of a script effect is "F." (facing 0 / 1) or "B." + name, mirrored for facing 1 / 2 */
static void fs1_dir_anim(Game *g, Unit *u, const char *name, int loop, Uint32 now)
{
    char nm[48];
    int ai;
    if (!u->apd)
        return;
    snprintf(nm, sizeof nm, "%s%s", (u->facing == 0 || u->facing == 1) ? "F." : "B.", name);
    ai = apd_find_anim(u->apd, nm);
    if (ai >= 0) {
        apd_play(&u->anim, u->apd, ai, APD_RUN | (loop ? APD_LOOP : 0) | ((u->facing == 1 || u->facing == 2) && !(g->game == 1 && (u->race == 66 || u->race == 71 || u->race == 72)) ? APD_HFLIP : 0), now);
        u->anim_base[0] = 0;
    }
    u->hidden = 0;
    (void)g;
}

/* SYS 47 / 55 (0x41107c / 0x4114fe): only the UI 0x10..0x1f and the characters 0x90..0xcf come back, from the copy SYS 42
 * took (0x453e94, the stage's own colours); the map keeps its state, so after EV50's FADE_OUT 32 the last frame stays dark
 * behind the "game ends" box */
static void fs1_restore_ui_chars(Uint32 now)
{
    palfx_set_all(0x10, 0x10, palfx_op_master(), 0, now);
    palfx_set_all(0x90, 0x40, palfx_op_master(), 0, now);
}

/* corpse / defeated record used by SYS 20 / 27 / 32 / 43 (state 1, hp 0) */
static void fs1_defeat(Unit *u)
{
    u->state = 1;
    u->hp = 0;
}

/* 0x43e614(0, text): centred message frame (DrawFrame at y 210, text 18 px inside), then a click wait */
static void fs1_message(Game *g, const char *text, int quit, Uint32 now)
{
    int len = (int)strlen(text), w = (len + 3) / 2, x = (640 - (len * 8 + 0x30)) / 2, y = 0xd2;
    TextStyle st = text_style_default();
    game_draw_frame(g->ui, x, y, w, 1);
    st.size = 16;
    st.color = COL_TEXT;
    st.effect = TEXT_SHADOW;
    st.effect_color = COL_SHADOW;
    text_draw(g->ui, x + 0x12, y + 0x12, (const uint8_t *)text, len, &st);
    g->msg_box = 1;
    g->msg_rect.x = x;
    g->msg_rect.y = y;
    g->msg_rect.w = w * 16 + 20;
    g->msg_rect.h = 64;
    g->msg_quit = quit;
    g->wait = WAIT_CLICK;
    g->click_since = now;
}

/* 0x40f9fa: stage title card "Stage N" (48 px italic at (100,120)) and the stage name in 「」 (60 px, centred), drawn into
 * the UI layer (cleared to transparent first). SYS 42 shows it on black; op 0x1D (0x40db07) over the map dimmed to 60 %. */
void game_fs1_title_text(Game *g)
{
    char buf[96];
    TextStyle st = text_style_default();
    const char *nm = exe_string_table(0x44e48c, g->event_no);
    SDL_FillRect(g->ui, NULL, 0);
    st.color = COL_TEXT;
    st.effect = TEXT_SHADOW;
    st.effect_color = COL_SHADOW;
    st.size = 48;
    st.ui = 1;     /* PMingLiU (新細明體, owner 2026-12-04); the name below keeps it */
    st.italic = 1; /* "Stage N" italic (docs/engine/script-semantics.md SYS 42), the stage name upright */
    if (g->event_no == 0x32)
        snprintf(buf, sizeof buf, "Final Stage");
    else
        snprintf(buf, sizeof buf, "Stage %d  ", g->event_no);
    if (g_dl_on)
        dl_text_as(0, 0, (const uint8_t *)(g->event_no == 0x32 ? "Final Stage" : "Stage %d  "), g->event_no == 0x32 ? 11 : 10);
    text_draw(g->ui, 100, 120, (const uint8_t *)buf, (int)strlen(buf), &st);
    if (nm) {
        int h = 0, w;
        st.size = 60;
        st.italic = 0;
        snprintf(buf, sizeof buf, "%s", nm); /* the quote marks are Shift-JIS in the exe; shown bare */
        w = text_measure((const uint8_t *)buf, (int)strlen(buf), &st, &h);
        if (g_dl_on)
            dl_text_as(0, 0, (const uint8_t *)"\x81" "u%s" "\x81" "v", 6);
        text_draw(g->ui, (640 - w) / 2, (480 - h) / 2, (const uint8_t *)buf, (int)strlen(buf), &st);
    }
}

static void fs1_title_card(Game *g)
{
    game_fs1_title_text(g);
    g->blank = 1;
    g->blank_idx = 0;
    g->titlecard = 1;
}

static void sys_op(Game *g, const Inst *in, Uint32 now)
{
    const int32_t *a = in->args;
    Field *f = &g->field;
    if (g->game != 1) {
        fs2_sys(g, in, now); /* FS2 sub-command table differs */
        return;
    }
    /* FADE_OUT (0x40c772) fades the palette 0xa..0xf5 to black; the port keeps FS1's fades as a whole-screen brightness.
     * A palette sub-command after it writes its entries from the master palette, so in the original those entries light
     * up again while the rest stays black (EVENT20 `complete`: FADE_OUT 16, SYS 34 16 = the dusk scene fades in; the port
     * stayed black for the whole scene). Hand the black over to the palette before such a sub-command runs. */
    static const unsigned char pal_sub[] = {4, 8, 9, 23, 25, 26, 28, 30, 34, 35, 36, 37, 38, 39, 41, 42, 47, 48, 49, 52,
                                            53, 54, 55};
    if (g->fade_to == 0 && !g->fs1_palblack && memchr(pal_sub, in->sub, sizeof pal_sub)) {
        palfx_set_all(0xa, 0xec, palfx_op_scale(0, 0, 0), 0, now);
        g->brightness = g->fade_from = g->fade_to = 256;
        g->fs1_palblack = 1;
    }
    switch (in->sub) {
    case 1: /* demote scripted enemy ids >= 100 to 10 */
        for (int k = 0; k < f->stage.nunits; k++)
            if (f->stage.units[k].used && f->stage.units[k].id >= 100)
                f->stage.units[k].id = 10;
        break;
    case 2: { /* U: frees the unit's ground-shadow sprite (+0x74, 0x40fba2) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            u->no_shadow = 1;
        break;
    }
    case 3: {
        Unit *u = unit_of(g, a[0]);
        if (u) {
            u->moved = u->acted = a[1] != 0; /* +0x5c / +0x60 := I, then reload */
            unit_refresh(u, now);
        }
        break;
    }
    case 4: /* 0x40fc2f: map 0x20..0x90 dims to 60 % over 16 * 128 ms, WAVE magic04 */
        fs1_grade_range(0x20, 0x70, 60, 16, now);
        audio_play_sfx_att("WAVE/magic04.WAV", 1400); /* PlayWave(name, -1400): -14 dB */
        break;
    case 8: /* 0x40fda3: UI palette 0x10..0x20 back to the master colours at once */
        palfx_set_all(0x10, 0x10, palfx_op_master(), 0, now);
        break;
    case 9: /* I: 0x20..0xd0 R x1.2 (clamped), G / B x0.8 over I * 128 ms (0x40fdba; = FS2 SYS 25) */
        fs1_grade_scene(palfx_op_scale(120, 80, 80), a[0], now);
        break;
    case 23: /* 0x4104f2: 0x10..0xf0 jump to white (the 0x46d280 table) */
        palfx_set_all(0x10, 0xe0, palfx_op_white(), 0, now);
        break;
    case 26: /* I pct, I speed: characters 0x90..0xd0 to pct % (0x410620) */
        fs1_grade_range(0x90, 0x40, a[0], a[1], now);
        break;
    case 28: { /* I: characters 0x90..0xd0 night grade (R / G x0.6, B x0.9), rest from the master, speed I (0x41066f) */
        PalOp ops[0xe0];
        for (int i = 0; i < 0xe0; i++)
            ops[i] = 0x10 + i >= 0x90 && 0x10 + i < 0xd0 ? palfx_op_scale(60, 60, 90) : palfx_op_master();
        palfx_set(0x10, 0xe0, ops, a[0], now);
        break;
    }
    case 34: { /* I (0x4109d4): 0x20..0xd0 dusk grade at speed I; then (0x410b36) unit 16 is shown and dissolves in over
                * 200 ms (EV19 Lucia in the memory scene) */
        fs1_grade_scene(palfx_op_dusk(), a[0], now);
        Unit *u = unit_of(g, 16);
        if (u) {
            u->hidden = 0;
            fs1_dissolve(u, 1, 200, now);
        }
        break;
    }
    case 49: /* I: 0x20..0xd0 night grade (R / G x0.6, B x0.9) at speed I (0x41113f; = FS2 SYS 49) */
        fs1_grade_scene(palfx_op_scale(60, 60, 90), a[0], now);
        break;
    case 53: /* 0x411385: effect entries 0xe0..0xf0 night grade, immediate */
        palfx_set_all(0xe0, 0x10, palfx_op_scale(60, 60, 90), 0, now);
        break;
    case 7: /* 0x40fd3f (unused in the data): party slots 0..9 with an id: acted (+0x60) := moved (+0x5c) := 0, pose
             * reloaded (0x4366a8) and the sprite drawn normally again (0x433cb2(spr, 0x80)) */
        for (int k = 0; k < PARTY_SLOTS && k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used || !u->id)
                continue;
            u->acted = u->moved = 0;
            if (g->have_field)
                unit_refresh(u, now);
        }
        break;
    case 10: /* 0x40febe: the line counter goes back by one (the next SAY overwrites the last line) */
        if (g->line > 0)
            g->line--;
        break;
    case 12: /* 0x40fef9: 0x40a320(1) resets the enemy-phase iterator (0x453df0); the port's battle driver owns its own */
        break;
    case 13: { /* U: shop clerk anim sale1 (before 1996-11-22) / sale2 (0x40ff08 compares GetLocalTime) */
        Unit *u = unit_of(g, a[0]);
        int ai = u && u->apd ? apd_find_anim(u->apd, "sale2") : -1;
        if (ai >= 0) {
            apd_play(&u->anim, u->apd, ai, APD_RUN | APD_LOOP, now);
            u->anim_base[0] = 0;
            u->hidden = 0;
        }
        break;
    }
    case 14: /* 0x40fffb: 0x437f1c over the whole unit table: every record freed (new game init) */
        if (g->have_field)
            for (int k = 0; k < f->stage.nunits; k++)
                f->stage.units[k].used = 0;
        break;
    case 16:
    case 17: { /* U: the effect sprite U is put at unit 9's position and dissolves in (16) / out (17) over 200 ms */
        Unit *h = unit_of(g, 9), *u = unit_of(g, a[0]);
        if (!u)
            break;
        if (h) {
            /* 0x415528: unit 9's screen pixel position (feet incl. walk offset) goes into the sprite instance */
            int sx, sy;
            field_unit_screen(f, h, &sx, &sy);
            /* the tile record stays where PLACE_UNIT put it (verified live: EVENT06 clones 102 / 103 keep (11,26) / (11,28)); the
             * depth-sort key x + y comes from that tile, so a clone shown low on screen is drawn in front of the trees there */
            u->px_set = 1;
            u->px_x = sx;
            u->px_y = sy;
            u->px_tx = u->x;
            u->px_ty = u->y;
        }
        u->hidden = 0;
        fs1_dissolve(u, in->sub == 16, 200, now);
        break;
    }
    case 18: { /* U: anim cast1a (once), body + shadow shown */
        Unit *u = unit_of(g, a[0]);
        if (u)
            fs1_dir_anim(g, u, "cast1a", 0, now); /* 0x410291: flags | 1 */
        break;
    }
    case 19: { /* U: anim cast1b, then the sprite dissolves out over 200 ms */
        Unit *u = unit_of(g, a[0]);
        if (u) {
            fs1_dir_anim(g, u, "cast1b", 1, now); /* 0x41031e: flags | 3, looping */
            fs1_dissolve(u, 0, 200, now);
        }
        break;
    }
    case 20: { /* 0x410398: unit 9 becomes a defeated record (mode 0, state 1, hp 0) and is reloaded */
        Unit *u = unit_of(g, 9);
        if (u) {
            u->mode = 0;
            fs1_defeat(u);
            int sm = g_unit_script_mode;
            g_unit_script_mode = 0; /* 0x4103c2: mode word 1 for the reload, so the pose is DOWN, not the script SET */
            unit_refresh(u, now);
            g_unit_script_mode = sm;
        }
        break;
    }
    case 21: { /* 0x4103e5: unit 15 plays the directional anim "event" */
        Unit *u = unit_of(g, 15);
        if (u)
            fs1_dir_anim(g, u, "event", 1, now); /* 0x410420: flags | 3, looping (EV09) */
        break;
    }
    case 22: { /* 0x410466: unit 14 shown and dissolves in over 200 ms */
        Unit *u = unit_of(g, 14);
        if (u) {
            u->hidden = 0;
            fs1_dissolve(u, 1, 200, now);
        }
        break;
    }
    case 25: /* 0x4105c1: white flash 0x10..0xf0, characters to 20 %, WAVE magic04 */
        palfx_set_all(0x10, 0xe0, palfx_op_white(), 0, now);
        fs1_grade_range(0x90, 0x40, 20, 0, now);
        audio_play_sfx("WAVE/magic04.WAV");
        break;
    case 27: { /* 0x410658: unit 9 hp := 0 */
        Unit *u = unit_of(g, 9);
        if (u)
            u->hp = 0;
        break;
    }
    case 29: { /* 0x410736: unit 7 becomes race 13, +2 levels, +200 exp, two level-up growths */
        Unit *u = unit_of(g, 7);
        if (u) {
            u->race = 13;
            u->level += 2;
            u->exp = (int16_t)(u->exp + 200);
            unit_level_up(u, 1);
            unit_level_up(u, 1);
        }
        break;
    }
    case 30: /* 0x4107a9: the live 0x20..0x8f are copied into the master, then the master 0xa..0xf5 is set at once: the map
              * keeps the colours it shows, the UI and unit ranges come back (EV99 gameover, then the title resets all) */
        palfx_set_all(0xa, 0x16, palfx_op_master(), 0, now);
        palfx_set_all(0x90, 0x66, palfx_op_master(), 0, now);
        break;
    case 31: { /* 0x4107f3 U: sprite and shadow shown, then 0x434357(8, 200) dissolves them out like SYS 17 / 19 (EV19 magic13) */
        Unit *u = unit_of(g, a[0]);
        if (u) {
            u->hidden = 0;
            fs1_dissolve(u, 0, 200, now);
        }
        break;
    }
    case 32: { /* U: defeated record, variant 'a', reload (0x410869) */
        Unit *u = unit_of(g, a[0]);
        if (u) {
            fs1_defeat(u);
            int sm = g_unit_script_mode;
            g_unit_script_mode = 0; /* 0x4108a4: mode word 1 for the reload (DOWN pose, EV13 Lucia) */
            unit_set_variant(&g->field, u, 'a', now);
            g_unit_script_mode = sm;
        }
        break;
    }
    case 40: /* 0x410f09: stores I in 0x46d274; read only by the 0x41a1c0 per-frame effect (ambient particle fall rate) */
        g->sys40 = a[0];
        weather_set_star_speed(a[0]);
        break;
    case 42: /* 0x410f49: stage title card, UI palette 0x10..0x20 from the master at speed I */
        fs1_title_card(g);
        palfx_set_all(0x10, 0x10, palfx_op_master(), a[0], now);
        break;
    case 43: { /* 0x410fac: units 26 and 27 defeated */
        Unit *u = unit_of(g, 26), *v = unit_of(g, 27);
        if (u)
            fs1_defeat(u);
        if (v)
            fs1_defeat(v);
        break;
    }
    case 46: /* I: gold += I, clamped to 0..999999 (0x4369cd) */
        g->gold += a[0];
        if (g->gold > 999999)
            g->gold = 999999;
        if (g->gold < 0)
            g->gold = 0;
        break;
    case 47: /* 0x41107c: palette reset, SaveGame(-1) = the save dialog (the player saves after the ending, V1 D6),
              * then the "game ends" message; the window is destroyed after the click */
        fs1_restore_ui_chars(now);
        if (!g->autoplay) {
            g->sys47_save = 1;
            game_open_ui(g, UIK_SAVE, NULL, 0);
            g->wait = WAIT_UI;
        } else
            fs1_message(g, "\xb9\x43\xc0\xb8\xb5\xb2\xa7\xf4\xa1\x43\xa8\xaf\xad\x57\xa4\x46", 2, now);
        break;
    case 48: /* I: 0x20..0xf0 to 60 % at speed I (0x411114) */
        fs1_grade_range(0x20, 0xd0, 60, a[0], now);
        break;
    case 50: /* 0x411204: unit 7 race := 15, in the unit table whether a map is loaded or not: EVENT26 `start` runs it before
              * LOAD_MAP 62, right after a load of the save made after the ending (the hidden chapters, V36) */
        {
            Unit *u = field_unit(&g->field, 7);
            if (u)
                u->race = 15;
        }
        break;
    case 51: /* S: message frame with the string, click to continue (0x411227) */
        fs1_message(g, in->strs[0], 0, now);
        break;
    case 52: { /* I (0x411259): like 28, and 0x411298 sets 0xd0..0xdf to the fixed dark blue (0, 0, 30): EV50 npc_13 starts
                * as a silhouette that SYS 54 then brings out */
        PalOp ops[0xe0];
        for (int i = 0; i < 0xe0; i++)
            ops[i] = 0x10 + i >= 0x90 && 0x10 + i < 0xd0 ? palfx_op_scale(60, 60, 90)
                     : 0x10 + i >= 0xd0 && 0x10 + i < 0xe0 ? palfx_op_rgb(0, 0, 30)
                                                          : palfx_op_master();
        palfx_set(0x10, 0xe0, ops, a[0], now);
        break;
    }
    case 54: /* I: 0xd0..0xe0 R/G x0.3, B x0.6 at speed I (0x41143d) */
        palfx_set_all(0xd0, 0x10, palfx_op_scale(30, 30, 60), a[0], now);
        break;
    case 55: /* 0x4114fe: palette reset, "game ends" message, CompleteFlag := 1 (SAVE/COMPLETE.FLG), quit after the click */
        fs1_restore_ui_chars(now);
        save_complete_flag(1);
        fs1_message(g, "\xb9\x43\xc0\xb8\xb5\xb2\xa7\xf4\xa1\x43\xa8\xaf\xad\x57\xa4\x46", 1, now);
        break;
    case 33: { /* U: sweat drop (0x4108c7) */
        Unit *u = unit_of(g, a[0]);
        if (u)
            fs1_sweat(g, u, now);
        break;
    }
    case 35: /* 0x410bc8: generic units 0xd0..0xf0 dusk (B x0.6, G x0.8, R + B'/2), immediate */
        palfx_set_all(0xd0, 0x20, palfx_op_dusk(), 0, now);
        break;
    case 36: /* 0x410d1e: generic units R x1.2, G / B x0.8, immediate */
        palfx_set_all(0xd0, 0x20, palfx_op_scale(120, 80, 80), 0, now);
        break;
    case 37: /* 0x410e11: generic units R / G x0.6, B x0.9, immediate */
        palfx_set_all(0xd0, 0x20, palfx_op_scale(60, 60, 90), 0, now);
        break;
    case 38: /* 0x410ec9: map 0x20..0x90 fades to black at speed 8 (the 0x46d680 table) */
        palfx_set_all(0x20, 0x70, palfx_op_scale(0, 0, 0), 8, now);
        break;
    case 39: /* I: characters 0x90..0xd0 back to the master palette at speed I (0x410ee3) */
        palfx_set_all(0x90, 0x40, palfx_op_master(), a[0], now);
        break;
    case 41: /* I: 0x10..0xf0 fade to white at speed I (0x410f20) */
        palfx_set_all(0x10, 0xe0, palfx_op_white(), a[0], now);
        break;
    case 44: /* 0x410fff: timeGetTime stamp */
        g->sys_stamp = now;
        break;
    case 45: /* I: yield until I seconds after the SYS 44 stamp (0x41100f rewinds the script by 3 bytes) */
        if (now - g->sys_stamp < (Uint32)a[0] * 1000u && !g->fast) {
            g->pc--;
            g->wait = WAIT_FRAME;
        }
        break;
    case 5: { /* show/hide */
        Unit *u = unit_of(g, a[0]);
        if (u)
            u->hidden = a[1] == 0;
        break;
    }
    case 6: /* purge generic (id 10) and scripted (id > 30) enemy units, except
             * defeated records; beat99 uses it to end the battle (docs
             * script-semantics.md 8) */
        if (g->have_field)
            battle_purge_generic(&f->stage);
        break;
    case 11: /* black screen */
        break;
    case 15: { /* solo scene */
        /* 0x410035 (V1 D1): EVERY used unit goes to tile (15,24) facing 2; the argument unit is shown (0x4366a8),
         * all others lose their sprites. A missing argument unit leaves everything untouched. */
        Unit *solo = unit_of(g, a[0]);
        if (!solo)
            break;
        for (int k = 0; k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (!u->used)
                continue;
            u->x = 15;
            u->y = 24;
            u->facing = 2;
            if (u == solo) {
                u->hidden = 0;
                unit_set_facing(u, 2, now);
            } else
                u->hidden = 1;
        }
        break;
    }
    case 24: { /* party turns to face unit U */
        Unit *t = unit_of(g, a[0]);
        if (!t)
            break;
        for (int k = 0; k < f->stage.nunits; k++) {
            Unit *u = &f->stage.units[k];
            if (u->used && u->id >= 1 && u->id <= 9 && u != t)
                face_toward(t, u, now);
        }
        break;
    }
    default:
        break;
    }
}

/* 0x40daca (1D) / 0x40db7a (AUTOSAVE): refill every used unit */
static void refill_units(Game *g)
{
    if (!g->have_field)
        return;
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        Unit *u = &g->field.stage.units[k];
        if (!u->used)
            continue;
        u->hp = u->maxhp;
        u->mp = (int16_t)(u->maxmp / 2);
        /* FS2 (0x4120bb..0x4120e2, V21 a11 / a06b traces): a second pass revives every record whose hp is still 0 after the refill (the
         * hp-less placeholders: object records with max hp 0, the state-9 reinforcement stubs of EVENT11 / EVENT5) or whose state is 1:
         * hp := 1, state := 0 - state 9 included, so such a record is no longer "not revealed" afterwards */
        if (g->game == 2 && (u->hp == 0 || u->state == 1)) {
            u->hp = 1;
            u->state = 0;
        }
        /* FS2 (0x412194): a state-9 unit (not revealed yet, see SYS 15) keeps its state */
        if (u->state != ST_HIDDEN && !(g->game == 2 && u->state == ST_9))
            u->state = 0;
        u->moved = u->acted = u->charged = 0;
    }
}

/* 0x436777 (END handler, battle start): every unit re-fetches its race's sprite row */
static void unstale_all(Game *g)
{
    if (!g->have_field)
        return;
    for (int k = 0; k < g->field.stage.nunits; k++)
        unit_unstale(&g->field.stage.units[k]);
}

/* Execute instructions until one yields (script-semantics.md section 7). */
static void run(Game *g, Uint32 now)
{
    g_unit_script_mode = g->mode == 0;
    if (g->sys47_save == 2) {
        g->sys47_save = 0;
        fs1_message(g, "\xb9\x43\xc0\xb8\xb5\xb2\xa7\xf4\xa1\x43\xa8\xaf\xad\x57\xa4\x46", 2, now);
        return;
    }
    if (g->quit_after_fx) {
        g->quit_request = 1;
        return;
    }
    if (g->msg_box) { /* the click closed the SYS 51 / 47 / 55 message frame */
        g->msg_box = 0;
        if (g->msg_quit == 2) {
            /* SYS 47 (0x41107c): after the click 0xa..0xf5 fade to black at speed 16 (blocking), then WM_DESTROY */
            palfx_set_all(0x0a, 0xec, palfx_op_rgb(0, 0, 0), 16, now);
            g->wait = WAIT_FX;
            g->quit_after_fx = 1;
            return;
        }
        SDL_FillRect(g->ui, &g->msg_rect, 0);
        if (g->msg_quit)
            g->quit_request = 1;
    }
    for (int guard = 0; guard < 20000 && g->wait == WAIT_NONE && !g->finished; guard++) {
        if (g->pc >= g->script->ninsts) {
            g->finished = 1;
            snprintf(g->status, sizeof(g->status), "end of file");
            return;
        }
        const Inst *in = &g->script->insts[g->pc++];
        const int32_t *a = in->args;
        Field *f = &g->field;
        if (g_trace)
            fprintf(stderr, "[%6u] %04x op %02x sub %d args %d %d %d %s\n", now, in->offset, in->op, in->sub,
                    in->nargs > 0 ? a[0] : 0, in->nargs > 1 ? a[1] : 0, in->nargs > 2 ? a[2] : 0,
                    in->nstrs ? in->strs[0] : "");
        switch (in->op) {
        case OP_SYS:
            sys_op(g, in, now);
            break;
        case OP_WAIT:
            g->wait = a[0] > 0 ? WAIT_TIME : WAIT_FRAME;
            g->wait_until = now + (Uint32)(a[0] > 0 ? a[0] : 0);
            break;
        case OP_FADE_IN:
            g->blank = 0;
            if (g->titlecard) {
                SDL_FillRect(g->ui, NULL, 0);
                g->titlecard = 0;
            }
            start_fade(g, 256, a[0], now);
            if (g->game == 2)
                g->wait = WAIT_FRAME; /* FS2 0x410ac5 leaves through the yield exit 0x41306c, FS1 0x40c734 goes on */
            break;
        case OP_FADE_OUT:
            start_fade(g, 0, a[0], now);
            break;
        case OP_WAIT_FX:
            if (g->game == 2 ? palfx_busy() : (g->brightness != g->fade_to || palfx_busy()))
                g->wait = WAIT_FX;
            break;
        case OP_FACE_TOP:
        case OP_FACE_BOTTOM: {
            /* FS1 0x40c845 / 0x40c9e4, FS2 0x410bf3 / 0x410dd6: another speaker in a box that shows a portrait first
             * clears the box and yields one frame with it blank, then the op runs again */
            int bi = in->op == OP_FACE_TOP ? 0 : 1;
            if (a[0] != 0 && g->face_prev[bi] != 0 && g->face_prev[bi] != a[0]) {
                SDL_Rect half = {0, bi ? 240 : 0, SCREEN_W, 240};
                if (g_trace)
                    fprintf(stderr, "[%6u] FACE blank %s face %d -> %d (@%u)\n", now, bi ? "bottom" : "top", g->face_prev[bi],
                            a[0], in->offset);
                titlecard_clear(g);
                SDL_FillRect(g->ui, &half, 0);
                face_free(g, bi);
                g->face_prev[bi] = 0;
                g->pc--;
                g->wait = WAIT_FRAME;
                break;
            }
            face_op(g, in->op == OP_FACE_TOP, a[0], in->nstrs ? in->strs[0] : NULL, now);
            break;
        }
        case OP_SAY:
            say_op(g, in->strs[0]);
            break;
        case OP_HOURGLASS:
            g->wait = WAIT_CLICK;
            g->click_since = now;
            /* FS2 0x411d51 / 0x410989: with I > 0 the wait also ends at now + I ms (event05 macdogal HOURGLASS 4000). The
             * original leaves its click flag 0x465e3c set and waits for a click again on the next frame: not kept */
            g->hg_timed = g->game == 2 && a[0] > 0;
            g->hg_until = now + (Uint32)(a[0] > 0 ? a[0] : 0);
            break;
        case OP_WAVE: {
            /* FS2 0x40e010 (script handler 0x4117f6): 16 buffer slots, the slot logic and its 1 s release ticks live in audio_script_wave (V23 / V25:
             * a loop always uses slot 0 and replaces what sits there, `WAVE ""` stops slot 0, a finished one-shot frees its slot at the next tick).
             * FS1 has one current buffer and no loop ever appears in its scripts. */
            /* FS1 0x40d33c: an empty name is passed as NULL and 0x409df0 returns at once (the playing sound goes on) */
            if (g->game == 1 && (!in->strs[0] || !in->strs[0][0])) {
                if (g_dl_on)
                    dl_se("wave", ""); /* the exe still calls PlayWave(NULL) */
                break;
            }
            int sl = audio_script_wave(in->strs[0], now);
            if (g_trace)
                fprintf(stderr, "[%6u] WAVE slot %d \"%s\"\n", now, sl, in->strs[0]);
            break;
        }
        case OP_BGM:
            g->bgm = a[0];
            if (a[0] < 0)
                audio_stop_bgm();
            else
                audio_play_bgm(a[0], game_bgm_loops(g, a[0]));
            g->bgm_fade_on = 0; /* 0x42c74c(0,1): full volume at once */
            g->bgm_fade_cur = 1.f;
            audio_set_bgm_fade(1.f);
            break;
        case OP_BGM_STOP: /* 0x40da32: yield while a fade runs; idle and last target 0 -> stop + full volume */
            if (g->bgm_fade_on) {
                g->pc--;
                g->wait = WAIT_FRAME;
            } else if (g->bgm_fade_b == 0) {
                g->bgm = -1; /* PlayBGM(-1) 0x41606e (V1 P7) */
                audio_stop_bgm();
                g->bgm_fade_cur = 1.f;
                audio_set_bgm_fade(1.f);
            }
            break;
        case OP_BGM_FADE: { /* 0x42c74c(a, b): b 0 = to silence, else to full */
            float to = a[1] ? 1.f : 0.f;
            g->bgm_fade_b = a[1];
            if (audio_cd_device()) { /* MusicDevice 2: 0x42c74c returns at once, no ramp, the volume stays (V17) */
                g->bgm_fade_on = 0;
            } else if (a[0] <= 0 || g->fast) {
                g->bgm_fade_on = 0;
                g->bgm_fade_cur = to;
                audio_set_bgm_fade(to);
            } else {
                g->bgm_fade_from = g->bgm_fade_cur;
                g->bgm_fade_to = to;
                g->bgm_fade_iv = (Uint32)(a[0] / 50 < 10 ? 10 : a[0] / 50);
                g->bgm_fade_t0 = now;
                g->bgm_fade_on = 1;
            }
            break;
        }
        case OP_LOAD_MAP:
            titlecard_clear(g);
            g->no_map = a[0] < 0; /* FS1 0x414a8e / 0x41b32a: the map is freed and the screen is no longer redrawn */
            g->blank = 0; /* the map is drawn into the buffer a SYS 21 / 24 / 30 fill covered */
            if (a[0] < 0) {
                /* FS1 0x414a8e / FS2 0x41b97b(-1): the map and its buffers are freed and nothing repaints the screen, so the
                 * last frame stays up to the next PICTURE / LOAD_MAP n. The port keeps that frame as a picture and frees
                 * the field; the next LOAD_MAP n loads a fresh one (the unit table is kept, as by the save-load path). */
                if (g->have_field && !g->picture) {
                    SDL_Surface *last = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
                    if (last) {
                        SDL_FillRect(last, NULL, 0xFF000000);
                        field_draw(f, last, now);
                        SDL_SetSurfaceBlendMode(last, SDL_BLENDMODE_NONE);
                        g->picture = last;
                        g->picture_raw = NULL;
                    }
                }
                if (g->have_field) {
                    field_free(f);
                    g->have_field = 0;
                }
                break;
            }
            if (!g->have_field) {
                /* keep units restored by game_load (the Restart script loads
                 * the map first; field_load would clear the unit table) */
                static Stage kept;
                kept = f->stage;
                memset(f, 0, sizeof(*f));
                f->script_mode = 1;
                if (field_load(f, a[0], -1) == 0) {
                    g->have_field = 1;
                    f->stage = kept;
                    f->stage.nunits = MAX_UNITS;
                    for (int k = 0; k < MAX_UNITS; k++) {
                        Unit *u = &f->stage.units[k];
                        if (!u->used || !u->is_char)
                            continue;
                        int v = u->id != generic_id() && u->id < 30 && !script_plain_race(u->race);
                        unit_set_variant(f, u, v ? 'V' : 'A', now);
                        u->hidden = unit_absent(u); /* loaded records: state 9 / 10 have no visible sprite */
                    }
                }
                if (g->game == 2)
                    f->scroll_x = f->scroll_y = 0; /* FS2 0x41bbee */
            } else {
                field_load_map(f, a[0]);
                if (g->game == 2) /* the FS2 map loader (0x41b97b, 0x41bbee) sets the scroll to 0,0; scenes that want another
                                   * view say so with SCROLL_TILE / SCROLL_UNIT / CAM_PAN (V1 FS2 C2: events 3, 4, 5, 9 kept the
                                   * previous scene's view) */
                    f->scroll_x = f->scroll_y = 0;
            }
            break;
        case OP_LOAD_UNITS:
            if (g->have_field)
                field_load_units(f, a[0]);
            break;
        case OP_CLEAR_SCENE:
        case OP_FIELD_UI:
            if (g->have_field) {
                /* 0x438177 frees the cached race rows, 0x436777 reloads every unit through 0x4366a8: the first unit of
                 * a race (table order) loads the row with its script-mode letter ('v' for ids < 30 except the generic
                 * one, 'a' otherwise), the rest of the race shares it (V1 P3: party / story actors are `..V` again
                 * after a battle or a CLEAR_SCENE). FS2 (0x43e311) uses the same rule with its own plain races. */
                field_rows_clear(0);
                /* FIELD_UI (op 0x30, FS2 0x412823) sets the mode word to 1 before the reload-all; FS1 0x40e2bf sets the
                 * caller's mode saved at script start ([0x454294], never 4: 0x40e594 restores it before the next event's
                 * start runs, 0x421d08 sets 1 for the first one): the rows load with the non-script letter 'a', so the party / actors stand as `..A` in the
                 * battle-field pose from here to the battle (V1 FS2 a11: after FIELD_UI at pc 10964 the original shows
                 * [25,30] sprites, the port showed the script variants) */
                int sm_saved = f->script_mode;
                if (in->op == OP_FIELD_UI)
                    f->script_mode = 0;
                for (int k = 0; k < BATTLE_SLOTS && k < f->stage.nunits; k++) {
                    Unit *u = &f->stage.units[k];
                    if (!u->used || UNIT_IS_PLACEHOLDER(u) || u->race < 0 || u->race >= race_count())
                        continue;
                    char rl = unit_row_letter(f, u);
                    if (u->is_char && u->variant != rl)
                        unit_set_variant(f, u, rl, now);
                }
                f->script_mode = sm_saved;
                int gm_saved = g_unit_script_mode;
                if (in->op == OP_FIELD_UI)
                    g_unit_script_mode = 0; /* the SET pose rule needs mode word 4: the reload poses are the battle ones */
                for (int k = 0; k < f->stage.nunits; k++) {
                    Unit *u = &f->stage.units[k];
                    if (!u->used)
                        continue;
                    /* 0x40de89 frees only the script sprites (SPAWN_SPRITE handles, our slots >= 50) and reloads
                     * every unit; party / enemy records, also hidden state-10 ones, stay in the table (V1 P4:
                     * EVENT03 lost its party at the CLEAR_SCENE before LOAD_UNITS 94 and got authored stats) */
                    if (!u->is_char && k >= BATTLE_SLOTS) {
                        if (in->op == OP_CLEAR_SCENE) /* FIELD_UI (0x40e2bf / FS2 0x412823) keeps them: they stay up to
                                                       * the battle (battle_start), EVENT03 st03d, FS2 event15 npc 100..102 */
                            u->used = 0;
                    } else if (u->is_char) {
                        if (in->op == OP_CLEAR_SCENE) /* only 0x40de89 sets the flags; FIELD_UI (0x40e2bf: 0x438177 + 0x436777 + 0x43828e) keeps them,
                                                       * so a loaded battle save keeps its moved / acted flags (kit saves of events 3, 18, ...) */
                            u->moved = u->acted = 1;
                        unit_unstale(u);
                        unit_refresh(u, now);
                    }
                }
                g_unit_script_mode = gm_saved;
            }
            break;
        case OP_SPAWN:
            if (g->have_field) {
                snprintf(g->last_sprite, sizeof(g->last_sprite), "%s", in->strs[0]);
                field_spawn(f, in->strs[0], a[0], a[1] > 0 ? a[1] : 0, a[2] > 0 ? a[2] : 0);
            }
            break;
        case OP_PLACE:
            /* 0x40d64c: the shared body reuses the last LOADED sprite handle (0x4542f8), also after the units that
             * used it were freed (V1 P2: EVENT03 places 29 NPCs of one npc_03a spawn) */
            if (g->have_field && g->last_sprite[0])
                field_spawn(f, g->last_sprite, a[0], a[1] > 0 ? a[1] : 0, a[2] > 0 ? a[2] : 0);
            break;
        case OP_TELEPORT: {
            Unit *u = unit_of(g, a[0]);
            if (u) {
                u->x = a[1];
                u->y = a[2];
            }
            break;
        }
        case OP_REMOVE:
            if (g->have_field)
                field_remove(f, a[0]);
            break;
        case OP_ANIM: {
            Unit *u = unit_of(g, a[0]);
            if (!u || !u->apd)
                break;
            unit_unstale(u); /* a stale unit starts its anim in the race's current row */
            const char *nm = in->strs[0];
            int flags = APD_RUN | (a[1] ? APD_HFLIP : 0);
            if (nm[0] == '*') {
                nm++;
                flags |= APD_LOOP;
            }
            int ai = apd_find_anim(u->apd, nm);
            if (ai >= 0) {
                apd_play(&u->anim, u->apd, ai, flags, now);
                u->anim_base[0] = 0;
                u->hidden = 0;
                u->unanimated = 0;
            }
            break;
        }
        case OP_PATH: {
            Unit *u = unit_of(g, a[0]);
            if (u)
                unit_start_path(u, in->strs[0], in->strs[1], now);
            break;
        }
        case OP_WAIT_UNIT: {
            Unit *u = unit_of(g, a[0]);
            if (!u)
                break;
            if (unit_busy(u)) {
                g->wait = WAIT_UNIT;
                g->wait_unit = a[0];
                g->pc--; /* re-run when idle: then refresh */
            } else {
                unit_refresh(u, now);
            }
            break;
        }
        case OP_FACING: {
            Unit *u = unit_of(g, a[0]);
            if (u)
                unit_set_facing(u, a[1], now);
            break;
        }
        case OP_SPR_OFFSET: { /* 26 U x y (0x433a96): the sprite instance's screen position := (x, y) */
            Unit *u = unit_of(g, a[0]);
            if (u) {
                u->px_set = 1;
                u->px_x = a[1];
                u->px_y = a[2];
                u->px_tx = u->x;
                u->px_ty = u->y;
            }
            break;
        }
        case OP_COPY_POS: { /* 25 A B: B turns to face A */
            Unit *ua = unit_of(g, a[0]), *ub = unit_of(g, a[1]);
            if (ua && ub)
                face_toward(ua, ub, now);
            break;
        }
        case OP_SET_VARIANT: {
            Unit *u = unit_of(g, a[0]);
            if (u && in->nstrs) {
                if (u->is_char) {
                    unit_set_variant(f, u, in->strs[0][0], now);
                    field_row_set(u->race, in->strs[0][0]); /* 0x40cf31 frees the race's row and loads the new letter */
                    snprintf(g->last_sprite, sizeof(g->last_sprite), "%s", u->sprite); /* 0x40cee0: 0x4542f8 := the unit's row */
                    /* 0x40cf31: the handler frees the sprite and creates a new instance with no animation
                     * (vis 0, pattern 0xffff) until an ANIM / PATH / SET_SIDE starts one (V1 item 4) */
                    if (u->apd) {
                        u->unanimated = 1;
                        u->hidden = 1;
                    }
                    /* the sprite rows are cached per race (0x462b70[race]): SET_VARIANT frees the row, so the
                     * other units of the race keep a dangling row = invisible placeholder (V1 item 3) */
                    for (int k = 0; k < f->stage.nunits; k++) {
                        Unit *v = &f->stage.units[k];
                        if (v != u && v->used && v->is_char && v->race == u->race && v->apd && !v->hidden) {
                            v->stale_row = 1;
                            v->hidden = 1;
                        }
                    }
                } else if (u->race < 0) {
                    /* script sprite: CHAR_<race>? not known; ignore */
                }
            }
            break;
        }
        case OP_RELOAD_SPRITE: { /* 0x21 U (0x40cf22): the unit takes the last loaded row (0x4542f8, set by SET_VARIANT / op 13)
                                  * and gets a fresh instance without an animation, like SET_VARIANT (EVENT10 `21 91; 21 99`) */
            Unit *u = unit_of(g, a[0]);
            /* FS2 0x411390: an unknown unit id is created first (race 7 / mode 1 script record: EVENT00 `21 100`
             * makes the F.SMOKE / F.SWORD effect unit with Karen's CHAR_01C row); FS1 skips the op */
            if (!u && g->game == 2 && g->have_field && g->last_sprite[0])
                u = field_spawn(f, g->last_sprite, a[0], 0, 0);
            if (u && (u->is_char || UNIT_IS_PLACEHOLDER(u)) && g->last_sprite[0]) {
                Apd *ap = apd_get(g->last_sprite);
                if (ap) {
                    u->apd = ap;
                    snprintf(u->sprite, sizeof(u->sprite), "%s", g->last_sprite);
                    size_t n = strlen(u->sprite);
                    if (n > 0)
                        u->variant = (char)toupper((unsigned char)u->sprite[n - 1]);
                    u->stale_row = 0;
                    u->unanimated = 1;
                    u->hidden = 1;
                }
            }
            break;
        }
        case OP_SCROLL_TILE:
            if (g->have_field) {
                int wx, wy;
                map_tile_world(f->map, a[0], a[1], &wx, &wy);
                camera_center_world(g, wx, wy);
            }
            break;
        case OP_SCROLL_UNIT: {
            Unit *u = unit_of(g, a[0]);
            if (u) {
                int wx, wy;
                map_tile_world(f->map, u->x, u->y, &wx, &wy);
                camera_center_world(g, wx, wy);
            }
            break;
        }
        case OP_CAM_PAN:
            g->pan_dx = a[0];
            g->pan_dy = a[1];
            g->pan_period = a[4];
            g->pan_has_target = (a[2] || a[3]) && g->have_field;
            if (g->pan_has_target)
                map_tile_world(f->map, a[2], a[3], &g->pan_tx, &g->pan_ty);
            g->pan_prev_d2 = 0;
            g->pan_last = now;
            break;
        case OP_WAIT_PAN: /* 0x40de6c / FS2 0x412462 rewind while the pan runs and then still yield one frame */
            g->wait = g->pan_period ? WAIT_PAN : WAIT_FRAME;
            break;
        case OP_GOTO:
            jump(g, in->strs[0]);
            break;
        case OP_CALL:
            if (g->sp < 8)
                g->stack[g->sp++] = g->pc;
            jump(g, in->strs[0]);
            break;
        case OP_RETURN:
            if (g->sp > 0)
                g->pc = g->stack[--g->sp];
            break;
        case OP_IF_EQ:
            if (g->flag_eq == (a[0] != 0))
                jump(g, in->strs[0]);
            break;
        case OP_IF_LT:
            if (g->flag_lt == (a[0] != 0))
                jump(g, in->strs[0]);
            break;
        case OP_VAR_SET:
        case OP_VAR_ADD:
        case OP_VAR_SUB:
        case OP_VAR_CMP: {
            int vi = var_index(a[0]);
            if (vi < 0)
                break;
            int val = a[1];
            if (in->op == OP_VAR_SET)
                g->vars[vi] = (int16_t)val;
            else if (in->op == OP_VAR_ADD)
                g->vars[vi] = (int16_t)(g->vars[vi] + val);
            else if (in->op == OP_VAR_SUB)
                g->vars[vi] = (int16_t)(g->vars[vi] - val);
            else {
                g->flag_eq = g->vars[vi] == val;
                g->flag_lt = g->vars[vi] < val;
            }
            break;
        }
        case OP_VARS_CLEAR:
            memset(g->vars, 0, sizeof(g->vars));
            break;
        case OP_PICTURE: {
            titlecard_clear(g);
            g->blank = 0;
            SDL_FreeSurface(g->picture);
            SDL_FreeSurface(g->picture_raw);
            g->picture = g->picture_raw = NULL;
            char path[64];
            snprintf(path, sizeof(path), "BMP/%s.BMP", in->strs[0]);
            SDL_Surface *raw = video_load_bmp(path);
            if (raw) {
                g->picture = video_to_argb(raw, -1);
                SDL_SetSurfaceBlendMode(g->picture, SDL_BLENDMODE_NONE);
                if (g->game == 2 && raw->format->palette) {
                    g->picture_raw = raw;
                    palsurf_init(&g->picture_ps, raw);
                } else {
                    SDL_FreeSurface(raw);
                }
                /* FS1 0x40e460 (0x4087e6(pal, 0xa, 0xec, I)) / FS2 0x4129d9 (0x408df0): the picture's palette is faded in
                 * from the palette on screen, not from black: black after a FADE_OUT, white after FS2 SYS 22 0, no
                 * visible fade when the same picture comes back (FS2 event00 begin, event03 next), and FS1 EVENT26's
                 * `PICTURE v_ed3_bg 16; FADE_OUT 16` fades the lit picture out over 2 s */
                if (g->game == 2)
                    g->brightness = 256;
                start_fade(g, 256, a[0], now);
            }
            break;
        }
        case OP_PICTURE_END:
            titlecard_clear(g);
            /* FS2 0x4129fd: 0x43ff90(1) shows the body and shadow sprite of every unit again (a unit hidden by
             * SYS 15 reappears; V1 item 5, EVENT01 `gohome` unit 14 after the vis00a picture) */
            if (g->have_field) /* FS1 0x40e484 does the same through 0x438251(1) (EVENT14 STAFF_ROLL 2 .. PICTURE_END) */
                for (int k = 0; k < f->stage.nunits; k++) {
                    Unit *u = &f->stage.units[k];
                    if (u->used && u->apd && u->state != ST_HIDDEN && u->state != ST_9)
                        u->hidden = 0;
                }
            if (g->no_map) /* EVENT99 gameover: the picture stays on screen up to the click (the next PICTURE replaces it) */
                break;
            SDL_FreeSurface(g->picture);
            SDL_FreeSurface(g->picture_raw);
            g->picture = g->picture_raw = NULL;
            break;
        case OP_PARTY_SELECT: { /* 31: really the SHOP (docs/engine/system-ui.md 5.1) */
            int items[SCRIPT_MAX_ARGS], n = 0;
            for (int k = 0; k < in->nargs && in->args[k] > 0; k++)
                items[n++] = in->args[k];
            if (g->autoplay) {
                autoplay_shop(g, items, n); /* harness: buy the best affordable gear (src/autoplay_shop.c) */
                break;
            }
            game_open_ui(g, UIK_SHOP, items, n);
            g->wait = WAIT_UI;
            return;
        }
        case OP_STAFF_ROLL: /* 34 n: hard-coded picture sequences (docs/engine/scenes.md) */
            /* 0x40e4cf / FS2 0x43ff90(0): body and shadow sprites of every unit are hidden (V1 T4) */
            if (g->have_field)
                for (int k = 0; k < f->stage.nunits; k++)
                    if (f->stage.units[k].used && f->stage.units[k].apd)
                        f->stage.units[k].hidden = 1;
            g->scene = scene_open(g->game, a[0]);
            if (g->scene) {
                g->scene_t0 = now;
                g->wait = WAIT_SCENE;
                return;
            }
            break;
        case OP_16: /* 16 item count: add to the party (0x436a43) */
            game_inventory_add(g, a[0], a[1]);
            break;
        case OP_17: /* 17 item count: take from the stock (FS1 0x436b89, FS2 0x43e7ea; unused in the data) */
            game_inventory_remove(g, a[0], a[1]);
            break;
        case OP_RESET:
            g->reset_flag = 1;
            memset(g->vars, 0, sizeof(g->vars));
            /* FS1 0x40dcaf: the turn counter 0x45cf90 := 0 as well, so the save made after the ending (SYS 47, "Stage 26")
             * does not carry stage 25's last turn into the hidden chapter's first battle */
            if (g->game == 1)
                g->battle.turn = 0;
            /* FS1 0x40dc68: every record of slots 10..49 (0x463d18..0x465078) is freed (0x437f1c) */
            for (int k = PARTY_SLOTS; g->game == 1 && g->have_field && k < BATTLE_SLOTS && k < f->stage.nunits; k++) {
                if (g_trace && f->stage.units[k].used)
                    fprintf(stderr, "[%6u] RESET frees slot %d (id %d)\n", now, k, f->stage.units[k].id);
                f->stage.units[k].used = 0;
            }
            break;
        case OP_AUTOSAVE:
            /* 0x40db7a does the same per-unit refill as 1D (HP := max, MP := max / 2, state := 0, flags cleared)
             * before SaveGame(30): the AUTOSAVE;END battle entries show half MP in the first player phase (V1 D6) */
            refill_units(g);
            g->battle.turn = 1; /* the exe's turn counter is 0 at the battle-start autosave (V1 P8) */
            game_save(g, 30);
            fs2_test_battle_save(g);
            /* FS2 battle intro scenes without op 1D (EVENT05/11/15/17 `OBJECTIVE; AUTOSAVE; END`): the END
             * after the autosave enters the field battle instead of returning to the town hub */
            /* FS1 EVENT25/50 `... AUTOSAVE; END` behave alike: END restores the mode the script was started
             * from (0x40e57d: [0x454294] -> [0x45de6c]) = the field battle (V1 D6) */
            if (g->chain && g->have_field && !g->resume_battle) {
                g->resume_battle = 1;
                /* FS1: the script's camera stays (V1 D6); FS2: the battle start centres on the first unit (V1 FS2 a11 traced:
                 * the original shows the camera of unit slot 0, [0,208], not the CAM_PAN view of the scene, [176,200]) */
                g->keep_camera = g->game == 1;
            }
            break;
        case OP_PLAYER_PHASE:
            /* 0x40daca: refill, reset flags, start the battle */
            refill_units(g);
            if (!g->chain || !g->have_field) {
                g->finished = 1;
                snprintf(g->status, sizeof(g->status), "PLAYER_PHASE (battle starts)");
                return;
            }
            g->battle.turn = 1; /* counter 0 in the autosave, not the previous battle's (V1 P8) */
            game_save(g, 30); /* 1D autosaves to slot 30 */
            {   /* test aid FARLAND_STOP_AT_BATTLE=N: quit right after the autosave of the Nth battle start (V2 save injection) */
                static int battles_seen;
                const char *sb = SDL_getenv("FARLAND_STOP_AT_BATTLE");
                if (sb && ++battles_seen == atoi(sb)) {
                    SDL_Event qe = {0};
                    qe.type = SDL_QUIT;
                    SDL_PushEvent(&qe);
                }
            }
            fs2_test_battle_save(g);
            g->resume_battle = 0; /* an FS2 AUTOSAVE before 1D must not restart the battle at a later END */
            g->keep_camera = 0;
            g->from_1d = 1;
            unstale_all(g);
            g->mode = 1;
            battle_start(g, now);
            return;
        case OP_END:
        case OP_END24:
            field_rows_clear(0); /* 0x40e603 frees every cached race row before the reload-all */
            if (g->game_over) {
                /* V2 (original traced, docs/archive/verify/v2-scripted-defeats.md): after `gameover:` (SYS 20 episode := 0, then END)
                 * the original shows the title's load dialog, it does not go on to the town hub / the next event */
                g->game_over = 0;
                g->finished = 1;
                snprintf(g->status, sizeof(g->status), "GAME OVER (title)");
                return;
            }
            if (g->resume_battle && g->have_field) {
                g->resume_battle = 0;
                unstale_all(g);
                g->mode = 1;
                SDL_FillRect(g->ui, NULL, 0);
                game_clear_faces(g);
                g->cur_face = 0;
                battle_start(g, now);
                return;
            }
            if (g->hook_return) {
                /* battle hook finished: back to the battle (24 resumes the
                 * postponed attack; our pipeline does that in any case) */
                g->hook_return = 0;
                if (g->hook_script) { /* `in` points into the hook's script: return without using it */
                    script_free(g->script);
                    g->script = g->hook_script;
                    g->pc = g->hook_pc;
                    g->hook_script = NULL;
                }
                g->mode = 1;
                SDL_FillRect(g->ui, NULL, 0);
                game_clear_faces(g);
                g->cur_face = 0;
                return;
            }
            if (g->chain && g->game == 2 && !g->reset_flag && g->event_no != 99) {
                /* FS2 location scenes end with a bare END: back to the town hub
                 * of the current episode (docs/engine/fs2.md) */
                if (game_run_event(g, g->event_no, "town") == 0 || game_run_event(g, 0, "town") == 0)
                    return;
            }
            if (g->chain && g->reset_flag) {
                int next = g->event_no + 1;
                fprintf(stderr, "event %d complete -> event %d begin\n", g->event_no, next);
                if (game_run_event(g, next, "begin") == 0)
                    return;
            }
            g->finished = 1;
            snprintf(g->status, sizeof(g->status), g->reset_flag ? "END (next event)" : "END");
            return;
        default:
            if (g->game == 2)
                fs2_op(g, in, now);
            break;
        }
    }
}

void game_click(Game *g)
{
    if (g->wait == WAIT_CLICK) {
        g->wait = WAIT_NONE;
        g->hg_timed = 0;
        g->say_fresh = 1;
    }
    /* FS2 opening: any key or click ends it at once (window proc 0x4563a0 sets the scene-abort flag 0x477114 = 2) */
    if (g->wait == WAIT_SCENE && g->game == 2 && scene_number(g->scene) == 0)
        scene_skip_to_end(g->scene);
}

int game_save(Game *g, int slot)
{
    static SaveGame s;
    memset(&s, 0, sizeof(s));
    s.event = (uint16_t)g->event_no;
    s.turn = (uint16_t)(g->battle.turn > 0 ? g->battle.turn - 1 : 0);
    for (int k = 0; k < SAVE_NUM_VARS && k < 26; k++)
        s.vars[k] = g->vars[k];
    s.bgm = (int16_t)g->bgm;
    s.gold = g->gold;
    for (int k = 0; k < SAVE_INV_SLOTS && k < 80; k++) {
        s.inv_item[k] = g->inv[k].item;
        s.inv_count[k] = g->inv[k].count;
    }
    if (g->have_field)
        for (int k = 0; k < 50; k++)
            s.units[k] = g->field.stage.units[k];
    if (g->game == 2)
        fs2_save_state(g, &s); /* FS2 header: episode, stage / hub marker, town block */
    int r = save_write(slot, &s);
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "save slot %d: %s\n", slot, r == 0 ? "ok" : "failed");
    return r;
}

static int g_quick_save;
void game_set_quick_save(int on) { g_quick_save = on != 0; }

int game_quick_key(Game *g, int key)
{
    if (!g_quick_save || (key != SDLK_F6 && key != SDLK_F9))
        return 0;
    if (key == SDLK_F6) {
        if (game_save(g, SAVE_SLOT_QUICK) == 0)
            audio_play_sfx("WAVE/FIND.WAV"); /* the save dialog's "saved" sound */
    } else
        game_load(g, SAVE_SLOT_QUICK); /* no QUICK.DAT yet: does nothing (save_read fails before any change) */
    return 1;
}

/* A load or a new game from inside a running battle / scene (F1, menu): start from the same clean state as at the title.
 * Without this the Restart script's LOAD_MAP took the `have_field` branch, which only swaps the map, and the
 * restored unit records (apd = NULL) never got their sprites: every unit was invisible until it acted (item 6). */
static void leave_scene(Game *g)
{
    field_free(&g->field);
    memset(&g->field, 0, sizeof(g->field));
    g->have_field = 0;
    memset(&g->battle, 0, sizeof(g->battle));
    g->mode = 0;
    SDL_FillRect(g->ui, NULL, 0);
    g->titlecard = 0;
    game_clear_faces(g);
    g->cur_face = 0;
    g->hook_return = 0;
    SDL_FreeSurface(g->picture);
    SDL_FreeSurface(g->picture_raw);
    g->picture = g->picture_raw = NULL;
}

int game_load(Game *g, int slot)
{
    static SaveGame s;
    if (save_read(slot, &s) != 0)
        return -1;
    if (g->have_field)
        leave_scene(g);
    if (g->scene) { /* a story sequence of the game left behind (FS2's new game opens one at once) does not outlive the load */
        scene_free(g->scene);
        g->scene = NULL;
    }
    memset(g->vars, 0, sizeof(g->vars));
    for (int k = 0; k < SAVE_NUM_VARS && k < 26; k++)
        g->vars[k] = s.vars[k];
    g->gold = s.gold;
    g->bgm = s.bgm;
    for (int k = 0; k < SAVE_INV_SLOTS && k < 80; k++) {
        g->inv[k].item = s.inv_item[k];
        g->inv[k].count = s.inv_count[k];
    }
    g->battle.turn = s.turn + 1;
    /* FS2 town-hub save (stage -1): back to the hub through EVENT00 `restart` -> `town` (0x4447f4..0x444826) */
    int hub = g->game == 2 && s.fs2 && s.stage < 0;
    if (g->game == 2 && s.fs2)
        fs2_load_state(g, &s);
    /* slots 30/31 and saves made during the player phase resume the battle
     * after the Restart script (FS.EXE: LoadGame returns to the field UI) */
    g->resume_battle = !hub;
    g->resume_turn = hub ? 0 : s.turn; /* a hub save carries the previous battle's turn; a new battle starts at 0 (V1 FS2 C3) */
    /* units: restored into the table; sprites are rebuilt by the scene the
     * Restart script loads (LOAD_MAP / CLEAR_SCENE refresh them) */
    if (!g->have_field) {
        memset(&g->field, 0, sizeof(g->field));
        stage_clear(&g->field.stage);
        g->field.script_mode = 1;
    }
    for (int k = 0; k < 50; k++) {
        Unit *u = &g->field.stage.units[k];
        *u = s.units[k];
        u->apd = NULL;
        u->anim.apd = NULL;
        u->anim.anim = -1;
        u->moving = 0;
        u->is_char = u->used && u->race >= 0 && !UNIT_IS_PLACEHOLDER(u);
    }
    if (hub) {
        if (game_run_event(g, 0, "Restart") != 0)
            return -1;
    } else if (game_run_event(g, s.event, "Restart") != 0 && game_run_event(g, s.event, "begin") != 0)
        return -1;
    if (s.bgm > 0)
        audio_play_bgm(s.bgm, game_bgm_loops(g, s.bgm));
    return 0;
}

int game_hook(Game *g, const char *label)
{
    if (!g->script)
        return 0;
    int pc = script_find_label(g->script, label);
    if (pc < 0)
        return 0;
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "battle hook %s (event %d)\n", label, g->event_no);
    g->pc = pc;
    g->sp = 0;
    g->wait = WAIT_NONE;
    g->finished = 0;
    g->hook_return = 1;
    g->mode = 0;
    return 1;
}

/* the same with a label of EVENT`no`; the END of the hook puts the battle's script back */
int game_hook_event(Game *g, int no, const char *label)
{
    if (no == g->event_no)
        return game_hook(g, label);
    Script *own = g->script, *s = own && !g->hook_script ? script_load(no, g->game) : NULL;
    int pc = g->pc;
    if (!s)
        return 0;
    g->script = s;
    if (!game_hook(g, label)) {
        g->script = own;
        script_free(s);
        return 0;
    }
    g->hook_script = own;
    g->hook_pc = pc;
    return 1;
}

/* AddItem (FS1 0x436a43, FS2 0x43e6a1; op 16 passes unit slot 0). Equipment (ITEM class 0..2): ONE copy into the first free word of the
 * unit's pack, whatever the count. Anything else: the stack of the item, else a free inventory slot; when the stack would pass its cap
 * (FS1 99, FS2 9999) nothing is added. Returns 1 when the item was stored, 0 when it did not fit (a chest stays, FS2 give says so). */
int game_inventory_add_to(Game *g, Unit *u, int item, int count)
{
    if (item <= 0 || count <= 0)
        return 0;
    if (item_w(item, 0x2E) < 3) {
        if (!u || !u->used)
            return 0;
        for (int k = 0; k < 4; k++)
            if (u->pack[k] == 0) {
                u->pack[k] = (int16_t)item;
                return 1;
            }
        return 0;
    }
    int slot = -1;
    for (int k = 0; k < 80 && slot < 0; k++)
        if (g->inv[k].item == item && g->inv[k].count > 0)
            slot = k;
    for (int k = 0; k < 80 && slot < 0; k++)
        if (g->inv[k].count <= 0)
            slot = k;
    const int cap = g->game == 2 ? 9999 : 99; /* FS1 0x436b4e, FS2 0x43e7ac */
    if (slot < 0)
        return 0;
    int have = g->inv[slot].count > 0 ? g->inv[slot].count : 0;
    if (have + count > cap)
        return 0;
    g->inv[slot].item = (int16_t)item;
    g->inv[slot].count = (int16_t)(have + count);
    return 1;
}

int game_inventory_add(Game *g, int item, int count)
{
    /* the table outlives the map: FS2 op 16 in the town fills slot 0 too (traced) */
    return game_inventory_add_to(g, &g->field.stage.units[0], item, count);
}

/* FS1 0x436b89 / FS2 0x43e7ea: equipment (class 0-2) is never taken; the first stack of the item loses `count`
 * (emptied at <= 0). The exe refuses when count + stack would pass the stack cap, as if adding (kept as the original) */
void game_inventory_remove(Game *g, int item, int count)
{
    if (item <= 0 || item_w(item, 0x2E) < 3)
        return;
    const int cap = g->game == 2 ? 9999 : 99;
    for (int k = 0; k < 80; k++)
        if (g->inv[k].item == item) {
            if (g->inv[k].count + count > cap)
                return;
            g->inv[k].count = (int16_t)(g->inv[k].count - count);
            if (g->inv[k].count <= 0)
                g->inv[k].item = g->inv[k].count = 0;
            return;
        }
}

/* An item used in battle (FS1 0x4170f3, FS2 0x41e2f6) goes through RemoveItem(item, 1), cap test included: a full stack (FS1 99, FS2
 * 9999) is not used up. This is the well-known FS1 cheat 道具無限 (buy an item up to 99), kept as the original. */
void game_inventory_take(Game *g, int item)
{
    game_inventory_remove(g, item, 1);
}

void game_open_ui(Game *g, int kind, const int *items, int n)
{
    if (g->ui_screen)
        return;
    switch (kind) {
    case UIK_SHOP:
        g->ui_screen = ui_shop_open(g, items, n);
        break;
    case UIK_ROSTER:
        g->ui_screen = ui_roster_open(g);
        break;
    case UIK_SAVE:
        g->ui_screen = ui_slots_open(g, 1);
        break;
    case UIK_BGM:
        g->ui_screen = ui_list_open(g, 0);
        break;
    case UIK_EPISODE:
        g->ui_screen = ui_list_open(g, 1);
        break;
    default:
        g->ui_screen = ui_slots_open(g, 0);
        break;
    }
    g->ui_kind = kind;
}

void game_open_unit_info(Game *g, Unit *u)
{
    if (g->ui_screen)
        return;
    g->ui_screen = ui_unit_open(g, u);
    g->ui_kind = UIK_UNIT;
}

static int new_run(Game *g, int ev, const char *label, int keep_inv)
{
    if (g->have_field)
        leave_scene(g);
    memset(&g->field, 0, sizeof(g->field));
    g->have_field = 0;
    g->resume_battle = 0;
    g->resume_turn = 0;
    if (!keep_inv)
        memset(g->inv, 0, sizeof(g->inv));
    memset(g->vars, 0, sizeof(g->vars));
    g->gold = 200;
    g->mode = 0;
    g->picture = NULL;
    if (g->game == 2)
        fs2_new_game(g);
    return game_run_event(g, ev, label);
}

/* New game (FS1 0x43c5d5, FS2 0x44462b: the load dialog's 重新開始): the unit table is cleared and gold := 200, but the item stock is
 * left as it is, so the items of a game loaded before carry over (the FS1 cheat 傳送道具, kept as the original). */
int game_new(Game *g)
{
    return new_run(g, g->game == 2 ? 0 : 1, "begin", 1);
}

int game_start_episode(Game *g, int ep)
{
    return new_run(g, ep, "fraud", 0);
}

static void ui_finished(Game *g, int r)
{
    int kind = g->ui_kind;
    ui_close(g->ui_screen);
    g->ui_screen = NULL;
    if (kind == UIK_SHOP && g->wait == WAIT_UI)
        g->wait = WAIT_NONE;
    if (kind == UIK_SAVE && g->sys47_save && g->wait == WAIT_UI) {
        g->wait = WAIT_NONE;
        g->sys47_save = 2; /* run() shows the closing message */
    }
    if (kind == UIK_ROSTER && r > 0 && g->mode == 1 && g->have_field && r <= MAX_UNITS)
        battle_select_unit(g, &g->field.stage.units[r - 1]);
    if (kind == UIK_LOAD && r >= 0)
        game_load(g, r);
    else if (kind == UIK_LOAD && r == -2) /* 重新開始 starts a new game from F1 too: LoadGame runs it itself (FS1 0x43c5d5, FS2 0x44462b) */
        game_new(g);
    if (kind == UIK_EPISODE) {
        /* 0x429920: > 0 starts that episode (no title / load dialog), 0 = Cancel falls through to the title */
        if (r > 0) {
            SDL_FreeSurface(g->picture);
            g->picture = NULL;
            if (game_start_episode(g, r) != 0)
                g->quit_request = 1;
        } else if (r < 0) /* the close box: the original returns 0 from WinMain (0x429932) */
            g->quit_request = 1;
        else
            game_open_ui(g, UIK_TITLE, NULL, 0);
    }
    if (kind == UIK_TITLE) {
        SDL_FreeSurface(g->picture);
        g->picture = NULL;
        if (r >= 0) {
            if (game_load(g, r) != 0)
                game_new(g);
        } else if (r == -2)
            game_new(g);
        else
            g->quit_request = 1;
    }
}

void game_update(Game *g, Uint32 now)
{
    if (g->ui_screen) {
        int r = 0;
        ui_update(g->ui_screen, g, now);
        if (ui_done(g->ui_screen, &r))
            ui_finished(g, r);
        return; /* modal: the game is paused */
    }
    /* (1) fade */
    palfx_tick(now);
    if (g->brightness != g->fade_to) {
        Uint32 el = now - g->fade_start;
        if (!g->fade_ms || el >= g->fade_ms)
            g->brightness = g->fade_to;
        else
            g->brightness = g->fade_from + (int)((long)(g->fade_to - g->fade_from) * (long)el / (long)g->fade_ms);
    }
    /* (2) camera pan */
    if (g->pan_period && g->have_field) {
        /* FS1 0x40c3d2..0x40c59a (FS2 the same): a step once now > last + period, then last := now; the target test
         * measures the centre before this step and stops once it grows. The original runs this from a PeekMessage busy
         * loop (0x421d3c, no sleep, 1 ms timeGetTime), so a step comes every period + 1 ms; the port's 60 Hz update takes
         * the steps that fell due since the last frame */
        while (g->pan_period && (Sint32)(now - (g->pan_last + (Uint32)g->pan_period)) > 0) {
            int ox = g->field.scroll_x, oy = g->field.scroll_y;
            g->field.scroll_x += g->pan_dx;
            g->field.scroll_y += g->pan_dy;
            map_clamp_scroll(g->field.map, &g->field.scroll_x, &g->field.scroll_y);
            g->pan_last += (Uint32)g->pan_period + 1;
            if (g->field.scroll_x == ox && g->field.scroll_y == oy)
                g->pan_period = 0;
            else if (g->pan_has_target) {
                long cx = ox + SCREEN_W / 2 - g->pan_tx;
                long cy = oy + SCREEN_H / 2 - g->pan_ty;
                long d2 = cx * cx + cy * cy;
                if (g->pan_prev_d2 && d2 > g->pan_prev_d2) {
                    g->pan_period = 0;
                    /* FS2 0x410904..0x410916: the stop puts the camera back on the centre before this step (FS1 keeps it;
                     * traced: event03 outfield@8939 ends at scroll 48,239 in the original) */
                    if (g->game == 2) {
                        g->field.scroll_x = ox;
                        g->field.scroll_y = oy;
                    }
                }
                g->pan_prev_d2 = d2;
            }
        }
    }
    g_unit_script_mode = g->mode == 0;
    if (g->have_field)
        field_update(&g->field, now);

    if (g->game == 2 && fs2_town_active(g)) {
        fs2_town_update(g, now);
        return;
    }
    if (g->mode == 1) {
        battle_update(g, now);
        if (g->battle.state == BS_DONE) {
            int won = g->battle.result > 0;
            fprintf(stderr, "battle %s after %d turns\n", won ? "won" : "lost", g->battle.turn);
            g->mode = 0;
            field_hl_clear(&g->field);
            g->field.cursor_on = 0;
            g->field.script_mode = 1;
            if (won) {
                game_run_event(g, g->event_no, "complete");
            } else {
                /* FS1 0x40c0f0(0x63, "GAMEOVER"); FS2 0x403214 pushes event 0 (EVENT00 `gameover:`,
                 * labels compared with lstrcmpiA; FS2's EVENT99 is the town hub and has no such label) */
                g->game_over = 1;
                game_run_event(g, g->game == 2 ? 0 : 99, "GAMEOVER");
            }
        }
        return;
    }

    /* BGM fade timer (WM_TIMER ticks every bgm_fade_iv ms, 1/32 of the range each) */
    if (g->bgm_fade_on) {
        Uint32 k = (now - g->bgm_fade_t0) / g->bgm_fade_iv;
        if (g->fast || k >= 32) {
            g->bgm_fade_on = 0;
            g->bgm_fade_cur = g->bgm_fade_to;
        } else {
            g->bgm_fade_cur = g->bgm_fade_from + (g->bgm_fade_to - g->bgm_fade_from) * (float)k / 32.f;
        }
        audio_set_bgm_fade(g->bgm_fade_cur);
    }

    /* (3) Ctrl fast-forward / autoplay */
    if (g->wait == WAIT_CLICK) {
        if (g->fast || (g->hg_timed && (Sint32)(now - g->hg_until) >= 0))
            game_click(g);
        else if (g->autoplay && !g->hg_timed && now - g->click_since > (Uint32)(audio_voice_playing() ? (g->game == 2 ? 1500 : 2500) : 800))
            game_click(g);
    }
    /* (4) waits */
    switch (g->wait) {
    case WAIT_TIME:
        if (g->fast || (Sint32)(now - g->wait_until) >= 0)
            g->wait = WAIT_NONE;
        break;
    case WAIT_FRAME:
        g->wait = WAIT_NONE;
        break;
    case WAIT_FX:
        if (g->game == 2 ? !palfx_busy() : (g->brightness == g->fade_to && !palfx_busy()))
            g->wait = WAIT_NONE;
        break;
    case WAIT_UNIT: {
        Unit *u = unit_of(g, g->wait_unit);
        if (!u || !unit_busy(u))
            g->wait = WAIT_NONE; /* the op re-runs and refreshes */
        break;
    }
    case WAIT_PAN:
        if (!g->pan_period)
            g->wait = WAIT_FRAME; /* the re-run op finds the pan done and yields once more */
        break;
    case WAIT_SCENE:
        if (g->fast)
            scene_skip_to_end(g->scene);
        if (scene_draw(g->scene, NULL, now - g->scene_t0)) {
            if (g->game == 1) {
                /* the scene leaves its last frame on the screen with its palette lit until PICTURE_END (every FS1 STAFF_ROLL
                 * has one): a following FADE_OUT fades that picture over the full 128 * v ms (EVENT26 `STAFF_ROLL 5/6; ..
                 * FADE_OUT 8`: the original shows 1.2 s per fade), and lines said over it are seen with it (EVENT18
                 * `STAFF_ROLL 10; WAIT 1000; .. SAY` = the family portrait, EVENT14 `STAFF_ROLL 2`, EVENT15 `STAFF_ROLL 4;
                 * HOURGLASS`: the port kept the brightness of the FADE_OUT before the scene, 0, and showed black) */
                SDL_Surface *last = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
                if (last) {
                    scene_draw(g->scene, last, now - g->scene_t0);
                    SDL_FreeSurface(g->picture);
                    SDL_FreeSurface(g->picture_raw);
                    g->picture = last;
                    g->picture_raw = NULL;
                    SDL_SetSurfaceBlendMode(g->picture, SDL_BLENDMODE_NONE);
                    g->brightness = g->fade_to = 256;
                }
            }
            scene_free(g->scene);
            g->scene = NULL;
            g->wait = WAIT_NONE;
        }
        break;
    default:
        break;
    }
    if (g->script && !g->finished && g->wait == WAIT_NONE)
        run(g, now);
}

/* FS2: the UI layer (window frames, text: palette range 0x10..0x20) through the palette state */
static void blit_ui_graded(Game *g, SDL_Surface *dst)
{
    uint8_t lut[3][256];
    int ident = 1;
    for (int ch = 0; ch < 3; ch++)
        for (int c = 0; c < 256; c++) {
            lut[ch][c] = (uint8_t)palfx_ch(0x18, ch, c);
            ident &= lut[ch][c] == c;
        }
    if (ident) {
        SDL_BlitSurface(g->ui, NULL, dst, NULL);
        return;
    }
    if (!g->ui_tmp)
        g->ui_tmp = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!g->ui_tmp)
        return;
    for (int y = 0; y < SCREEN_H; y++) {
        const Uint32 *sp = (const Uint32 *)((const Uint8 *)g->ui->pixels + (size_t)y * g->ui->pitch);
        Uint32 *dp = (Uint32 *)((Uint8 *)g->ui_tmp->pixels + (size_t)y * g->ui_tmp->pitch);
        for (int x = 0; x < SCREEN_W; x++) {
            Uint32 v = sp[x];
            dp[x] = (v & 0xFF000000u) | ((Uint32)lut[0][(v >> 16) & 255] << 16) | ((Uint32)lut[1][(v >> 8) & 255] << 8) |
                    lut[2][v & 255];
        }
    }
    SDL_SetSurfaceBlendMode(g->ui_tmp, SDL_BLENDMODE_BLEND);
    SDL_BlitSurface(g->ui_tmp, NULL, dst, NULL);
}

void game_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    int shaken = 0, shake_sx = 0, shake_sy = 0;
    if (g->scene) {
        scene_draw(g->scene, dst, now - g->scene_t0);
        return;
    }
    palfx_tick(now);
    SDL_FillRect(dst, NULL, 0xFF000000);
    if (g->blank) {
        /* SYS 21 / 24 / 30: the screen was filled with one palette entry (0x408fd3), shown through its current value */
        Uint32 c = 0xFF000000u;
        if (g->game == 2 && g->blank_idx >= 10) {
            int v = 0x10; /* the UI palette colour 16 (COL_SHADOW 0x101010) */
            c |= ((Uint32)palfx_ch(g->blank_idx, 0, v) << 16) | ((Uint32)palfx_ch(g->blank_idx, 1, v) << 8) |
                 (Uint32)palfx_ch(g->blank_idx, 2, v);
        }
        SDL_FillRect(dst, NULL, c);
    } else if (g->picture) {
        if (g->picture_raw && palsurf_apply(&g->picture_ps, g->picture_raw, &PALSPEC_PICTURE)) {
            video_bake_argb(g->picture, g->picture_raw, -1);
            SDL_SetSurfaceBlendMode(g->picture, SDL_BLENDMODE_NONE);
        }
        SDL_Rect d = {(SCREEN_W - g->picture->w) / 2, (SCREEN_H - g->picture->h) / 2, 0, 0};
        SDL_BlitSurface(g->picture, NULL, dst, &d);
    } else if (g->have_field) {
        /* FS2 SYS 23 (0x4222b1..0x4225ca): each frame scrolls by x rand(I + 1) - I / 2, y rand(2I + 1) - I, kept inside
         * the map, and the scroll comes back after the frame (EVENT07 / EVENT16 earthquakes) */
        if (g->game == 2 && g->shake > 0 && g->field.map) {
            shake_sx = g->field.scroll_x;
            shake_sy = g->field.scroll_y;
            shaken = 1;
            g->field.scroll_x += rand() % (g->shake + 1) - g->shake / 2;
            g->field.scroll_y += rand() % (2 * g->shake + 1) - g->shake;
            map_clamp_scroll(g->field.map, &g->field.scroll_x, &g->field.scroll_y);
        }
        field_set_fx_hook(g->mode == 1 && !g->blank ? battle_fx_hook : NULL, g);
        field_draw(&g->field, dst, now);
        field_set_fx_hook(NULL, NULL);
    }
    if (g->mode == 1 && !g->blank && g->have_field)
        battle_draw(g, dst, now);
    if (shaken) {
        g->field.scroll_x = shake_sx;
        g->field.scroll_y = shake_sy;
    }
    if (g->game == 2 && !g->blank && fs2_town_active(g))
        fs2_town_draw(g, dst, now);
    if (ui_graded(g))
        blit_ui_graded(g, dst);
    else
        SDL_BlitSurface(g->ui, NULL, dst, NULL);
    for (int i = 0; i < 2; i++) {
        if (!g->face[i].argb)
            continue;
        if (palsurf_apply(&g->face[i].ps, g->face[i].raw, &PALSPEC_CHAR)) {
            video_bake_argb(g->face[i].argb, g->face[i].raw, 255);
            SDL_SetSurfaceBlendMode(g->face[i].argb, SDL_BLENDMODE_BLEND);
        }
        SDL_Surface *p = g->face[i].argb;
        SDL_Rect src = {0, 0, p->w, p->h > 16 ? p->h - 16 : p->h}; /* top 176 rows */
        SDL_Rect d = {g->face[i].x, g->face[i].y, 0, 0};
        SDL_BlitSurface(p, &src, dst, &d);
    }
    if (g->ui_screen)
        ui_draw(g->ui_screen, g, dst, now);
}
