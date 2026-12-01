/* State trace (--trace FILE): one JSON object per line whenever the observable game state changes, same field names
 * and units as tools/origtrace (which reads the original game's memory).  Schema: docs/state-trace.md. */
#include "trace.h"
#include "scenes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battle.h"
#include "fs2.h"
#include "game.h"
#include "palfx.h"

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
    g_tf = fopen(path, "wb");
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

int trace_on(void) { return g_tf != NULL; }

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

static void emit_units(Sb *o, Game *g)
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
        if (u->apd) {
            int sx = 0, sy = 0;
            field_unit_screen(&g->field, u, &sx, &sy);
            sb_add(o, ",\"sx\":%d,\"sy\":%d,\"pat\":%d,\"flip\":%d,\"anim\":%d,\"apd\":[%d,%d]", sx, sy,
                   apd_player_pattern(&u->anim), (u->anim.flags & APD_HFLIP) ? 1 : 0, u->anim.anim, u->apd->nanims,
                   u->apd->npatterns);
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
            sb_add(&o, "]}");
        }
    }
    if (g->have_field)
        emit_units(&o, g);
    sb_add(&o, "}");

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
