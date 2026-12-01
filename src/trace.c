/* State trace (--trace FILE): one JSON object per line whenever the observable game state changes, same field names
 * and units as tools/origtrace (which reads the original game's memory).  Schema: docs/state-trace.md. */
#include "trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battle.h"
#include "game.h"
#include "palfx.h"

static FILE *g_tf;
static char *g_prev;
static Uint32 g_t0, g_last;
static int g_t0_set;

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
    sb_add(&o, "{\"game\":%d,\"mode\":\"%s\",\"ev\":%d,\"turn\":%d,\"ui\":%d", g->game, mode, g->event_no,
           g->mode == 1 && g->battle.turn > 0 ? g->battle.turn - 1 : 0, g->mode == 1 ? ui_state(&g->battle) : 0);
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
    }
    if (g->have_field)
        emit_units(&o, g);
    sb_add(&o, "}");

    if (!g_prev || strcmp(g_prev, o.p) != 0) {
        fprintf(g_tf, "{\"t\":%u,%s\n", (unsigned)(now - g_t0), o.p + 1);
        free(g_prev);
        g_prev = o.p;
    } else {
        free(o.p);
    }
}
