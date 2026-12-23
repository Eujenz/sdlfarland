/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* State trace (--trace FILE): one JSON object per line whenever the observable game state changes, same field names
 * and units as tools/origtrace (which reads the original game's memory).  Schema: docs/testing/state-trace.md. */
#include "trace.h"
#include "u8file.h"
#include "scenes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battle.h"
#include "bui.h"
#include "fs2.h"
#include "game.h"
#include "palfx.h"
#include "apd.h"
#include "cursors.h"
#include "video.h"

static FILE *g_tf;
static char *g_prev;
int g_trace_step; /* test aid (V3-V5): number of the running scripted test step, 0 = none */
static Uint32 g_t0, g_last;
static int g_t0_set;
static int g_ev_cur = -1;
static Uint32 g_ev_t0;
static uint8_t g_pal_prev[256 * 3];
static int g_pal_have;

typedef struct {
    char *p;
    size_t n, cap;
} Sb;

static void sb_add(Sb *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    for (;;) {
        int w = vsnprintf(s->p + s->n, s->cap - s->n, fmt, ap);
        va_end(ap);
        if (w >= 0 && (size_t)w < s->cap - s->n) {
            s->n += (size_t)w;
            return;
        }
        s->cap *= 2;
        s->p = realloc(s->p, s->cap);
        va_start(ap, fmt);
    }
}

static void sb_str(Sb *s, const char *t)
{
    sb_add(s, "\"");
    for (; *t; t++) {
        unsigned char c = (unsigned char)*t;
        if (c == '"' || c == '\\')
            sb_add(s, "\\%c", c);
        else if (c < 0x20)
            sb_add(s, " ");
        else if (c >= 0x80)
            sb_add(s, "\\u%04x", c); /* raw (Big5) bytes as latin-1 code points; decoded by the Python tools */
        else
            sb_add(s, "%c", c);
    }
    sb_add(s, "\"");
}

int trace_open(const char *path)
{
    g_tf = u8_fopen(path, "wb");
    return g_tf ? 0 : -1;
}

void trace_close(void)
{
    if (g_tf)
        fclose(g_tf);
    g_tf = NULL;
    free(g_prev);
    g_prev = NULL;
}

/* script position = the next op to run (the original's pointer; a click wait has already stepped past its op) */
static const Inst *cur_inst(const Game *g)
{
    const Script *s = g->script;
    if (!s || !s->ninsts)
        return NULL;
    int i = g->pc;
    if (i >= s->ninsts)
        i = s->ninsts - 1;
    return &s->insts[i];
}

static const char *label_of(const Script *s, uint32_t off)
{
    const char *best = "";
    uint32_t bo = 0;
    for (int i = 0; i < s->nlabels; i++) {
        uint32_t o = s->insts[s->labels[i].inst].offset;
        if (o <= off && o >= bo) {
            bo = o;
            best = s->labels[i].name;
        }
    }
    return best;
}

static int ui_state(const Battle *b)
{
    switch (b->state) {
    case BS_RANGE: return 1;
    case BS_FACING: return 2;
    case BS_TARGET: return 3;
    case BS_ACTING: return 5;
    case BS_ENEMY: return 7;
    case BS_DONE: return 9;
    default: return 0;
    }
}

static void emit_units(Sb *o, Game *g, int probe)
{
    int first = 1;
    sb_add(o, ",\"units\":[");
    Stage *st = &g->field.stage;
    for (int i = 0; i < st->nunits; i++) {
        Unit *u = &st->units[i];
        if (!u->used || !u->id)
            continue;
        sb_add(o, "%s{\"slot\":%d,\"id\":%d,\"race\":%d,\"lv\":%d,\"x\":%d,\"y\":%d,\"f\":%d,\"st\":%d,\"md\":%d,"
                  "\"hp\":%d,\"mhp\":%d,\"mp\":%d,\"mmp\":%d,\"exp\":%d,\"moved\":%d,\"acted\":%d,\"vis\":%d",
               first ? "" : ",", i, u->id, u->race, u->level, u->x, u->y, u->facing, u->state, u->mode, u->hp,
               u->maxhp, u->mp, u->maxmp, u->exp, u->moved, u->acted, (u->apd && !u->hidden) ? 1 : 0);
        first = 0;
        if (probe)
            sb_add(o, ",\"una\":%d,\"stale\":%d,\"hid\":%d,\"mv\":%d,\"pp\":%d,\"pl\":%d,\"fin\":%d,\"chg\":%d", u->unanimated,
                   u->stale_row, u->hidden, u->moving, u->path_pos, u->path_len, u->anim.finished, u->charged);
        if (u->apd) {
            int sx = 0, sy = 0;
            field_unit_screen(&g->field, u, &sx, &sy);
            sb_add(o, ",\"sx\":%d,\"sy\":%d,\"pat\":%d,\"flip\":%d,\"anim\":%d,\"apd\":[%d,%d]", sx, sy,
                   apd_player_pattern(&u->anim), (u->anim.flags & APD_HFLIP) ? 1 : 0, u->anim.anim, u->apd->nanims,
                   u->apd->npatterns);
            if (probe && u->anim.anim >= 0 && u->anim.anim < u->apd->nanims) {
                const ApdAnim *an = &u->apd->anims[u->anim.anim];
                int ams = 0;
                for (int k = 0; k < an->nentries; k++)
                    ams += an->entries[k].delay;
                sb_add(o, ",\"ams\":%d,\"asteps\":%d", an->nsteps > 0 ? an->steps[0].duration : ams, an->nsteps);
            }
            if (u->anim.anim >= 0 && u->anim.anim < u->apd->nanims) {
                sb_add(o, ",\"aname\":");
                sb_str(o, u->apd->anims[u->anim.anim].name);
            }
        }
        sb_add(o, "}");
    }
    sb_add(o, "]");
}


/* Palette (FS2 only: the port has the fader model of palfx.c): displayed colour of a grey-128 input per entry, so the
 * values are the grade of each entry in percent of the master colour.  pal = hash of the 256 entries, palr = index runs
 * that changed since the previous frame, palg = grade in percent per class (UI 0x10..0x20, map 0x20..0x90, characters
 * 0x90..0xd0, generic units 0xd0..0xf0) - the original side derives the same numbers from live / master palette. */
static void emit_palette(Sb *o)
{
    uint8_t cur[256 * 3];
    for (int i = 0; i < 256; i++) {
        int in[3] = {128, 128, 128}, out[3];
        palfx_rgb(i, in, out);
        for (int k = 0; k < 3; k++)
            cur[i * 3 + k] = (uint8_t)(out[k] < 0 ? 0 : out[k] > 255 ? 255 : out[k]);
    }
    uint32_t h = 2166136261u;
    for (int i = 0; i < 256 * 3; i++)
        h = (h ^ cur[i]) * 16777619u;
    sb_add(o, ",\"pal\":%u,\"palr\":[", (unsigned)h);
    int first = 1;
    for (int i = 0; i < 256;) {
        if (g_pal_have && !memcmp(cur + i * 3, g_pal_prev + i * 3, 3)) {
            i++;
            continue;
        }
        int j = i;
        while (j + 1 < 256 && !(g_pal_have && !memcmp(cur + (j + 1) * 3, g_pal_prev + (j + 1) * 3, 3)))
            j++;
        sb_add(o, "%s[%d,%d]", first ? "" : ",", i, j);
        first = 0;
        i = j + 1;
    }
    sb_add(o, "]");
    memcpy(g_pal_prev, cur, sizeof(cur));
    g_pal_have = 1;
    static const int cls[4][2] = {{0x10, 0x20}, {0x20, 0x90}, {0x90, 0xd0}, {0xd0, 0xf0}};
    sb_add(o, ",\"palg\":[");
    for (int c = 0; c < 4; c++) {
        int sum = 0, n = 0;
        for (int i = cls[c][0]; i < cls[c][1]; i++, n++)
            sum += cur[i * 3] + cur[i * 3 + 1] + cur[i * 3 + 2];
        sb_add(o, "%s%d", c ? "," : "", (int)((sum * 100.0 / (n * 3 * 128)) + 0.5));
    }
    sb_add(o, "]");
}

static int unit_id_of(const Unit *u) { return u ? u->id : 0; }


/* ---- ui log (text / control rectangles of the frame) + probe fields for tools/uiflow ---------------------------------- */
int g_uilog_on;
#define UL_TEXTS 600
#define UL_RECTS 400
static struct {
    int x, y, w, h, ui;
    char s[48];
} g_ul_t[UL_TEXTS];
static int g_ul_nt;
static struct {
    int kind, x, y, w, h, nt; /* nt: number of texts drawn before this rectangle (a text with a lower index lies under it) */
} g_ul_r[UL_RECTS];
static int g_ul_nr;

void uilog_reset(void) { g_ul_nt = g_ul_nr = 0; }

void uilog_text(int x, int y, int w, int h, const char *s, int len, int ui)
{
    if (g_ul_nt >= UL_TEXTS)
        return;
    g_ul_t[g_ul_nt].x = x;
    g_ul_t[g_ul_nt].y = y;
    g_ul_t[g_ul_nt].w = w;
    g_ul_t[g_ul_nt].h = h;
    g_ul_t[g_ul_nt].ui = ui;
    if (len > 47)
        len = 47;
    memcpy(g_ul_t[g_ul_nt].s, s, (size_t)len);
    g_ul_t[g_ul_nt].s[len] = 0;
    g_ul_nt++;
}

/* tests/bar_test.c: read the text log of the frame (needs g_uilog_on) */
int uilog_text_count(void) { return g_ul_nt; }
int uilog_text_get(int i, int *x, int *y, int *w, int *h, char *s48)
{
    if (i < 0 || i >= g_ul_nt)
        return 0;
    *x = g_ul_t[i].x;
    *y = g_ul_t[i].y;
    *w = g_ul_t[i].w;
    *h = g_ul_t[i].h;
    memcpy(s48, g_ul_t[i].s, 48);
    return 1;
}

void uilog_rect(int kind, int x, int y, int w, int h)
{
    if (!g_uilog_on || g_ul_nr >= UL_RECTS)
        return;
    g_ul_r[g_ul_nr].kind = kind;
    g_ul_r[g_ul_nr].x = x;
    g_ul_r[g_ul_nr].y = y;
    g_ul_r[g_ul_nr].w = w;
    g_ul_r[g_ul_nr].h = h;
    g_ul_r[g_ul_nr].nt = g_ul_nt;
    g_ul_nr++;
}

static void emit_probe(Sb *o, Game *g, Uint32 now, const char *extra)
{
    sb_add(o, ",\"p\":{\"now\":%u,\"uis\":%d", (unsigned)now, g->ui_screen ? g->ui_kind : -1);
    {
        int px, py, nw;
        video_pointer(&px, &py, &nw);
        sb_add(o, ",\"cid\":%d,\"ptr\":[%d,%d,%d]", cursor_current(), px, py, nw);
    }
    if (g->mode == 1) {
        Battle *b = &g->battle;
        Field *f = &g->field;
        int hl1 = 0, hl2 = 0;
        if (f->hl && f->map)
            for (int i = 0; i < f->map->n * f->map->n; i++) {
                hl1 += f->hl[i] == 1;
                hl2 += f->hl[i] == 2;
            }
        sb_add(o, ",\"bs\":%d,\"dlg\":%d,\"dfocus\":%d,\"dpress\":%d,\"castpop\":%d,\"sat\":%d,\"fdir\":%d,\"pend\":%d,\"vm\":%d,"
                  "\"hl1\":%d,\"hl2\":%d,\"mx\":%d,\"my\":%d,\"drag\":%d,\"shift\":%d,\"inv\":%d,\"expon\":%d,\"fx\":%d,\"seq\":%d,"
                  "\"astage\":%d,\"sqk\":%d,\"res\":%d,\"turnraw\":%d,\"cur\":[%d,%d,%d,%d],\"scr\":[%d,%d]",
               b->state, b->dlg, b->dlg_focus, b->dlg_pressed, b->cast_pop, b->satellite, b->fdir, b->pending_action, b->vmoved,
               hl1, hl2, b->mx, b->my, b->drag, b->shift, 0, b->exp.on, b->nfx, b->sq.kind, b->act.stage, b->sq.kind, b->result,
               b->turn, f->cursor_on, f->cursor_x, f->cursor_y, f->cursor_hidden, f->scroll_x, f->scroll_y);
        if (f->map)
            sb_add(o, ",\"world\":[%d,%d]", f->map->world_w, f->map->world_h);
        sb_add(o, ",\"msg\":");
        sb_str(o, b->msg);
        sb_add(o, ",\"bn\":%d,\"msgleft\":%d,\"hint\":", b->banner, (int)(b->msg_until - now) > 0 ? (int)(b->msg_until - now) : 0);
        sb_str(o, b->hint);
        sb_add(o, ",\"pops\":[");
        for (int i = 0; i < b->npops; i++) {
            sb_add(o, "%s{\"u\":%d,\"s\":%d,\"t0\":%u,\"nd\":%d,\"txt\":", i ? "," : "", unit_id_of(b->pops[i].u),
                   b->pops[i].u ? (int)(b->pops[i].u - f->stage.units) : -1, (unsigned)b->pops[i].t0, b->pops[i].ndig);
            sb_str(o, b->pops[i].txt);
            if (b->pops[i].ndig > 0) { /* the number is drawn from NUMBER.APD anims "B_POP_n" (damage) / "POP_n" (healing) */
                const Apd *num = apd_get("NUMBER");
                char dg[8] = "";
                int heal = 0;
                for (int k = 0; num && k < b->pops[i].ndig && k < 5; k++) {
                    int an = b->pops[i].dig[k].anim;
                    if (an >= 0 && an < num->nanims) {
                        const char *nm = num->anims[an].name;
                        size_t l = strlen(nm);
                        dg[k] = l ? nm[l - 1] : '?';
                        heal = strncmp(nm, "B_", 2) != 0;
                    }
                }
                sb_add(o, ",\"val\":\"%s\",\"heal\":%d", dg, heal);
            }
            sb_add(o, "}");
        }
        sb_add(o, "]");
        if (b->pop) {
            char *buf = malloc(32768);
            w95_popup_dump(b->pop, buf, 32768);
            sb_add(o, ",\"pop\":%s", buf);
            free(buf);
        }
        sb_add(o, ",\"popunit\":%d", unit_id_of(b->pop_unit));
        sb_add(o, ",\"hudunit\":%d,\"curtile\":[%d,%d]", unit_id_of(b->pan_draw), f->cursor_x, f->cursor_y);
        if (f->hl && f->map && (hl1 + hl2) < 400) {
            sb_add(o, ",\"hl\":[");
            int first = 1;
            for (int ty = 0; ty < f->map->n; ty++)
                for (int tx = 0; tx < f->map->n; tx++) {
                    uint32_t k = f->hl[ty * f->map->n + tx];
                    if (!k)
                        continue;
                    int wx, wy;
                    map_tile_world(f->map, tx, ty, &wx, &wy);
                    sb_add(o, "%s[%d,%d,%u,%d,%d]", first ? "" : ",", tx, ty, (unsigned)k, wx - f->scroll_x, wy - f->scroll_y);
                    first = 0;
                }
            sb_add(o, "]");
        }
    }
    if (extra && extra[0])
        sb_add(o, ",%s", extra);
    if (g_uilog_on) {
        sb_add(o, ",\"texts\":[");
        for (int i = 0; i < g_ul_nt; i++) {
            sb_add(o, "%s[%d,%d,%d,%d,%d,", i ? "," : "", g_ul_t[i].x, g_ul_t[i].y, g_ul_t[i].w, g_ul_t[i].h, g_ul_t[i].ui);
            sb_str(o, g_ul_t[i].s);
            sb_add(o, "]");
        }
        sb_add(o, "],\"rects\":[");
        for (int i = 0; i < g_ul_nr; i++)
            sb_add(o, "%s[%d,%d,%d,%d,%d,%d]", i ? "," : "", g_ul_r[i].kind, g_ul_r[i].x, g_ul_r[i].y, g_ul_r[i].w, g_ul_r[i].h, g_ul_r[i].nt);
        sb_add(o, "]");
    }
    sb_add(o, "}");
}

/* the state record of this frame (heap string "{...}"); probe = also the extra fields of the ui-flow harness */
static char *state_json(Game *g, Uint32 now, int probe, const char *extra)
{
    (void)now;
    Sb o = {malloc(8192), 0, 8192};
    const char *mode = g->scene ? "scene" : g->ui_screen ? "ui" : g->mode == 1 ? "battle" : "script";
    Fs2TownTrace tt;
    int town = g->game == 2 && fs2_trace_town(g, &tt);
    if (town && tt.mode == 1 && !g->scene && !g->ui_screen && g->mode != 1)
        mode = "town";
    sb_add(&o, "{\"game\":%d,\"mode\":\"%s\",\"ev\":%d,\"turn\":%d,\"ui\":%d", g->game, mode, g->event_no,
           g->mode == 1 && g->battle.turn > 0 ? g->battle.turn - 1 : 0, g->mode == 1 ? ui_state(&g->battle) : 0);
    if (g->scene)
        sb_add(&o, ",\"scn\":%d", scene_number(g->scene));
    if (g->mode == 0 && !g->scene && g->script) {
        const Inst *in = cur_inst(g);
        if (in) {
            sb_add(&o, ",\"pc\":%u,\"op\":%d,\"label\":", in->offset, in->op);
            sb_str(&o, label_of(g->script, in->offset));
            if (g->wait == WAIT_CLICK && g->pc > 1 && g->script->insts[g->pc - 1].op == OP_HOURGLASS &&
                g->script->insts[g->pc - 2].op == OP_SAY) {
                sb_add(&o, ",\"say\":");
                sb_str(&o, g->last_say);
            }
        }
        sb_add(&o, ",\"face\":%d,\"box\":\"%s\"", g->cur_face, g->cur_top ? "top" : "bottom");
    }
    sb_add(&o, ",\"vars\":[");
    for (int i = 0; i < 26; i++)
        sb_add(&o, "%s%d", i ? "," : "", g->vars[i]);
    sb_add(&o, "],\"bgm\":%d,\"gold\":%d,\"cam\":[%d,%d],\"map\":%d", g->bgm, g->gold, g->field.scroll_x,
           g->field.scroll_y, g->have_field ? g->field.map_no : 0);
    sb_add(&o, ",\"fade\":%d,\"palser\":%u", g->brightness, (unsigned)palfx_serial());
    if (palfx_on)
        emit_palette(&o);
    if (town)
        sb_add(&o, ",\"town\":{\"m\":%d,\"en\":%d,\"all\":%d,\"night\":%d,\"dark\":%d,\"lamp\":%d,\"hov\":%d}", tt.mode,
               tt.enabled, tt.show_all, tt.phase == 2, tt.phase == 3, tt.lamp, tt.hover);
    if (town) {
        char *pb = malloc(32768);
        if (fs2_trace_popup(pb, 32768))
            sb_add(&o, ",\"tpop\":%s", pb);
        free(pb);
    }
    if (g_trace_step > 0)
        sb_add(&o, ",\"step\":%d", g_trace_step);
    if (g->mode == 1) {
        const char *ph = "player";
        switch (g->battle.state) {
        case BS_ENEMY: ph = "enemy"; break;
        case BS_ACTING: ph = "act"; break;
        default: break;
        }
        sb_add(&o, ",\"phase\":\"%s\"", ph);
        if (g->battle.state == BS_ENEMY)
            sb_add(&o, ",\"active\":%d", g->battle.enemy_slot);
        /* selected unit and the action in progress (original: [0x45cca8] unit pointer, actor [0x4509a4], player's action
         * word [0x45c7d8], result list 0x450120 x [0x450990]) */
        sb_add(&o, ",\"sel\":%d", unit_id_of(g->battle.sel));
        if (g->battle.state == BS_ACTING && g->battle.act.u) {
            sb_add(&o, ",\"act\":{\"u\":%d,\"a\":%d,\"tg\":[", g->battle.act.u->id, g->battle.act.action);
            for (int i = 0; i < g->battle.act.ntargets; i++)
                sb_add(&o, "%s%d", i ? "," : "", unit_id_of(g->battle.act.targets[i]));
            sb_add(&o, "]");
            if (probe) {
                sb_add(&o, ",\"us\":%d,\"tgs\":[", (int)(g->battle.act.u - g->field.stage.units));
                for (int i = 0; i < g->battle.act.ntargets; i++)
                    sb_add(&o, "%s%d", i ? "," : "", g->battle.act.targets[i] ? (int)(g->battle.act.targets[i] - g->field.stage.units) : -1);
                sb_add(&o, "]");
            }
            sb_add(&o, "}");
        }
    }
    if (probe && g->mode == 1 && g->battle.act.u) { /* the latest action (stays after it ended; `t` identifies it) */
        const Battle *b = &g->battle;
        sb_add(&o, ",\"pact\":{\"us\":%d,\"a\":%d,\"t\":%u,\"stage\":%d,\"tgs\":[", (int)(b->act.u - g->field.stage.units), b->act.action,
               (unsigned)b->act.t, b->act.stage);
        for (int i = 0; i < b->act.ntargets; i++)
            sb_add(&o, "%s%d", i ? "," : "", b->act.targets[i] ? (int)(b->act.targets[i] - g->field.stage.units) : -1);
        sb_add(&o, "]}");
    }
    if (g->have_field)
        emit_units(&o, g, probe);
    if (probe)
        emit_probe(&o, g, now, extra);
    sb_add(&o, "}");
    return o.p;
}

void trace_frame(Game *g, Uint32 now)
{
    if (!g_tf)
        return;
    if (!g_t0_set) {
        g_t0 = now;
        g_t0_set = 1;
    }
    if ((Sint32)(now - g_last) < 33)
        return;
    g_last = now;

    Sb o = {state_json(g, now, 0, NULL), 0, 0};
    if (g->event_no != g_ev_cur) {
        g_ev_cur = g->event_no;
        g_ev_t0 = now;
    }
    if (!g_prev || strcmp(g_prev, o.p) != 0) {
        fprintf(g_tf, "{\"t\":%u,\"evt\":%u,%s\n", (unsigned)(now - g_t0), (unsigned)(now - g_ev_t0), o.p + 1);
        free(g_prev);
        g_prev = o.p;
    } else {
        free(o.p);
    }
}

char *trace_probe(Game *g, Uint32 now, const char *extra) { return state_json(g, now, 1, extra); }
