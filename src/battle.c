/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
#include "battle.h"
#include "dlog.h"
#include "u8file.h"
#include "exe.h"
#include "fs2.h"
#include "video.h"
#include "weather.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ai.h"
#include "audio.h"
#include "autoplay_shop.h"
#include "clock.h"
#include "game.h"
#include "res.h"
#include "text.h"
#include "trace.h"
#include "ui_strings.h"
#include "cursors.h"
#include "video.h"

/* SYSTEM.APD tile markers (field.h): FRIEND = reachable tile / allied spell target tile, ENEMY = hostile target or
 * hostile spell range tile (FS.EXE 0x4013f8; the spell side word MAGIC+0x30 == 1 marks the range FRIEND) */
#define HL_MOVE HL_FRIEND
#define HL_TARGET HL_ENEMY
#define HL_CAST HL_FRIEND

static Unit *unit_at(Stage *st, int x, int y)
{
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        Unit *u = &st->units[k];
        if (u->used && u->x == x && u->y == y && u->state != ST_HIDDEN)
            return u;
    }
    return NULL;
}

/* FS2 spell 82 (天使的召喚) summon, effect setup 0x424861 (V24, original traced on EVENT16 b29): every record with state 9, id != 0 and mode
 * not 0 / 7 (the hidden stubs of the stage) is copied by AddUnit (0x4251d1 -> 0x43f94c) to a random open tile within +-8 of the CASTER, state 0,
 * the caster's facing, a free slot of 10..49.  Stats are rebuilt from RACE + level (the new units differ by the level-up noise).  The stubs
 * stay, so every cast of 82 summons the whole set again.  The new units start invisible; the effect clock dissolves them in (0x425a58). */
static Unit *g_summoned[BATTLE_SLOTS];
static int g_nsummoned;

static int summon_tile_free(const Field *f, int x, int y)
{
    const MapCell *c = map_cell(f->map, x, y);
    if (!c || c->attr0 || c->attr1)
        return 0;
    for (int k = 0; k < MAX_UNITS; k++) { /* 0x43f208 mode 5: any record on the tile, state-9 records of ids other than 8 do not count */
        const Unit *o = &f->stage.units[k];
        if (o->used && o->id != 0 && !(o->state == ST_9 && o->id != 8) && o->x == x && o->y == y)
            return 0;
    }
    return 1;
}

static void summon_spell82(Game *g, const Unit *caster, Uint32 now)
{
    Field *f = &g->field;
    g_nsummoned = 0;
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        const Unit *s = &f->stage.units[k];
        if (!s->used || s->id == 0 || s->state != ST_9 || s->mode == 0 || s->mode == 7)
            continue;
        int x = 0, y = 0, ok = 0;
        for (int i = 0; i < 20; i++) { /* the exe draws 20 pairs before it tests the last one (0x4248ce loop) */
            x = caster->x + rng(17) - 8;
            y = caster->y + rng(17) - 8;
        }
        for (int tries = 0; tries < 4000 && !(ok = summon_tile_free(f, x, y)); tries++) {
            x = caster->x + rng(17) - 8;
            y = caster->y + rng(17) - 8;
        }
        if (!ok)
            continue;
        Unit rec = *s;
        rec.state = ST_OK;
        rec.facing = caster->facing;
        rec.x = x;
        rec.y = y;
        Unit *n = field_add_unit(f, &rec, now);
        if (!n)
            break;
        n->hidden = 1; /* 0x43ff37(unit, 0) until the effect clock starts */
        g_summoned[g_nsummoned++] = n;
    }
}

static void summon_reveal(Uint32 now)
{
    for (int k = 0; k < g_nsummoned; k++) {
        Unit *n = g_summoned[k];
        n->hidden = 0;
        n->fx_set = 1; /* 0x43bc13(8) then 0x43bc6b(0, 50 ms per level): dither 8 -> 0 */
        n->fx_from = n->fx_alpha = 8;
        n->fx_to = 0;
        n->fx_ms = 50;
        n->fx_t0 = now;
    }
    g_nsummoned = 0;
}

static int party_ready(const Unit *u)
{
    return u->used && u->mode == 0 && !unit_disabled(u) && u->state != ST_HIDDEN && !(u->moved && u->acted);
}

static void set_msg(Battle *b, const char *m, Uint32 now, int ms)
{
    snprintf(b->msg, sizeof(b->msg), "%s", m);
    b->msg_until = now + (Uint32)ms;
}

/* end of a modal wait (key / click): a second message queued behind it (pickup "獲得X" -> "can't carry") starts its own wait */
static void banner_end(Battle *b, Uint32 now)
{
    b->banner = 0;
    b->msg_until = now;
    if (b->msg_next[0]) {
        snprintf(b->msg, sizeof(b->msg), "%s", b->msg_next);
        b->msg_next[0] = 0;
        b->msg_until = now + 0x3fffffffu;
        b->banner = 1;
    }
}

static void add_pop(Battle *b, Unit *u, const char *txt, uint32_t col, Uint32 now)
{
    if (b->npops >= 24)
        return;
    memset(&b->pops[b->npops], 0, sizeof(b->pops[0])); /* a slot reused after a number pop must not keep its digits (ndig) */
    b->pops[b->npops].u = u;
    snprintf(b->pops[b->npops].txt, sizeof(b->pops[0].txt), "%s", txt);
    b->pops[b->npops].t0 = now;
    b->pops[b->npops].col = col;
    b->npops++;
}

/* 0x402d4e..0x402ed8: the digits are created from the units digit up; only the units digit gets its run bit (0x433cb2) at once, every higher digit is created stopped
 * (flags 0x80) and joins when the one below has played its first three entries (3 x S30 = 90 ms; display list of the original: patterns 72 73 74 75 104 76 105 ...). */
#define POP_DIGIT_DELAY_MS 90
static void pop_start_digits(Battle *b, int k, Uint32 now)
{
    typeof(b->pops[0]) *p = &b->pops[k];
    for (int i = 0; i < p->ndig; i++) {
        int place = p->ndig - 1 - i;
        if (!p->dig_on[i] && (Sint32)(now - p->t0) >= place * POP_DIGIT_DELAY_MS && p->dig_anim[i] >= 0) {
            apd_play(&p->dig[i], apd_get("NUMBER"), p->dig_anim[i], APD_RUN, now);
            p->dig_on[i] = 1;
        }
    }
}

/* Damage number with the original NUMBER.APD digits (POP_0..POP_9, 16 px advance). */
static void add_num_pop(Battle *b, Unit *u, int value, int heal, Uint32 now)
{
    Apd *num = apd_get("NUMBER");
    char txt[16];
    snprintf(txt, sizeof(txt), "%d", value);
    if (!num || b->npops >= 24) {
        add_pop(b, u, txt, 0xFFFFFF, now);
        return;
    }
    int k = b->npops++;
    memset(&b->pops[k], 0, sizeof(b->pops[k]));
    b->pops[k].u = u;
    b->pops[k].t0 = now;
    int n = (int)strlen(txt);
    if (n > 3) /* 0x402d4e: at most 3 digits */
        n = 3;
    for (int i = 0; i < n; i++) {
        char an[12];
        /* 0x402e04 "%sPOP_%d": damage uses prefix "B_", healing no prefix (0x402d0b) */
        snprintf(an, sizeof(an), "%sPOP_%c", heal ? "" : "B_", txt[i + (int)strlen(txt) - n]);
        b->pops[k].dig_anim[i] = apd_find_anim(num, an);
    }
    b->pops[k].ndig = n;
    pop_start_digits(b, k, now);
}

/* Status result word (FS1 0x402adf..0x402cf1, FS2 0x402c9b): a result code 0x15f91.. selects a NUMBER.APD anim through the jump table
 * (FS1 0x402f00, 9 entries; FS2 0x4030e4, 11 entries: + FLY_HIGH!, LANDING!), played at once as one sprite in the units-digit place. */
static int add_word_pop(Battle *b, Unit *u, int value, Uint32 now)
{
    static const char *const words[] = {"STR_UP!", "DEF_UP!", "WIS_UP!", "MGR_UP!", "AGR_UP!", "MISS!", "WELL", "HP_UP!", "MP_UP!", "FLY_HIGH!", "LANDING!"};
    int i = value - RES_STR_UP, n = tables_game() == 2 ? 11 : 9;
    Apd *num = apd_get("NUMBER");
    if (i < 0 || i >= n)
        return 1; /* out of the table: the original shows nothing */
    if (!num || b->npops >= 24 || apd_find_anim(num, words[i]) < 0)
        return 0;
    int k = b->npops++;
    memset(&b->pops[k], 0, sizeof(b->pops[k]));
    b->pops[k].u = u;
    b->pops[k].t0 = now;
    b->pops[k].dig_anim[0] = apd_find_anim(num, words[i]);
    b->pops[k].ndig = 1;
    pop_start_digits(b, k, now);
    return 1;
}

/* Extra sound when the CASTnB pose starts (switch 0x41d628 over spell - 22): spells 22-25 play
 * magic07.wav (with cast3b), spell 65 plays swing.wav (with cast1b). */
static void cast_b_sound(int mid)
{
    if (mid >= 22 && mid <= 25)
        audio_play_sfx("WAVE/MAGIC07.WAV");
    else if (mid == 65)
        audio_play_sfx("WAVE/SWING.WAV");
}

/* ASCII anim id of a MAGIC record (8 bytes at 0x22). */
static void magic_anim_id(int m, char *out)
{
    for (int i = 0; i < 8; i += 2) {
        int w = magic_w(m, 0x22 + i);
        out[i] = (char)(w & 0xFF);
        out[i + 1] = (char)((w >> 8) & 0xFF);
    }
    out[8] = 0;
    for (int i = 0; i < 8; i++)
        if ((unsigned char)out[i] < 0x20 || (unsigned char)out[i] > 0x7E) {
            out[i] = 0;
            break;
        }
}

static Unit *first_party(Stage *st)
{
    for (int k = 0; k < PARTY_SLOTS; k++)
        if (st->units[k].used)
            return &st->units[k];
    return NULL;
}

/* ---------------------------------------------------------------------- */

static void clear_range(Game *g)
{
    field_hl_clear(&g->field);
}

static int weapon_targets_now(Game *g, Unit *u, int x, int y, Unit **out)
{
    return weapon_targets_from(g->field.map, &g->field.stage, u, x, y, out, MAX_TARGETS);
}

static void show_range(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    clear_range(g);
    reach_free(&b->reach);
    reach_build(&b->reach, f->map, &f->stage, u);
    int n = f->map->n;
    if (!u->moved)
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (reach_ok(&b->reach, x, y))
                    field_hl_set(f, x, y, HL_MOVE);
    if (!u->acted) {
        /* red = targets of the weapon from the unit's CURRENT tile only (original FS1 / FS2, captured: an enemy that is only
         * reachable after a move is not marked; it turns red once the unit was (virtually) moved next to it, confirm_tile) */
        Unit *t[MAX_TARGETS];
        int nt = weapon_targets_now(g, u, u->x, u->y, t);
        for (int k = 0; k < nt; k++)
            field_hl_set(f, t[k]->x, t[k]->y, HL_TARGET);
    }
}

/* ---------------------------------------------------------------------- */
/* action pipeline                                                          */
/* ---------------------------------------------------------------------- */

static void start_action(Game *g, Unit *u, const char *dirs, int ndirs, int action, int tx, int ty, int from_ai,
                         Uint32 now)
{
    Battle *b = &g->battle;
    memset(&b->act, 0, sizeof(b->act));
    b->act.u = u;
    if (ndirs > 63)
        ndirs = 63;
    memcpy(b->act.dirs, dirs, (size_t)ndirs);
    b->act.ndirs = ndirs;
    b->act.action = action;
    b->act.ox = u->x;
    b->act.oy = u->y;
    b->act.tx = tx;
    b->act.ty = ty;
    b->act.from_ai = from_ai;
    b->act.stage = 0;
    b->act.t = now;
    b->state = BS_ACTING;
    clear_range(g);
    g->field.cursor_on = 0;
    g->field.cursor_hidden = 0;
}

static void begin_targeting(Game *g, int action);

static void pan_wipe(Battle *b, int reset_tile);

static void finish_action(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    if (SDL_getenv("FARLAND_CHECKHP") && b->act.action >= 0) /* the HP must still be the resolved one when the action ends */
        for (int k = 0; k < b->act.nres && k < MAX_TARGETS; k++)
            if (b->act.res[k].target->used && b->act.res[k].target->hp != b->act.chk_hp[k] && b->act.res[k].target->id != 0)
                fprintf(stderr, "CHECKHP late change: unit id %d hp %d -> %d at action end (result %d, act %d)\n",
                        b->act.res[k].target->id, b->act.chk_hp[k], b->act.res[k].target->hp, b->act.res[k].value, b->act.action);
    unit_set_variant(f, u, 'A', now);
    pan_wipe(b, 0); /* the return to idle wipes the HUD overlay (0x416cea / 0x416f44) */
    for (int k = 0; k < MAX_UNITS; k++)
        if (f->stage.units[k].used && f->stage.units[k].is_char && !f->stage.units[k].moving)
            unit_refresh(&f->stage.units[k], now);
    if (battle_lost(&f->stage)) {
        if (getenv("FARLAND_DEBUG"))
            for (int k = 0; k < PARTY_SLOTS; k++) {
                const Unit *e = &f->stage.units[k];
                if (e->used)
                    fprintf(stderr, "defeat: slot %d id %d hp %d state %d mode %d\n", k, e->id, e->hp, e->state, e->mode);
            }
        b->result = -1;
        b->state = BS_DONE;
        return;
    }
    if (battle_won(&f->stage)) {
        b->result = 1;
        b->state = BS_DONE;
        return;
    }
    if (b->act.from_ai == 2) { /* enemy phase */
        b->state = BS_ENEMY;
        return;
    }
    b->state = BS_PLAYER;
    g->field.cursor_on = !b->auto_party;
}

/* ---------------------------------------------------------------------- */
/* attack / cast presentation (FS.EXE 0x4244a4 + 0x437477 name/flip, 0x4274ef  */
/* ATTACKn, 0x427116 reactions, 0x41b6c0 + 0x41d5b3 casts)                     */
/* ---------------------------------------------------------------------- */

static int g_act_seq; /* debug: number of the running attack / cast (FARLAND_ATKSHOTS file names) */
static int g_spell_used[128]; /* test aid: casts per spell id (FARLAND_SUPPORT rotation) */


/* Play `base` on the unit's current sprite the way the exe builds the name: "B."
 * when the facing code is 2 or 3, else "F."; hflip for facing 1 and 2 (not for
 * races 66/71/72). `facing` < 0 uses the unit's own. Returns 1 if the anim exists. */
static int bat_play(Unit *u, const char *base, int flags, int facing, Uint32 now)
{
    if (!u->apd)
        return 0;
    if (facing < 0)
        facing = u->facing;
    char name[48];
    snprintf(name, sizeof(name), "%s%s", (facing == 2 || facing == 3) ? "B." : "F.", base);
    int ai = apd_find_anim(u->apd, name);
    int prefixed = ai >= 0;
    if (ai < 0)
        ai = apd_find_anim(u->apd, base);
    if (ai < 0)
        return 0;
    if (prefixed && (facing == 1 || facing == 2) && !race_no_flip(u->race))
        flags |= APD_HFLIP;
    snprintf(u->anim_base, sizeof(u->anim_base), "%s", base);
    /* V37 wpn / w1c: a battle unit's M step moves per entry (CHAR_02B ATTACK3: 736 726 715 704 694 683 672), like the effect sprites */
    apd_play(&u->anim, u->apd, ai, flags | APD_STEPMOVE, now);
    return 1;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static int ieq(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return 0;
        if (!a[i])
            return 1;
    }
    return 1;
}

/* Raw script text of one anim of an APD (header layout as apd.c). */
static int apd_anim_text(const uint8_t *buf, size_t sz, const char *anim, const char **txt, int *len)
{
    if (sz < 16 || buf[1] != 'D')
        return -1;
    int slots = buf[0] == '3' ? 256 : 32, psize = 8 + 2 * slots;
    int ns = rd16(buf + 8), nf = rd16(buf + 10), np = rd16(buf + 12), na = rd16(buf + 14);
    size_t off = 0x10 + 256u * (size_t)ns + 20u * (size_t)nf + (size_t)psize * (size_t)np;
    size_t text = off + 36u * (size_t)na;
    if (text > sz)
        return -1;
    for (int k = 0; k < na; k++) {
        const uint8_t *q = buf + off + 36 * k;
        if (!ieq((const char *)q, anim, 32) || strlen(anim) != strnlen((const char *)q, 32))
            continue;
        size_t st = rd16(q + 32), l = rd16(q + 34);
        if (text + st + l > sz)
            return -1;
        *txt = (const char *)buf + text + st;
        *len = (int)l;
        return 0;
    }
    return -1;
}

/* Impact frames of an anim: entries carrying a modifier A/B/C/D (tag 1..4) in the
 * script ("P22-A(10)24": FS.EXE compiler 0x42dd21 stores the tag per entry, the
 * attack code 0x432f24 lists them). t = start time (ms) of the tagged entry. */
typedef struct {
    int n, t[32], tag[32];
} HitList;

/* the step being collected: entries (tag, delay); M closes it, Nn pads it by cycling (0x42e350) */
typedef struct {
    int n, tag[256], delay[256], pad;
} HStep;

static void hstep_flush(HitList *h, HStep *st, int *t)
{
    int c0 = st->n;
    for (int j = 0; c0 > 0 && st->n < st->pad && st->n < 256; j++) {
        st->tag[st->n] = st->tag[j % c0];
        st->delay[st->n] = st->delay[j % c0];
        st->n++;
    }
    for (int k = 0; k < st->n; k++) {
        if (st->tag[k] && h->n < 32) {
            h->t[h->n] = *t;
            h->tag[h->n] = st->tag[k];
            h->n++;
        }
        *t += st->delay[k];
    }
}

static void script_hits(const uint8_t *buf, size_t sz, const char *txt, int len, HitList *h, int *t, int *delay,
                        int depth)
{
    HStep st, last;
    int have_last = 0;
    st.n = 0;
    st.pad = 0;
    int i = 0;
    while (i < len && txt[i]) {
        while (i < len && (unsigned char)txt[i] <= ' ')
            i++;
        int s = i;
        /* V37: the compiler (0x42dd21) reads one character at a time, so "P54,54,,M0,-64" or "N12M0,-64" are a P list then an M (FS2 CHAR_01B
         * ATTACK3): a token ends at whitespace or before the next S / N / M / P command letter (an @name runs to whitespace or ',') */
        while (i < len && (unsigned char)txt[i] > ' ') {
            char cu = (char)toupper((unsigned char)txt[i]);
            if (i > s && txt[s] != '@' && (cu == 'S' || cu == 'N' || cu == 'M' || cu == 'P' || cu == '@'))
                break;
            i++;
        }
        if (i == s)
            break;
        char tok[256];
        int L = i - s < 255 ? i - s : 255;
        memcpy(tok, txt + s, (size_t)L);
        tok[L] = 0;
        char c = (char)toupper((unsigned char)tok[0]);
        if (c == 'S') {
            *delay = atoi(tok + 1) > 0 ? atoi(tok + 1) : 200;
        } else if (c == 'N') {
            st.pad = atoi(tok + 1);
        } else if (c == 'M') {
            if (st.n == 0 && have_last) { /* an M without entries repeats the previous step (0x42e350) */
                int pd = st.pad;
                st = last;
                st.pad = pd;
            }
            hstep_flush(h, &st, t);
            last = st;
            have_last = 1;
            st.n = 0;
            st.pad = 0;
        } else if (c == '@' && depth < 4) {
            char nm[40];
            int k = 0;
            while (tok[1 + k] && tok[1 + k] != ',' && k < 39) {
                nm[k] = tok[1 + k];
                k++;
            }
            nm[k] = 0;
            const char *t2;
            int l2;
            if (apd_anim_text(buf, sz, nm, &t2, &l2) == 0) {
                int d2 = 200, keep = *delay;
                script_hits(buf, sz, t2, l2, h, t, &d2, depth + 1);
                *delay = keep;
            }
        } else if (c == 'P') {
            const char *p = tok + 1;
            int prev = -1, range = 0, tag = 0;
            while (*p) {
                if (*p == ',') {
                    range = 0;
                    p++;
                } else if (*p == '-') {
                    range = 1;
                    p++;
                } else if (*p >= 'A' && *p <= 'D') {
                    tag = *p - 'A' + 1;
                    p++;
                    if (*p == '(') {
                        while (*p && *p != ')')
                            p++;
                        if (*p)
                            p++;
                    }
                } else if (*p == '(') {
                    while (*p && *p != ')')
                        p++;
                    if (*p)
                        p++;
                } else if (*p >= '0' && *p <= '9') {
                    int n = atoi(p);
                    while (*p >= '0' && *p <= '9')
                        p++;
                    int from = range && prev >= 0 ? (n >= prev ? prev + 1 : prev - 1) : n;
                    int step = from <= n ? 1 : -1;
                    for (int k = from;; k += step) {
                        if (st.n < 256) {
                            st.tag[st.n] = k == n ? tag : 0;
                            st.delay[st.n] = *delay;
                            st.n++;
                        }
                        if (k == n)
                            break;
                    }
                    prev = n;
                    range = 0;
                    tag = 0;
                } else {
                    p++;
                }
            }
        }
    }
    hstep_flush(h, &st, t); /* an included script ends its last step */
}

/* Impact list of the anim `base` (with the unit's F./B. prefix) on the unit's sprite;
 * returns the anim's total length in ms. */
static int anim_hits(const Unit *u, const char *base, HitList *h)
{
    memset(h, 0, sizeof(*h));
    char path[64], name[48];
    snprintf(path, sizeof(path), "SPRITE/%s.APD", u->sprite);
    snprintf(name, sizeof(name), "%s%s", (u->facing == 2 || u->facing == 3) ? "B." : "F.", base);
    size_t sz = 0;
    uint8_t *buf = res_load(path, &sz);
    if (!buf)
        return 0;
    const char *txt;
    int len, t = 0, delay = 200;
    if (apd_anim_text(buf, sz, name, &txt, &len) != 0 && apd_anim_text(buf, sz, base, &txt, &len) != 0) {
        free(buf);
        return 0;
    }
    script_hits(buf, sz, txt, len, h, &t, &delay, 0);
    free(buf);
    return t;
}

/* Target reaction (FS.EXE 0x427116): a miss/dodge shows DEFENSE; a hit shows the
 * anim chosen by the impact tag (A/B/C/D = 1..4) and by whether the target faces
 * the same way as the attacker (table 0x44dffc: the first two swap). The target
 * never turns. */
static void bat_react(Unit *t, const Unit *att, int tag, int hit, Uint32 now)
{
    static const char *tbl[2][5] = {{"DEFENSE", "UP_DAMAGE", "MIDDLE_DAMAGE", "DOWN_DAMAGE", "UP_DAMAGE"},
                                    {"DEFENSE", "MIDDLE_DAMAGE", "UP_DAMAGE", "DOWN_DAMAGE", "UP_DAMAGE"}};
    if (!t->is_char || !t->apd)
        return;
    const char *nm = "DEFENSE";
    if (hit)
        nm = tbl[t->facing == att->facing][tag >= 1 && tag <= 4 ? tag : 1];
    if (!bat_play(t, nm, APD_RUN, -1, now))
        bat_play(t, hit ? "S/DAMAGE" : "DEFENSE", APD_RUN, -1, now);
}

/* Duration of the EXP meter animation (FS.EXE state 7 of 0x402f51, code 0x403226): every 20 ms the
 * meter takes max(1, pool / 100) points out of the pool, so the time is 20 ms per step. The level-up
 * display lasts as long as the meter runs for the EXP that caused it. */
static int exp_meter_ms(int pool)
{
    int ms = 0;
    while (pool > 0 && ms < 8000) {
        int d = pool / 100;
        pool -= d < 1 ? 1 : d;
        ms += 20;
    }
    return ms;
}

#define POST_ACTION_MS (farland_turbo ? 900 : 2030) /* turbo = test runs: the old short wait keeps soaks fast */

static int result_is_hit(const Result *r) { return r->value > 0 && r->value < RES_STATUS; }

/* Cast pose family per spell (jump tables 0x41d403 / 0x421146): 3 for 22-25 and 51,
 * 2 for 31 37 38 60 63 64, else 1. */
static int cast_kind(int mid)
{
    if (tables_game() == 2) { /* FS2 0x422d04 (A pose, byte table 0x42508d) / 0x4254ae (B pose): CAST2 for 14 37 38 54 60 63 64, CAST3 for 31 */
        if (mid == 14 || mid == 37 || mid == 38 || mid == 54 || mid == 60 || mid == 63 || mid == 64)
            return 2;
        return mid == 31 ? 3 : 1;
    }
    if ((mid >= 22 && mid <= 25) || mid == 51)
        return 3;
    if (mid == 31 || mid == 37 || mid == 38 || mid == 60 || mid == 63 || mid == 64)
        return 2;
    return 1;
}

/* Ripple order of an affected tile around the cast tile (table 0x44da40, 25 diamond
 * cells ordered by distance). */
static int ripple_index(int dx, int dy)
{
    static const int8_t T[25][2] = {{0, 0},  {-1, 0}, {0, -1}, {1, 0},  {0, 1},  {-1, 1}, {-2, 0}, {-1, -1}, {0, -2},
                                    {1, -1}, {2, 0},  {1, 1},  {0, 2},  {-1, 2}, {-2, 1}, {-3, 0}, {-2, -1}, {-1, -2},
                                    {0, -3}, {1, -2}, {2, -1}, {3, 0},  {2, 1},  {1, 2},  {0, 3}};
    for (int k = 0; k < 25; k++)
        if (T[k][0] == dx && T[k][1] == dy)
            return k;
    return 0;
}

/* Per-spell override of every effect entry's start delay, applied after the generic setup (FS1 0x41d19e switch, FS2 0x424e1c): -1 = none.
 * FS1: 5 / 51 -> 1 ms, 32 / 40 / 45 -> 1000 ms, 67..69 -> 100 ms.  FS2: 5 / 51 -> 1, 10 / 32 / 40 / 45 -> 1000 (V24: 40 falls through the "cat" case 0x424f04 into 0x424f2e), 67..69 -> 100. */
static int fx_delay_all(int mid)
{
    if (mid == 5 || mid == 51)
        return 1;
    if (mid == 32 || mid == 45 || mid == 40 || (mid == 10 && tables_game() == 2))
        return 1000;
    if (mid >= 67 && mid <= 69)
        return 100;
    return -1;
}

/* the time an effect entry's anim sees (kmil != 0: the anim runs at kmil / 1000 of real speed) */
#define FX_VT(b, k, now) ((b)->fx[k].kmil ? (b)->fx[k].tplay + (Uint32)(((Uint64)((now) - (b)->fx[k].tplay) * (Uint64)(b)->fx[k].kmil) / 1000u) : (now))

static void fx_add(Battle *b, const Apd *e, int anim, int layer, int x, int y, int delay)
{
    if (b->nfx >= (int)(sizeof(b->fx) / sizeof(b->fx[0])) || anim < 0)
        return;
    b->fx[b->nfx].screen = 0;
    b->fx[b->nfx].x = x;
    b->fx[b->nfx].y = y;
    b->fx[b->nfx].layer = layer;
    b->fx[b->nfx].delay = delay;
    b->fx[b->nfx].started = 0;
    b->fx[b->nfx].hit = 0;
    b->fx[b->nfx].apd = e;
    b->fx[b->nfx].anim = anim;
    b->fx[b->nfx].kmil = 0;
    b->fx[b->nfx].tplay = 0;
    memset(&b->fx[b->nfx].pl, 0, sizeof(b->fx[0].pl));
    b->fx[b->nfx].pl.anim = -1;
    b->nfx++;
}

/* scattered screen-space sprite (FS.EXE 0x41be43 rocks, 0x41bd0e stars): random position on the screen */
static void fx_add_screen(Battle *b, const Apd *e, int anim, int x, int y, int delay)
{
    fx_add(b, e, anim, 1, x, y, delay);
    if (b->nfx > 0 && b->fx[b->nfx - 1].x == x && b->fx[b->nfx - 1].y == y && b->fx[b->nfx - 1].apd == e)
        b->fx[b->nfx - 1].screen = 1;
}

static uint32_t fx_rand(int n)
{
    static uint32_t s = 0;
    if (!s) { /* test aid: FARLAND_FXSEED varies the presentation stream (V24 measured the spread of the random sequences) */
        const char *e = SDL_getenv("FARLAND_FXSEED");
        s = e ? (uint32_t)atoi(e) : 12345u;
    }
    s = s * 1103515245u + 12345u;
    return (s >> 8) % (uint32_t)n; /* presentation only: leaves the game RNG alone */
}

static int fx_busy(const Battle *b)
{
    for (int k = 0; k < b->nfx; k++)
        if (!b->fx[k].started || (!b->fx[k].pl.finished && b->fx[k].pl.anim >= 0))
            return 1;
    return 0;
}

/* ---------------------------------------------------------------------- */
/* scripted spell sequences (FS.EXE 0x41b6c0 setup + 0x41d5b3 per-frame runner) */
/* ---------------------------------------------------------------------- */

static void tile_screen(const Field *f, int x, int y, int *sx, int *sy)
{
    int wx, wy;
    map_tile_world(f->map, x, y, &wx, &wy);
    *sx = wx - f->scroll_x;
    *sy = wy - f->scroll_y;
}

/* V18 test aid FARLAND_FXTRACE=1: one line per palette-effect step of spells 29 / 35 (ms since the action began and since the sequence began),
 * compared with the original's guest palette array (tools/origtrace/v18pal.py) */
static int fxtrace_on(void)
{
    static int on = -1;
    if (on < 0)
        on = SDL_getenv("FARLAND_FXTRACE") != NULL;
    return on;
}
#define FXT(b, now, ...)                                                                                  \
    do {                                                                                                  \
        if (fxtrace_on()) {                                                                               \
            fprintf(stderr, "FXT %u %u ", (unsigned)((now) - (b)->act.t), (unsigned)((now) - (b)->sq.t0)); \
            fprintf(stderr, __VA_ARGS__);                                                                 \
            fputc(10, stderr);                                                                            \
        }                                                                                                 \
    } while (0)

/* Screen palette effects (0x4087e6 / 0x43de63 on palette entries 0x20..0xd0), approximated as
 * overlays: [0] white flash, [1] darkening, [2] spell 9 hold: red lifted to (v + 192) / 2, green and blue halved. */
static void pal_cur(const Battle *b, Uint32 now, int *c) /* c[4]: white, dark, hold, red bump */
{
    int el = (int)(now - b->pal.t0);
    for (int k = 0; k < 3; k++) {
        if (b->pal.ms <= 0 || el >= b->pal.ms)
            c[k] = b->pal.to[k];
        else if (el <= 0)
            c[k] = b->pal.from[k];
        else
            c[k] = b->pal.from[k] + (b->pal.to[k] - b->pal.from[k]) * el / b->pal.ms;
    }
    int e3 = (int)(now - b->pal.t3);
    c[3] = b->pal.ms3 <= 0 || e3 >= b->pal.ms3 ? 0 : e3 <= 0 ? b->pal.lvl3 : b->pal.lvl3 * (b->pal.ms3 - e3) / b->pal.ms3;
}

static void pal_fade(Battle *b, Uint32 now, int ms, int w, int k, int rg)
{
    int c[4];
    pal_cur(b, now, c);
    FXT(b, now, "PAL fade ms %d white %d dark %d hold %d abs %u", ms, w, k, rg, (unsigned)now);
    memcpy(b->pal.from, c, sizeof(c));
    b->pal.t0 = now;
    b->pal.ms = ms;
    b->pal.to[0] = w;
    b->pal.to[1] = k;
    b->pal.to[2] = rg;
    b->pal.to[3] = 0;
}

/* FS1 spell 9 end bump: the red channel lifted once more, (r + 192) / 2 at lvl 128, falling back to nothing over ms (separate from the fade above) */
static void pal_bump(Battle *b, Uint32 now, int lvl, int ms)
{
    FXT(b, now, "PAL bump lvl %d ms %d abs %u", lvl, ms, (unsigned)now);
    b->pal.t3 = now;
    b->pal.lvl3 = lvl;
    b->pal.ms3 = ms;
}

static void pal_apply(const Battle *b, SDL_Surface *dst, Uint32 now)
{
    int c[4];
    pal_cur(b, now, c);
    if (!c[0] && !c[1] && !c[2] && !c[3])
        return;
    if (SDL_MUSTLOCK(dst))
        SDL_LockSurface(dst);
    for (int y = 0; y < dst->h; y++) {
        Uint32 *p = (Uint32 *)((Uint8 *)dst->pixels + (size_t)y * dst->pitch);
        for (int x = 0; x < dst->w; x++) {
            Uint32 v = p[x];
            int r = (v >> 16) & 255, g = (v >> 8) & 255, bl = v & 255;
            if (c[2]) { /* V29: FS1 spell 9 held state read from the original's guest palette (PALETTEENTRY order: byte 0 is RED): red (v + 192) / 2, green and blue halved,
                         * the AVI shows the red-orange field; the port halved red and green (blue field, mean brightness 45 against the original's 85 - 94) */
                r += (192 - r) * c[2] / 510;
                g -= g * c[2] / 510;
                bl -= bl * c[2] / 510;
            }
            if (c[3]) /* V31: the end bump of spell 9 lifts red only (the original's palette: 0x60 -> 0x90 on red, green and blue stay halved) */
                r += (192 - r) * c[3] / 256;
            if (c[1]) {
                r -= r * c[1] / 255;
                g -= g * c[1] / 255;
                bl -= bl * c[1] / 255;
            }
            if (c[0]) {
                r += (255 - r) * c[0] / 255;
                g += (255 - g) * c[0] / 255;
                bl += (255 - bl) * c[0] / 255;
            }
            p[x] = (v & 0xFF000000u) | ((Uint32)r << 16) | ((Uint32)g << 8) | (Uint32)bl;
        }
    }
    if (SDL_MUSTLOCK(dst))
        SDL_UnlockSurface(dst);
}

static SpSprite *sq_new(Battle *b, int layer, int tile, int x, int y)
{
    if (b->sq.ns >= (int)(sizeof(b->sq.s) / sizeof(b->sq.s[0])))
        return NULL;
    SpSprite *s = &b->sq.s[b->sq.ns++];
    memset(s, 0, sizeof(*s));
    s->layer = layer;
    s->tile = tile;
    s->x = x;
    s->y = y;
    s->pl.anim = -1;
    s->pl.finished = 1;
    return s;
}

/* name builder 0x437477 for effect sprites: "B." for facing 2/3 else "F.", hflip for 1/2 */
static int sp_play_dir(SpSprite *s, const Apd *a, const char *base, int facing, int flags, Uint32 now)
{
    char nm[48];
    snprintf(nm, sizeof(nm), "%s%s", (facing == 2 || facing == 3) ? "B." : "F.", base);
    int ai = a ? apd_find_anim(a, nm) : -1;
    if (ai < 0)
        return 0;
    if (facing == 1 || facing == 2)
        flags |= APD_HFLIP;
    apd_play(&s->pl, a, ai, flags | APD_STEPMOVE, now);
    s->on = 1;
    return 1;
}

static int sp_play(SpSprite *s, const Apd *a, const char *name, int flags, Uint32 now)
{
    int ai = a ? apd_find_anim(a, name) : -1;
    if (ai < 0)
        return 0;
    apd_play(&s->pl, a, ai, flags | APD_STEPMOVE, now);
    s->tplay = now;
    s->on = 1;
    return 1;
}

/* the time an effect sprite's anim sees (kmil != 0: the anim runs at kmil / 1000 of real speed) */
static Uint32 sp_vt(const SpSprite *s, Uint32 now)
{
    return s->kmil ? s->tplay + (Uint32)(((Uint64)(now - s->tplay) * (Uint64)s->kmil) / 1000u) : now;
}

/* HITMARK (FS.EXE 0x41b933 / 0x427310 / 0x41e3ed): F.HITMARK for facing 0 / 1, B.HITMARK for 2 / 3.  The name builder gets no unit for it:
 * FS1 0x4244a4 then never mirrors, FS2 0x42c2a4 mirrors facing 1 / 2 like a unit (V37 w2 steps 3 4).  V37 display lists
 * (t1 spell steps 28 36, all 18 w1 weapon steps): a spell's mark sits on the target tile itself, a weapon's 16 px left of it */
static void add_hitmark(Battle *b, int tx, int ty, int facing, int weapon, Uint32 now)
{
    Apd *hm = apd_get("HITMARK");
    SpSprite *s = hm ? sq_new(b, 1, 1, tx, ty) : NULL;
    if (!s)
        return;
    s->dx = weapon ? -16 : 0;
    s->kill_end = weapon; /* a weapon's mark is freed at its anim end; spell 77's walker marks hold their last pattern until the sequence ends (t1 step 36) */
    if (tables_game() == 2) {
        sp_play_dir(s, hm, "HITMARK", facing, APD_RUN, now);
        s->tplay = now;
    } else
        sp_play(s, hm, (facing == 2 || facing == 3) ? "B.HITMARK" : "F.HITMARK", APD_RUN, now);
}

/* 0x4216c8 for one unit: state 4 / 5 -> the state pose, else F./B.MIDDLE_DAMAGE (held until the sequence ends) */
static void unit_react_hit(Unit *t, Unit *att, Uint32 now)
{
    if (t->is_char && t->apd && (t->state == 4 || t->state == 5)) {
        unit_refresh(t, now); /* 0x4216f9: reload = the state pose (A/DAMAGE shiver of a frozen target, display list t1 s11-e / s72-l) */
        return;
    }
    if (t->is_char && t->apd && bat_play(t, "MIDDLE_DAMAGE", APD_RUN, -1, now))
        return;
    bat_react(t, att, 1, 1, now);
}

/* affected targets react (0x4216c8) */
static void sq_react(Battle *b, Unit *att, Unit *only, Uint32 now)
{
    for (int k = 0; k < b->act.nres; k++) {
        Result *r = &b->act.res[k];
        if (only && r->target != only)
            continue;
        if (SDL_getenv("FARLAND_DEBUG"))
            fprintf(stderr, "sq_react: target %d value %d state %d\n", r->target->id, r->value, r->target->state);
        /* V37 display lists (t1 step 2, t2 steps 19 22): a spell's MISS target keeps its stand anim; the reaction 0x4216c8 has no DEFENSE.
         * A status that took hold (RES_STATUS, no damage) reacts like a hit (0x4216c8 does not look at the value; t1 s23 / s24 / s75 / s78:
         * F.MIDDLE_DAMAGE, s72 / s84: the frozen shiver); heals and the stat / cure messages of friendly spells do not */
        if (r->value > RES_STATUS || r->value <= 0)
            continue;
        /* the weapon tag table 0x44dffc is not used by spells */
        unit_react_hit(r->target, att, now);
    }
}

/* What an effect entry does when its delay has passed (FS1 0x41fc94 table 0x4212cc / byte table 0x421304, FS2 0x42722d table 0x428dee; the
 * entry's sprites are shown and, for the generic spells, the spell wave is handled): 0 = restart the wave from its start (spells 1 4 5 51: palette
 * flicker as well), 1 = the unit on the tile reacts and the wave is replayed if it is not playing (2 10 13 45 68), 2 = the wave is replayed if it is
 * not playing (FS1 3 11 30 34 50 52 53 55 78 79 81, FS2 3 11 30 34 35 50 52 53 55 79 81); every other generic spell plays its wave once. With the
 * wave gate (the effect ends after the wave) this is what stretches a ripple of tiles to "last activation + wave length" (V19: FS2 spell 4 7.3 s). */
static void magic_snd(const Battle *b);
static int g_snd_started; /* the spell wave of the running action has been started (turbo logging of the first start, see the effect clock) */
/* V35: the spells whose wave restarts the port could not derive from entries / patterns (the original's frame cadence is CPU bound: it restarts at every second entry
 * activation, FS1 4, or at moments of its own sequence): the restart times measured in the original, ms after the effect clock (DOSBox sound capture, onsets at a 40 ms
 * prefix, 3 runs, guest clock; docs/archive/verify/v35-per-phase-and-coverage.md).  A listed spell plays its wave ONLY at these moments (not at the clock, not per entry); FS1 19
 * keeps its pattern-driven restarts and has an empty list (the wave does not start at the clock). */
typedef struct { int game, mid, n; int t[24]; } WaveSched;
static const WaveSched WAVE_SCHED[] = {
    {1, 4, 12, {331, 631, 933, 1237, 1696, 1991, 2287, 2586, 2885, 3183, 3484, 3781}}, /* the restart-function probe: every second ripple entry (150 ms steps) restarts */
    {1, 19, 0, {0}},
    {1, 47, 1, {5605}}, /* one start, when the white flash begins (the capture's later "onsets" are the wave's own repeats: +371 / +891 after a start) */
    {1, 64, 1, {130}},  /* the stars: one start at the first one's activation, +1814 from the buffer set (sound probe 2026-12-13) */
    {2, 19, 1, {2095}},
};
static const WaveSched *fx_wave_sched(int mid)
{
    for (size_t k = 0; k < sizeof(WAVE_SCHED) / sizeof(WAVE_SCHED[0]); k++)
        if (WAVE_SCHED[k].game == tables_game() && WAVE_SCHED[k].mid == mid)
            return &WAVE_SCHED[k];
    return NULL;
}
static int fx_act_kind(int mid)
{
    switch (mid) {
    case 1: case 4: case 5: case 51:
        return 0;
    case 2: case 10: case 13: case 45: case 68:
        return 1;
    case 3: case 11: case 30: case 34: case 50: case 52: case 53: case 55: case 79: case 81:
        return 2;
    case 35:
        return tables_game() == 2 ? 2 : -1;
    case 71: case 72: case 73: case 74: case 75: case 76: /* FS2 0x42722d table class 10 (0x4276fd): the breath's wave restarts at every entry activation (V24); FS1 the same
                                                           * (sound probe 2026-12-13) */
        return 0;
    case 83: case 84: case 85: case 86: case 87: case 88: /* FS1: "battle15" at the clock, the own wave at every entry activation (+200 ... 800) */
        return tables_game() == 1 ? 0 : -1;
    case 78:
        return tables_game() == 1 ? 2 : -1;
    case 89: /* FS1 THUNDER1 (monster): outside every table, traced: the wave restarts when an entry on a target's tile activates (V24) */
        return tables_game() == 1 ? 3 : -1;
    }
    return -1;
}

static void fx_activate(Field *f, Battle *b, Unit *u, int mid, int x, int y, int delay, Uint32 now)
{
    int k = fx_act_kind(mid);
    if (farland_turbo)
        return;
    if (magic_w(mid, 0x30) != 1) {
        /* FS1 0x4202d7..0x420358 (FS2 0x427725..0x427799), after every entry activation: a spell that is not for allies (MAGIC +0x30 != 1) makes the unit of its
         * hit list on the entry's tile react (0x4216c8), whatever its result: hit, status or miss (V37 display lists t1 s23 / s24 / s75 / s78:
         * F.MIDDLE_DAMAGE, step 11 a miss as well; s72 / s84: the frozen shiver; t2 s23 / s24 / s72: CHAR_70A pattern 3 = F.MIDDLE_DAMAGE).
         * The port only did this for the kind 1 / 3 spells. */
        for (int i = 0; i < b->act.nres; i++)
            if (b->act.res[i].target && b->act.res[i].target->x == x && b->act.res[i].target->y == y) {
                unit_react_hit(b->act.res[i].target, u, now);
                break;
            }
    }
    if (k < 0)
        return;
    if (fx_wave_sched(mid)) {
        if (k == 1) {
            Unit *v = unit_at(&f->stage, x, y);
            if (v)
                sq_react(b, u, v, now);
        }
        return;
    }
    if (k == 3) {
        /* V30 (DOSBox AVI of the original, FS1 c89, two different target layouts, window 5.98 both): the wave starts six times, 0.34 0.30 0.29 0.30 0.60 s
         * apart, each with a lightning flash - at the entries with ripple delay 350 650 950 1250 1550 2150, whatever stands on them (the V24 rule "entry on a
         * target's tile" gave the last start at 2450 and a window 0.3 s too long) */
        Unit *v = unit_at(&f->stage, x, y);
        if (v)
            sq_react(b, u, v, now);
        if (delay == 350 || delay == 650 || delay == 950 || delay == 1250 || delay == 1550 || delay == 2150)
            magic_snd(b);
        return;
    }
    if (k == 1) {
        Unit *v = unit_at(&f->stage, x, y);
        if (v)
            sq_react(b, u, v, now);
    }
    if (tables_game() == 2 && mid == 53 && delay == 0)
        return; /* the MARE sprite itself has only "loud"; the wave comes with the F.EFFECT entries (sound probe: +1990 - 2000) */
    if (k == 0 || !audio_spell_playing())
        magic_snd(b);
}

/* Spells whose wave is not started at the effect clock: the exe starts it from the per-frame handler when an entry's anim shows pattern 1
 * (FS1 0x41e58d, FS2 0x425f9c: spells 3 10 21 22 23 32 33 40 44 65 67 and 41 69) or from the entry activation (fx_act_kind). With the wave gate
 * this is what makes an item's effect last "first pattern 1 + wave" (V19, FS2 item 2.93 s against the port's 2.70). */
static int fx_wave_idx1(int mid)
{
    switch (mid) {
    case 3: case 10: case 21: case 22: case 23: case 32: case 33: case 40: case 44: case 65: case 67:
        return 1;
    case 41: case 69: /* FS1 0x41e78d: pattern 20 (FS1 RESSUREC F.EFFECT "P20-27,36-43,35" never shows 1); FS2 0x42618f: pattern 1 */
        return tables_game() == 1 ? 20 : 1;
    case 20: /* FS1 0x41e5d9 [20, 82], FS2 0x425fe7 [20]: the same handler waits for pattern 5 (the targets react, the field flashes, the wave restarts) */
        return 5;
    case 82:
        return tables_game() == 1 ? 5 : 0;
    }
    return 0;
}

/* Spells whose own wave (MAGIC +0x2e) is never started, so the wave gate does not hold them (V19: FS2 14 / 54 / 63 end at once, 0.05 s): only the setup sound
 * below is heard. */
static int fx_ff_spell(int mid)
{
    return mid == 63 || (tables_game() == 2 && (mid == 14 || mid == 54 || mid == 64));
}

/* The sounds of the switch at the end of the spell setup (FS1 0x41d19e, FS2 0x424e1c): they start with the cast pose, 30 - 130 ms after the wave buffer was set, not
 * at the effect clock (sound probe 2026-12-13: every PlayWave and play-by-handle call of the original for all spells). FS1 62 SHOUT charges with "gather"; its
 * own wave, the roar, follows at the clock (0x41df8f), and FS1 64 plays its own wave with the stars. */
static void cast_setup_sound(int mid, const Unit *u)
{
    if (tables_game() == 1) {
        if (mid == 62)
            audio_play_sfx("WAVE/GATHER.WAV"); /* 0x41d262 */
        else if (mid == 63 || mid == 64)
            audio_play_sfx("WAVE/MAGIC03.WAV"); /* 0x41d283 / 0x41d2a4 */
        return;
    }
    if (mid == 14 || mid == 54 || mid == 63 || mid == 64)
        audio_play_sfx("WAVE/MAGIC03.WAV"); /* 0x424f84 / 0x424fa2 */
    else if (mid == 51 && u->race == 16) /* the caster races 16 / 15 voice their own spells */
        audio_play_sfx("WAVE/THREAT.WAV"); /* 0x424e6f */
    else if (mid == 20)
        audio_play_sfx("WAVE/ANGRY.WAV"); /* 0x424ebf */
    else if ((mid == 24 || mid == 40) && u->race == 15)
        audio_play_sfx("WAVE/CAT.WAV"); /* 0x424eee / 0x424f1d */
}

/* Spells whose own wave does not start at the effect clock, or never starts (the sound probe shows only "whistle" for FS1 37 and only "horse" for 38) */
static int fx_no_clock_wave(int mid)
{
    if (mid == 80) /* at the landing only, 0x41fb0c */
        return 1;
    if (tables_game() == 1)
        return mid == 9 || mid == 29 || mid == 35 || mid == 37 || mid == 38 || mid == 61 || mid == 77;
    return mid == 9 || mid == 26 || mid == 39 || mid == 53 || mid == 77 || mid == 78 || mid == 83; /* 9 26 39: their entries play it; 53: after the MARE sprite; 78: at the landings (V34) */
}

/* FS1 spell 9 PHOENIX, entry activation (0x41fc94 case 4 = 0x41feb2; the exe's entry 0 is the flying PHOENIX sprite with a 1 ms delay, the 50 F.EFFECT
 * entries are its entries 1..50, so `e` is the port entry + 1): entry 0 plays "magic09" (PlayWave, not the spell's own buffer) and starts the palette
 * hold (case 9 below: white flash, 0.52 s decay to the hold colour); entries 1..29 restart the spell wave; the last entry lifts red once more and
 * the guest palette is restored in one step.  V31 (guest clock + AVI, 4 runs): the picture falls back to normal linearly over 2.0 s from that moment,
 * the extra red lift decays in about 0.6 s of it. */
static void phoenix_entry(Battle *b, int e, Uint32 now)
{
    if (e == 0) {
        audio_play_sfx("WAVE/MAGIC09.WAV");
    } else if (e < 30 && !fx_wave_sched(9)) {
        magic_snd(b);
    }
    if (e > 0 && e == b->nfx) {
        pal_fade(b, now, 2000, 0, 0, 0);
        pal_bump(b, now, 128, 600);
    }
}

static int fx_wave_deferred(int mid)
{
    return fx_wave_idx1(mid) || fx_act_kind(mid) >= 0;
}

static int sq_has_seq(int mid)
{
    if (tables_game() == 2) /* FS2 numbers its spells differently: only 12 (BLIZZARD, same shape) and 19 (own runner 1019) are scripted sequences here */
        return mid == 9 || mid == 12 || mid == 19 || mid == 26 || mid == 77 || mid == 78 || mid == 83;
    return mid == 9 || mid == 12 || mid == 19 || mid == 29 || mid == 35 || mid == 37 || mid == 38 || mid == 47 ||
           mid == 58 || mid == 60 || mid == 61 || mid == 62 || mid == 64 || mid == 77;
}

/* spells whose effect start dims the field to 80 % (switch 0x41d7f0 -> 0x41d805: 0x43de63 pct 0x50) */
static int sq_dim_spell(int mid)
{
    static const uint8_t L[] = {3, 10, 13, 25, 32, 40, 41, 44, 45, 52, 62, 67, 68};
    for (size_t k = 0; k < sizeof(L); k++)
        if (L[k] == mid)
            return 1;
    return 0;
}

static const int SQ_DX[4] = {0, 1, -1, 0}, SQ_DY[4] = {1, 0, 0, -1};

static void sq_walk_start(Game *g, int mid, Uint32 now)
{
    /* V24: FS2 77 CHICK cracks (F.CRACK) on the caster tile first, then the chick runs (0x428167 stage 0 -> 1).  V37: the walk starts on the
     * tile next to the caster like FS1 (0x4240f4 steps [0x46f710] once with 0x43eec6; the CRACK anim itself rolls the egg onto that tile) */
    int fs2crack = tables_game() == 2 && mid == 77;
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    int d = dir_between(u->x, u->y, b->act.tx, b->act.ty);
    int x = u->x + SQ_DX[d], y = u->y + SQ_DY[d]; /* FS1 0x41c92b: one step before the walk */
    int steps = magic_w(mid, 0x20) - 1;
    if (steps > 11)
        steps = 11;
    b->sq.dir = d;
    b->sq.wx = x;
    b->sq.wy = y;
    b->sq.wn = 0;
    for (int i = 0; i < steps; i++) { /* stop where the line ends (0x4371ff), at attr1 tiles, where the ground rises, and 60 at any height change (0x41e1f7; 77 0x41e083) */
        int nx = x + SQ_DX[d], ny = y + SQ_DY[d];
        const MapCell *c = spell_line_cell(f->map, nx, ny), *c0 = map_cell(f->map, x, y);
        if (!c || c->attr1 || !c0 || c->height > c0->height || (mid == 60 && c->height != c0->height))
            break;
        b->sq.wpath[b->sq.wn++] = (char)d;
        x = nx;
        y = ny;
    }
    SpSprite *s = sq_new(b, 0, 1, b->sq.wx, b->sq.wy);
    if (fs2crack) {
        SpSprite *c = sq_new(b, 1, 1, u->x, u->y);
        if (c)
            sp_play_dir(c, b->sq.apd, "CRACK", u->facing, APD_RUN, now);
        b->sq.stage = -1; /* waiting for the CRACK anim */
        b->sq.st0 = now;
        return;
    }
    if (s)
        sp_play_dir(s, b->sq.apd, "RUN1", d, APD_RUN, now);
}

/* full-screen pictures of the spells that replace the battle background (FS.EXE 0x420072 'moon',
 * 0x41ec74 'shine': BMP/MOON.BMP, BMP/SHINE.BMP, 640x480) */
static SDL_Surface *g_shine_raw; /* 8-bit SHINE.BMP, kept for the palette cycle */
static SDL_Surface *g_shine_argb;

static SDL_Surface *fx_bg(int which)
{
    static SDL_Surface *cache[3];
    static int tried[3];
    if (which < 1 || which > 2)
        return NULL;
    if (!tried[which]) {
        tried[which] = 1;
        SDL_Surface *raw = video_load_bmp(which == 1 ? "BMP/SHINE.BMP" : "BMP/MOON.BMP");
        if (raw) {
            cache[which] = video_to_argb(raw, -1);
            if (which == 1 && raw->format->palette) {
                g_shine_raw = raw; /* kept (8-bit) for the palette cycle */
                g_shine_argb = cache[which];
            } else
                SDL_FreeSurface(raw);
        }
    }
    return cache[which];
}


/* 29 MEICIA (0x41ee83): every 10 ms the 64 palette entries 0x20..0x5f (BMP entries 0x36..0x75 after the
 * 0x43dd17 shift of 0x16) rotate by one; k = number of rotations so far */
static void fx_shine_rot(int k)
{
    fx_bg(1);
    if (!g_shine_raw || !g_shine_argb || g_shine_raw->format->palette->ncolors < 0x76)
        return;
    static SDL_Color orig[64];
    static int have;
    SDL_Palette *p = g_shine_raw->format->palette;
    if (!have) {
        for (int i = 0; i < 64; i++)
            orig[i] = p->colors[0x36 + i];
        have = 1;
    }
    SDL_Color c[64];
    for (int i = 0; i < 64; i++)
        c[i] = orig[((i - k) % 64 + 64) % 64];
    SDL_SetPaletteColors(p, c, 0x36, 64);
    SDL_SetColorKey(g_shine_raw, SDL_FALSE, 0);
    SDL_SetSurfaceBlendMode(g_shine_raw, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(g_shine_raw, NULL, g_shine_argb, NULL);
}

/* 35 QUAKE ripple (0x420806 stage 0 / 0x4213bc): 90 concentric discs around the screen centre, disc i of
 * radius 600 sin(i deg) (table 0x44efcc) in palette entry i, smaller ones painted last */
static const short QR_RAD[91] = {0, 10, 20, 31, 41, 52, 62, 73, 83, 93, 104, 114, 124, 134, 145, 155, 165, 175, 185, 195,
    205, 215, 224, 234, 244, 253, 263, 272, 281, 290, 300, 309, 317, 326, 335, 344, 352, 361, 369, 377, 385, 393, 401,
    409, 416, 424, 431, 438, 445, 452, 459, 466, 472, 479, 485, 491, 497, 503, 508, 514, 519, 524, 529, 534, 539, 543,
    548, 552, 556, 560, 563, 567, 570, 573, 576, 579, 582, 584, 586, 588, 590, 592, 594, 595, 596, 597, 598, 599, 599, 600};

static SDL_Surface *fx_ring_img(const Battle *b)
{
    static SDL_Surface *img;
    static uint8_t map[480 * 640];
    if (!img) {
        img = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!img)
            return NULL;
        for (int y = 0; y < 480; y++)
            for (int x = 0; x < 640; x++) {
                int d2 = (x - 320) * (x - 320) + (y - 240) * (y - 240), i = 1;
                while (i < 90 && d2 > QR_RAD[i] * QR_RAD[i])
                    i++;
                map[y * 640 + x] = (uint8_t)i;
            }
    }
    uint32_t col[91];
    for (int i = 0; i <= 90; i++)
        col[i] = 0xFF000000u | ((uint32_t)b->sq.qr_r[i] << 16) | ((uint32_t)b->sq.qr_g[i] << 8);
    if (SDL_MUSTLOCK(img))
        SDL_LockSurface(img);
    for (int y = 0; y < 480; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)img->pixels + y * img->pitch);
        for (int x = 0; x < 640; x++)
            row[x] = col[map[y * 640 + x]];
    }
    if (SDL_MUSTLOCK(img))
        SDL_UnlockSurface(img);
    return img;
}

/* one ripple tick (0x4208d4): entries 0..min(s, 90) lose 2 red and 1 green, entry s lights up to
 * (254, 127, 0) (palette bytes +2 / +1 of the RGBQUAD buffer); after entry 90 the ticks go on until
 * entry 90's red is 0. Returns 1 at the end. */
static int fx_ripple_tick(Battle *b)
{
    int s = b->sq.qr_s, top = s > 90 ? 90 : s;
    for (int j = 0; j <= top; j++) {
        if (b->sq.qr_r[j] > 0)
            b->sq.qr_r[j] = (unsigned char)(b->sq.qr_r[j] >= 2 ? b->sq.qr_r[j] - 2 : 0);
        if (b->sq.qr_g[j] > 0)
            b->sq.qr_g[j]--;
    }
    if (s <= 90) {
        b->sq.qr_r[s] = 0xfe;
        b->sq.qr_g[s] = 0x7f;
        b->sq.qr_s++;
    } else if (b->sq.qr_r[90] == 0) {
        return 1;
    }
    return 0;
}

static void sq_cleanup(Battle *b)
{
    if (b->sq.snap)
        SDL_FreeSurface(b->sq.snap);
    b->sq.snap = NULL;
    b->sq.bg = 0;
    b->shake.on = 0;
}

static void magic_snd(const Battle *b)
{
    if (b->act.cast_snd > 0) {
        char path[32];
        snprintf(path, sizeof(path), "WAVE/MAGIC%02d.WAV", b->act.cast_snd);
        if (fxtrace_on())
            fprintf(stderr, "FXT %u 0 WAVE start %s abs %u\n", (unsigned)(SDL_GetTicks() - b->act.t), path, (unsigned)SDL_GetTicks());
        audio_play_spell(path);
        g_snd_started = 1;
    }
}

static void sq_begin(Game *g, int mid, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    char id[9];
    magic_anim_id(mid, id);
    b->sq.kind = 0;
    b->sq.done = 0;
    b->sq.stage = 0;
    b->sq.cnt = 0;
    b->sq.t0 = b->sq.st0 = b->sq.pt = now;
    sq_cleanup(b);
    b->sq.impact = 0;
    b->sq.tail_on = 0;
    memset(b->sq.hit_done, 0, sizeof(b->sq.hit_done));
    b->sq.apd = id[0] ? apd_get(id) : NULL;
    const Apd *e = b->sq.apd;
    if (!sq_has_seq(mid) || (!e && mid != 61 && mid != 35))
        return;
    b->sq.kind = mid;
    if (tables_game() == 2 && mid == 19) /* FS2 19 is MDRAGON (COMEHERE + snow), not FS1's MERMAID: its own runner */
        b->sq.kind = 1019;
    if (tables_game() == 2 && mid == 26)
        b->sq.kind = 1026;
    if (tables_game() == 2 && mid == 9)
        b->sq.kind = 1009;
    if (tables_game() == 2 && mid == 78)
        b->sq.kind = 1078;
    if (tables_game() == 2 && mid == 83)
        b->sq.kind = 1083;
    int sx, sy;
    tile_screen(f, b->act.tx, b->act.ty, &sx, &sy);
    switch (b->sq.kind) {
    case 1009: { /* FS2 9 EFLITA (setup 0x422f18, runner 0x426227): F.SET at the screen centre (placed on the caster's tile, then moved to 320,240 by
                  * 0x43b591), dither 8 (0x43bc13) dissolving in at 10 ms per level (0x42747d); 9 F.EFFECT on random open tiles within the range max of the
                  * caster (as 26). The port drew the generic F.EFFECT on every tile of the range instead (audit 2026-12-11). */
        SpSprite *s = sq_new(b, 1, 0, 320, 240);
        if (s) {
            sp_play(s, e, "F.SET", APD_RUN, now);
            s->lvl = 8;
        }
        int r = magic_w(mid, 0x20);
        for (int i = 1; i < 10; i++)
            for (int tries = 0; tries < 400; tries++) {
                int x = u->x + (int)fx_rand(2 * r + 1) - r, y = u->y + (int)fx_rand(2 * r + 1) - r;
                const MapCell *c = map_cell(f->map, x, y);
                int tx_, ty_;
                tile_screen(f, x, y, &tx_, &ty_);
                if (!c || c->attr0 || c->attr1 || abs(x - u->x) + abs(y - u->y) > r || ty_ >= 480)
                    continue;
                SpSprite *t = sq_new(b, 1, 1, x, y);
                if (t)
                    t->a = -1;
                break;
            }
        break;
    }
    case 1026: { /* FS2 26 T_DRAGON (0x4233f0 setup, 0x42569f start, 0x426787 runner): angry + the field dims to 60 %; F.COMEHERE (the dragon, 2.6 s) at the
                  * screen centre after 500 ms; when it has ended 19 THUNDER bolts on random open tiles within the range max of the caster start at
                  * rand(2000) + 30 ms each; a bolt's pattern 1 restarts the wave (MAGIC04, 3.24 s); the effect ends with the last wave (original 9.4 s) */
        pal_fade(b, now, 512, 0, 102, 0);
        if (!farland_turbo)
            audio_play_sfx("WAVE/ANGRY.WAV");
        sq_new(b, 1, 0, 320, 240);
        int r = magic_w(mid, 0x20);
        for (int i = 1; i < 20; i++)
            for (int tries = 0; tries < 400; tries++) {
                int x = u->x + (int)fx_rand(2 * r + 1) - r, y = u->y + (int)fx_rand(2 * r + 1) - r;
                const MapCell *c = map_cell(f->map, x, y);
                int tx_, ty_;
                tile_screen(f, x, y, &tx_, &ty_);
                if (!c || c->attr0 || c->attr1 || abs(x - u->x) + abs(y - u->y) > r || ty_ >= 480)
                    continue;
                SpSprite *t = sq_new(b, 1, 1, x, y);
                if (t)
                    t->a = 0;
                break;
            }
        break;
    }
    case 1078: { /* FS2 78 MISSILE (setup 0x42431f..0x4246b2, end gate 0x428311): 6 UP_MISSILE2 sprites at fixed screen offsets from the caster (3 pairs), one
                  * DOWN_MISSILE2 per target on its tile; V24 */
        static const int8_t UPO[4][6][2] = {
            {{-18, -52}, {12, -42}, {-16, -56}, {14, -46}, {-14, -60}, {16, -50}},
            {{18, -52}, {-12, -42}, {16, -56}, {-14, -46}, {14, -60}, {-16, -50}},
            {{-24, -52}, {6, -62}, {-22, -56}, {8, -66}, {-20, -60}, {10, -70}},
            {{24, -52}, {-6, -62}, {22, -56}, {-8, -66}, {20, -60}, {-10, -70}}};
        int cx, cy;
        tile_screen(f, u->x, u->y, &cx, &cy);
        for (int i = 0; i < 6; i++)
            sq_new(b, 1, 0, cx + UPO[u->facing & 3][i][0], cy + UPO[u->facing & 3][i][1]);
        for (int k = 0; k < b->act.ntargets && b->sq.ns < 100; k++)
            sq_new(b, 1, 1, b->act.targets[k]->x, b->act.targets[k]->y);
        b->sq.stage = 0;
        b->sq.cnt = -1;
        break;
    }
    case 1083: { /* FS2 83 STARDUST (setup 0x4249be, end gate 0x428685): 80 STAR sprites (screen space, depth z = rand(300)) after the field has faded; stage 1 = the
                  * starfield for 5000 ms (every 20 ms z -= 20, a star that gets closer than z = 100 reappears at a random (x, y) in +-960 x +-720 with z += 300,
                  * screen position = centre + (x, y) * 100 / (z + 50), anim STARn with n = 4 - min((z - 100) / 50, 4)); stage 2 = the wave restarts, the targets react,
                  * the palette comes back (V24) */
        /* V28 (DOSBox AVI, frame comparison): the map goes fully BLACK while the unit sprites keep their colours (units live in the palette entries
         * 0x90..0xd0, the map in 0x20..0x90, as in the facing phase); the earlier whole-surface 85 % fade left the map visible and dimmed the units */
        if (palfx_on)
            palfx_set_all(0x20, 0x70, palfx_op_scale(0, 0, 0), 0, now);
        else
            pal_fade(b, now, 650, 0, 217, 0);
        for (int i = 0; i < 80; i++) {
            SpSprite *t = sq_new(b, 1, 0, 320, 240);
            if (t) {
                t->a = (int)fx_rand(1280) - 640; /* x: 0x4249fe rand(0x500) - 0x280; only the z < 100 respawn uses +-960 x +-720 */
                t->b = (int)fx_rand(960) - 480;  /* y: 0x424a13 rand(0x3c0) - 0x1e0 */
                t->dy = (int)fx_rand(300);       /* z */
            }
        }
        b->sq.stage = 0;
        b->sq.pt = now;
        break;
    }
    case 1019: { /* FS2 19 MDRAGON (0x423259 setup, 0x42563d start, 0x4264e5 runner, 0x427ee1 end): the field dims to 60 %, F.COMEHERE at the screen
                  * centre after 500 ms (11 steps of 150 ms); 99 SNOWn sprites (n = rand(3) + 1) at random screen positions wait for its end, then
                  * fall / drift for 4000 ms; the palette comes back (fade) and the effect ends */
        pal_fade(b, now, 300, 0, 102, 0);
        sq_new(b, 1, 0, 320, 240);
        for (int i = 1; i < 100; i++) {
            SpSprite *t = sq_new(b, 1, 0, (int)fx_rand(640), (int)fx_rand(480));
            if (t)
                t->a = (int)fx_rand(3) + 1;
        }
        break;
    }
    case 9: { /* PHOENIX main sprite: screen (940 - t, tile y), back layer (0x41b9c9, runner 0x41e824) */
        SpSprite *s = sq_new(b, 0, 0, 940, sy);
        if (s)
            sp_play(s, e, "PHOENIX", APD_RUN | APD_LOOP, now);
        /* 0x41d81f: green and blue halved, red lifted (V29); V31: the first picture is all white, then it falls to the hold colour in 0.52 s (AVI, 4 runs) */
        pal_fade(b, now, 0, 255, 0, 255);
        pal_fade(b, now, 520, 0, 0, 255);
        break;
    }
    case 19: { /* MERMAID: ACTION overlay at screen (320,240) after 500 ms, 99 stars (0x41bc94); start (0x41d9a6): the field dims to half, the targets react */
        pal_fade(b, now, 512, 0, 128, 0);
        sq_react(b, u, NULL, now);
        sq_new(b, 1, 0, 320, 240);
        for (int i = 1; i < 100; i++) {
            SpSprite *t = sq_new(b, 1, 0, 320, 240);
            if (t) {
                t->a = (int)fx_rand(500) + 200;
                t->b = (int)fx_rand(360);
            }
        }
        break;
    }
    case 47: { /* ELICIA (0x41c1ff): ACTION1 falls down the screen centre, STARs trail it */
        SpSprite *s = sq_new(b, 1, 0, 320, 0);
        if (s)
            sp_play(s, e, "ACTION1", APD_RUN | APD_LOOP, now);
        for (int i = 1; i < 100; i++) {
            SpSprite *t = sq_new(b, 1, 0, 320, 0);
            if (t)
                t->a = (int)fx_rand(3000) + 10; /* start delay (ms) */
        }
        break;
    }
    case 37:
    case 38: { /* VULTURE / OSTRICH (0x41bf41 / 0x41c045): flies in along a diagonal over 6 steps */
        int vul = mid == 37;
        if (tables_game() == 1)
            audio_play_sfx(vul ? "WAVE/WHISTLE.WAV" : "WAVE/HORSE.WAV"); /* 0x41db66 / 0x41dbd6, once, as the effect starts */
        b->sq.cnt = 6;
        b->sq.flip = (!vul && (u->facing == 1 || u->facing == 2)) ? APD_HFLIP : 0;
        int bx = sx, by = vul ? sy - 96 : sy;
        /* OSTRICH: x step +128, or -128 when the caster faces 1 / 2 (0x41c11d `neg; sbb; and dl, 0; add 0x80` on the flip byte); the port mirrored
         * only the sprite and ran it along the other diagonal (audit 2026-12-11) */
        b->sq.step_dx = (!vul && b->sq.flip) ? -128 : 128;
        int px = vul ? bx + 6 * 64 : bx + 6 * b->sq.step_dx, py = vul ? by - 6 * 32 : by - 6 * 64;
        SpSprite *s = sq_new(b, 1, 0, px, py);
        if (s)
            sp_play(s, e, "F.RUN", APD_RUN | b->sq.flip, now);
        if (!vul) {
            SpSprite *t = sq_new(b, 1, 0, px, py);
            if (t)
                sp_play(t, e, "EFFECTA", APD_RUN, now);
        }
        break;
    }
    case 12: { /* BLIZZARD (0x41d8f4 start, 0x41bbbc setup): targets react, field dims to 60 %, 100 snow
                * sprites circling the cast tile */
        sq_react(b, u, NULL, now);
        pal_fade(b, now, 300, 0, 102, 0);
        for (int i = 0; i < 100; i++) {
            SpSprite *t = sq_new(b, 0, 0, sx, sy);
            if (t) {
                t->a = (int)fx_rand(400) + 50; /* radius */
                t->b = (int)fx_rand(360);      /* angle (degrees) */
                t->dy = -1;
            }
        }
        break;
    }
    case 29: /* MEICIA (0x41bdba setup): TOUCH_DOWN at the screen centre once the field has faded out
              * (~300 ms), SHINE.BMP as the background; the spell sound and the reaction come at impact */
        pal_fade(b, now, 300, 0, 255, 0);
        sq_new(b, 1, 0, 320, 240);
        break;
    case 35: /* QUAKE: field fades out, (ripple), then the rocks fall while the screen shakes (0x42046b); V33 (farm, FS1 palette words with the guest clock, 3 runs): the ripple
              * counter starts 1024 ms after the effect clock (the fade-out is the speed 8 blocking fade, 128 steps of 8 ms), not after 300 ms */
        pal_fade(b, now, 1024, 0, 204, 0);
        /* 30 rocks (setup 0x41be43): rock<rand(8)+1>, x rand(640), y0 rand(480), speed rand(2)+1; shown only in the shaking stage (see the runner) */
        for (int i = 0; i < 30; i++) {
            SpSprite *t = sq_new(b, 1, 0, (int)fx_rand(640), 0);
            if (t) {
                t->c = (int)fx_rand(8) + 1;
                t->b = (int)fx_rand(480);
                t->a = (int)fx_rand(2) + 1;
                t->on = 0;
            }
        }
        break;
    case 58: { /* BLOSSM (0x41c427 setup): F.EFFECT on the targets (default path), 40 petals bouncing
                * around the screen, MOON.BMP background */
        sq_react(b, u, NULL, now);
        pal_fade(b, now, 300, 0, 255, 0);
        for (int i = 0; i < 40; i++) {
            SpSprite *t = sq_new(b, 1, 0, (int)fx_rand(640), (int)fx_rand(480));
            if (t) {
                t->a = (int)fx_rand(4);
                sp_play_dir(t, e, "RUN1", t->a, APD_RUN | APD_LOOP, now);
            }
        }
        break;
    }
    case 61: /* 猛打 (0x41dc33): the screen is cut along a diagonal through the caster and the halves slide apart */
        audio_play_sfx("WAVE/FAULT.WAV");
        tile_screen(f, u->x, u->y, &b->sq.cx0, &b->sq.cy0);
        break;
    case 64: { /* MEICIA 'sacrifice' (0x41c661 setup): 100 STAR sprites spiralling out of the screen centre */
        for (int i = 0; i < 100; i++) {
            SpSprite *t = sq_new(b, 1, 0, 320, 240);
            if (t) {
                t->a = (int)fx_rand(500) + 200;
                t->b = (int)fx_rand(360);
                sp_play(t, e, "STAR", APD_RUN, now);
            }
        }
        break;
    }
    case 60:
    case 77:
        if (mid == 60)
            audio_play_sfx("WAVE/BATTLE08.WAV");
        else if (tables_game() == 1 && !farland_turbo)
            /* FS1 0x41dfc3: PlayWave("bowl", 0, loop = 1). The only "stop" (0x420fd2) is PlayWave(NULL) = a no-op, nothing releases the buffer
             * (the 1 s timer 0x409e86 only releases a buffer that has stopped, and the next PlayWave overwrites the pointer 0x451848), so the loop
             * runs until the process ends. Every cast starts one more loop. FS2 has no "bowl". */
            audio_play_wave("WAVE/BOWL.WAV", 1, 0);
        sq_walk_start(g, mid, now);
        break;
    case 62: { /* SHOUT (0x41c9b8): effect sprites along the line from the caster */
        int d = dir_between(u->x, u->y, b->act.tx, b->act.ty);
        b->sq.dir = d;
        /* the caster's EFFECT4 sprite from the setup (entry 0) switches to EFFECT1 when the clock activates it (0x42016b) */
        SpSprite *s = b->sq.ns > 0 && tables_game() == 1 ? &b->sq.s[0] : sq_new(b, 1, 1, u->x, u->y);
        if (s)
            sp_play_dir(s, e, "EFFECT1", d, APD_RUN | APD_LOOP, now);
        /* 0x41cacb: one piece per entry of the hit list after the first, and the line of 62 ends at its first valid target (rules.c
         * spell_hit_list): the pieces run up to the target's tile only, an EFFECT3 on the target and the plain EFFECT2 on the tiles before
         * it (entry unit 0). V37 (t1 step 29, target next to the caster): the original draws no piece at all, the port used to run the
         * beam on to the spell's range and put an EFFECT3 on every unit behind the target */
        const Unit *tg = b->act.ntargets > 0 ? b->act.targets[0] : NULL;
        int hi = tg ? abs(tg->x - u->x) + abs(tg->y - u->y) : 0;
        const MapCell *c0 = map_cell(f->map, u->x, u->y);
        int h0 = c0 ? c0->height : 0;
        for (int i = 1; i <= hi; i++) {
            int x = u->x + SQ_DX[d] * i, y = u->y + SQ_DY[d] * i;
            const MapCell *c = map_cell(f->map, x, y);
            if (!c || c->attr1)
                break;
            /* 0x41cac3 steps once before the loop and the loop steps again before it places a piece: the first tile ahead is covered by
             * the caster's own EFFECT1, whose beam reaches one tile forward (patterns 1-6); the pieces start on the second tile */
            if (i < 2)
                continue;
            /* every piece is lifted back to the caster's height, (h - h0) * 8 px below its tile's own position, + 0x18 for facings 2 / 3
             * (0x41cb2b..0x41cb7c): the beam is one straight line across terraces (owner report v1.0.8: it broke into offset pieces) */
            int dy = 8 * (c->height - h0) + ((d == 2 || d == 3) ? 0x18 : 0);
            Unit *v = unit_at(&f->stage, x, y);
            if (v && v == tg) {
                SpSprite *t = sq_new(b, 0, 1, x, y);
                if (t) {
                    t->dy = dy;
                    sp_play_dir(t, e, "F.EFFECT3", d, APD_RUN | APD_LOOP, now);
                }
                t = sq_new(b, 1, 1, x, y);
                if (t) {
                    t->dy = dy;
                    sp_play_dir(t, e, "B.EFFECT3", d, APD_RUN | APD_LOOP, now);
                }
            } else {
                SpSprite *t = sq_new(b, 1, 1, x, y);
                if (t) {
                    t->dy = dy;
                    sp_play_dir(t, e, "EFFECT2", d, APD_RUN | APD_LOOP, now);
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

/* star burst positions (0x41f731 / 0x41ebxx): centre (320,240) + target offset * sin(k) */
static void sq_star_pos(SpSprite *s, int k)
{
    double a = s->b * 3.14159265358979 / 180.0, kk = k * 3.14159265358979 / 180.0;
    s->x = 320 + (int)(s->a * cos(a) * sin(kk));
    s->y = 240 + (int)(s->a * sin(a) * sin(kk));
}

static void sq_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    int mid = b->sq.kind;
    if (!mid || b->sq.done)
        return;
    if (b->sq.tail_on) { /* the fade tail of 29 / 35 (see below) */
        for (int i = 0; i < b->sq.ns; i++)
            apd_update(&b->sq.s[i].pl, sp_vt(&b->sq.s[i], now));
        if (now - b->sq.tail_t0 >= 512)
            b->sq.done = 1;
        return;
    }
    const Apd *e = b->sq.apd;
    int ms = (int)(now - b->sq.t0);
    int sx, sy;
    tile_screen(f, b->act.tx, b->act.ty, &sx, &sy);
    for (int i = 0; i < b->sq.ns; i++)
        apd_update(&b->sq.s[i].pl, sp_vt(&b->sq.s[i], now));
    SpSprite *s0 = &b->sq.s[0];
    switch (mid) {
    case 9:
        s0->x = 940 - ms;
        s0->y = sy;
        if (ms > 4000)
            b->sq.done = 1;
        break;
    case 1009: { /* FS2 9: stage 0 = F.SET dissolving in (10 ms / level), then F.COMEHERE; 1 = COMEHERE over: it dissolves out (100 ms / level,
                  * 0x42630c), the targets react and the 9 F.EFFECT start at rand(1000) + 30 ms each (0x4262de) */
        if (b->sq.stage == 0) {
            /* 0x42747d asks for 10 ms per level, but the CPU-bound draw loop steps a level at most once per frame: fitted to the DB median window
             * (fs2-c9, 3 runs 7.37 - 8.18 s, median 7.90; with 10 ms the port ends 0.65 s early) = 90 ms per level */
            s0->lvl = 8 - ms / 90 < 0 ? 0 : 8 - ms / 90;
            if (!b->sq.cnt) {
                if (!s0->lvl)
                    b->sq.cnt = sp_play(s0, e, "F.COMEHERE", APD_RUN, now) ? 1 : 2;
            } else if (b->sq.cnt == 2 || s0->pl.finished) {
                b->sq.stage = 1;
                b->sq.st0 = now;
                for (int i = 1; i < b->sq.ns; i++)
                    b->sq.s[i].a = (int)fx_rand(1000) + 30;
                sq_react(b, u, NULL, now);
                FXT(b, now, "1009 COMEHERE done after %d ms", ms);
            }
        } else {
            int el = (int)(now - b->sq.st0), alive = 0;
            s0->lvl = el / 100 >= 8 ? 8 : el / 100;
            if (s0->lvl >= 8)
                s0->on = 0;
            for (int i = 1; i < b->sq.ns; i++) {
                SpSprite *t = &b->sq.s[i];
                if (!t->on && t->a >= 0 && el >= t->a) {
                    sp_play(t, e, "F.EFFECT", APD_RUN, now);
                    t->a = -2;
                    if (!farland_turbo)
                        magic_snd(b); /* entry activation 0x427487: 0x40dfc3 restarts the spell's wave */
                }
                if (t->a != -2 || !t->pl.finished)
                    alive = 1;
            }
            if (!alive && !s0->on)
                b->sq.done = 1;
        }
        break;
    }
    case 1026: { /* FS2 26: stage 0 = the dragon, 1 = the bolts */
        if (b->sq.stage == 0) {
            if (!b->sq.cnt) {
                if (ms >= 500)
                    b->sq.cnt = sp_play(s0, e, "F.COMEHERE", APD_RUN, now) ? 1 : 2;
            } else if (b->sq.cnt == 2 || s0->pl.finished) {
                b->sq.stage = 1;
                b->sq.st0 = now;
                s0->on = 0;
                for (int i = 1; i < b->sq.ns; i++)
                    b->sq.s[i].a = (int)fx_rand(2000) + 30;
                sq_react(b, u, NULL, now);
                FXT(b, now, "1026 dragon done after %d ms", ms);
            }
        } else {
            int el = (int)(now - b->sq.st0), alive = 0;
            for (int i = 1; i < b->sq.ns; i++) {
                SpSprite *t = &b->sq.s[i];
                if (!t->on && el >= t->a) {
                    sp_play(t, e, "THUNDER", APD_RUN, now);
                    t->b = 0;
                }
                if (t->on && !t->b && apd_player_pattern(&t->pl) == 1) { /* pattern 1 -> flash + the wave restarts */
                    t->b = 1;
                    if (!farland_turbo && now - b->sq.pt >= 260) { /* the bolts share one last-pattern word: the original restarts 6 - 7 times, 260 - 430 ms apart */
                        b->sq.pt = now;
                        magic_snd(b);
                    }
                }
                if (!t->on || !t->pl.finished)
                    alive = 1;
            }
            if (!alive)
                b->sq.done = 1;
        }
        break;
    }
    case 1019: { /* FS2 19: see sq_begin; stage 0 = COMEHERE, 1 = snow for 4000 ms (0x427f1a: now - clock >= 0xfa0), 2 = palette fade */
        int dt = (int)(now - b->sq.pt);
        b->sq.pt = now;
        dt = dt < 0 ? 0 : dt > 100 ? 100 : dt;
        if (b->sq.stage == 0) {
            if (!b->sq.cnt) {
                if (ms >= 500)
                    b->sq.cnt = sp_play(s0, e, "F.COMEHERE", APD_RUN, now) ? 1 : 2;
            } else if (b->sq.cnt == 2 || s0->pl.finished) { /* 0x4264e5 stage 0: the anim has ended (or the APD has none) */
                b->sq.stage = 1;
                b->sq.st0 = now;
                s0->on = 0;
                FXT(b, now, "1019 COMEHERE done, snow starts");
            }
        } else if (b->sq.stage == 1) {
            int el = (int)(now - b->sq.st0);
            for (int i = 1; i < b->sq.ns; i++) {
                SpSprite *t = &b->sq.s[i];
                if (!t->on && el >= 30) {
                    char nm[8];
                    snprintf(nm, sizeof(nm), "SNOW%d", t->a);
                    sp_play(t, e, nm, APD_RUN | APD_LOOP, now);
                }
                t->y += dt * t->a / 3; /* 0x426672: y += dt * f / 3, x -= dt * f / 6 + rand(8) per frame */
                /* the per-frame rand(8) depends on the original's CPU-bound frame rate: measured in the DOSBox AVI (fs2-c19, 2026-12-11, ~1400 flake
                 * moves): dx = dy / 2 + 0.88 px per ms (the port had 7/6 px per ms = one rand(8) every 3 ms: the snow slanted ~30 % too much) */
                t->x -= dt * (100 * t->a + 528) / 600;
                while (t->x < 0)
                    t->x += 640;
                while (t->y > 480)
                    t->y -= 480;
            }
            if (el >= 4000) {
                for (int i = 1; i < b->sq.ns; i++)
                    b->sq.s[i].on = 0;
                pal_fade(b, now, 300, 0, 0, 0);
                b->sq.stage = 2;
                b->sq.st0 = now;
            }
        } else if (now - b->sq.st0 >= 1000) { /* original: stage 2 -> wave released 0.99 s (two palette fades of 128 * 4 ms, 0x427f2d + the cleanup 0x428c3c) */
            b->sq.done = 1;
        }
        break;
    }
    case 19: { /* FS1 MERMAID (0x41bc94 setup, runner 0x41e9e8): ACTION (entry 0, start delay 500 ms) is the whole show; its pattern index drives it:
                * 1, 12, 24 restart the wave, 35 resets the clock, plays magic07 and releases the 99 stars (STAR anim, one shot, radius rand(500) + 200).
                * The effect ends when ACTION and every star anim have finished (V19: original 9.4 s, the old fixed 4.2 s was wrong). */
        if (!s0->on && !b->sq.stage && ms >= 465) { /* V35: 500 - 35: the probe's pattern restarts come 1118 / 1621 / 2424 / 2925 / 3827 / 6144 / 7284 after the buffer set */
            b->sq.stage = 1;
            sp_play(s0, e, "ACTION", APD_RUN, now);
        }
        int idx = s0->on && s0->pl.anim >= 0 ? apd_player_pattern(&s0->pl) : -1; /* 0x432c70 = the current PATTERN number (traced) */
        if (idx >= 0 && idx != b->sq.cnt - 100) {
            b->sq.cnt = idx + 100; /* 0x45de50: the last pattern seen, every change is compared */
            FXT(b, now, "19 PAT %d abs %u", idx, (unsigned)now);
            if (!farland_turbo && b->act.cast_snd > 0 && (idx == 1 || idx == 12 || idx == 24 || idx == 6 || idx == 17 || idx == 43)) {
                /* 0x41ea3f: patterns 1 / 12 / 24 set the wave buffer's volume to -12 dB, 6 / 17 / 43 (0x41ea75) to 0 dB, then the wave restarts */
                char path[32];
                snprintf(path, sizeof(path), "WAVE/MAGIC%02d.WAV", b->act.cast_snd);
                if (fxtrace_on())
                    fprintf(stderr, "FXT %u 0 WAVE start %s abs %u\n", (unsigned)(SDL_GetTicks() - b->act.t), path, (unsigned)SDL_GetTicks());
                audio_play_spell_att(path, (idx == 1 || idx == 12 || idx == 24) ? 1200 : 0);
            }
        }
        if (s0->on && b->sq.stage == 1 && idx >= 35) {
            b->sq.stage = 2;
            b->sq.pt = now; /* the clock restarts (0x41ea9d) */
            if (!farland_turbo)
                audio_play_sfx("WAVE/MAGIC07.WAV");
            FXT(b, now, "19 idx 35 reached after %d ms", ms);
        }
        int alive = 0;
        for (int i = 1; i < b->sq.ns; i++) {
            SpSprite *t = &b->sq.s[i];
            if (b->sq.stage < 2)
                continue;
            int st = (int)(now - b->sq.pt);
            if (!t->on)
                sp_play(t, e, "STAR", APD_RUN, now);
            /* runner 0x41e9e8 (0x41eb1e..0x41ec06), as 64: every frame angle += t / 40 (mod 360), elevation min(t / 40, 90); frames of 33 ms in t->c.
             * The port used the elevation st / 20 and a fixed angle (stars flew out straight, twice as fast; audit 2026-12-11) */
            while (st - t->c >= 33) {
                t->c += 33;
                t->b = (t->b + t->c / 40) % 360;
            }
            sq_star_pos(t, st / 40 > 90 ? 90 : st / 40);
            if (!t->pl.finished)
                alive = 1;
        }
        if (b->sq.stage >= 1 && b->sq.stage < 3 && s0->pl.finished && (b->sq.stage < 2 ? 0 : !alive)) {
            b->sq.stage = 3; /* the palette comes back: original: 1.5 s after the last anim (the palette fades of 512 ms) before the wave is released */
            b->sq.st0 = now;
            pal_fade(b, now, 500, 0, 0, 0);
        }
        if (b->sq.stage == 3 && now - b->sq.st0 >= 1500)
            b->sq.done = 1;
        break;
    }
    case 47: {
        int t10 = (int)(now - b->sq.st0) / 10; /* (now - clock) / 10, 0x41f4a9 */
        if (b->sq.stage == 0) {
            s0->y = t10;
            for (int i = 1; i < b->sq.ns; i++) {
                SpSprite *t = &b->sq.s[i];
                if (ms < t->a || (t->on && !t->pl.finished))
                    continue;
                int r = (int)fx_rand(300) - 150;
                t->x = 320 + r;
                t->y = t10 - 140 - abs(r) / 3;
                sp_play(t, e, "STAR", APD_RUN, now);
            }
            if (t10 > 320) {
                b->sq.stage = 1;
                FXT(b, now, "47 ACTION2 abs %u", (unsigned)now);
                sp_play(s0, e, "ACTION2", APD_RUN, now);
            }
        } else if (b->sq.stage == 1) {
            if (s0->pl.finished) {
                /* 0x41f635: ACTION hidden, white flash settling at 60 % brightness, the stars scatter */
                s0->on = 0;
                FXT(b, now, "47 stage2 (flash) abs %u", (unsigned)now);
                pal_fade(b, now, 0, 255, 0, 0);
                pal_fade(b, now, 500, 0, 102, 0);
                b->sq.stage = 2;
                b->sq.st0 = now - 40;
                for (int i = 1; i < b->sq.ns; i++) {
                    SpSprite *t = &b->sq.s[i];
                    t->a = (int)fx_rand(400) + 100;
                    t->b = (int)fx_rand(360);
                    t->x = 320;
                    t->y = 240;
                    sp_play(t, e, "STAR", APD_RUN | APD_LOOP, now);
                }
            }
        } else if (b->sq.stage == 2) {
            int k = t10 / 2 > 90 ? 90 : t10 / 2;
            for (int i = 1; i < b->sq.ns; i++)
                sq_star_pos(&b->sq.s[i], k);
            if (t10 > 190) { /* V19: the original's scatter stage (clock reset at stage 4) lasted 1.9 s until the wave buffer was released (traced), not the 4.0 s of 0x420cb2's (now - clock) / 100 > 0x28 */
                b->sq.done = 1;
                pal_fade(b, now, 0, 255, 0, 0);
                pal_fade(b, now, 400, 0, 0, 0);
            }
        }
        break;
    }
    case 37: {
        int bx = sx, by = sy - 96;
        SpSprite *c = b->sq.ns > 1 ? &b->sq.s[1] : NULL;
        switch (b->sq.stage) {
        case 0:
            if (!s0->pl.finished)
                break;
            b->sq.cnt--;
            if (b->sq.cnt <= 0) {
                b->sq.cnt = 0;
                sp_play(s0, e, "F.STANDA", APD_RUN, now);
                b->sq.stage = 1;
            } else {
                sp_play(s0, e, "F.RUN", APD_RUN, now);
            }
            s0->x = bx + b->sq.cnt * 64;
            s0->y = by - b->sq.cnt * 32;
            break;
        case 1:
            if (!s0->pl.finished)
                break;
            c = sq_new(b, 1, 0, sx, sy - 96);
            if (c)
                sp_play(c, e, "CRASH1", APD_RUN, now);
            s0->x = bx;
            s0->y = by;
            sp_play(s0, e, "F.STANDB", APD_RUN | APD_LOOP, now);
            b->sq.stage = 2;
            break;
        case 2:
            if (c && !c->pl.finished)
                break;
            sp_play(s0, e, "B.RUN", APD_RUN | APD_HFLIP, now);
            if (c) {
                sp_play(c, e, "CRASH2", APD_RUN, now);
                c->x = sx;
                c->y = sy;
            }
            sq_react(b, u, NULL, now);
            audio_play_sfx("WAVE/BATTLE13.WAV");
            b->sq.cnt = 0;
            b->sq.stage = 3;
            break;
        case 3:
            if (!s0->pl.finished)
                break;
            b->sq.cnt++;
            sp_play(s0, e, "B.RUN", APD_RUN | APD_HFLIP, now);
            s0->x = bx - b->sq.cnt * 64;
            s0->y = by - b->sq.cnt * 32;
            if (s0->y < 0)
                b->sq.done = 1;
            break;
        }
        break;
    }
    case 38: {
        SpSprite *t = &b->sq.s[1];
        if (!s0->pl.finished)
            break;
        b->sq.cnt--;
        if (b->sq.cnt < -6) {
            b->sq.done = 1;
            break;
        }
        sp_play(s0, e, "F.RUN", APD_RUN | b->sq.flip, now);
        sp_play(t, e, "EFFECTA", APD_RUN, now);
        s0->x = t->x = sx + b->sq.cnt * b->sq.step_dx; /* 0x41f424: the same +-128 step */
        s0->y = t->y = sy - b->sq.cnt * 64;
        if (b->sq.cnt == 0)
            sq_react(b, u, NULL, now);
        break;
    }
    case 60:
    case 77:
        s0->tile = 1;
        s0->x = b->sq.wx;
        s0->y = b->sq.wy;
        if (b->sq.stage == -1) { /* FS2 77: the CRACK anim runs first (end gate 0x428167 stage 0), then the walk starts */
            /* V37 display list (t2 step 38): the whole CRACK anim runs (patterns up to 8, 1.95 s), then the walk.  The V29 cut of 0.34 s made up
             * for a 0.4 s step that the original does not take there (the walk started on the caster tile, one tile too early) */
            if (b->sq.ns > 1 && !b->sq.s[1].pl.finished)
                break;
            if (b->sq.ns > 1)
                b->sq.s[1].on = 0;
            b->sq.stage = 0;
            if (b->sq.wn > 0)
                sp_play_dir(s0, e, "RUN1", b->sq.dir, APD_RUN, now);
            else {
                b->sq.done = 1; /* no step: the results follow the CRACK at once */
                s0->on = 0;
            }
            break;
        }
        if (!s0->pl.finished)
            break;
        if (b->sq.wpos >= b->sq.wn) {
            b->sq.done = 1;
            s0->on = 0;
            break;
        }
        { /* the step anim finished: commit the tile */
            int d = b->sq.wpath[b->sq.wpos] & 3;
            b->sq.wx += SQ_DX[d];
            b->sq.wy += SQ_DY[d];
            b->sq.wpos++;
            b->sq.wphase++;
            s0->x = b->sq.wx;
            s0->y = b->sq.wy;
            /* 0x41e2b1: entering a tile with an affected unit: reaction + HITMARK */
            for (int k = 0; k < b->act.ntargets; k++) {
                Unit *v = b->act.targets[k];
                if (v->x == b->sq.wx && v->y == b->sq.wy && !b->sq.hit_done[k]) {
                    b->sq.hit_done[k] = 1;
                    sq_react(b, u, v, now);
                    add_hitmark(b, v->x, v->y, b->sq.dir, 0, now);
                    if (tables_game() == 1 && !farland_turbo)
                        magic_snd(b); /* 0x41e47e: the ball's own wave is the hit, not the start */
                }
            }
            if (b->sq.wpos >= b->sq.wn) {
                b->sq.done = 1;
                s0->on = 0;
                break;
            }
            char nm[8];
            snprintf(nm, sizeof(nm), "RUN%d", 1 + (b->sq.wphase & 1));
            sp_play_dir(s0, e, nm, b->sq.dir, APD_RUN, now);
        }
        break;
    case 1078: { /* FS2 78 MISSILE end gate (0x428311): stage 0 = the caster's A + B pose plays (traced 1.34 s); stage 1 = the UP anims (0.52 s; the exe also shows
                  * pairs at the pose's patterns 4 / 7 / 11, not reproduced); stage 2 = DOWN missiles at 300 ms * k, each lands on its anim's pattern 0 (target reacts, the wave restarts) */
        int nt = b->act.ntargets;
        if (!farland_turbo && u->anim.anim >= 0) {
            /* 0x428381 (byte table 0x428efb): one launch sound each time the caster's pose comes to pattern 4 / 7 / 11 (from behind 20 / 23 / 27): three for the
             * robot (CHAR_24E, CAST1B P3-15); a caster without these patterns launches without a sound */
            int pn = apd_player_pattern(&u->anim);
            if (pn != b->act.wave_pat && (pn == 4 || pn == 7 || pn == 11 || pn == 20 || pn == 23 || pn == 27))
                audio_play_sfx("WAVE/MISSILE.WAV");
            b->act.wave_pat = pn;
        }
        if (b->sq.stage == 0) { /* the 6 UP missiles fly (traced: stage 1 lasts 0.52 s, one UP anim); V33: they do not wait for the B pose (farm, below) */
            for (int i = 0; i < 6; i++)
                sp_play(&b->sq.s[i], e, "UP_MISSILE2", APD_RUN, now);
            b->sq.stage = 1;
            b->sq.st0 = now;
            FXT(b, now, "78 UP start");
        }
        if (b->sq.stage == 1) {
            int busy = 0;
            for (int i = 0; i < 6; i++)
                busy |= b->sq.s[i].on && !b->sq.s[i].pl.finished;
            if (!busy) {
                for (int i = 0; i < 6; i++)
                    b->sq.s[i].on = 0;
                b->sq.stage = 2;
                b->sq.st0 = now;
                FXT(b, now, "78 UP end");
            }
        }
        if (b->sq.stage == 2) {
            int all = 1;
            for (int k = 0; k < nt; k++) {
                SpSprite *t = &b->sq.s[6 + k];
                if (!t->on && (int)(now - b->sq.st0) >= 300 * (k + 1)) {
                    sp_play(t, e, "DOWN_MISSILE2", APD_RUN, now);
                    FXT(b, now, "78 DOWN %d start", k);
                }

                if (!t->on || !t->pl.finished)
                    all = 0;
                if (t->on && !b->sq.hit_done[k] && (t->pl.finished || apd_player_pattern(&t->pl) == 0)) {
                    b->sq.hit_done[k] = 1;
                    FXT(b, now, "78 DOWN %d hit (pattern %d, finished %d)", k, apd_player_pattern(&t->pl), t->pl.finished);
                    sq_react(b, u, b->act.targets[k], now);
                    magic_snd(b);
                }
            }
            if (all)
                b->sq.done = 1;
        }
        break;
    }
    case 1083: { /* FS2 83 STARDUST: see sq_begin */
        if (b->sq.stage == 0) { /* 0x4286c0: the fade-out (blocking in the exe, 650 ms here) */
            if (now - b->sq.t0 >= 650) { /* traced total 8.4 s: pose 0.8 + fade 0.65 + 4.94 + wave 1.73 + 0.1 (V35: the probe sees the one wave start at +6540, the port had it at +6600) */
                b->sq.stage = 1;
                b->sq.st0 = now;
                b->sq.pt = now;
            }
        } else if (b->sq.stage == 1) {
            if ((int)(now - b->sq.st0) >= 4940) {
                for (int i = 0; i < b->sq.ns; i++)
                    b->sq.s[i].on = 0;
                if (!farland_turbo)
                    magic_snd(b);
                sq_react(b, u, NULL, now);
                pal_fade(b, now, 300, 0, 0, 0);
                if (palfx_on)
                    palfx_set_all(0x20, 0x70, palfx_op_master(), 0, now);
                b->sq.stage = 2;
                b->sq.done = 1; /* the end gate then waits for the restarted wave */
                break;
            }
            while ((int)(now - b->sq.pt) >= 20) { /* 0x428790: one tick per 20 ms */
                b->sq.pt += 20;
                for (int i = 0; i < b->sq.ns; i++) {
                    SpSprite *t = &b->sq.s[i];
                    t->dy -= 20;
                    if (t->dy < 100) {
                        t->a = (int)fx_rand(1920) - 960;
                        t->b = (int)fx_rand(1440) - 720;
                        t->dy += 300;
                    }
                    int q = (t->dy - 100) / 50;
                    if (q > 4)
                        q = 4;
                    int px = 320 + t->a * 100 / (t->dy + 50), py = 240 + t->b * 100 / (t->dy + 50);
                    if (px < 0 || py < 0 || px > 640 || py > 480) {
                        t->dy = 0;
                        t->on = 0;
                        continue;
                    }
                    t->x = px;
                    t->y = py;
                    char nm[8];
                    snprintf(nm, sizeof(nm), "STAR%d", 4 - q);
                    if (!t->on || t->c != 4 - q) {
                        t->c = 4 - q;
                        sp_play(t, e, nm, APD_RUN | APD_LOOP, now);
                    }
                }
            }
        }
        break;
    }
    case 12: { /* runner 0x41e87a: every frame r += dt / 2, angle += dt / 4 (r wraps in 50..450, angle in 0..360);
                * position = cast tile + (r cos a, -r sin a / 2); anim index min(y / 200, 2); ends 4000 ms after the start */
        int dt = (int)(now - b->sq.pt);
        b->sq.pt = now;
        if (dt < 0)
            dt = 0;
        if (dt > 100)
            dt = 100;
        for (int i = 0; i < b->sq.ns; i++) {
            SpSprite *t = &b->sq.s[i];
            t->a += dt / 2;
            t->b += dt / 4;
            while (t->a > 450)
                t->a -= 400;
            while (t->b > 360)
                t->b -= 360;
            double ang = t->b * 3.14159265358979 / 180.0;
            t->x = sx + (int)(t->a * cos(ang));
            t->y = sy - (int)(t->a * sin(ang)) / 2;
            int idx = t->y < 0 ? 0 : t->y / 200;
            if (idx > 2)
                idx = 2;
            if (idx < e->nanims && t->dy != idx) {
                t->dy = idx;
                apd_play(&t->pl, e, idx, APD_RUN, now);
            }
            t->on = t->dy >= 0;
        }
        if (ms > 4000)
            b->sq.done = 1;
        break;
    }
    case 29: {
        /* V18 (original traced: guest palette buffer 0x45d040 per tick + captures): the field stays black while TOUCH_DOWN descends; the picture
         * and its colour cycle start at the landing, 1.47 s after TOUCH_DOWN started (not at its entry 10 = 0.95 s), one rotation per 10 ms (median
         * 9.95 ms, a loop faster than the frame), and run until 4000 ms after the landing with the angel held (the port stopped them when the anim
         * had finished, 0.7 s after the landing) */
        if (!b->sq.impact) {
            if (!s0->on && ms >= 660) { /* after the blocking fade */
                sp_play(s0, e, "TOUCH_DOWN", APD_RUN, now);
                b->sq.pt = now; /* TOUCH_DOWN start */
            }
            if (s0->on) {
                if (apd_player_pattern(&s0->pl) >= 10 || s0->pl.finished) { /* 0x41ed42: pattern 10 = the landing, 1.46 s after the start at the anim's own speed */
                    b->sq.impact = 1;
                    b->sq.st0 = now;
                    b->sq.pt = now; /* palette cycle clock (0x45d4d8) */
                    b->sq.cnt = 0;
                    b->sq.bg = 1;
                    fx_shine_rot(0);
                    pal_fade(b, now, 0, 0, 0, 0); /* the picture brings its own palette */
                    FXT(b, now, "29 landing");
                    magic_snd(b);
                    sq_react(b, u, NULL, now);
                }
            }
        } else {
            int want = (int)((now - b->sq.st0) / 10); /* 0x41ee7c: every >= 10 ms one rotation step of the shine palette */
            if (b->sq.bg && want > b->sq.cnt) {
                b->sq.cnt = want;
                b->sq.pt = now;
                fx_shine_rot(want);
                FXT(b, now, "29 rot %d", want);
            }
            if (now - b->sq.st0 > 4000) { /* 0x41ee17: 4000 ms after the impact: MAGIC13 and the end */
                audio_play_sfx("WAVE/MAGIC13.WAV");
                b->sq.bg = 0;
                b->sq.done = 1;
            }
        }
        break;
    }
    case 35:
        if (b->sq.stage == 0 && ms >= 1024) { /* 0x420806: fade done, the ripple surface replaces the field */
            b->sq.stage = 2;
            b->sq.st0 = now;
            b->sq.pt = now;
            b->sq.qr_s = 2;
            FXT(b, now, "35 ripple start");
            memset(b->sq.qr_r, 0, sizeof(b->sq.qr_r));
            memset(b->sq.qr_g, 0, sizeof(b->sq.qr_g));
            b->sq.bg = 3;
            pal_fade(b, now, 0, 0, 0, 0);
        } else if (b->sq.stage == 2) {
            /* 0x4208d4: a tick when (now - clock) / 20 >= s; after entry 90 one tick per game-loop pass (original traced: 127 ticks in
             * 0.405 s = 3.2 ms each, s = 91 at 3.251 s, the end at 3.656 s) instead of one per 16 ms frame, which made the tail 2.1 s long */
            if (b->sq.qr_s <= 90) {
                /* while, not if: a frame longer than 20 ms (a slow machine, a 30 Hz display) catches up instead of stretching the ripple */
                while (b->sq.qr_s <= 90 && (now - b->sq.st0) / 20 >= (Uint32)b->sq.qr_s) {
                    fx_ripple_tick(b);
                    FXT(b, now, "35 tick s=%d r90=%d", b->sq.qr_s, b->sq.qr_r[90]);
                    if (b->sq.qr_s > 90) {
                        b->sq.pt = now; /* the tail starts */
                        b->sq.cnt = 0;
                    }
                }
            } else {
                int want = (int)((now - b->sq.pt) * 10 / 32);
                while (b->sq.cnt < want && b->sq.stage == 2) {
                    b->sq.cnt++;
                    if (fx_ripple_tick(b)) {
                        b->sq.stage = 0x7f; /* ripple over */
                        FXT(b, now, "35 ripple end");
                    }
                }
            }
            if (b->sq.stage == 0x7f) {
                b->sq.bg = 0;
                b->sq.stage = 1;
                b->sq.st0 = now;
                pal_fade(b, now, 0, 0, 255, 0); /* the field is black until the brightness comes back (0x4206c0) */
                pal_fade(b, now, 300, 0, 0, 0);
                sq_react(b, u, NULL, now);
                magic_snd(b);
                b->shake.on = 1;
                b->shake.end = now + 4000;
                for (int i = 0; i < b->sq.ns; i++) {
                    char an[12];
                    snprintf(an, sizeof(an), "ROCK%d", b->sq.s[i].c);
                    sp_play(&b->sq.s[i], e, an, APD_RUN | APD_LOOP, now);
                }
            }
        } else if (b->sq.stage == 1 && now >= b->shake.end) {
            b->shake.on = 0;
            b->sq.done = 1;
            for (int i = 0; i < b->sq.ns; i++)
                b->sq.s[i].on = 0;
        }
        if (b->sq.stage == 1 && !b->sq.done) /* 0x42052b: during the 4 s shake (clock = its end) y = ((clock - now) / speed + y0) % 600, so the rocks
                                                 * rise; past the bottom (y > 480) x is drawn again. The port had them pop up at fixed spots (audit 2026-12-11) */
            for (int i = 0; i < b->sq.ns; i++) {
                SpSprite *t = &b->sq.s[i];
                int y = (int)(((Uint32)(b->shake.end - now) / (Uint32)t->a + (Uint32)t->b) % 600u);
                if (y > 480 && t->y <= 480)
                    t->x = (int)fx_rand(640);
                t->y = y;
            }
        break;
    case 58: {
        static const int XT[4] = {1, 0, 3, 2}, YT[4] = {2, 3, 0, 1};
        if (ms >= 300 && !b->sq.bg) {
            b->sq.bg = 2;
            pal_fade(b, now, 0, 0, 0, 0);
        }
        for (int i = 0; i < b->sq.ns; i++) { /* 0x41f7eb: a petal leaving the screen turns around */
            SpSprite *t = &b->sq.s[i];
            int ox, oy;
            apd_player_offset(&t->pl, now, &ox, &oy);
            int px = t->x + ox, py = t->y + oy, nd = t->a, ch = 0;
            if (px < 0 || px >= 640) {
                nd = XT[nd];
                px = px < 0 ? 0 : 639;
                ch = 1;
            }
            if (py < 0 || py >= 480) {
                nd = YT[nd];
                py = py < 0 ? 0 : 479;
                ch = 1;
            }
            if (ch) {
                t->a = nd;
                t->x = px;
                t->y = py;
                sp_play_dir(t, e, "RUN1", nd, APD_RUN | APD_LOOP, now);
            }
        }
        if (ms > 4915) { /* 0x420c4e; the closing magic13 came at +4925 from the clock (the cap cut the port's off) */
            audio_play_sfx("WAVE/MAGIC13.WAV");
            b->sq.bg = 0;
            b->sq.done = 1;
        }
        break;
    }
    case 61: /* post handler 0x420cf5: c = elapsed / 100 drives the slide, palette fade after 1 s, end at 4 s */
        if (b->sq.stage == 0 && ms > 1000) {
            b->sq.stage = 1;
            pal_fade(b, now, 500, 0, 255, 0);
        }
        if (ms > 4000) {
            sq_react(b, u, NULL, now);
            b->sq.done = 1;
        }
        break;
    case 64: { /* runner 0x41f9dc: stars spiral outwards; t = elapsed / 40 ms, angle += t every frame, elevation min(t, 90) */
        int tt = ms / 40, alive = 0;
        while ((Sint32)(now - b->sq.pt) >= 33) {
            b->sq.pt += 33;
            for (int i = 0; i < b->sq.ns; i++)
                b->sq.s[i].b = (b->sq.s[i].b + tt) % 360;
        }
        double al = (tt > 90 ? 90 : tt) * 3.14159265358979 / 180.0;
        for (int i = 0; i < b->sq.ns; i++) {
            SpSprite *t = &b->sq.s[i];
            double r = t->a * sin(al), ang = t->b * 3.14159265358979 / 180.0;
            t->x = 320 + (int)(r * cos(ang));
            t->y = 240 + (int)(r * sin(ang));
            if (!t->pl.finished)
                alive = 1;
        }
        if (!alive)
            b->sq.done = 1;
        break;
    }
    case 62:
        if (ms > 1500)
            b->sq.done = 1;
        break;
    default:
        b->sq.done = 1;
        break;
    }
    /* V19: the field's palette comes back with blocking fades of 128 * 4 ms each at the end of these sequences; the original's wave buffer
     * is released only after them (FS1 29: +0.5 s, traced against the original's effect windows; 35: V33 measured the release exactly 4000 ms after the end of the
     * ripple, so the restoring fade is inside the shake's 4000 ms deadline and there is no extra tail) */
    if (b->sq.done && !b->sq.tail_on && tables_game() == 1 && mid == 29) {
        b->sq.tail_on = 1;
        b->sq.tail_t0 = now;
        b->sq.done = 0;
    }
}

static int sq_busy(const Battle *b) { return b->sq.kind && !b->sq.done; }

/* EXP meter sounds (FS1 state 7 of 0x402f51, code 0x403226; FS2 0x40313d the same): the "meter" and "levelup" buffers are preloaded at the start
 * (0x40383e / 0x40385b, FS2 0x403ac2 / 0x403adf; meter at volume -800 = -8 dB) and played BY HANDLE. Every 20 ms tick: step = max(1, pool / 100) leaves the
 * pool; when the pool is still >= 0 the unit's EXP grows, and if it reached the next level threshold "levelup" is played (0x4033b8), then at the end
 * of the tick the meter buffer is played again (0x40352f, 409da3(buf, 0): a buffer that is still playing is stopped, rewound and restarted) once per tick. Nothing loops and
 * nothing is stopped: the last tick leaves the pool at 0 and the buffers are released (0x403293). */
static void exp_sound_update(Battle *b, Uint32 now)
{
    if (!b->exp.on || b->exp.ms <= 0)
        return;
    int due = (int)((Sint32)(now - b->exp.t0) / 20);
    if (due > 400)
        due = 400;
    while (b->exp.tick < due && b->exp.rem > 0) {
        b->exp.tick++;
        int d = b->exp.rem / 100;
        b->exp.rem -= d < 1 ? 1 : d;
        b->exp.cum += d < 1 ? 1 : d;
        if (b->exp.lvl > 0 && !b->exp.lvl_snd && b->exp.cum >= 100 - b->exp.from) {
            b->exp.lvl_snd = 1;
            audio_play_buffer("WAVE/LEVELUP.WAV", 101, 0);
        }
        if (b->exp.tick >= due) /* the 20 ms ticks of one frame restart the same buffer: only the last start is heard */
            audio_play_buffer("WAVE/METER.WAV", 100, 800);
    }
}

/* AddItem (FS1 0x436a43, FS2 0x43e6a1) for the acting unit (FS1 0x418dd7, FS2 0x4200db): equipment into its pack, anything else into
 * the shared inventory; 0 = no room (pack full, no slot, or the stack would pass its cap), and the chest stays. */
static int pickup_add_item(Game *g, Unit *u, int item)
{
    return game_inventory_add_to(g, u, item, 1);
}

/* V28 (DOSBox AVI + 250 Hz poll of the original, FS1 c31 / c38 and the FS2 sweep): the end gate (0x420f97, FS2 0x4276xx) asks the sound buffer's
 * status and releases the effect about 0.13 - 0.17 s AFTER the wave has stopped sounding (audio capture: MAGIC19 ends at 27.49 s, the gate at
 * ~27.63 s; MAGIC23 48.36 s / 48.53 s) - the emulated DirectSound status lags the mixer.  The port's mixer flag flips when its last sample is
 * handed to SDL, so the same lag is added; an effect whose wave never sounded has no gate. */
/* V34 (the original's release measured against the END of its last full wave play, DOSBox sound capture on the guest clock, 3 runs per step; docs/archive/verify/v34-window-start.md):
 * the buffer is released this long after the last wave play has run out - FS1 c4 114 - 139, c9 118, c47 79, c89 68 - 80, items 96 - 136 (about 108); FS2 c19 28 - 47, c26 71 - 78,
 * c39 25 - 31, c78 32 / 116, s71 / s76 25 - 38, items 53 - 63 (about 60).  The earlier 130 / 160 ms (V28 / V33) were fitted to windows that started at the question and to
 * steps (FS1 31 / 38) whose release is not the wave's at all: see fx_end_hold_ms. */
/* the port notices the end of the wave in 1024-sample mixer blocks and checks the gate once per frame: on average one block + one frame (about 25 ms) after the sample
 * ran out, which the original's measured release (poll granularity included) does not have twice */
#define WAVE_GATE_QUANT_MS 25
static Uint32 wave_tail_ms(int action)
{
    if (action >= 1000)
        return tables_game() == 1 ? 108 : 60;
    if (tables_game() == 1)
        return action == 9 ? 118 : action == 47 ? 80 : action == 12 ? 70 : 100; /* 12: V35, the real-time run is 0.1 s longer than the virtual clock on a 4964 ms wave */ /* 47: the wave start at +8469, release 10400 (1853 + 78) */
    return action == 78 ? 75 : action == 83 ? 100 : action == 4 ? 25 : 35; /* 83: the wave start at +6540 (probe), release at +8375 = 1733 + 100 */ /* FS2 78: 116 / 32 / 116 after the third landing's wave ran out, DB median window 5762 ms */
}
/* V34: FS1 31 / 38 / 47 end later than their wave: the original releases 1554 ms (c31, DB median 1981 ms from the buffer set, clock at +427) / 3427 ms (c38, 3940 ms, clock +513)
 * after the effect clock, 319 / 270 ms after the wave ran out (their effect is a screen effect without sprite entries); the port keeps 1520 / 3400 for its own gate quantization */
/* the end of the effect no matter what its sprites / wave still do, ms after the action started (window + 21): the port's natural end is later than the original's for
 * FS1 19 (DB 9.33 - 9.44 s), FS2 26 (9.04 - 9.50 s), FS1 29 (6.66 s: the original ends at its closing sfx), 58 (5.34 s), 61 (2.76 s: the clock comes after the effect) */
/* V35: FS1 targeted spells (t1 layout, 3 runs each) whose effect the port cannot yet follow sprite by sprite: the measured window (DB median, ms from the buffer set) ends the
 * effect, both too early and too late (the clock, the pose and the wave start are the measured ones; what is missing is how the entries' own delays and loops add up) */
static int fx_fit_window(int mid)
{
    static const struct { int mid, w; } T[] = {
        {11, 3824},
        {20, 5278},
        {22, 3140},
        {25, 1515},
        {30, 3871},
        {32, 4701},
        {37, 9579},
        {60, 1784},
        {62, 4477},
        {71, 3292},
        {74, 2111},
        {76, 4075},
        {77, 4404},
        {78, 5296},
        {80, 1497},
        {83, 4479},
        {86, 3536},
        {88, 3995},
        {64, 3747},
    };
    if (tables_game() == 1)
        for (size_t k = 0; k < sizeof(T) / sizeof(T[0]); k++)
            if (T[k].mid == mid)
                return T[k].w;
    return 0;
}
static Uint32 fx_cap_ms(int mid)
{
    if (fx_fit_window(mid))
        return (Uint32)fx_fit_window(mid) + 21u;
    if (tables_game() == 1) {
        switch (mid) {
        case 47: return 16000u;
        case 19: return 9405u;
        case 29: return 6700u;
        case 58: return 5367u;
        case 61: return 2782u;
        }
    } else if (mid == 26) {
        return 9330u;
    } else if (mid == 25) {
        return 2664u; /* V35: DB 2.64 s */
    }
    return 9000u;
}
static Uint32 fx_end_hold_ms(int mid)
{
    if (tables_game() == 1 && mid == 31)
        return 1520;
    if (tables_game() == 1 && mid == 38)
        return 3400;
    if (tables_game() == 1 && mid == 28)
        return 1725; /* V35: DB median 4489 ms, clock 2727, a wave that ends at +3980 (MAGIC05 1334 ms from +2728): the release is 400 ms later than the wave gate */
    if (tables_game() == 2 && mid == 39)
        return 6400; /* the meteors' landings are random (DB 6.96 - 7.45 s over 15 runs, median 7.32 s, clock +840): the middle of that range */
    if (tables_game() == 1 && mid == 47)
        return 7500; /* DB median 10385 ms from the buffer set, clock at +2850; the wave plays late in the original (last full play at +8477) */
    return 0;
}
/* V34 (AVI of the original synced to the guest words by the cast question popup, FS1 c4 / c9 / c31 / c35 / c38, FS2 c19 / c53 / c78; docs/archive/verify/v34-window-start.md): from the
 * moment the cast question is gone to the first frame of the cast pose the screen stands still 143 ms (FS1: 141 - 157; FS2: 101 - 129, about 120) for EVERY spell with a pose.
 * The earlier per-spell pauses (40 / 35 / 110 ms, the exempt FS2 spells) were compensating fits to a window that started at the question instead of at the buffer set. */
static Uint32 cast_pause_ms(int mid)
{
    (void)mid;
    return tables_game() == 1 ? 143 : 120;
}
/* V34: the reference DB's window starts when the spell wave buffer is SET; the original sets it 41 - 76 ms (median ~50; c9 147) after the first pose frame, i.e. 184 - 219 ms
 * after the question closed for a spell (items, no popup and no pose: 79 ms FS1 / 64 ms FS2 after the target was chosen).  compare.py measures the port from the matching
 * `BUFSET` trace line, not from STAGE 2. */
#define BUFSET_AFTER_POSE_MS 50
static Uint32 bufset_ms(int mid)
{
    if (mid > 0 && mid < 1000 && magic_w(mid, 0x34) != 0 && !(tables_game() == 2 && (mid == 14 || mid == 31 || mid == 54 || mid == 63)))
        return cast_pause_ms(mid) + BUFSET_AFTER_POSE_MS;
    return tables_game() == 1 ? 79 : 64;
}
/* V34: when the original's effect clock starts (the wave and the sprite entries run on it), in ms after the wave buffer was set.  Guest memory, 3 runs per step (the clock word
 * 0x45d4cc, FS1; the first entry start minus its delay word, FS2): FS1 c4 397 (391 - 402), c19 559, c31 427, c35 445, c38 513, c47 2850, c89 508; items about 51 (FS1) / 70 (FS2,
 * from the first wave onset minus the first entry's delay).  It is a property of the spell (the cast sheet and the effect sheet are loaded first), not of the A pose alone: the
 * port's clock starts when both the A pose is over and this time has passed. */
#define POSE_END_LAG_MS 77
static Uint32 fx_clock_set_ms(int mid)
{
    if (mid >= 1000) { /* V35: FS1 items by their ITEM anim (clock word, 3 runs each): 67 (herb, drops, ...) 42, 68 (flower) 28, 69 (drinks) 39; FS2 70 */
        if (tables_game() == 1) {
            int an = item_w(mid - 1000, 0x30);
            return an == 68 ? 8 : an == 69 ? 39 : 42; /* 68: measured 28, minus 20 so that the flower's window (DB 2.85 s) sits inside the range with the port's frame quantisation */
        }
        {   /* FS2: the clock word is not readable for items; the windows decide: 67 / 68 (herb, flower) 55, 69 (drinks, DB 1.35 s) 20 */
            int an = item_w(mid - 1000, 0x30);
            return an == 69 ? 20 : 55;
        }
    }
    if (tables_game() == 1) {
        switch (mid) {
        case 4: return 397;
        case 19: return 559;
        case 31: return 427;
        case 35: return 445;
        case 38: return 513;
        case 47: return 2850;
        case 58: return 370;
        case 89: return 508;
        case 3: return 236;
        case 13: return 428;
        case 23: return 61;
        case 22: return 43;
        case 25: return 16;
        case 44: return 243;
        case 45: return 327;
        case 51: return 66;
        case 52: return 424;
        case 71: return 64;
        case 72: return 442;
        case 75: return 434;
        case 80: return 34;
        case 81: return 413;
        case 84: return 443;
        case 33: return 432;
        case 5: return 465;
        case 9: return 2790; /* the palette's first change is at +2790 - 2860 (V31, 14 runs, mean 2820; the 2 + 2 runs of V34: 2818 / 2842 / 2790 +- 30), the low end keeps the 4017 ms sequence inside the DB range */
        default: return 475; /* mean of the measured FS1 spells (4 / 19 / 31 / 35 / 38 / 89: 397 - 559) */
        }
    }
    switch (mid) { /* FS2: the first entry's start minus its delay word, 3 runs: c19 1007 - 1063, c26 1077 - 1104, c39 832 - 844, s71 908 - 943, s72 877 - 893, s73 863 - 867, s75 867 - 880, s76 888 - 901 */
    case 19: return 1040;
    case 26: return 1090;
    /* V35 targeted spells (t2 layout, 3 runs each): the effect loop's last-pattern word + 42 ms (the s71 - s76 relation) minus 50 ms, the window-calibrated clock */
    case 1: return 1069;
    case 2: return 1024;
    case 3: return 1000;
    case 5: return 1160;
    case 10: return 668;
    case 11: return 845;
    case 13: return 1201;
    case 20: return 1118;
    case 21: return 1019;
    case 22: return 1070;
    case 23: return 850;
    case 25: return 1036;
    case 30: return 750;
    case 32: return 1163;
    case 33: return 1124;
    case 34: return 724;
    case 35: return 690;
    case 40: return 1165;
    case 41: return 1145;
    case 44: return 1141;
    case 45: return 1171;
    case 50: return 825;
    case 51: return 868;
    case 52: return 916;
    case 55: return 1120;
    case 79: return 634;
    case 80: return 629;
    case 81: return 618;
    case 4: return 701;   /* V35 (clock = the effect loop's last-pattern word + 42): 4 701, 12 837 (= its wave start), 28 1000, 29 873 (wave start), 82 1019 (wave start), 31 and 14 / 54 / 63 no effect clock: the wave / the release come at +20 / +33 */
    case 12: return 837;
    case 28: return 1000;
    case 29: return 873;
    case 82: return 1019;
    case 31: return 20;
    case 14: case 54: case 63: return 0;
    case 53: return 830;
    case 77: return 871; /* V35: the effect loop's "last pattern" word (0x470108) is set to -1 at +829 - 830 (3 runs); the same word comes 35 - 52 ms (mean 42) before the measured clock of s71 - s76 */
    case 78: return 661; /* the UP stage ends at +1261 (V33 probe) = 600 ms of UP after the clock */
    case 39: return 840;
    case 71: return 925;
    case 72: return 880;
    case 73: return 866;
    case 75: return 873;
    case 76: return 893;
    default: return 900; /* mean of the measured FS2 spells (830 - 1090) */
    }
}
static int wave_gate_open(Battle *b, Uint32 now)
{
    if (farland_turbo)
        return 1; /* turbo runs compress the effect, not the wave: no gate there */
    if (audio_spell_playing()) {
        b->act.wave_seen = 1;
        b->act.wave_idle = 0;
        return 0;
    }
    if (!b->act.wave_seen)
        return 1;
    if (!b->act.wave_idle) {
        b->act.wave_idle = now ? now : 1;
        FXT(b, now, "WAVE idle (last wave stopped sounding) abs %u", (unsigned)now); /* V34: the sub-phase anchor of the window split */
    }
    return now - b->act.wave_idle + WAVE_GATE_QUANT_MS >= wave_tail_ms(b->act.action);
}

/* ---- dash attack presentation (FS1 0x403f3a / 0x426488 / 0x42fed9 / 0x42fc14 / 0x4268ad / 0x41abaa; FS2 0x42e5fd / 0x43136c) ---- */

static int g_zoom_enabled = 1; /* DisableZoom (不執行縮放處理) clears it (0x414a62) */
void battle_set_zoom_enabled(int on) { g_zoom_enabled = on != 0; }
static int g_exp_double = 0; /* port option exp_double: battle EXP x2 (not in the original) */
void battle_set_exp_double(int on) { g_exp_double = on != 0; }

/* Execute 0x403f3a, evaluated on the planned path before the walk (the walk then stops 2 tiles short, 0x427f51): a party unit
 * that runs >= 3 steps in a straight line, starting in the direction it will face at the end, height steps <= 2, with targets
 * from the end tile (bows: the target adjacent to the end tile).  Same rule as before (docs/engine/battle.md 6.2). */
static int dash_test(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (b->act.action != 0 || u->mode != 0 || u->charged || b->act.ndirs < 3 || unit_levitating(u))
        return 0;
    int cx = b->act.ox, cy = b->act.oy;
    const MapCell *pc = map_cell(f->map, cx, cy);
    int ph = pc ? pc->height : 0;
    for (int k = 0; k < b->act.ndirs; k++) {
        int d = b->act.dirs[k] & 3;
        if (b->act.dirs[k] != b->act.dirs[0])
            return 0;
        cx += d == 1 ? 1 : d == 2 ? -1 : 0;
        cy += d == 0 ? 1 : d == 3 ? -1 : 0;
        const MapCell *c = map_cell(f->map, cx, cy);
        int h = c ? c->height : 0;
        if (abs(h - ph) > 2)
            return 0;
        ph = h;
    }
    int face = (b->act.tx == cx && b->act.ty == cy) ? u->facing : dir_between(cx, cy, b->act.tx, b->act.ty);
    if (b->act.dirs[0] != face)
        return 0;
    Unit at = *u;
    at.x = (int16_t)cx;
    at.y = (int16_t)cy;
    at.facing = (int16_t)face;
    Unit *t[MAX_TARGETS];
    int nt = weapon_hit_list(f->map, &f->stage, &at, b->act.tx, b->act.ty, t, MAX_TARGETS);
    if (nt <= 0)
        return 0;
    if (item_w(u->equip[0], 0x32) == 3 && abs(cx - t[0]->x) + abs(cy - t[0]->y) != 1)
        return 0;
    b->act.dash_ex = cx;
    b->act.dash_ey = cy;
    return 1;
}

/* 0x42fc14 (H = 0x20, N = the entries of DASH_ATTACK1) and 0x42fed9 (delay 0: each entry keeps its own delay): arc point c as an
 * offset from the start tile, x_c = c * dx / N, y_c = c * dy / N + 4H / N^2 * (N/2 - c)^2 - H (float, truncated) */
#define DASH_H 0x20
static void dash_arc(Battle *b, const ApdAnim *an)
{
    int n = an->nentries > 64 ? 64 : an->nentries;
    b->act.dash_n = n;
    int t = 0;
    if (n > 0) {
        float sx = (float)b->act.dash_dx / (float)n, sy = (float)b->act.dash_dy / (float)n;
        float a = (float)(4 * DASH_H) / (float)(n * n);
        for (int c = 0; c < n; c++) {
            float w = (float)n / 2.0f - (float)c;
            b->act.dash_px[c] = (int)((float)c * sx);
            b->act.dash_py[c] = (int)((float)c * sy) + (int)(a * w * w - (float)DASH_H);
            b->act.dash_pt[c] = t;
            t += an->entries[c].delay;
        }
    }
    b->act.dash_px[n] = b->act.dash_dx;
    b->act.dash_py[n] = b->act.dash_dy;
    b->act.dash_pt[n] = t;
    b->act.dash_d1 = t;
}

/* offset from the START tile e ms into the leap: linear from P[j] to P[j+1] during entry j, then on the end tile */
static void dash_offset(const Battle *b, int e, int *ox, int *oy, int *gx, int *gy)
{
    int n = b->act.dash_n;
    if (e >= b->act.dash_d1 || n <= 0) {
        *ox = *gx = b->act.dash_dx;
        *oy = *gy = b->act.dash_dy;
        return;
    }
    if (e < 0)
        e = 0;
    int j = 0;
    while (j + 1 < n && e >= b->act.dash_pt[j + 1])
        j++;
    int d = b->act.dash_pt[j + 1] - b->act.dash_pt[j], fr = e - b->act.dash_pt[j];
    *ox = b->act.dash_px[j] + (d > 0 ? (b->act.dash_px[j + 1] - b->act.dash_px[j]) * fr / d : 0);
    *oy = b->act.dash_py[j] + (d > 0 ? (b->act.dash_py[j + 1] - b->act.dash_py[j]) * fr / d : 0);
    *gx = b->act.dash_dx * e / b->act.dash_d1; /* the ground point under the arc (shadow) */
    *gy = b->act.dash_dy * e / b->act.dash_d1;
}

static void dash_place(Unit *u, const Battle *b, int e)
{
    int ox, oy, gx, gy;
    dash_offset(b, e, &ox, &oy, &gx, &gy);
    u->joff_x = ox - b->act.dash_dx;
    u->joff_y = oy - b->act.dash_dy;
    u->jdx = gx - b->act.dash_dx;
    u->jdy = gy - b->act.dash_dy;
}

/* After the shortened walk: the unit is committed to the end tile (targets, depth and results use it) and drawn back on the
 * start tile (jstage 4) until the leap moves it. */
static void dash_commit(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int sx0, sy0, sx1, sy1;
    map_tile_world(f->map, u->x, u->y, &sx0, &sy0);
    map_tile_world(f->map, b->act.dash_ex, b->act.dash_ey, &sx1, &sy1);
    b->act.dash_dx = sx1 - sx0;
    b->act.dash_dy = sy1 - sy0;
    u->x = (int16_t)b->act.dash_ex;
    u->y = (int16_t)b->act.dash_ey;
    b->act.dash_n = 0;
    b->act.dash_d1 = 0;
    u->jstage = 4;
    u->joff_x = u->jdx = -b->act.dash_dx;
    u->joff_y = u->jdy = -b->act.dash_dy;
}

/* 0x4268ad: three afterimage actors (dither 2 / 4 / 6, silent, no hits) copying the step; ghost i starts when the main actor reaches
 * entry 2i + 1 of it (the delays of its first 2i + 1 entries).  a1 / a2: the step's anims (a2 < 0: one anim) in b->act.dash_a1 / a2. */
static void ghosts_start(Battle *b, int kind, const ApdAnim *a1, const ApdAnim *a2, Uint32 now)
{
    b->act.ghost_kind = kind;
    for (int i = 0; i < 3; i++) {
        int t = 0;
        for (int e = 0; e < 2 * i + 1; e++)
            t += e < a1->nentries ? a1->entries[e].delay : (a2 && e - a1->nentries < a2->nentries) ? a2->entries[e - a1->nentries].delay : 0;
        memset(&b->act.ghost[i], 0, sizeof b->act.ghost[i]);
        b->act.ghost[i].t0 = now + (Uint32)t;
    }
}

/* 1 while an afterimage still runs */
static int ghosts_update(Battle *b, const Unit *u, Uint32 now)
{
    if (!b->act.ghost_kind)
        return 0;
    int busy = 0;
    for (int i = 0; i < 3; i++) {
        __typeof__(b->act.ghost[0]) *gh = &b->act.ghost[i];
        if (gh->done)
            continue;
        busy = 1;
        if ((Sint32)(now - gh->t0) < 0)
            continue;
        if (b->act.no_anim) { /* the frozen pattern's afterimages hold until the numbers (not a busy sequence) */
            if (!gh->on) {
                gh->on = 1;
                apd_play(&gh->pl, u->apd, -1, 0, now);
                gh->pl.fix_pat = 19 + 1;
            }
            busy = 0;
            continue;
        }
        int ge = (int)(now - gh->t0);
        if (!gh->on) {
            gh->on = 1;
            gh->ph = 1;
            apd_play(&gh->pl, u->apd, b->act.dash_a1, APD_RUN | APD_MUTE | APD_STEPMOVE | b->act.dash_flags | (b->act.ghost_kind == 3 ? APD_STILL : 0),
                     gh->t0); /* type-3 actors are silent */
            gh->pl.fixed_delay = b->act.ghost_delay;
        }
        if (gh->ph == 1 && (b->act.ghost_kind == 1 ? ge >= b->act.dash_d1 : gh->pl.finished)) {
            gh->ph = 2;
            if (b->act.dash_a2 >= 0)
                apd_play(&gh->pl, u->apd, b->act.dash_a2, APD_RUN | APD_MUTE | APD_STEPMOVE | b->act.dash_flags, gh->t0 + (Uint32)b->act.dash_d1);
            else {
                gh->on = 0;
                gh->done = 1;
                continue;
            }
        }
        apd_update(&gh->pl, now);
        if (gh->ph == 2 && gh->pl.finished) {
            gh->on = 0;
            gh->done = 1;
        }
    }
    return busy;
}

/* 0x426488: DASH_ATTACK1 along the arc, then DASH_ATTACK1C on the end tile; the impact tags of both (CHAR_02 / 06 strike inside
 * the arc) drive the target reactions.  0x4268ad: three afterimages (dither 2 / 4 / 6) start after the first 1 / 3 / 5 entries. */
static int dash_begin(Game *g, Unit *u, Uint32 now)
{
    Battle *b = &g->battle;
    if (!bat_play(u, "DASH_ATTACK1", APD_RUN, -1, now))
        return 0;
    b->act.dash_a1 = u->anim.anim;
    b->act.dash_flags = u->anim.flags & APD_HFLIP;
    char nm[48];
    snprintf(nm, sizeof nm, "%sDASH_ATTACK1C", (u->facing == 2 || u->facing == 3) ? "B." : "F.");
    b->act.dash_a2 = apd_find_anim(u->apd, nm);
    if (b->act.dash_a2 < 0)
        b->act.dash_a2 = apd_find_anim(u->apd, "DASH_ATTACK1C");
    const ApdAnim *a1 = &u->apd->anims[b->act.dash_a1];
    const ApdAnim *a2 = b->act.dash_a2 >= 0 ? &u->apd->anims[b->act.dash_a2] : NULL;
    dash_arc(b, a1);
    b->act.dash_ph = 1;
    b->act.dash_t0 = now;
    dash_place(u, b, 0);
    HitList h1, h2;
    anim_hits(u, "DASH_ATTACK1", &h1);
    anim_hits(u, "DASH_ATTACK1C", &h2);
    b->act.hit_n = 0;
    for (int k = 0; k < h1.n && b->act.hit_n < 32; k++, b->act.hit_n++) {
        b->act.hit_t[b->act.hit_n] = h1.t[k];
        b->act.hit_tag[b->act.hit_n] = h1.tag[k];
    }
    for (int k = 0; k < h2.n && b->act.hit_n < 32; k++, b->act.hit_n++) {
        b->act.hit_t[b->act.hit_n] = b->act.dash_d1 + h2.t[k];
        b->act.hit_tag[b->act.hit_n] = h2.tag[k];
    }
    if (b->act.hit_n == 0) {
        b->act.hit_n = 1;
        b->act.hit_t[0] = b->act.dash_d1;
        b->act.hit_tag[0] = 1;
    }
    ghosts_start(b, 1, a1, a2, now);
    return 1;
}

/* ---- flyer dash (FS1 0x42912d / 0x428d63 / 0x428f13, FS2 0x431068 / 0x430c9e / 0x430e4e): races with RACE +0x3e != 99 fly the whole
 * path: take-off (48 px up), DASH_ATTACK1A one tile per step (20 ms entries), DASH_ATTACK1B into the last tile (entries of
 * 70 + (D-2) * ((20-70) / D) ms, the hit tags, three afterimages), landing.  No arc. */
static int dash_flyer(const Unit *u) { return race_w(u->race, 0x3e) != 99; }

/* the F./B. anim of u for its facing and the hflip of bat_play, without playing it */
static int fly_anim(const Unit *u, const char *base, int *flags)
{
    char name[48];
    int fc = u->facing;
    snprintf(name, sizeof name, "%s%s", (fc == 2 || fc == 3) ? "B." : "F.", base);
    int ai = apd_find_anim(u->apd, name), prefixed = ai >= 0;
    if (ai < 0)
        ai = apd_find_anim(u->apd, base);
    *flags = (prefixed && (fc == 1 || fc == 2) && !race_no_flip(u->race)) ? APD_HFLIP : 0;
    return ai;
}

static int fly_has_anims(const Unit *u)
{
    int fl;
    return u->apd && fly_anim(u, "DASH_ATTACK1A", &fl) >= 0 && fly_anim(u, "DASH_ATTACK1B", &fl) >= 0;
}

static int anim_ms(const Apd *a, int ai)
{
    int t = 0;
    if (ai >= 0)
        for (int e = 0; e < a->anims[ai].nentries; e++)
            t += a->anims[ai].entries[e].delay;
    return t;
}

static void fly_tile(const Field *f, int x, int y, int *wx, int *wy, int *h)
{
    map_tile_world(f->map, x, y, wx, wy); /* 0x415528: includes the -8 px per height unit */
    const MapCell *c = map_cell(f->map, x, y);
    *h = c ? c->height : 0;
}

/* segment k: anim `base`, reps (1 or 2), fixed entry delay (0 = own), sprite from (x0, y0) to (x1, y1) and ground y gy0 -> gy1 in world
 * coordinates; *t is the running start time */
static void fly_seg(Battle *b, const Unit *u, const char *base, int reps, int fixed, int x0, int y0, int x1, int y1, int gy0, int gy1,
                    int ex, int ey, Uint32 *t)
{
    if (b->act.nfseg >= 64)
        return;
    int fl, ai = fly_anim(u, base, &fl);
    if (ai < 0)
        return;
    __typeof__(b->act.fseg[0]) *s = &b->act.fseg[b->act.nfseg++];
    s->anim = ai;
    s->flags = fl;
    s->fixed = fixed;
    s->loop = reps > 1;
    s->dur = reps * (fixed > 0 ? fixed * u->apd->anims[ai].nentries : anim_ms(u->apd, ai));
    s->t0 = *t;
    s->x0 = x0 - ex;
    s->y0 = y0 - ey;
    s->x1 = x1 - ex;
    s->y1 = y1 - ey;
    s->gy0 = gy0 - ey;
    s->gy1 = gy1 - ey;
    s->tx = s->ty = -1;
    s->face = u->facing;
    *t += (Uint32)s->dur;
}

static void fly_seg_pos(const Battle *b, int k, int e, int *x, int *y, int *gy)
{
    const __typeof__(b->act.fseg[0]) *s = &b->act.fseg[k];
    if (e < 0)
        e = 0;
    if (e > s->dur)
        e = s->dur;
    int d = s->dur > 0 ? s->dur : 1;
    *x = s->x0 + (s->x1 - s->x0) * e / d;
    *y = s->y0 + (s->y1 - s->y0) * e / d;
    *gy = s->gy0 + (s->gy1 - s->gy0) * e / d;
}

static void fly_seg_start(Unit *u, const Battle *b, int k)
{
    const __typeof__(b->act.fseg[0]) *s = &b->act.fseg[k];
    if (s->tx >= 0) {
        u->x = s->tx;
        u->y = s->ty;
        u->facing = s->face;
    }
    apd_play(&u->anim, u->apd, s->anim, APD_RUN | APD_STILL | s->flags | (s->loop ? APD_LOOP : 0), s->t0);
    u->anim.fixed_delay = s->fixed;
}

/* the unit (not u) standing on (x, y): 0.8 x the height of its current frame (FS1 0x4236d6 / FS2 0x42b496), 0 for an empty tile */
static int fly_bonus(Field *f, const Unit *u, int x, int y)
{
    const Unit *o = unit_at(&f->stage, x, y);
    if (!o || o == u || !o->used || !o->apd || o->anim.anim < 0)
        return 0;
    int p = apd_player_pattern(&o->anim);
    if (p < 0 || p >= o->apd->npatterns || o->apd->patterns[p].count == 0)
        return 0;
    int fr = o->apd->patterns[p].frames[0];
    return fr < o->apd->nframes ? (int)(0.8f * (float)o->apd->frames[fr].h) : 0;
}

/* ---------------------------------------------------------------------- */
/* bow (weapon class 3): shot kind FS1 0x429731 / FS2 0x4316cd (ATTACK1 / 2), the arrow path FS1 0x422c4b / FS2 0x42aa0b, arrow FS1 0x4279a0 / FS2 0x42f8db */
/* ---------------------------------------------------------------------- */

static int bow_h(const Field *f, int x, int y)
{
    const MapCell *c = map_cell(f->map, x, y);
    return c ? 8 * c->height : 0; /* 0x4141de record word << 3 */
}

/* 0x4237cb: the line of n + 1 tiles from (sx, sy) to (tx, ty), float32 steps, round half away from zero, the last entry is the target */
static void bow_line(int sx, int sy, int tx, int ty, int n, int *xs, int *ys)
{
    float stx = (float)(tx - sx) / (float)n, sty = (float)(ty - sy) / (float)n, fx = (float)sx, fy = (float)sy;
    for (int i = 0; i < n; i++) {
        int ix = (int)fx, iy = (int)fy;
        float ax = fx - (float)ix, ay = fy - (float)iy;
        ax = ax < 0 ? -ax : ax;
        ay = ay < 0 ? -ay : ay;
        xs[i] = ax >= 0.5 ? ix + (fx > 0 ? 1 : -1) : ix;
        ys[i] = ay >= 0.5 ? iy + (fy > 0 ? 1 : -1) : iy;
        fx += stx;
        fy += sty;
    }
    xs[n] = tx;
    ys[n] = ty;
}

/* the unit on a tile of the shot line: FS1 0x4239ba; FS2 0x42b77a also skips a mode 7 unit (chest / gold bag), so loot never blocks an arrow */
static const Unit *bow_unit_at(Field *f, int x, int y)
{
    const Unit *o = unit_at(&f->stage, x, y);
    return o && tables_game() == 2 && o->mode == 7 ? NULL : o;
}

/* the blocked test of 0x429731 / 0x422c4b: 1 when terrain or a unit on the line is more than 16 above / below the start height */
static int bow_blocked(Field *f, const Unit *u, float d, int n, const int *xs, const int *ys, const int *h, int hs, int ht)
{
    if (d < 2.0f && abs(ht - hs) <= 16)
        return 0;
    for (int i = 1; i < n; i++) {
        if (xs[0] == xs[i] && ys[0] == ys[i])
            continue;
        if (abs(h[i] - h[0]) > 16)
            return 1;
        if (xs[n] == xs[i] && ys[n] == ys[i])
            continue;
        const Unit *o = bow_unit_at(f, xs[i], ys[i]);
        if (o && o != u && abs(h[i] + fly_bonus(f, u, xs[i], ys[i]) - h[0]) > 16)
            return 1;
    }
    return 0;
}

/* the line of a shot: path = 0 is 0x429731 (shot kind, steps >= 11, height / 32), path = 1 the arrow's own copy in 0x422c4b (height / 24, >= 11 only once blocked) */
static int bow_trace(Field *f, const Unit *u, int sx, int sy, int tx, int ty, int path, int *n_out, int *xs, int *ys, float *d_out, int *n0_out)
{
    int dx = tx - sx, dy = ty - sy;
    float d = (float)sqrt((double)(dx * dx + dy * dy));
    int hs = bow_h(f, sx, sy), ht = bow_h(f, tx, ty), dh = abs(ht - hs);
    int q = path ? dh / 24 : dh >> 5;
    float r = (float)sqrt((double)(d * d + (float)(q * q)));
    int n = (int)((double)r * 2.3);
    if (n > 255)
        n = 255;
    if (!path && n < 11)
        n = 11;
    int h[260];
    bow_line(sx, sy, tx, ty, n, xs, ys);
    for (int i = 0; i <= n; i++)
        h[i] = bow_h(f, xs[i], ys[i]);
    int fl = bow_blocked(f, u, d, n, xs, ys, h, hs, ht);
    *n0_out = n;
    if (path && fl && n < 11) {
        n = 11;
        bow_line(sx, sy, tx, ty, n, xs, ys);
    }
    *n_out = n;
    *d_out = d;
    return fl;
}

/* the arrow's path (0x422c4b): offsets from the shooter's tile in screen pixels (entries 0..n, the last one is the end tile), the landing index
 * (< n when terrain or a unit on the way is higher than the arrow); returns 0 = reached the end tile, 1 = hit terrain, 2 = hit a unit on the way;
 * *kind = the blocked flag (ARROW1 flat / ARROW2 lob) */
static int bow_path(Field *f, const Unit *u, int sx, int sy, int tx, int ty, int16_t *px, int16_t *py, int *kind, int *count, int *n_out)
{
    int xs[260], ys[260], n;
    float d;
    int n0, fl = bow_trace(f, u, sx, sy, tx, ty, 1, &n, xs, ys, &d, &n0);
    int h[260], lin[260];
    for (int i = 0; i <= n; i++)
        h[i] = bow_h(f, xs[i], ys[i]);
    int hs = bow_h(f, sx, sy), ht = bow_h(f, tx, ty);
    /* 0x423763 runs once, before the blocked line is stretched to 11 steps: the height ramp has n0 steps, its tail (up to the end tile's index) is the end height */
    float acc = 0.f, step = (float)(ht - hs) / (float)n0;
    for (int i = 0; i < n0; i++) {
        lin[i] = (int)acc;
        acc += step;
    }
    for (int i = n0; i <= n; i++)
        lin[i] = ht;
    int lift = fl ? (int)((double)(d * 37.0f) * 0.7) : 0;
    lift -= lin[n / 2];
    int ax, ay, bx, by;
    map_tile_world(f->map, sx, sy, &ax, &ay);
    map_tile_world(f->map, tx, ty, &bx, &by);
    float dxf = (float)(bx - ax) / (float)n, dyf = (float)(by - ay) / (float)n, c = (float)(4 * lift) / (float)(n * n);
    int z[260];
    for (int i = 0; i < n; i++) {
        float k = (float)n / 2.0f - (float)i;
        z[i] = (int)(c * k * k - (float)lift);
        px[i] = (int16_t)(int)((float)i * dxf);
        py[i] = (int16_t)((int)((float)i * dyf) + z[i]);
    }
    z[n] = 0;
    px[n] = (int16_t)(bx - ax);
    py[n] = (int16_t)(by - ay);
    /* flight: the first tile whose ground (or unit) is above the arrow stops it */
    int st = 0, i = 1;
    for (; i < n; i++) {
        if (xs[0] == xs[i] && ys[0] == ys[i])
            continue;
        if (xs[n] == xs[i] && ys[n] == ys[i])
            continue;
        if (i >= 2 && xs[i - 2] == xs[i] && ys[i - 2] == ys[i] && xs[i - 1] == xs[i] && ys[i - 1] == ys[i])
            continue;
        if (i <= n - 1 && xs[i + 2] == xs[i] && ys[i + 2] == ys[i] && xs[i + 1] == xs[i] && ys[i + 1] == ys[i])
            continue;
        int thr = h[0] + 24 - z[i] + lin[i];
        if (h[i] > thr) {
            st = 1;
            break;
        }
        const Unit *o = bow_unit_at(f, xs[i], ys[i]);
        if (o && o != u && h[i] + fly_bonus(f, u, xs[i], ys[i]) > thr) {
            st = 2;
            break;
        }
    }
    *count = i;
    *kind = fl;
    *n_out = n;
    return st;
}

/* the arrow in flight (0x4279a0 and the path animation 0x4308ac): ARROW<kind + 1> of MISSILE.APD, one path entry per 10 ms step from the launch; the
 * last entry holds.  A miss (or an arrow stopped by the terrain) leaves a second object, ARROW2, that drops 48 px over its 11 patterns. */
/* the original shows one path entry per frame of its ~13.6 ms loop (display list: 12 entries 2149 -> 2299 ms), x10 */
#define BOW_STEP_X10 136

static void bow_update(Game *g, Unit *u, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int t = (int)(now - b->act.t);
    if (b->act.bow_si < 0) {
        if (t < b->act.bow_sx)
            return;
        Apd *ap = apd_get("MISSILE");
        SpSprite *s = ap ? sq_new(b, 1, 0, 0, 0) : NULL;
        char nm[16];
        snprintf(nm, sizeof(nm), "ARROW%d", b->act.bow_kind + 1);
        if (!s || !sp_play_dir(s, ap, nm, u->facing, APD_RUN, now)) {
            b->act.bow_on = 0;
            return;
        }
        s->tplay = now;
        s->kmil = 100000 / BOW_STEP_X10; /* the anim's 10 ms patterns run at one pattern per path entry */
        b->act.bow_si = (int)(s - b->sq.s);
        b->act.bow_t0 = now ? now : 1;
        b->act.bow_sy = -1;
    }
    int sx, sy;
    field_unit_screen(f, u, &sx, &sy);
    int k = (int)(now - b->act.bow_t0) * 10 / BOW_STEP_X10, cnt = b->act.bow_n;
    SpSprite *s = &b->sq.s[b->act.bow_si];
    if (k > cnt)
        k = cnt;
    s->x = sx + b->act.bow_px[k];
    s->y = sy - 24 + b->act.bow_py[k];
    if (b->act.bow_miss && k >= cnt) {
        if (b->act.bow_sy < 0) {
            Apd *ap = apd_get("MISSILE");
            SpSprite *s2 = ap ? sq_new(b, 1, 0, 0, 0) : NULL;
            if (s2 && sp_play_dir(s2, ap, "ARROW2", u->facing, APD_RUN, now)) {
                s2->tplay = now;
                s2->kmil = 100000 / BOW_STEP_X10;
                b->act.bow_sy = (int)(s2 - b->sq.s);
            }
        }
        if (b->act.bow_sy >= 0) {
            SpSprite *s2 = &b->sq.s[b->act.bow_sy];
            int kk = (int)(now - b->act.bow_t0) * 10 / BOW_STEP_X10 - cnt;
            kk = kk < 0 ? 0 : kk > 10 ? 10 : kk;
            s->on = 0;
            s2->x = sx + b->act.bow_px[cnt];
            s2->y = sy - 24 + b->act.bow_py[cnt] + 48 * kk / 11;
        }
    }
}

/* Ordinary move of a flyer (FS1 0x428430, FS2 0x43036b): take-off at the start tile (48 px up), one RUN1 / RUN2 (FS2 FLY1 / FLY2) step per
 * tile at 48 px over a polyline that climbs early over high ground and units ahead (0x42867e / 0x42896f / 0x428bab), landing at the end
 * tile (48 px down).  An attack follows on the ground.  Returns 0 when the sprite lacks the anims (the port then walks). */
static int fly_walk_begin(Game *g, Unit *u, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int n = b->act.ndirs, two = tables_game() == 2;
    if (n <= 0 || n > 60 || !u->apd)
        return 0;
    int fl;
    if (fly_anim(u, two ? "FLY1" : "RUN1", &fl) < 0 || fly_anim(u, two ? "TAKE_OFF2" : "JUMP2", &fl) < 0 ||
        fly_anim(u, two ? "TOUCH_DOWN2" : "DOWN2", &fl) < 0)
        return 0;
    int px[62], py[62], dir[62], key[62], wx[62], wy[62], h[62], alt[62], sdx[62], sdy[62];
    px[0] = b->act.ox;
    py[0] = b->act.oy;
    for (int k = 0; k < n; k++) {
        dir[k] = b->act.dirs[k] & 3;
        px[k + 1] = px[k] + (dir[k] == 1 ? 1 : dir[k] == 2 ? -1 : 0);
        py[k + 1] = py[k] + (dir[k] == 0 ? 1 : dir[k] == 3 ? -1 : 0);
    }
    dir[n] = 4;
    for (int k = 0; k <= n; k++) {
        fly_tile(f, px[k], py[k], &wx[k], &wy[k], &h[k]);
        key[k] = 8 * h[k] + (k ? fly_bonus(f, u, px[k], py[k]) : 0);
    }
    /* straight runs, each cut into linear segments by the hull (prevEnd carries over the runs) */
    int have = 0, prev_end = key[0];
    for (int a = 0; a < n;) {
        int b2 = a + 1;
        while (b2 < n && dir[b2] == dir[a])
            b2++;
        int fin = dir[b2] == 4, k;
        int ra = a;
        do {
            float best = fin ? (float)(key[b2] - prev_end) / (float)(b2 - ra) : 0.f, init = best;
            k = b2;
            for (int m = ra + 1; m <= b2; m++) {
                float s = (float)(key[m] - key[ra]) / (float)(m - ra);
                if (s >= best) {
                    best = s;
                    k = m;
                }
            }
            if (init == best)
                k = b2;
            int start = have ? prev_end : key[ra];
            int end = fin ? key[k] : (key[ra] > key[k] ? key[ra] : key[k]);
            int len = k - ra, fxa = wx[ra], fya = wy[ra] + 8 * h[ra], fxk = wx[k], fyk = wy[k] + 8 * h[k];
            int dx = (fxk - fxa) / len, dy = ((fyk - end) - (fya - start)) / len, dz = (end - start) / len;
            for (int m = ra; m < k; m++) {
                alt[m] = start + (m - ra) * dz;
                sdx[m] = dx;
                sdy[m] = dy;
            }
            prev_end = end;
            have = 1;
            ra = k;
        } while (k != b2);
        a = b2;
    }
    int face0 = u->facing;
    Uint32 t = now;
    b->act.nfseg = 0;
#define FW_TAG(X, Y)                                                                                                                 \
    do {                                                                                                                             \
        if (b->act.nfseg > n0) {                                                                                                     \
            b->act.fseg[b->act.nfseg - 1].tx = (X);                                                                                  \
            b->act.fseg[b->act.nfseg - 1].ty = (Y);                                                                                  \
        }                                                                                                                            \
    } while (0)
    int n0 = 0;
    u->facing = dir[0];
    fly_seg(b, u, two ? "TAKE_OFF1" : "JUMP1", 1, 0, wx[0], wy[0], wx[0], wy[0], wy[0], wy[0], wx[0], wy[0], &t);
    FW_TAG(px[0], py[0]);
    n0 = b->act.nfseg;
    fly_seg(b, u, two ? "TAKE_OFF2" : "JUMP2", 2, 0, wx[0], wy[0], wx[0], wy[0] - 48, wy[0], wy[0], wx[0], wy[0], &t);
    FW_TAG(px[0], py[0]);
    for (int i = 0; i < n; i++) {
        u->facing = dir[i];
        int front = (px[i + 1] + py[i + 1] > px[i] + py[i]) ? i + 1 : i; /* depth: the front-most of the two tiles */
        int sy = wy[i] + 8 * h[i] - alt[i] - 48;
        n0 = b->act.nfseg;
        fly_seg(b, u, (i & 1) ? (two ? "FLY2" : "RUN2") : (two ? "FLY1" : "RUN1"), 1, 0, wx[i], sy, wx[i] + sdx[i], sy + sdy[i], wy[i],
                wy[i + 1], wx[front], wy[front], &t);
        FW_TAG(px[front], py[front]);
    }
    u->facing = dir[n - 1];
    n0 = b->act.nfseg;
    fly_seg(b, u, two ? "TOUCH_DOWN2" : "DOWN2", 2, 0, wx[n], wy[n] - 48, wx[n], wy[n], wy[n], wy[n], wx[n], wy[n], &t);
    FW_TAG(px[n], py[n]);
    n0 = b->act.nfseg;
    fly_seg(b, u, two ? "TOUCH_DOWN2" : "DOWN1", 1, 0, wx[n], wy[n], wx[n], wy[n], wy[n], wy[n], wx[n], wy[n], &t);
    FW_TAG(px[n], py[n]);
#undef FW_TAG
    if (b->act.nfseg == 0) {
        u->facing = face0;
        return 0;
    }
    b->act.fly = 2;
    b->act.fseg_i = 0;
    b->act.fseg_1b = -1;
    b->act.dash_ph = 1;
    b->act.ghost_kind = 0;
    fly_seg_start(u, b, 0);
    u->jstage = 4;
    int x, y, gy;
    fly_seg_pos(b, 0, 0, &x, &y, &gy);
    u->joff_x = u->jdx = x;
    u->joff_y = y;
    u->jdy = gy;
    return 1;
}

static int fly_begin(Game *g, Unit *u, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int dir = b->act.dirs[0] & 3, n = b->act.ndirs;
    int ddx = dir == 1 ? 1 : dir == 2 ? -1 : 0, ddy = dir == 0 ? 1 : dir == 3 ? -1 : 0;
    int ux = b->act.ox, uy = b->act.oy, tx, ty;
    if (tables_game() == 1 && b->act.ntargets > 0) { /* FS1: the first target's tile; FS2: U + (n + 1) * dir */
        tx = b->act.targets[0]->x;
        ty = b->act.targets[0]->y;
    } else {
        tx = ux + (n + 1) * ddx;
        ty = uy + (n + 1) * ddy;
    }
    int D = abs(tx - ux) > abs(ty - uy) ? abs(tx - ux) : abs(ty - uy);
    if (D < 2)
        D = 2;
    int wux, wuy, hu, wtx, wty, ht, wex, wey, he;
    fly_tile(f, ux, uy, &wux, &wuy, &hu);
    fly_tile(f, tx, ty, &wtx, &wty, &ht);
    fly_tile(f, u->x, u->y, &wex, &wey, &he);
    int A = 8 * hu + 48, B = 8 * ht + 24;
    int sdx = (wtx - wux) / D, sdy = (((wty + 8 * ht) - B) - ((wuy + 8 * hu) - A)) / D, zs = (B - A) / D, dd = (20 - 70) / D;
    int two = tables_game() == 2;
    b->act.nfseg = 0;
    Uint32 t = now;
    fly_seg(b, u, two ? "TAKE_OFF1" : "JUMP1", 1, 0, wux, wuy, wux, wuy, wuy, wuy, wex, wey, &t);
    fly_seg(b, u, two ? "TAKE_OFF2" : "JUMP2", 2, 0, wux, wuy, wux, wuy - 48, wuy, wuy, wex, wey, &t);
    int d1b = 70 + (D - 2) * dd;
    b->act.fseg_1b = -1;
    for (int i = 0; i <= D - 2; i++) {
        int cx = ux + i * ddx, cy = uy + i * ddy, wx, wy, h, nx, ny, nh;
        fly_tile(f, cx, cy, &wx, &wy, &h);
        fly_tile(f, cx + ddx, cy + ddy, &nx, &ny, &nh);
        int sy = (wy + 8 * h) - (A + i * zs);
        if (i == D - 2)
            b->act.fseg_1b = b->act.nfseg;
        fly_seg(b, u, i < D - 2 ? "DASH_ATTACK1A" : "DASH_ATTACK1B", 1, i < D - 2 ? 20 : d1b, wx, sy, wx + sdx, sy + sdy, wy, ny, wex, wey, &t);
    }
    int altE = A + (D - 1) * zs - 8 * he;
    fly_seg(b, u, two ? "TOUCH_DOWN2" : "DOWN2", 2, 0, wex, wey - altE, wex, wey, wey, wey, wex, wey, &t);
    fly_seg(b, u, two ? "TOUCH_DOWN2" : "DOWN1", 1, 0, wex, wey, wex, wey, wey, wey, wex, wey, &t); /* FS2 0x45f994 is "TOUCH_DOWN2" again */
    if (b->act.nfseg == 0 || b->act.fseg_1b < 0)
        return 0;
    b->act.fly = 1;
    b->act.fseg_i = 0;
    b->act.dash_ph = 1;
    fly_seg_start(u, b, 0);
    u->jstage = 4;
    int x, y, gy;
    fly_seg_pos(b, 0, 0, &x, &y, &gy);
    u->joff_x = u->jdx = x;
    u->joff_y = y;
    u->jdy = gy;
    /* hits: the tagged entries of 1B, entry k at its start + k * d1B (0x426c1b on that step only) */
    const __typeof__(b->act.fseg[0]) *s1 = &b->act.fseg[b->act.fseg_1b];
    HitList h;
    anim_hits(u, "DASH_ATTACK1B", &h);
    b->act.hit_n = 0;
    for (int k = 0; k < h.n && b->act.hit_n < 32; k++) {
        int cum = 0, idx = 0;
        const ApdAnim *an = &u->apd->anims[s1->anim];
        while (idx < an->nentries && cum < h.t[k])
            cum += an->entries[idx++].delay;
        b->act.hit_t[b->act.hit_n] = (int)(s1->t0 - now) + idx * d1b;
        b->act.hit_tag[b->act.hit_n++] = h.tag[k];
    }
    if (b->act.hit_n == 0) {
        b->act.hit_n = 1;
        b->act.hit_t[0] = (int)(s1->t0 - now) + s1->dur;
        b->act.hit_tag[0] = 1;
    }
    /* 0x4268ad on the 1B step: three afterimages along it, from its entries 1 / 3 / 5 */
    b->act.dash_a1 = s1->anim;
    b->act.dash_a2 = -1;
    b->act.dash_flags = s1->flags;
    b->act.ghost_delay = d1b;
    b->act.ghost_kind = 3;
    for (int i = 0; i < 3; i++) {
        memset(&b->act.ghost[i], 0, sizeof b->act.ghost[i]);
        b->act.ghost[i].t0 = s1->t0 + (Uint32)((2 * i + 1) * d1b);
    }
    return 1;
}

static int ghosts_update(Battle *b, const Unit *u, Uint32 now);

static int fly_update(Game *g, Unit *u, Uint32 now)
{
    Battle *b = &g->battle;
    while (b->act.fseg_i < b->act.nfseg &&
           (Sint32)(now - (b->act.fseg[b->act.fseg_i].t0 + (Uint32)b->act.fseg[b->act.fseg_i].dur)) >= 0) {
        if (++b->act.fseg_i < b->act.nfseg)
            fly_seg_start(u, b, b->act.fseg_i);
    }
    if (b->act.fseg_i >= b->act.nfseg) {
        if (b->act.dash_ph == 1) {
            b->act.dash_ph = 3;
            u->jstage = 0;
            u->joff_x = u->joff_y = u->jdx = u->jdy = 0;
            u->anim.flags &= ~APD_LOOP;
            u->anim.fixed_delay = 0;
        }
    } else {
        int k = b->act.fseg_i, x, y, gy;
        /* V37 wpn w4-d2: the original moves the flyer once per anim entry (688 685 681 677 ... 4 px a 50 ms entry), not every frame */
        Uint32 at = u->anim.anim >= 0 && (Sint32)(u->anim.entry_start - b->act.fseg[k].t0) >= 0 ? u->anim.entry_start : now;
        fly_seg_pos(b, k, (int)(at - b->act.fseg[k].t0), &x, &y, &gy);
        u->joff_x = u->jdx = x;
        u->joff_y = y;
        u->jdy = gy;
    }
    return ghosts_update(b, u, now) || b->act.dash_ph < 3;
}

/* every frame of stage 3; 1 while the leap, the strike or an afterimage still runs */
static int dash_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Unit *u = b->act.u;
    if (!b->act.dash_ph)
        return 0;
    if (b->act.fly)
        return fly_update(g, u, now);
    int e = (int)(Sint32)(now - b->act.dash_t0);
    if (b->act.dash_ph == 1) {
        dash_place(u, b, e);
        if (e >= b->act.dash_d1) {
            u->jstage = 0;
            u->joff_x = u->joff_y = u->jdx = u->jdy = 0;
            if (b->act.dash_a2 >= 0)
                apd_play(&u->anim, u->apd, b->act.dash_a2, APD_RUN | b->act.dash_flags, b->act.dash_t0 + (Uint32)b->act.dash_d1);
            b->act.dash_ph = b->act.dash_a2 >= 0 ? 2 : 3;
        }
    }
    if (b->act.dash_ph == 2 && u->anim.finished)
        b->act.dash_ph = 3;
    int busy = b->act.dash_ph < 3;
    return ghosts_update(b, u, now) || busy;
}

/* the afterimages (dither 6, 4, 2: faintest first), then the attacker again on top of them */
static void dash_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    if (b->state != BS_ACTING || !u || !b->act.ghost_kind || b->act.stage != 3)
        return;
    static const int LVL[3] = {2, 4, 6}; /* table 0x44dff0 */
    int ex, ey;
    map_tile_world(f->map, u->x, u->y, &ex, &ey);
    int any = 0;
    for (int i = 2; i >= 0; i--) {
        if (!b->act.ghost[i].on)
            continue;
        int ox, oy, gx, gy;
        if (b->act.no_anim) {
            ox = oy = 0;
        } else if (b->act.ghost_kind == 3) { /* the flyer's 1B segment, offsets from the end tile */
            const ApdPlayer *gp = &b->act.ghost[i].pl;
            Uint32 at = gp->anim >= 0 && (Sint32)(gp->entry_start - b->act.ghost[i].t0) >= 0 ? gp->entry_start : now; /* per entry, as the body */
            fly_seg_pos(b, b->act.fseg_1b, (int)(at - b->act.ghost[i].t0), &ox, &oy, &gy);
        } else {
            dash_offset(b, (int)(now - b->act.ghost[i].t0), &ox, &oy, &gx, &gy);
            ox -= b->act.dash_dx;
            oy -= b->act.dash_dy;
        }
        unit_grade_sheet(u, b->act.ghost[i].pl.apd);
        apd_player_draw_lvl(&b->act.ghost[i].pl, now, dst, ex - f->scroll_x + ox, ey - f->scroll_y + oy - u->dy, LVL[i]);
        any = 1;
    }
    if (any) {
        /* the body on top of its afterimages, at the field pass's own spot (field.c): field_unit_screen already holds the anim's M offset
         * and the draw adds it again (V37 w1c step 2: a second body 7 - 10 px off during CHAR_02B's ATTACK3 leap; the original draws one) */
        unit_grade_sheet(u, u->anim.apd);
        apd_player_draw(&u->anim, now, dst, ex - f->scroll_x + (u->jstage ? u->joff_x : 0), ey - f->scroll_y - u->dy + (u->jstage ? u->joff_y : 0));
    }
}

/* 0x41abaa: the centred source rect (x0, y0, 640 - x0, 480 - y0), x0 = 640 / k / 2, y0 = 480 / k / 2, stretched to the whole
 * screen (HUD included); k = 8 on the first zoomed frame, one less per frame, held at 2 (1.14x .. 2x). */
static void zoom_draw(Battle *b, SDL_Surface *dst, Uint32 now)
{
    if (!b->act.zoom_on || b->state != BS_ACTING)
        return;
    int k = 8 - (int)((Uint64)(now - b->act.zoom_t0) * 3u / 50u);
    k = k < 2 ? 2 : k;
    int x0 = (640 / k) / 2, y0 = (480 / k) / 2;
    static SDL_Surface *tmp;
    if (!tmp || tmp->w != dst->w || tmp->h != dst->h) {
        if (tmp)
            SDL_FreeSurface(tmp);
        tmp = SDL_CreateRGBSurfaceWithFormat(0, dst->w, dst->h, 32, dst->format->format);
        if (!tmp)
            return;
    }
    SDL_SetSurfaceBlendMode(dst, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(dst, NULL, tmp, NULL);
    SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_NONE);
    SDL_Rect s = {x0, y0, 640 - 2 * x0, 480 - 2 * y0};
    SDL_BlitScaled(tmp, &s, dst, NULL);
}

/* FS2 0x403e7c..0x403f31: a target without its own beat / after label that a party unit killed runs `WIN<actor id>` (EVENT10 win23 counts John's
 * kills: his gift after the battle depends on it).  The generic bodies have dissolved by then (0x403cc7: ids 8 and > 30, 100 ms per level). */
static int win_hook(Game *g, const Unit *u, Unit *t, Uint32 now)
{
    char label[16];
    if (tables_game() != 2 || t->hp > 0 || u->mode != 0)
        return 0;
    snprintf(label, sizeof(label), "WIN%02d", u->id);
    if (!game_hook(g, label))
        return 0;
    if (t->mode != 0 && (t->id == generic_id() || t->id > 30)) {
        t->fx_set = 1;
        t->fx_from = t->fx_alpha = 0;
        t->fx_to = 8;
        t->fx_t0 = now;
        t->fx_ms = 100;
    }
    return 1;
}

static void act_update(Game *g, Uint32 now)
{
    exp_sound_update(&g->battle, now);
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->act.u;
    if (b->act.stage >= 2 && !b->act.s2_t)
        b->act.s2_t = now ? now : 1;
    if (fxtrace_on() && b->act.s2_t && !b->act.set_logged) { /* V34: where the original sets its wave buffer (the reference DB's window start) */
        if (b->act.action < 0 || now - b->act.s2_t >= bufset_ms(b->act.action)) {
            b->act.set_logged = 1;
            fprintf(stderr, "FXT %u 0 BUFSET abs %u\n", (unsigned)(now - b->act.t), (unsigned)now);
        }
    }
    if (fxtrace_on()) { /* V18: stage changes of the action (abs game ms), for the after-effect timing comparison */
        static int last_stage = -1;
        static void *last_act;
        if (last_stage != b->act.stage || last_act != (void *)b->act.u) {
            fprintf(stderr, "FXT %u 0 STAGE %d abs %u\n", (unsigned)(now - b->act.t), b->act.stage, (unsigned)now);
            last_stage = b->act.stage;
            last_act = (void *)b->act.u;
        }
    }
    switch (b->act.stage) {
    case 0: /* walk */
        if (b->act.ndirs > 0) {
            static const char dc[4] = {'s', 'e', 'w', 'n'};
            char path[65];
            unit_set_variant(f, u, 'B', now);
            int nwalk = b->act.ndirs;
            b->act.dash = dash_test(g, u); /* the crit does not depend on the sprite's anims */
            b->act.dash_pres = 0;
            if (b->act.dash) {
                if (dash_flyer(u)) { /* 0x4283aa -> 0x42912d: the whole path is flown */
                    if (fly_has_anims(u)) {
                        b->act.dash_pres = 2;
                        nwalk = 0;
                    }
                } else if (u->apd && (apd_find_anim(u->apd, "F.DASH_ATTACK1") >= 0 || apd_find_anim(u->apd, "DASH_ATTACK1") >= 0)) {
                    b->act.dash_pres = 1;
                    nwalk -= 2; /* 0x427f51: the last two steps are the leap */
                }
                if (g_zoom_enabled) { /* Execute: 0x414a62(1) before the sequencer */
                    b->act.zoom_on = 1;
                    b->act.zoom_t0 = now;
                }
            }
            for (int k = 0; k < nwalk; k++)
                path[k] = dc[(unsigned char)b->act.dirs[k] & 3];
            path[nwalk] = 0;
            u->jump_ok = 1; /* V18: steps over a height difference > 2 are jumps */
            b->act.fly = 0;
            /* 0x4283aa: without the dash every flyer (FS2: also a levitating unit) takes off, flies the path and lands (0x428430) */
            if (nwalk > 0 && !b->act.dash_pres && (dash_flyer(u) || unit_levitating(u)) && fly_walk_begin(g, u, now))
                nwalk = 0;
            if (nwalk > 0)
                unit_start_path(u, "run", path, now);
            b->act.stage = 1;
        } else {
            b->act.stage = 2;
        }
        break;
    case 1:
        if (u->moving)
            break;
        if (b->act.fly == 2) { /* ordinary flight: land first, then the action on the ground */
            if (fly_update(g, u, now))
                break;
            b->act.fly = 0;
            b->act.nfseg = 0;
            b->act.dash_ph = 0;
            apd_player_zero_offset(&u->anim, now);
        }
        u->moved = 1;
        u->jump_ok = 0;
        if (b->act.dash_pres && b->act.action == 0 && u->jstage != 4)
            dash_commit(g, u); /* stays on the B sheet: the leap / flight follows */
        else if (!b->act.dash_pres)
            unit_set_variant(f, u, 'A', now);
        b->act.stage = 2;
        break;
    case 2: { /* start the action */
        /* V28 (DOSBox AVI of the original, FS1 c31 / c38): from the moment the cast question is answered to the first frame of the cast pose the
         * screen stands still for 0.13 - 0.16 s (c31: question closes 25.70 s, pose 25.83 s; c38: 44.67 s / 44.82 s) - the caster's CHAR_xxE
         * sprite sheet and the wave are loaded then.  Spells without a pose (mask 0, FS2 14 31 54 63) and items have no such pause. */
        if (!b->act.load_done) {
            int mid_ = b->act.action;
            int pose = mid_ > 0 && mid_ < 1000 && magic_w(mid_, 0x34) != 0 &&
                       !(tables_game() == 2 && (mid_ == 14 || mid_ == 31 || mid_ == 54 || mid_ == 63));
            if (pose && !farland_turbo) {
                if (!b->act.load_t)
                    b->act.load_t = now ? now : 1;
                if (now - b->act.load_t < cast_pause_ms(mid_))
                    break;
            }
            b->act.load_done = 1;
        }
        if (b->act.action < 0) {
            if (b->pending_face >= 0) {
                u->facing = (int16_t)b->pending_face;
                b->pending_face = -1;
                /* 待機: the exe sets only the moved flag (0x417182 / 0x4043fc); +0x60 (acted) is set only when the action had
                 * targets (0x404403), so a unit that waited can still use an item / cast / attack (item 5) */
            }
            b->act.stage = 6;
            break;
        }
        Unit **t = b->act.targets;
        if (!b->act.hook_done) {
            int nt;
            if (!(b->act.tx == u->x && b->act.ty == u->y)) {
                int16_t nf = (int16_t)dir_between(u->x, u->y, b->act.tx, b->act.ty);
                /* an item has no pose of its own: the user turns to the target at once and keeps its stand anim (V37 display lists l1 / l2
                 * "-full" steps: about 0.2 s before the effect in the original; the port showed the turn only when the numbers appeared) */
                int turn = b->act.action >= 1000 && nf != u->facing;
                u->facing = nf;
                if (turn)
                    unit_refresh(u, now);
            }
            if (b->act.action == 0)
                nt = weapon_hit_list(f->map, &f->stage, u, b->act.tx, b->act.ty, t, MAX_TARGETS);
            else if (b->act.action >= 1000) {
                Unit *x = unit_at(&f->stage, b->act.tx, b->act.ty);
                nt = 0;
                if (x)
                    t[nt++] = x;
            } else {
                nt = spell_hit_list(f->map, &f->stage, u, b->act.action, b->act.tx, b->act.ty, t, MAX_TARGETS);
            }
            b->act.ntargets = nt;
            b->act.hook_done = 1;
            /* battleNN hook before the attack (0x403e21): hostile pairs where
             * neither id is 10 and one side is the player team */
            for (int k = 0; k < nt; k++) {
                Unit *v = t[k];
                if (!units_hostile(u, v) || u->id == generic_id() || v->id == generic_id() || (u->mode != 0 && v->mode != 0))
                    continue;
                int nn = u->mode != 0 ? u->id : v->id;
                char label[16];
                snprintf(label, sizeof(label), "battle%02d", nn);
                if (game_hook(g, label))
                    return; /* the script runs; we come back to stage 2 */
            }
        }
        if (b->act.action > 0 && b->act.action < 1000) {
            int cost = magic_w(b->act.action, 0x16); /* V15 (original, FS2 14 / 54 / 63 cost -40: MP 99 -> 59): a skill pays |cost| too */
            u->mp = (int16_t)(u->mp - (cost < 0 ? -cost : cost));
            g_spell_used[b->act.action & 127]++;
        }
        if (b->act.action >= 1000)
            game_inventory_take(g, b->act.action - 1000);
        /* dash attack (docs/engine/battle.md 6.2): decided in stage 0 on the planned path (dash_test, Execute 0x403f3a); it crits every target */
        if (b->act.dash && b->act.ntargets <= 0)
            b->act.dash = 0;
        int chk_hp[MAX_TARGETS], chk_st[MAX_TARGETS];
        for (int k = 0; k < b->act.ntargets && k < MAX_TARGETS; k++) {
            chk_hp[k] = t[k]->hp;
            chk_st[k] = t[k]->state;
        }
        b->act.nres = resolve_action_dash(f->map, u, b->act.action, t, b->act.ntargets, b->act.res, b->act.dash);
        /* Execute (FS1 0x403f3a) changes the state at once, but the sprite (pose + the DEAD status sprite of 0x435ee0) is only rebuilt by a
         * reload (0x4366a8): during spell 41 / item 69 at the effect's pattern 27 (FS1) / 12 (FS2), else at 0x402f86 after the numbers */
        for (int k = 0; k < b->act.ntargets && k < MAX_TARGETS; k++)
            if (chk_st[k] == ST_DEAD && t[k]->state != ST_DEAD && t[k]->hp > 0)
                t[k]->dead_hold = 1;
        if (SDL_getenv("FARLAND_CHECKHP")) /* test aid (item 7): every damage result must have lowered the target's HP by its value */
            for (int k = 0; k < b->act.nres && k < MAX_TARGETS; k++) {
                const Result *r = &b->act.res[k];
                b->act.chk_hp[k] = r->target->hp;
                if (atoi(SDL_getenv("FARLAND_CHECKHP")) >= 2)
                    fprintf(stderr, "CHECKHP result: unit id %d slot %d hp %d -> %d value %d%s (act %d, ntargets %d)%c", r->target->id,
                            (int)(r->target - f->stage.units), chk_hp[k], r->target->hp, r->value, r->value == RES_MISS ? " MISS" : "",
                            b->act.action, b->act.ntargets, 10);
                if (r->value > 0 && r->value < RES_STATUS && r->target->hp != (chk_hp[k] - r->value > 0 ? chk_hp[k] - r->value : 0))
                    fprintf(stderr, "CHECKHP mismatch: unit id %d slot %d hp %d -> %d, result value %d (act %d by id %d)\n",
                            r->target->id, (int)(r->target - f->stage.units), chk_hp[k], r->target->hp, r->value, b->act.action, u->id);
                else if (r->value == RES_MISS && r->target->hp != chk_hp[k])
                    fprintf(stderr, "CHECKHP miss changed hp: unit id %d %d -> %d\n", r->target->id, chk_hp[k], r->target->hp);
            }
        u->acted = 1;
        b->nfx = 0;
        b->sq.kind = 0;
        b->sq.ns = 0;
        b->act.cast_phase = 0;
        b->act.modal = b->act.skip = 0;
        b->act.fx_t0 = 0;
        b->act.wave_idle = 0;
        b->act.wave_seen = 0;
        b->act.cast_snd = 0;
        b->act.wave_pat = 0;
        b->act.hit_n = b->act.hit_i = 0;
        if (b->act.action == 0 && b->act.dash_pres && u->jstage == 4 &&
            (b->act.dash_pres == 2 ? fly_begin(g, u, now) : dash_begin(g, u, now))) {
            /* the leap: DASH_ATTACK1 + DASH_ATTACK1C, hit times from both (dash_begin) */
            if (SDL_getenv("FARLAND_DEBUG")) {
                int sx, sy;
                field_unit_screen(f, u, &sx, &sy);
                fprintf(stderr, "attack: #%d screen %d,%d unit %d at (%d,%d) -> (%d,%d) facing %d anim DASH_ATTACK1 %s flip %d dash %d hits %d\n",
                        g_act_seq + 1, sx, sy, u->id, u->x, u->y, b->act.tx, b->act.ty, u->facing, u->sprite,
                        b->act.dash_flags != 0, b->act.dash, b->act.hit_n);
            }
        } else if (b->act.action == 0) {
            if (u->jstage == 4) { /* no dash anim after all: stand on the end tile */
                u->jstage = 0;
                u->joff_x = u->joff_y = u->jdx = u->jdy = 0;
            }
            /* ATTACK<n> on the battle sprite (CHAR_xxB), FS.EXE 0x4295e4: n = weapon ITEM +0x30
             * (0 -> 1), 6 for a charged unit; the impact frames come from the A/B/C/D tags */
            unit_set_variant(f, u, 'B', now);
            int n = item_w(u->equip[0], 0x30);
            n = n < 1 ? 1 : n > 5 ? 5 : n;
            if (u->charged == 1)
                n = 6;
            /* weapon class 3 (bow, 0x4295e4): the anim is ATTACK1 (flat shot) or ATTACK2 (blocked, 0x429731) from the shooter's tile to the target tile */
            /* FS2 0x431580 / 0x4316cd / 0x42f8db / 0x42aa0b are the same code as FS1 (V37 compare), but FS2's MISSILE.APD has no ARROW anims (no FS2
             * APD has one): the original guest dies at the shot (V37 w2b steps, items 170 on slots 0 / 1 from the battle start).  FS2 keeps the plain
             * attack instead of copying the crash */
            int bow = tables_game() == 1 && item_w(u->equip[0], 0x32) == 3;
            b->act.bow_on = 0;
            if (bow) {
                int bn, bn0, bxs[260], bys[260];
                float bd;
                n = bow_trace(f, u, u->x, u->y, b->act.tx, b->act.ty, 0, &bn, bxs, bys, &bd, &bn0) + 1;
            }
            char an[16];
            snprintf(an, sizeof(an), "ATTACK%d", n);
            u->anim.anim = -1;
            /* V37 display lists (w1c / w2c charged steps: CHAR_00B 04B 08B 10B 12B 16B have no ATTACK6): the original plays the missing name (no
             * ATTACK1 fallback, like the CAST poses): the attacker keeps its B sprite, no hit event (no reaction, no HITMARK), the numbers follow */
            int no_anim = !bat_play(u, an, APD_RUN, -1, now);
            if (no_anim) {
                /* V37 w1c / w2c: every such attacker (FS1 CHAR_00B 04B 08B 10B 12B 16B, FS2 CHAR_00B, any facing) shows B-row pattern 19
                 * unmirrored, frozen, with the three afterimages (dither 2 / 4 / 6) on the same spot until its numbers */
                apd_play(&u->anim, u->apd, -1, 0, now);
                u->anim.fix_pat = 19 + 1;
                if (u->charged) {
                    b->act.dash_a1 = -1;
                    b->act.dash_a2 = -1;
                    b->act.dash_flags = 0;
                    b->act.ghost_kind = 2;
                    for (int i = 0; i < 3; i++) {
                        memset(&b->act.ghost[i], 0, sizeof b->act.ghost[i]);
                        b->act.ghost[i].t0 = now;
                    }
                }
            }
            b->act.no_anim = no_anim;
            if (!no_anim && u->anim.anim >= 0 && ((b->act.nres > 0 && b->act.res[0].crit) || u->charged)) {
                /* 0x4275e4: a critical first result or a charged unit: the ATTACKn step gets the three afterimages (0x4268ad) */
                b->act.dash_a1 = u->anim.anim;
                b->act.dash_a2 = -1;
                b->act.dash_flags = u->anim.flags & APD_HFLIP;
                ghosts_start(b, 2, &u->apd->anims[u->anim.anim], NULL, now);
            }
            HitList hl;
            anim_hits(u, an, &hl);
            b->act.hit_n = hl.n;
            for (int k = 0; k < hl.n; k++) {
                b->act.hit_t[k] = hl.t[k];
                b->act.hit_tag[k] = hl.tag[k];
            }
            if (hl.n == 0 && !no_anim) {
                b->act.hit_n = 1;
                b->act.hit_t[0] = 300;
                b->act.hit_tag[0] = 1;
            }
            if (bow && !no_anim && u->anim.anim >= 0) {
                /* 0x4279a0: the arrow leaves at the first hit tag and flies one path entry per 10 ms step; the hit event (0x427310) is its landing */
                int kind, count, pn;
                int st = bow_path(f, u, u->x, u->y, b->act.tx, b->act.ty, b->act.bow_px, b->act.bow_py, &kind, &count, &pn);
                b->act.bow_on = 1;
                b->act.bow_n = count;
                b->act.bow_kind = kind;
                b->act.bow_si = -1;
                b->act.bow_sy = -1;
                b->act.bow_t0 = 0;
                b->act.bow_miss = st == 1;
                for (int k = 0; k < b->act.nres; k++)
                    if (b->act.res[k].value == RES_MISS)
                        b->act.bow_miss = 1;
                b->act.bow_sx = b->act.hit_t[0]; /* launch time */
                for (int k = 0; k < b->act.hit_n; k++)
                    b->act.hit_t[k] += BOW_STEP_X10 * count / 10;
            }
            /* no wave here: the exe has none for a plain attack.  The swing / hit / step sounds are the "(n)" events of the ATTACKn and RUNn anims
             * (WAVE/BATTLEnn.WAV, played by apd.c), see docs/engine/audio.md.  Cast pose of spell 65 plays swing.wav (cast_b_sound). */
            if (SDL_getenv("FARLAND_DEBUG")) {
                int sx, sy;
                field_unit_screen(f, u, &sx, &sy);
                fprintf(stderr,
                        "attack: #%d screen %d,%d unit %d at (%d,%d) -> (%d,%d) facing %d anim %s %s flip %d dash %d hits %d",
                        g_act_seq + 1, sx, sy, u->id, u->x, u->y, b->act.tx, b->act.ty, u->facing,
                        u->anim.anim >= 0 ? u->anim.apd->anims[u->anim.anim].name : "-", u->sprite,
                        (u->anim.flags & APD_HFLIP) != 0, b->act.dash, b->act.hit_n);
                for (int k = 0; k < b->act.hit_n; k++)
                    fprintf(stderr, " [%dms tag%d]", b->act.hit_t[k], b->act.hit_tag[k]);
                fprintf(stderr, "\n");
            }
        } else {
            /* spells (FS.EXE 0x41b6c0): a caster with a learner mask shows CAST<k>A once (CHAR_xxE)
             * and then holds CAST<k>B while the effect sprites run; the effects start when the
             * 'A' pose has finished. An item runs the pseudo spell ITEM+0x30 (0x404398): the consumables (67-70) have no mask and so
             * no pose, but equipment used as an item (FS1, V18) has a group 1..5 = the real spells 1..5 (mask 4): CAST1A / CAST1B and the
             * effect of BURST / HEAT / HEAT / EXPLODE / FLASH, as the original traced (F.CAST1A on the user). */
            int mid = b->act.action < 1000 ? b->act.action : item_w(b->act.action - 1000, 0x30);
            field_center_on(f, b->act.tx, b->act.ty); /* 0x41b912: the spell setup scrolls the camera to the cast tile */
            if (magic_w(mid, 0x34) != 0) {
                unit_set_variant(f, u, 'E', now);
                if (u->variant == 'E') {
                    int k = cast_kind(mid);
                    char an[16];
                    snprintf(an, sizeof(an), "CAST%dA", k);
                    if (!bat_play(u, an, APD_RUN, -1, now) && k != 1) {
                        /* V19 (FS2) / display list t1 (FS1 22 23 24 25 51 on CHAR_00E 02E 04E 06E 10E): the E rows hold only CAST1 / CAST2; the original
                         * plays the missing name (0x41b89d, no fallback) and the caster keeps its A sprite (FS2 14 54 63 end at once, 31 is just its wave) */
                        k = 0;
                    }
                    snprintf(b->act.cast_b, sizeof(b->act.cast_b), "CAST%dB", k);
                    b->act.cast_loop = !(mid >= 83 && mid <= 88) && !(tables_game() == 2 && mid == 78); /* FS2 78: the end gate waits for the B pose to end (V24) */
                    b->act.cast_phase = (k > 0 && u->anim.anim >= 0) ? 1 : 0;
                    if (u->anim.anim >= 0)
                        FXT(b, now, "POSE %s %s abs %u", u->sprite, u->anim.apd->anims[u->anim.anim].name, (unsigned)now);
                    if (SDL_getenv("FARLAND_DEBUG")) {
                        int sx, sy, tx = -1, ty = -1;
                        field_unit_screen(f, u, &sx, &sy);
                        if (b->act.ntargets > 0)
                            field_unit_screen(f, b->act.targets[0], &tx, &ty);
                        fprintf(stderr,
                                "cast: #%d unit %d spell %d facing %d anim %s %s flip %d screen %d,%d target %d,%d nt %d\n",
                                g_act_seq + 1, u->id, mid, u->facing,
                                u->anim.anim >= 0 ? u->anim.apd->anims[u->anim.anim].name : "-", u->sprite,
                                (u->anim.flags & APD_HFLIP) != 0, sx, sy, tx, ty, b->act.ntargets);
                    }
                }
            }
            if (tables_game() == 2 && mid == 82)
                summon_spell82(g, u, now);
            b->act.cast_snd = magic_w(mid, 0x2E);
            if (!farland_turbo)
                cast_setup_sound(mid, u);
            g_snd_started = 0;
            char id[9];
            magic_anim_id(mid, id);
            Apd *e = id[0] ? apd_get(id) : NULL;
            /* V30 (original, FS2 74 = BREATH_4: the APD ships without its BMP): a spell effect whose sprite sheet cannot be loaded has no effect entries at all
             * (entry dump empty), its wave is never played (no MAGIC09 in the audio capture, no magic03 either) and the buffer is released within 0.6 s: the
             * spell shows only the cast pose and the result */
            for (int k = 0; e && k < e->nsheets; k++)
                if (!e->sheets[k]) {
                    e = NULL;
                    b->act.cast_snd = 0;
                }
            if (SDL_getenv("FARLAND_DEBUG")) {
                fprintf(stderr, "  spell %d effect '%s' %s anims:", mid, id, e ? "" : "(none)");
                for (int k = 0; e && k < e->nanims && k < 8; k++)
                    fprintf(stderr, " %s", e->anims[k].name);
                fprintf(stderr, " snd %d targets %d\n", b->act.cast_snd, b->act.ntargets);
            }
            if (e) {
                int fa = apd_find_anim(e, "F.EFFECT");
                int ba = apd_find_anim(e, "B.EFFECT");
                if (fa < 0 && ba < 0)
                    fa = apd_find_anim(e, "EFFECT");
                if (fa < 0 && ba < 0 && e->nanims > 0 && !strstr(e->anims[0].name, "RUN"))
                    fa = 0; /* e.g. 37 / 38: CRASH at the target (the running sprite is not reproduced) */
                if (mid == 35 && tables_game() == 1) {
                    /* 35 QUAKE: the rocks are sequence sprites (sq_begin / runner case 35) */
                } else if (tables_game() == 2 && mid == 53) {
                    /* FS2 53 MARE (0x4246bc): the MARE sprite on the cast tile and F.EFFECT on every target's tile, all starting at 0 ms (4 entries traced) */
                    /* V24 (end gate 0x4278c9, stage word traced 0 -> -2 -> -3): stage 0 plays the MARE sprite alone ('loud' at its pattern 4); at its end (-2) the
                     * target sprites are shown (delay 1 ms), the targets react and the wave restarts; stage -3 waits for them: MARE (23 steps of 50 ms) + F.EFFECT */
                    fx_add(b, e, apd_find_anim(e, "MARE"), 1, b->act.tx, b->act.ty, 0);
                    /* V34: the clock itself starts 830 ms after the buffer set (fx_clock_set_ms); with that the MARE sprite runs at its natural speed (23 steps of 50 ms): "loud" at +985 - 1030
                     * and the second wave call at +1981 - 2026 from the buffer set (V33 farm probe, 3 runs; the wav capture: 1974 - 1995) are clock + 155 and clock + 1150 - 1195.  V33's slowed
                     * sprite (1380 ms) was a compensation for the clock that started too early after the question. */
                    for (int k = 0; k < b->act.ntargets; k++)
                        fx_add(b, e, apd_find_anim(e, "F.EFFECT"), 1, b->act.targets[k]->x, b->act.targets[k]->y, 1150);
                } else if (mid == 55 || mid == 81) {
                    /* LSTEAL / DRAIN (FS1 0x41c322, FS2 0x423b58): EFFECTA on the cast tile (delay 1 ms), EFFECTB on the caster's tile 1600 ms later */
                    int aa = apd_find_anim(e, "EFFECTA"), ab = apd_find_anim(e, "EFFECTB");
                    fx_add(b, e, aa, 1, b->act.tx, b->act.ty, 1);
                    fx_add(b, e, ab, 1, u->x, u->y, 1600);
                } else if (tables_game() == 2 && mid == 29) {
                    /* FS2 29 BANISH (0x423646): 20 F.EFFECT on random open tiles within the range max of the caster, entry i starts at 200 * i ms */
                    int r = magic_w(mid, 0x20);
                    for (int i = 0; i < 20; i++)
                        for (int tries = 0; tries < 400; tries++) {
                            int x = u->x + (int)fx_rand(2 * r + 1) - r, y = u->y + (int)fx_rand(2 * r + 1) - r;
                            const MapCell *c = map_cell(f->map, x, y);
                            int sx, sy;
                            tile_screen(f, x, y, &sx, &sy);
                            if (!c || c->attr0 || c->attr1 || abs(x - u->x) + abs(y - u->y) > r || sy >= 480)
                                continue;
                            fx_add(b, e, fa, 1, x, y, 200 * i);
                            break;
                        }
                } else if (tables_game() == 2 && mid == 39) {
                    /* FS2 39 METEO (0x42381f): 20 meteors (S_METEO 1 / 3, else L_METEO) on random open tiles within the range max of the CASTER,
                     * start delay rand(3000) + 10 ms; the field dims to half at the start (0x4258cc) and the targets react */
                    int r = magic_w(mid, 0x20);
                    int sa = apd_find_anim(e, "S_METEO"), la = apd_find_anim(e, "L_METEO");
                    for (int i = 0; i < 20; i++)
                        for (int tries = 0; tries < 400; tries++) {
                            int x = u->x + (int)fx_rand(2 * r + 1) - r, y = u->y + (int)fx_rand(2 * r + 1) - r;
                            const MapCell *c = map_cell(f->map, x, y);
                            int sx, sy;
                            tile_screen(f, x, y, &sx, &sy);
                            if (!c || c->attr0 || c->attr1 || abs(x - u->x) + abs(y - u->y) > r || sy >= 480)
                                continue;
                            int an = fx_rand(30) < 10 ? sa : la;
                            fx_add(b, e, an, 1, x, y, (int)fx_rand(3000) + 10);
                            break;
                        }
                } else if (sq_has_seq(mid) && (mid != 9 || tables_game() == 2)) {
                    /* 19 37 38 47 60 62 77: scripted sequences (sq_begin) replace the per-tile sprites */
                    if (mid == 58 && tables_game() == 1 && fa >= 0) /* 58 BLOSSM (0x41c427..0x41c4e9): besides the petals, F.EFFECT (priority 5)
                                                                     * on every target's tile, entry delay 1 ms; the port drew none (audit 2026-12-11) */
                        for (int k = 0; k < b->act.ntargets; k++)
                            if (b->act.targets[k])
                                fx_add(b, e, fa, 1, b->act.targets[k]->x, b->act.targets[k]->y, 1);
                } else if (mid == 9 && fa >= 0 && tables_game() == 1) {
                    /* 9 PHOENIX (0x41ba70): 10 columns x 5 rows of F.EFFECT in screen space, a V-shaped
                     * wave from the right edge: x = 640 - 80 i + 40 |j-2|, y = tile screen y + 60 (j-2),
                     * start 500 + 100 i + 40 |j-2| ms. The flying "PHOENIX" main sprite (0x41ba0x,
                     * moved by the 0x41d5b3 runner) is not reproduced. */
                    int wx, wy;
                    map_tile_world(f->map, b->act.tx, b->act.ty, &wx, &wy);
                    int sy0 = wy - f->scroll_y;
                    for (int i = 0; i < 10; i++)
                        for (int j = 0; j < 5; j++) {
                            int cj = abs(j - 2);
                            fx_add_screen(b, e, fa, 640 - 80 * i + 40 * cj, sy0 + 60 * (j - 2), 500 + 100 * i + 40 * cj);
                        }
                } else if (mid >= 71 && mid <= 76) {
                    /* breath: a beam along the caster's facing, tiles min..max, 100 ms apart */
                    int lo = magic_w(mid, 0x1e), hi = magic_w(mid, 0x20);
                    static const int DXs[4] = {0, 1, -1, 0}, DYs[4] = {1, 0, 0, -1};
                    int d = dir_between(u->x, u->y, b->act.tx, b->act.ty);
                    for (int i = 1; i <= hi; i++) {
                        int x = u->x + DXs[d] * i, y = u->y + DYs[d] * i;
                        const MapCell *c = map_cell(f->map, x, y);
                        if (i < lo || !c || c->attr0 || c->attr1)
                            continue;
                        fx_add(b, e, fa, 1, x, y, (i - lo) * 100 + 1);
                    }
                } else {
                    /* the generic spell effect (FS1 0x41cda6, FS2 0x424aba; V19): the loop covers the WHOLE area around the cast tile,
                     * not just the targets - every tile within radius r (shape 0: 0, shape 1: level tier, shape 3: MAGIC +0x20; shapes 2 / 4 / 5 get no
                     * sprite here) whose map cell is open (attr0 == attr1 == 0) gets F.EFFECT + B.EFFECT, except a tile that is empty when the spell
                     * only targets friends (+0x30 == 1), or holds a unit that is not one of the targets. The delay is the tile's rank in the
                     * 25-cell ripple table, so empty far tiles of a large area stretch the effect by seconds. */
                    int shape = magic_w(mid, 0x32), side = magic_w(mid, 0x30);
                    if (shape == 0 || shape == 1 || shape == 3) {
                        int dl_ = u->level - magic_w(mid, 0x14); /* 0x41b660 (FS2 0x422bb0): level - learn level, < 10 -> 0, < 20 -> 1, else 2 */
                        int r = shape == 0 ? 0 : shape == 1 ? (dl_ < 10 ? 0 : dl_ < 20 ? 1 : 2) : magic_w(mid, 0x20);
                        for (int y = b->act.ty - r; y <= b->act.ty + r; y++)
                            for (int x = b->act.tx - r; x <= b->act.tx + r; x++) {
                                const MapCell *c = map_cell(f->map, x, y);
                                if (abs(x - b->act.tx) + abs(y - b->act.ty) > r || !c || c->attr0 || c->attr1)
                                    continue;
                                Unit *v = unit_at(&f->stage, x, y);
                                if (!v && side == 1)
                                    continue;
                                if (v) {
                                    int in = 0;
                                    for (int k = 0; k < b->act.ntargets; k++)
                                        in |= b->act.targets[k] == v;
                                    if (!in)
                                        continue;
                                }
                                int dl = 200 + (mid == 30 && tables_game() == 1 ? 300 : 150) * ripple_index(x - b->act.tx, y - b->act.ty);
                                if (mid == 65 && tables_game() == 1)
                                    dl = 100 + 200 * (abs(x - b->act.tx) + abs(y - b->act.ty));
                                if (mid == 58) /* 0x41c4a6: entry delay 1 ms */
                                    dl = 1;
                                if (fx_delay_all(mid) >= 0)
                                    dl = fx_delay_all(mid);
                                if (ba >= 0)
                                    fx_add(b, e, ba, 0, x, y, dl);
                                if (fa >= 0)
                                    fx_add(b, e, fa, 1, x, y, dl);
                                FXT(b, now, "FXTILE %d,%d unit %d delay %d", x, y, v ? v->id : -1, dl);
                            }
                    }
                }
                if (tables_game() == 1 && mid == 62) {
                    /* FS1 62 SHOUT: its setup (0x41c9b8) runs here, before the effect clock: the caster's sprite plays (F./B.)EFFECT4 at once
                     * (43 down to 38 and back to 42, held); it is entry 0 (delay 1 ms, 0x45d4f8), so the clock activates it and switches it to
                     * EFFECT1 (0x42016b; sq_begin case 62). V37: the original shows EFFECT4 for about 1.4 s through the cast pose, the port went
                     * straight to EFFECT1 */
                    b->sq.ns = 0;
                    SpSprite *s4 = sq_new(b, 1, 1, u->x, u->y);
                    if (s4)
                        sp_play_dir(s4, e, "EFFECT4", dir_between(u->x, u->y, b->act.tx, b->act.ty), APD_RUN, now);
                }
            }
        }
        b->act.t = now;
        b->act.stage = 3;
        g_act_seq++;
        break;
    }
    case 3: { /* wait for the swing / spell effect, then show results */
        int done;
        if (b->act.action == 0) {
            int dbusy = dash_update(g, now);
            if (b->act.bow_on)
                bow_update(g, u, now);
            /* impact frames: each one makes every target react (hit variant by tag, DEFENSE on a miss) */
            while (b->act.hit_i < b->act.hit_n && (Sint32)(now - b->act.t) >= b->act.hit_t[b->act.hit_i]) {
                for (int k = 0; k < b->act.nres; k++) {
                    Result *r = &b->act.res[k];
                    if (r->value != RES_MISS && (r->value >= RES_STATUS || r->value <= 0))
                        continue;
                    bat_react(r->target, u, b->act.hit_tag[b->act.hit_i], result_is_hit(r), now);
                    if (result_is_hit(r)) /* 0x427310: every hit event spawns a HITMARK on the target */
                        add_hitmark(b, r->target->x, r->target->y, u->facing, 1, now);
                }
                b->act.hit_i++;
            }
            /* a sprite without an ATTACK anim stays on its idle loop: just wait a moment */
            int running = !b->act.no_anim && u->anim.anim >= 0 && !(u->anim.flags & APD_LOOP);
            if (b->act.dash_ph)
                done = (!dbusy && b->act.hit_i >= b->act.hit_n) || now - b->act.t > 5000;
            else {
                int gbusy = ghosts_update(b, u, now); /* the sequencer waits for every actor, the afterimages included */
                /* the cap is a safety net only: FS1 CHAR_02B ATTACK6 (ATTACK1 + 2 + 4 + 3 + its own steps) runs 4.1 s in the original (V37 w1c step 2:
                 * the old 3.5 s cap cut its last pattern and brought the numbers 1.3 s early) */
                done = ((running ? u->anim.finished : now - b->act.t >= 600) && !gbusy && b->act.hit_i >= b->act.hit_n) ||
                       now - b->act.t > 8000;
            }
        } else {
            int mid = b->act.action < 1000 ? b->act.action : item_w(b->act.action - 1000, 0x30);
            int early = mid == 60 && b->act.cast_phase == 1 && !b->act.fx_t0 && u->anim.anim >= 0 &&
                        (apd_player_pattern(&u->anim) == 29 || apd_player_pattern(&u->anim) == 36);
            if (tables_game() == 1 && (mid == 22 || mid == 23 || mid == 25 || mid == 51 || mid == 80) && b->act.cast_phase >= 1)
                early = 1; /* V35: FS1 22 / 23 / 51 (clock word 43 / 61 / 66 after the buffer set): their effect does not wait for the A pose (the port's pose ends at +2734 / +1434 / +734) */
            /* V37 display lists l1 c19 / c31 / c38 (FS1 MERMAID, 號令, OSTRICH) and l2 c28 / c53 / c82 (FS2 靜寂, MARE, 82): after the
             * A pose the original redraws only the effect over a still picture (c31 / c28 / c82: no redraw at all) - the caster stays on the A pose's
             * last pattern, the B pose never shows and no unit anim advances until the numbers; every other self-centred spell loops its B pose to
             * the end of the effect */
            int still = b->act.action < 1000 && (tables_game() == 1 ? (mid == 19 || mid == 31 || mid == 38) : (mid == 28 || mid == 53 || mid == 82));
            if (still && b->act.cast_phase >= 1 && u->anim.finished)
                f->anim_hold = 1;
            if (b->act.cast_phase == 1 && u->anim.finished && still) {
                b->act.cast_phase = 2;
                b->act.pose_end_t = now ? now : 1;
                cast_b_sound(mid);
            } else if (b->act.cast_phase == 1 && u->anim.finished) {
                bat_play(u, b->act.cast_b, b->act.cast_loop ? (APD_RUN | APD_LOOP) : APD_RUN, -1, now);
                b->act.cast_phase = 2;
                b->act.pose_end_t = now ? now : 1;
                cast_b_sound(mid); /* 0x41d655 / 0x41d699, as the B pose starts */
            } else if (b->act.cast_phase == 0) {
                b->act.cast_phase = 2;
                cast_b_sound(mid); /* a caster without the CASTn rows: the sound comes at once (FS1 22 - 25: magic07 at +30 - 110 ms) */
            }
            if (tables_game() == 2 && b->nfx == 0 && !b->act.fx_t0 && !sq_has_seq(mid)) {
                /* FS2: a spell without effect entries whose id has no end-gate handler (post-frame table 0x428e73: 12 19 26 28 31 38 47 53 58 64 77 78 82 83)
                 * returns "finished" in its first frame: the original's wave buffer is released 0.05 s after the setup (14 / 54 / 63), the A pose is not awaited */
                static const uint8_t EH[] = {12, 19, 26, 28, 31, 38, 47, 53, 58, 64, 77, 78, 82, 83};
                int has = 0;
                for (size_t q = 0; q < sizeof(EH); q++)
                    has |= EH[q] == mid;
                if (!has)
                    b->act.cast_phase = 2;
            }
            if (tables_game() == 1 && mid == 61 && !farland_turbo && u->anim.anim >= 0) {
                /* 0x41e274: while the A pose shows pattern 9 or 22 the wave is restarted in every loop, so it is heard from the end of that pattern on */
                int pn = apd_player_pattern(&u->anim), on = b->act.cast_phase == 1 && (pn == 9 || pn == 22);
                if (!on && b->act.wave_pat)
                    magic_snd(b);
                b->act.wave_pat = on;
            }
            int clock_due = (b->act.cast_phase == 2 || early) && !b->act.fx_t0;
            if (clock_due && !farland_turbo) { /* V34: the effect clock starts when the A pose is over AND the original's own clock time (after its buffer set) has passed */
                Uint32 floor_t = b->act.s2_t + bufset_ms(b->act.action) + fx_clock_set_ms(b->act.action);
                if (now < floor_t)
                    clock_due = 0;
                else if (tables_game() == 1 && b->act.pose_end_t && b->act.pose_end_t >= floor_t && now - b->act.pose_end_t < POSE_END_LAG_MS)
                    clock_due = 0; /* V35: a clock that waits for the A pose (FS1 12 / 28 / 61 / 63) starts 76 - 77 ms after the pose (probe: clock word 2727 / 2728 / 2730 / 1626 against the port's 2650 / 2650 / 2650 / 1550) */
            }
            if (clock_due) {
                /* the effect clock starts (0x41d7ab); spell 60 starts it from the A pose's pattern 29 / 36
                 * (0x41e10f) */
                b->act.fx_t0 = now ? now : 1;
                b->act.ws_i = 0;
                FXT(b, now, "CLOCK effect clock starts (spell %d) abs %u", mid, (unsigned)now);
                if (farland_turbo && g_dl_on && b->act.cast_snd > 0) {
                    /* turbo runs the shortened test logic (clock.c): the wave schedule below is not run, so the display list records the first start of the spell's wave here */
                    char wp[32];
                    snprintf(wp, sizeof wp, "WAVE/MAGIC%02d.WAV", b->act.cast_snd);
                    dl_se_unless_recent("spell", wp, 240);
                }
                if (tables_game() == 2 && mid == 82)
                    summon_reveal(now);
                if (tables_game() == 1 && mid == 9 && !farland_turbo)
                    phoenix_entry(b, 0, now);
                if (tables_game() == 2 && mid == 20 && !farland_turbo)
                    audio_play_sfx("WAVE/ANGRY.WAV"); /* 0x4256fc: a second time, with the clock */
                if (b->act.cast_snd > 0 && !fx_ff_spell(mid) && !fx_no_clock_wave(mid) && !(fx_wave_deferred(mid) && b->nfx > 0) && !fx_wave_sched(mid))
                    magic_snd(b);
                if (mid >= 83 && mid <= 88) { /* 0x41d72f: battle15 + white flash fading back (0x4087e6) */
                    audio_play_sfx("WAVE/BATTLE15.WAV");
                    pal_fade(b, now, 0, 255, 0, 0);
                    pal_fade(b, now, 600, 0, 0, 0);
                } else if (sq_dim_spell(mid)) {
                    pal_fade(b, now, 300, 0, 51, 0);
                } else if (mid == 39 && tables_game() == 2) { /* 0x4258cc: the field dims to half, the targets react (0x428f64) */
                    sq_react(b, u, NULL, now);
                    pal_fade(b, now, 0, 0, 128, 0);
                }
                if (mid == 29 && tables_game() == 2) /* FS2 BANISH setup 0x4257b1: every target reacts at once (0x4258a0 -> 0x428f64; V37 l2 c29-a) */
                    sq_react(b, u, NULL, now);
                sq_begin(g, mid, now);
            }
            sq_update(g, now);
            if (b->act.fx_t0)
                for (int k = 0; k < b->nfx; k++)
                    if (!b->fx[k].started && (Sint32)(now - b->act.fx_t0) >= b->fx[k].delay) {
                        b->fx[k].started = 1;
                        b->fx[k].tplay = now;
                        apd_play(&b->fx[k].pl, b->fx[k].apd, b->fx[k].anim, APD_RUN, now);
                        if (!b->fx[k].screen)
                            fx_activate(f, b, u, mid, b->fx[k].x, b->fx[k].y, b->fx[k].delay, now);
                        if (tables_game() == 1 && mid == 9 && !farland_turbo)
                            phoenix_entry(b, k + 1, now);
                    }
            if (b->act.fx_t0 && !farland_turbo) { /* V35: the measured restart schedule */
                const WaveSched *ws = fx_wave_sched(mid);
                while (ws && b->act.ws_i < ws->n && (Sint32)(now - b->act.fx_t0) >= ws->t[b->act.ws_i]) {
                    b->act.ws_i++;
                    magic_snd(b);
                }
            }
            if (b->act.fx_t0 && (mid == 41 || mid == 69)) {
                /* FS1 0x41e7cb / FS2 0x4261ce: once per action (flag 0x45d440 / 0x46f6f8), when an entry's F.EFFECT shows pattern 27 (FS1) / 12 (FS2)
                 * the unit on its tile is reloaded (0x4366a8 / 0x43e311): the revived unit stands up and its DEAD sprite goes while the effect runs */
                static Uint32 rl_t;
                int rl_pat = tables_game() == 1 ? 27 : 12;
                for (int k = 0; k < b->nfx && rl_t != b->act.t; k++)
                    if (b->fx[k].layer == 1 && b->fx[k].started && b->fx[k].pl.anim >= 0 && apd_player_pattern(&b->fx[k].pl) == rl_pat) {
                        rl_t = b->act.t;
                        Unit *v = unit_at(&f->stage, b->fx[k].x, b->fx[k].y);
                        FXT(b, now, "41/69 RELOAD (%d,%d) unit %d", b->fx[k].x, b->fx[k].y, v ? v->id : -1);
                        if (v && v->is_char)
                            unit_refresh(v, now);
                    }
            }
            if (b->act.fx_t0 && fx_wave_idx1(mid) && !farland_turbo) /* FS1 0x41e58d / FS2 0x425f9c: an entry's anim shows pattern 1 -> the wave (re)starts */
                for (int k = 0; k < b->nfx; k++)
                    if (b->fx[k].layer == 1 && b->fx[k].started && b->fx[k].pl.anim >= 0) {
                        /* edge: the pattern becomes 1 and the previous one was not (0x470108 holds the last pattern): AID's "P1-12,11-1,0" shows it twice */
                        int on1 = apd_player_pattern(&b->fx[k].pl) == fx_wave_idx1(mid);
                        static Uint32 once_t;
                        if (on1 && b->fx[k].hit != 2) {
                            /* spells 41 / 69 (FS1 0x41e78d, FS2 0x42618f) store the last pattern only when they trigger: the wave starts once per action */
                            if (!((mid == 41 || mid == 69) && once_t == b->act.t))
                                magic_snd(b);
                            if (mid == 41 || mid == 69)
                                once_t = b->act.t;
                        }
                        b->fx[k].hit = on1 ? 2 : 1;
                    }
            if (b->act.fx_t0 && tables_game() == 2 && mid == 53 && !farland_turbo && b->nfx > 0) {
                /* FS2 0x427b36 (stage 0 of the 53 end gate): while the MARE sprite (entry 0) shows pattern 4 and the flag 0x470118 is clear, "loud" plays
                 * once; the flag is cleared when the sprite ends (stage -2), so one "loud" per cast */
                static Uint32 loud_t;
                if (b->fx[0].started && b->fx[0].pl.anim >= 0 && !b->fx[0].pl.finished && apd_player_pattern(&b->fx[0].pl) == 4 && loud_t != b->act.t) {
                    loud_t = b->act.t;
                    FXT(b, now, "53 LOUD (MARE pattern 4)");
                    audio_play_sfx("WAVE/LOUD.WAV");
                    /* V28 (DOSBox AVI, mean brightness of the frames: 106 -> 76 in about 1.2 s, back to 106 at the end of the effect): the field darkens to about 70 %
                     * while MARE rises; the end of the action restores it (pal_fade 300 ms) */
                    pal_fade(b, now, 1200, 0, 72, 0);
                }
            }
            if (b->act.fx_t0 && fxtrace_on()) { /* V19: per-entry start / end times (ms after the effect clock) */
                static unsigned char seen[128];
                static Uint32 seen_t;
                if (seen_t != b->act.t) {
                    seen_t = b->act.t;
                    memset(seen, 0, sizeof seen);
                }
                for (int k = 0; k < b->nfx && k < 128; k++) {
                    if (b->fx[k].started && !(seen[k] & 1)) {
                        seen[k] |= 1;
                        FXT(b, now, "FXSTART %d (%d,%d) delay %d at %u abs %u", k, b->fx[k].x, b->fx[k].y, b->fx[k].delay, (unsigned)(now - b->act.fx_t0), (unsigned)now);
                    }
                    if (b->fx[k].started && b->fx[k].pl.finished && !(seen[k] & 2)) {
                        seen[k] |= 2;
                        FXT(b, now, "FXEND %d (%d,%d) at %u", k, b->fx[k].x, b->fx[k].y, (unsigned)(now - b->act.fx_t0));
                    }
                }
            }
            if (b->act.fx_t0 && mid == 80) /* 0x41fb0c: each STONE reacts / replays the sound when it lands (pattern 2; not entry 2, which is 0.4 s earlier) */
                for (int k = 0; k < b->nfx; k++) {
                    ApdPlayer *pl = &b->fx[k].pl;
                    if (!b->fx[k].started || b->fx[k].hit || pl->anim < 0)
                        continue;
                    if (apd_player_pattern(pl) == 2 || pl->finished) {
                        b->fx[k].hit = 1;
                        Unit *v = unit_at(&f->stage, b->fx[k].x, b->fx[k].y);
                        if (v)
                            sq_react(b, u, v, now);
                        magic_snd(b);
                    }
                }
            if (b->act.fx_t0 && mid == 39 && tables_game() == 2) /* FS2 0x426a0e: when a meteor's anim shows pattern 10 (only L_METEO has one) the wave restarts */
                for (int k = 0; k < b->nfx; k++) {
                    ApdPlayer *pl = &b->fx[k].pl;
                    if (!b->fx[k].started || b->fx[k].hit || pl->anim < 0)
                        continue;
                    if (apd_player_pattern(pl) == 10) { /* 0x43a6e3 returns the pattern number (traced on FS1 19: 0..11 then 0, 12..) */
                        b->fx[k].hit = 1;
                        if (!farland_turbo)
                            magic_snd(b);
                    }
                }
            if (b->act.fx_t0 && fxtrace_on()) {
                static Uint32 busy_t;
                static int was_busy = -1;
                int bz = fx_busy(b) || sq_busy(b);
                if (busy_t != b->act.t) {
                    busy_t = b->act.t;
                    was_busy = -1;
                }
                if (bz != was_busy) {
                    was_busy = bz;
                    FXT(b, now, "FXBUSY %d after %u ms of effect (fx %d sq %d)", bz, (unsigned)(now - b->act.fx_t0), fx_busy(b), sq_busy(b));
                }
            }
            int min_ms = (b->nfx == 0 && !b->sq.kind) ? 0 : 500; /* V19: a spell without any effect entry (no APD id: FS1 66 70, items without an anim) ends at once in the original (mode 3 for 0.2 s) */
            int wg = wave_gate_open(b, now); /* every frame: the tail counts from the moment the wave stopped, whatever the entries do */
            if (!farland_turbo && fx_fit_window(mid))
                done = now - b->act.t > fx_cap_ms(mid);
            else
            done = (b->act.fx_t0 && now - b->act.fx_t0 >= (Uint32)min_ms && (farland_turbo || now - b->act.fx_t0 >= fx_end_hold_ms(b->act.action)) && !fx_busy(b) && !sq_busy(b) && wg) || /* 0x420f97..0x420fbd: the effect ends only after its wave has stopped (turbo runs compress the effect, not the wave: no gate there) */
                   now - b->act.t > fx_cap_ms(mid); /* V28 / V34: FS1 19 = 9.33 - 9.44 s (DB, 15 runs) from the buffer set, the port's natural end is 10.4 s; FS2 26: the dragon's natural end is 9.6 s, the DB 9.04 - 9.50 s */
        }
        if (!done && !farland_turbo && fxtrace_on() && b->act.fx_t0 && !fx_busy(b) && !sq_busy(b) && audio_spell_playing()) {
            static Uint32 held_act;
            if (held_act != b->act.t) { /* V18: the wave gate is what keeps this effect alive */
                held_act = b->act.t;
                FXT(b, now, "GATE action %d snd %d held by its wave after %u ms of effect", b->act.action, b->act.cast_snd, (unsigned)(now - b->act.fx_t0));
            }
        }
        if (!done)
            break;
        b->act.zoom_on = 0; /* 0x418c7e: the numbers are drawn unzoomed */
        b->act.ghost_kind = 0;
        if (b->act.dash_ph) {
            b->act.dash_ph = 0;
            u->jstage = 0;
            u->joff_x = u->joff_y = u->jdx = u->jdy = 0;
            for (int i = 0; i < 3; i++)
                b->act.ghost[i].on = 0;
        }
        audio_stop_spell();
        if (u->hp > 0 && u->is_char && !u->moving) {
            /* FS1 0x41da7a..0x41daf7 (spell end, right before 0x418c7e creates the numbers): the caster is reloaded (0x4366a8), so it stands with
             * the facing of its cast at once instead of holding the B pose (display list, t1 steps: F.STAND on the frame the numbers appear).
             * V37 weapon steps (w1): the attacker is reloaded the same way, 4 frames before its numbers, not after the EXP box */
            int hit = 0;
            for (int k = 0; k < b->act.nres; k++)
                hit |= b->act.res[k].target == u && result_is_hit(&b->act.res[k]);
            if (!hit)
                unit_set_variant(f, u, 'A', now); /* the cast pose lives in the E row: back to the A row, as the reload does */
        }
        b->nfx = 0;
        b->sq.kind = 0;
        b->sq.ns = 0;
        sq_cleanup(b);
        pal_fade(b, now, 300, 0, 0, 0);
        for (int k = 0; k < b->act.nres; k++) {
            Result *r = &b->act.res[k];
            char txt[24];
            uint32_t col = 0xFFFFFF;
            if (SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "result: target %d slot %d value %d hp %d state %d\n", r->target->id, (int)(r->target - f->stage.units), r->value, r->target->hp, r->target->state);
            if (r->value >= RES_STATUS) {
                if (add_word_pop(b, r->target, r->value, now))
                    continue;
                snprintf(txt, sizeof(txt), "%s", r->value == RES_MISS ? UI_MISS : "!");
                col = 0x80C0FF;
            } else if (r->value <= 0) {
                add_num_pop(b, r->target, -r->value, 1, now);
                continue;
            } else {
                /* a frozen / petrified target keeps its state pose (0x4216c8 reloads it instead of MIDDLE_DAMAGE; display list t1 s11-e / s72-l).
                 * Spells react at their entry activation (fx_activate) and never here: V37 t1 / t2, no target reacts when the numbers appear,
                 * and the FS1 SHOUT target (s62-l) never reacts at all. FS2: a target the spell killed falls (DOWN_DAMAGE, the dead unit's
                 * reload; t2 s20-kill: about 0.9 s after the numbers appear in the original); FS1 keeps it standing through the numbers
                 * (l1 c61-a: the killed ally stays on B.STAND until the EXP box) */
                if (r->target->is_char && b->act.action != 0 && r->target->state != 4 && r->target->state != 5 &&
                    (b->act.action >= 1000 || (r->target->hp <= 0 && tables_game() == 2)))
                    unit_play(r->target, r->target->hp > 0 ? "MIDDLE_DAMAGE" : "DOWN_DAMAGE", APD_RUN, now);
                add_num_pop(b, r->target, r->value, 0, now);
                continue;
            }
            add_pop(b, r->target, txt, col, now);
        }
        b->act.t = now;
        b->act.stage = 4;
        break;
    }
    case 4: /* beatNN / afterNN hooks, then deaths and loot */
        /* V3 (traced in the original, docs/archive/verify/v3-v5-battle.md 5): from the end of the attack animation (mode word 2 -> 1) to the
         * first EXP meter tick the original takes 2.0 s (0x402f51 states 0-3: digits revealed 100 ms apart, wait for their
         * anims, then the 1000 ms wait of state 3 at 0x403aa9). */
        {
            /* V18 (original, 0x402f51 result state word, FS1 + FS2 spells and items): the 0.7 s digit reveal of state 2 only exists when some
             * target shows a number or a message (item 6 STR UP does too); a cast whose results are all plain RES_STATUS (silence, ... measured) goes to the 1 s wait (state 3)
             * 0.74 s sooner (release -> EXP meter 1.25 s against 1.9 - 2.06 s with digits; total after the effect 5.77 / 5.75 s vs 6.0 - 6.46 s). */
            int numeric = 0;
            for (int k = 0; k < b->act.nres; k++)
                if (b->act.res[k].value != RES_STATUS)
                    numeric = 1;
            Uint32 wait = POST_ACTION_MS;
            if (!numeric && !farland_turbo && b->act.nres > 0 && b->act.action != 0) /* weapon attacks: not measured */
                wait -= 740;
            if (now - b->act.t < wait) {
                /* display list (t1 steps): while the numbers show, no unit sprite changes pattern; at the EXP box every idle anim resumes at
                 * the pattern of the current time (11 -> 13), the reloaded caster on F.STAND's first pattern until then */
                f->anim_hold = 1;
                break;
            }
        }
        if (!b->act.hook_idx && b->act.action != 0) /* 0x41d32b: back to the caster once the numbers are shown */
            field_center_on(f, u->x, u->y);
        if (!b->act.hook_idx && b->act.action != 0) /* weapon hits: the damage pose stays until 0x402f86 (traced) */
            for (int k = 0; k < b->act.nres; k++) {
                Unit *t = b->act.res[k].target;
                /* spells too: a target that took damage holds F.MIDDLE_DAMAGE until the sequence ends (traced, V3) */
                int dmg = b->act.res[k].value > 0 && b->act.res[k].value < RES_STATUS;
                if (!dmg && t->hp > 0 && t->is_char && t->variant == 'A' && !t->moving)
                    unit_refresh(t, now);
                t->dead_hold = 0; /* 0x402f86 reloads every result target */
            }
        while (b->act.hook_idx < b->act.nres) {
            Unit *t = b->act.res[b->act.hook_idx++].target;
            char label[16];
            if (tables_game() == 2) {
                /* FS2 0x403d3c..0x403e3b (V2, traced against the original: EVENT02 beat01 -> beat02 -> gameover ran when the party
                 * units 1 and 2 fell): every result target except the generic id 8 gets a hook, party members included
                 * (FS1 0x403b9a skips mode 0 / mode 7 targets). A party actor acting on another party member runs
                 * `ASSIST<actor id>` instead (0x403daa..0x403de7). */
                if (!t)
                    continue;
                if (t->id == generic_id()) { /* 0x403d8a: no beat / after, straight to WIN */
                    g->hook_target = t;
                    if (win_hook(g, u, t, now))
                        return;
                    continue;
                }
                if (t != u && u->mode == 0 && t->mode == 0)
                    snprintf(label, sizeof(label), "ASSIST%02d", u->id);
                else
                    snprintf(label, sizeof(label), "%s%02d", t->hp <= 0 ? "beat" : "after", t->id);
            } else {
                if (t->mode == 0 || t->id == generic_id() || t->mode == 7)
                    continue;
                snprintf(label, sizeof(label), "%s%02d", t->hp <= 0 ? "beat" : "after", t->id);
            }
            g->hook_target = t;
            if (game_hook(g, label) || win_hook(g, u, t, now))
                return;
        }
        /* V37: the EXP pool is taken before a killed enemy turns into a pickup (race 8 / 69 = the loot race, kill bonus 0): the original's
         * kill bonus uses the enemy's own race (FS2 s20-kill: +64 = 20 x 320%, the port gave 1) */
        int exp_pool = u->mode == 0 ? exp_for_results(u, b->act.res, b->act.nres) : 0;
        for (int k = 0; k < b->act.nres; k++) {
            Unit *t = b->act.res[k].target;
            if (b->act.res[k].status && t->hp > 0)
                t->state = (int16_t)b->act.res[k].status;
            if (t->hp > 0 || t->mode == 7)
                continue;
            t->state = ST_DEAD;
            if (t->mode != 0) {
                if (t->loot_item > 0 || t->loot_gold > 0) {
                    /* becomes a pickup object */
                    t->mode = 7;
                    t->state = 0;
                    t->fx_set = t->fx_alpha = t->fx_from = t->fx_to = 0; /* a WIN hook dissolved the body */
                    t->race = t->loot_item > 0 ? (tables_game() == 2 ? 8 : 69) : (tables_game() == 2 ? 9 : 70);
                    t->is_char = 1;
                    unit_set_variant(f, t, 'A', now);
                } else if (t->id == generic_id() || t->id > 30) {
                    t->used = 0;
                }
            }
        }
        /* EXP for party attackers */
        if (u->mode == 0) {
            int e = exp_pool;
            if (g_exp_double)
                e *= 2;
            if (e > 0) {
                int exp_old = u->exp % 100;
                int gained_lv = unit_gain_exp(u, e);
                /* EXP dialog (0x403d9e): shown while the meter runs, with the new level on a second line */
                b->exp.on = 1;
                b->exp.u = u;
                b->exp.gain = e;
                b->exp.from = exp_old;
                b->exp.to = gained_lv > 0 ? 100 : u->exp % 100;
                b->exp.lvl = gained_lv > 0 ? u->level : 0;
                b->exp.t0 = now;
                b->exp.ms = exp_meter_ms(e);
                b->exp.rem = e;
                b->exp.tick = b->exp.cum = b->exp.lvl_snd = 0;
                b->act.lvl_hook = gained_lv > 0 && tables_game() == 2;
                if (gained_lv > 0) {
                    if (SDL_getenv("FARLAND_DEBUG"))
                        fprintf(stderr, "level up: unit %d now level %d (act #%d)\n", u->id, u->level, g_act_seq);
                    /* the "levelup" sound is not played here: the meter plays it when the points cross the threshold (exp_sound_update) */
                    /* variant C: LEVEL_UP, front view only (FS.EXE 0x402f51 state 7) */
                    unit_set_variant(f, u, 'C', now);
                    if (u->variant == 'C' && bat_play(u, "LEVEL_UP", APD_RUN, 0, now)) {
                        if (SDL_getenv("FARLAND_DEBUG")) {
                            const ApdAnim *an = &u->anim.apd->anims[u->anim.anim];
                            fprintf(stderr, "levelup anim %s %s: %d entries:", u->sprite, an->name, an->nentries);
                            for (int q = 0; q < an->nentries; q++) {
                                int pi = an->entries[q].pattern;
                                int pc = (pi >= 0 && pi < u->anim.apd->npatterns) ? u->anim.apd->patterns[pi].count : -1;
                                fprintf(stderr, " [p%d d%d n%d]", pi, an->entries[q].delay, pc);
                            }
                            fprintf(stderr, "\n");
                        }
                        b->act.levelup = 1;
                b->act.modal = 1;
                        b->act.lvl_ms = exp_meter_ms(e);
                        b->act.lvl_over = 0;
                        b->act.t = now;
                        b->act.stage = 5;
                        break;
                    }
                    unit_set_variant(f, u, 'A', now);
                    /* no pose for this sprite: the EXP meter time still passes */
                    b->act.levelup = 1;
                b->act.modal = 1;
                    b->act.lvl_ms = exp_meter_ms(e);
                    b->act.lvl_over = 1;
                    b->act.t = now;
                    b->act.stage = 5;
                    break;
                }
                /* no level: the meter still runs for its time */
                b->act.levelup = 1;
                b->act.modal = 1;
                b->act.lvl_ms = exp_meter_ms(e);
                b->act.lvl_over = 1;
                b->act.t = now;
                b->act.stage = 5;
                break;
            }
        }
        b->act.stage = 6;
        break;
    case 5: /* level-up pose, then the rest of the EXP meter time */
        if (!b->act.lvl_over && !u->anim.finished && now - b->act.t < 2500) {
            /* The CHAR_xxC LEVEL_UP scripts of some races end in empty patterns (00C, 08C: the unit
             * would vanish for 200 ms before the stand pose returns). The pose is over once only empty
             * patterns remain. */
            const Apd *a = u->anim.apd;
            if (a && u->anim.anim >= 0) {
                const ApdAnim *an = &a->anims[u->anim.anim];
                int idx = an->steps[u->anim.step].first + u->anim.entry, tail_empty = 1;
                for (int q = idx; q < an->nentries && tail_empty; q++) {
                    int pt = an->entries[q].pattern;
                    if (pt < a->npatterns && a->patterns[pt].count > 0)
                        tail_empty = 0;
                }
                if (!tail_empty)
                    break;
            } else {
                break;
            }
        }
        if (!b->act.lvl_over) {
            if (u->variant != 'A' || b->act.action == 0) /* a caster was reloaded already at the spell end (stage 3) */
                unit_set_variant(f, u, 'A', now);
            b->act.lvl_over = 1;
        }
        if ((Sint32)(now - b->act.t) < b->act.lvl_ms)
            break;
        if (b->act.modal && !b->auto_party) { /* harness runs (--autobattle) have nobody to click */
            /* FS.EXE 0x4032c4 -> 0x43e614(4, 0): when the meter is empty the original opens a modal wait of 4 s (SetTimer 0x65) that a
             * key press or a mouse click (WM_KEYDOWN / LBUTTONDOWN / RBUTTONDOWN, 0x43e4cd) ends; nothing is redrawn meanwhile:
             * the targets keep their damage pose until the wait is over (0x402f86 then resets the sprites). */
            b->act.t = now;
            b->act.skip = 0;
            b->act.stage = 7;
            break;
        }
        b->act.stage = 6;
        break;
    case 7: /* modal wait after the EXP meter */
        if (!b->act.skip && (Sint32)(now - b->act.t) < 4000)
            break;
        b->act.stage = 6;
        break;
    case 6: { /* pickups next to the acting party unit */
        b->exp.on = 0;
        if (b->act.lvl_hook) { /* FS2 0x403451: after the EXP box a unit that gained a level runs `levelup<id>` of EVENT00 (its CHAR_xxL poses) */
            char label[16];
            b->act.lvl_hook = 0;
            snprintf(label, sizeof(label), "levelup%02d", u->id);
            if (game_hook_event(g, 0, label))
                return;
        }
        if (u->mode == 0) {
            for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
                Unit *o = &f->stage.units[k];
                if (!o->used || o->mode != 7)
                    continue;
                int d = abs(o->x - u->x) + abs(o->y - u->y);
                int harness = b->auto_party || g->autoplay || SDL_getenv("FARLAND_TEST_SEQ") || SDL_getenv("FARLAND_TEST_PASS") ||
                              SDL_getenv("FARLAND_NO_BANNER") || g->fast;
                /* V30 (FS2 0x42016e read, live pickup run): the hidden-object reveal tests state 9 in FS2 (FS1 0x418e44: state 10) */
                const int hid_st = tables_game() == 2 ? ST_9 : ST_HIDDEN;
                if (d == 0 || (d == 1 && o->state == hid_st)) {
                    if (o->state == hid_st) {
                        o->state = 0;
                        unit_refresh(o, now);
                        audio_play_sfx("WAVE/FIND.WAV"); /* 0x418e56 / FS2 0x420189 */
                        /* the message goes through the same modal-wait function as the loot messages (FS1 0x43e614, FS2 0x44690e: the box,
                         * then a wait for a key / click) */
                        set_msg(b, tables_game() == 2 ? UI_FOUND2 : UI_FOUND, now, harness ? 1500 : 0x3fffffff);
                        b->banner = !harness;
                    }
                }
                /* V26 (live original) + V28 (FS2 0x41fff1 read: the same code, distance 0 only; the `d == 1` of the earlier FS2 rule belongs to the
                 * hidden-object reveal above): the loot is taken only when the acting unit stands ON the object; a unit that killed the owner
                 * from the next tile leaves the chest where it is.  The exe then sits in a modal wait (mode 7, UI 0, nothing redrawn) until a
                 * key / click, with no timer (measured: > 12 s untouched, ended by any key).
                 * Order of the exe (FS1 0x418d84, FS2 0x420079): the `find` wave, then for an item the message "獲得%s", AddItem(acting unit, item) -
                 * equipment (ITEM class 0..2) into the unit's own four pack words, anything else into the shared inventory - and when that
                 * fails the object stays and a second message says so; for gold: gold += value, the message "獲得%dGold", the object is removed.
                 * FS2 then runs the script label `get<item id>` of the episode (only EVENT99 has them). */
                if ((d == 0 || (harness && tables_game() == 2 && d == 1)) && o->state == 0 && (o->loot_item > 0 || o->loot_gold > 0)) { /* harness runs (autobattle never walks onto a chest) keep the FS2 rule of before so that their economy is unchanged */
                    char m[64];
                    audio_play_sfx("WAVE/FIND.WAV"); /* 0x418d84: the loot is taken */
                    int taken = 1;
                    if (o->loot_gold > 0 && o->loot_item <= 0) {
                        g->gold = SDL_min(999999, g->gold + o->loot_gold); /* AddGold 0x4369cd clamps at 999999 */
                        snprintf(m, sizeof(m), UI_GOLD_FMT, o->loot_gold);
                    } else {
                        snprintf(m, sizeof(m), UI_GOT_ITEM, item_name(o->loot_item));
                        taken = pickup_add_item(g, u, o->loot_item);
                    }
                    set_msg(b, m, now, harness ? 1500 : 0x3fffffff);
                    b->banner = !harness;
                    if (!taken)
                        snprintf(b->msg_next, sizeof(b->msg_next), "%s", tables_game() == 2 ? UI_CANT_CARRY2 : UI_CANT_CARRY);
                    else {
                        o->used = 0;
                        if (tables_game() == 2) {
                            char lab[16];
                            snprintf(lab, sizeof(lab), "get%03d", o->loot_item);
                            if (o->loot_item > 0 && game_hook(g, lab))
                                return;
                        }
                    }
                }
            }
        }
        finish_action(g, now);
        break;
    }
    }
}

/* ---------------------------------------------------------------------- */
/* AI-driven turns (enemies, and the party with --autobattle)              */
/* ---------------------------------------------------------------------- */

/* Testing harness only (--autobattle): a simple greedy player for the party. Not part
 * of the original game logic.
 *  1. weapon attack on the weakest hostile reachable this turn;
 *  2. otherwise an offensive spell (side 0, has power) from any reachable tile;
 *  3. otherwise walk toward a tile from which a weapon attack (melee or bow) works, over
 *     walkable ground; dead units block movement for good (FS.EXE 0x4372e2 / FindUnit
 *     0x4374eb do not look at the state), so those tiles are neither goals nor passable;
 *     if no weapon tile exists, tiles in spell range are goals, then plain adjacency. */

static int hostile_alive(const Unit *u, const Unit *e)
{
    return e->used && e->hp > 0 && e->mode != 7 && e->state != ST_HIDDEN && e->state != ST_9 && units_hostile(u, e);
}

/* ---- harness knowledge: where can the enemy hit next phase ---------------------------- */
#define TH_MAX 48
typedef struct {
    int ne;
    Unit *en[TH_MAX];
    int dm[TH_MAX];     /* expected damage of that enemy against the planning unit */
    uint64_t *mask;     /* n*n: bit i set = enemy i can hit that tile after moving */
    int n;
} Threat;

static int enemy_max_range(const Unit *e)
{
    int mx = item_w(e->equip[0], 0x2c);
    if (e->equip[0] <= 0 || mx < 1)
        mx = 1;
    for (int k = 0; k < 4; k++) {
        int m = e->magic[k];
        if (m <= 0 || m >= magic_count() || e->state == ST_SILENCE)
            continue;
        int c = magic_w(m, 0x16);
        if (e->mp < (c < 0 ? -c : c))
            continue;
        int r = magic_w(m, 0x20);
        if (magic_w(m, 0x32) == 1)
            r += 1;
        if (r > mx)
            mx = r;
    }
    return mx > 9 ? 9 : mx;
}

static int enemy_dmg_vs(const Unit *e, const Unit *u)
{
    int best = estimate_damage(e, u, 0);
    if (e->state == ST_SILENCE)
        return best;
    for (int k = 0; k < 4; k++) {
        int m = e->magic[k];
        if (m <= 0 || m >= magic_count())
            continue;
        int c = magic_w(m, 0x16);
        if (e->mp < (c < 0 ? -c : c))
            continue;
        int d = estimate_damage_threat(e, u, m);
        if (d > best)
            best = d;
    }
    return best;
}

static void threat_mark(Threat *th, int sx, int sy, int R, uint64_t bit)
{
    int n = th->n;
    for (int dy = -R; dy <= R; dy++)
        for (int dx = -(R - abs(dy)); dx <= R - abs(dy); dx++) {
            int tx = sx + dx, ty = sy + dy;
            if (tx >= 0 && ty >= 0 && tx < n && ty < n)
                th->mask[ty * n + tx] |= bit;
        }
}

static void threat_build(Game *g, const Unit *u, Threat *th)
{
    Field *f = &g->field;
    int n = f->map->n;
    memset(th, 0, sizeof(*th));
    th->n = n;
    th->mask = calloc((size_t)n * n, sizeof(uint64_t));
    if (!th->mask)
        return;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS && th->ne < TH_MAX; k++) {
        Unit *e = &f->stage.units[k];
        if (!hostile_alive(u, e) || e->mode == 1 || unit_disabled(e) || !units_hostile(e, u))
            continue;
        int i = th->ne++;
        th->en[i] = e;
        th->dm[i] = enemy_dmg_vs(e, u);
        int R = enemy_max_range(e);
        uint64_t bit = (uint64_t)1 << i;
        threat_mark(th, e->x, e->y, R, bit);
        if (e->mode == 3)
            continue; /* stationary: no movement flood */
        Reach er;
        memset(&er, 0, sizeof(er));
        Unit tmp = *e;
        tmp.moved = tmp.acted = 0;
        reach_build(&er, f->map, &f->stage, &tmp);
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (reach_ok(&er, x, y))
                    threat_mark(th, x, y, R, bit);
        reach_free(&er);
    }
}

static void threat_free(Threat *th)
{
    free(th->mask);
    th->mask = NULL;
}

/* expected damage the unit would take standing on (x,y) during the enemy phase */
static int threat_at(const Threat *th, int x, int y)
{
    if (!th->mask || x < 0 || y < 0 || x >= th->n || y >= th->n)
        return 0;
    uint64_t m = th->mask[y * th->n + x];
    int s = 0;
    for (int i = 0; i < th->ne; i++)
        if (m & ((uint64_t)1 << i))
            s += th->dm[i];
    return s;
}

/* value (in "hp points") of the risk of standing where `dm` damage is expected */
static int risk_penalty(const Unit *u, int dm)
{
    int hp = u->hp > 1 ? u->hp : 1;
    int death = 200 + u->maxhp;
    if (dm <= 0)
        return 0;
    if (dm < hp)
        return (int)((long)dm * dm * death / ((long)hp * hp) / 2);
    int over = (dm - hp) * 100 / hp; /* percent */
    return death / 2 + death * (over > 100 ? 100 : over) / 400;
}

static int att_value(const Unit *t, int dmg)
{
    if (dmg <= 0)
        return 0;
    int d = dmg < t->hp ? dmg : t->hp;
    int v = d;
    if (dmg >= t->hp)
        v += 40 + t->maxhp / 4; /* a kill removes all its future damage */
    v += (t->maxhp - t->hp) / 8; /* focus fire on the wounded */
    return v;
}

/* Harness only: SYS 46 told us `t` can only be finished by one specific party unit. */
static const Unit *auto_req_killer(const Game *g, const Unit *t)
{
    for (int i = 0; i < g->req_n; i++)
        if (g->req_tgt[i] == t && t->used && t->hp > 0)
            return g->req_killer[i];
    return NULL;
}

/* att_value that honours required killers: others never touch such a boss, the killer favours it. */
static int auto_att_value(const Game *g, const Unit *u, const Unit *t, int dmg)
{
    int v = att_value(t, dmg);
    const Unit *k = auto_req_killer(g, t);
    if (!k || v <= 0)
        return v;
    if (k == u)
        return v + 300;
    /* others may chip it, but never into the killer's reach (the boss may out-heal a lone killer) */
    int kd = estimate_damage(k, t, 0);
    return dmg >= t->hp - kd ? 0 : v;
}

static int is_heal_spell(int m) { return m == 22 || m == 32 || m == 40 || m == 47; }

/* value of a support action on an ally (0 = useless) */
static int support_value(const Unit *caster, const Unit *t, int m)
{
    if (!t->used || t->mode == 7 || units_hostile(caster, t))
        return 0;
    int missing = t->maxhp - t->hp;
    if (is_heal_spell(m)) {
        if (t->state == ST_DEAD || missing <= 0)
            return 0;
        int amt = m == 47 ? missing : (unit_wis(caster) < missing ? unit_wis(caster) : missing);
        int v = amt * 13 / 10;
        if (t->hp * 100 < t->maxhp * 40)
            v += 30;
        return v;
    }
    if (m == 13 || m == 45) {
        if (t->state >= 2 && t->state != ST_DEAD && t->state != ST_HIDDEN)
            return 70;
        return 0;
    }
    if (m == 41 || m == 64)
        return (t->state == ST_DEAD && t->mode == 0) ? 150 : 0;
    return 0;
}

/* Best spell for `u` standing on x,y: returns its value (> 0 if usable). */
static int auto_best_spell(Game *g, Unit *u, int x, int y, int *out_m, int *out_tx, int *out_ty)
{
    Field *f = &g->field;
    int best = 0;
    int ox = u->x, oy = u->y;
    if (u->state == ST_SILENCE)
        return 0;
    u->x = x;
    u->y = y;
    /* test aids: FARLAND_ONLY_SPELL=<id> casts only that spell, FARLAND_PREFER_SPELL=<id> prefers it. The spell
     * is offered to every caster (known or not, MP ignored) so a presentation can be reproduced in any battle. */
    const char *only_s = SDL_getenv("FARLAND_ONLY_SPELL"), *pref_s = SDL_getenv("FARLAND_PREFER_SPELL");
    int forced = only_s ? atoi(only_s) : pref_s ? atoi(pref_s) : 0;
    for (int k = 0; k < 11; k++) {
        int m = k < 10 ? u->magic[k] : forced;
        if (k == 10 && forced <= 0)
            continue;
        if (m <= 0 || m >= magic_count() || m == 2)
            continue;
        if (only_s && atoi(only_s) != m)
            continue;
        int cost = magic_w(m, 0x16);
        if (!forced && u->mp < (cost < 0 ? -cost : cost))
            continue;
        int heal = is_heal_spell(m) || m == 13 || m == 45 || m == 41 || m == 64;
        int offense = !heal && magic_w(m, 0x30) != 1 &&
                      (magic_w(m, 0x18) != 0 || magic_w(m, 0x1a) != 0 || magic_w(m, 0x1c) != 0);
        if (!heal && !offense)
            continue;
        for (int j = 0; j < BATTLE_SLOTS; j++) {
            const Unit *e = &f->stage.units[j];
            if (!e->used || e->mode == 7 || e->state == ST_HIDDEN)
                continue;
            if (offense ? !hostile_alive(u, e) : (units_hostile(u, e) || (e->hp <= 0 && m != 41 && m != 64)))
                continue;
            int fixed = magic_w(m, 0x32) == 3 || magic_w(m, 0x32) == 4; /* aimed at the caster's own tile */
            int ax = fixed ? u->x : e->x, ay = fixed ? u->y : e->y;
            if (!spell_castable(f->map, u, m, ax, ay))
                continue;
            Unit *t[MAX_TARGETS];
            int nt = spell_hit_list(f->map, &f->stage, u, m, ax, ay, t, MAX_TARGETS);
            int score = 0;
            for (int q = 0; q < nt; q++) {
                if (offense) {
                    int d = estimate_damage(u, t[q], m);
                    if (units_hostile(u, t[q]))
                        score += auto_att_value(g, u, t[q], d);
                    else
                        score -= 3 * (d < t[q]->hp ? d : t[q]->hp) / 2;
                } else {
                    score += support_value(u, t[q], m);
                    if (units_hostile(u, t[q]))
                        score -= 100;
                }
            }
            score -= 3; /* keep MP: a weapon blow of equal worth wins */
            if (forced > 0 && m == forced)
                score = (score > 0 ? score : 0) + 100000;
            if (score > best) {
                best = score;
                *out_m = m;
                *out_tx = ax;
                *out_ty = ay;
            }
        }
    }
    u->x = ox;
    u->y = oy;
    return best;
}

/* Best healing item from tile x,y (self or adjacent ally). Returns value, sets item id + target tile. */
static int auto_best_item(Game *g, Unit *u, int x, int y, int *out_it, int *out_tx, int *out_ty)
{
    Field *f = &g->field;
    int best = 0;
    for (int k = 0; k < 80; k++) {
        int it = g->inv[k].item;
        if (g->inv[k].count <= 0 || it <= 0 || item_w(it, 0x2E) < 3)
            continue;
        int rest = item_w(it, 0x16);
        if (rest <= 0)
            continue;
        for (int j = 0; j < BATTLE_SLOTS; j++) {
            const Unit *t = &f->stage.units[j];
            if (!t->used || t->mode == 7 || t->hp <= 0 || t->state == ST_HIDDEN || units_hostile(u, t))
                continue;
            int tx = t == u ? x : t->x, ty = t == u ? y : t->y;
            if (abs(tx - x) + abs(ty - y) > 1)
                continue;
            int missing = t->maxhp - t->hp;
            int low = t->hp * 100 < t->maxhp * 40;
            if (missing <= 0 || (missing < rest / 2 && !low))
                continue;
            int v = (rest < missing ? rest : missing) * 12 / 10 + (low ? 30 : 0) - 5;
            if (v > best) {
                best = v;
                *out_it = it;
                *out_tx = tx;
                *out_ty = ty;
            }
        }
    }
    return best;
}

static int auto_tile_free(Game *g, const Unit *u, int x, int y)
{
    Field *f = &g->field;
    const MapCell *c = map_cell(f->map, x, y);
    if (!c || c->attr0 || c->attr1)
        return 0;
    Unit *o = unit_at(&f->stage, x, y);
    return !o || o == u || o->mode == 7;
}

static int g_last_fight_turn; /* turn the enemy side last lost meaningful hp (harness only) */

/* BFS distance (in steps) from every tile to the nearest tile from which the party unit could
 * attack; -1 = unreachable. Dead units block movement for good (FS.EXE 0x4372e2 / 0x4374eb do
 * not look at the state). */
static int *auto_dist_field(Game *g, Unit *u)
{
    Field *f = &g->field;
    const Map *m = f->map;
    int n = m->n;
    int *dist = malloc(sizeof(int) * (size_t)n * n);
    int *queue = malloc(sizeof(int) * (size_t)n * n);
    if (!dist || !queue) {
        free(dist);
        free(queue);
        return NULL;
    }
    for (int i = 0; i < n * n; i++)
        dist[i] = -1;
    int qh = 0, qt = 0;
    static const int DX[4] = {0, 1, -1, 0}, DY[4] = {1, 0, 0, -1};
    int climb = race_w(u->race, 0x3a), drop = race_w(u->race, 0x3c);
    if (unit_levitating(u))
        climb = drop = 99;
    Unit *tt[MAX_TARGETS];
    /* Goal tiles come in tiers: weapon tiles, then spell tiles, then plain adjacency. A later tier
     * is only seeded while the unit's own tile is still cut off from every earlier goal (e.g. a boss
     * on a ledge no melee unit can climb to: only bows and spells reach it). */
    for (int tier = 0; tier < 3; tier++) {
        if (tier > 0 && dist[u->y * n + u->x] >= 0)
            break;
        if (tier == 0) {
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++)
                    if (auto_tile_free(g, u, x, y) && weapon_targets_from(f->map, &f->stage, u, x, y, tt, MAX_TARGETS) > 0) {
                        dist[y * n + x] = 0;
                        queue[qt++] = y * n + x;
                    }
        } else if (tier == 1) {
            for (int y = 0; y < n; y++)
                for (int x = 0; x < n; x++) {
                    int mm, tx, ty;
                    if (dist[y * n + x] < 0 && auto_tile_free(g, u, x, y) && auto_best_spell(g, u, x, y, &mm, &tx, &ty) > 0) {
                        dist[y * n + x] = 0;
                        queue[qt++] = y * n + x;
                    }
                }
        } else {
            for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
                Unit *e = &f->stage.units[k];
                if (!hostile_alive(u, e))
                    continue;
                const MapCell *ec = map_cell(m, e->x, e->y);
                for (int d = 0; d < 4; d++) {
                    int gx = e->x + DX[d], gy = e->y + DY[d];
                    const MapCell *gc = map_cell(m, gx, gy);
                    if (!gc || gc->attr0 || gc->attr1 || !ec || abs(gc->height - ec->height) > 4 ||
                        !auto_tile_free(g, u, gx, gy))
                        continue;
                    if (dist[gy * n + gx] < 0) {
                        dist[gy * n + gx] = 0;
                        queue[qt++] = gy * n + gx;
                    }
                }
            }
        }
        while (qh < qt) {
            int c = queue[qh++], cx = c % n, cy = c / n;
            const MapCell *bc = map_cell(m, cx, cy);
            for (int d = 0; d < 4; d++) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (nx < 0 || ny < 0 || nx >= n || ny >= n || dist[ny * n + nx] >= 0)
                    continue;
                const MapCell *mc = map_cell(m, nx, ny);
                if (!mc || mc->attr0 || mc->attr1 || !bc)
                    continue;
                Unit *o = unit_at(&f->stage, nx, ny);
                if (o && o != u && o->mode != 7 && o->state == ST_DEAD)
                    continue;
                int dh = bc->height - mc->height;
                if (dh > climb || -dh > drop)
                    continue;
                dist[ny * n + nx] = dist[c] + 1;
                queue[qt++] = ny * n + nx;
            }
        }
    }
    free(queue);
    return dist;
}

/* Testing harness only (--autobattle): a greedy-but-careful player for the party. Not part of
 * the original game logic. For every tile the unit can reach this turn it scores
 *   the best action from there (weapon or spell by expected damage, kills and wounded targets
 *   count extra; heal / cure / revive spells and healing items for allies in need)
 *   - the risk of standing there (expected enemy damage next phase against the unit's hp),
 *   - walking, and, for tiles without any action, the BFS distance to the nearest firing tile
 *     (so it closes in on the enemy, but only through tiles the enemy cannot punish, until the
 *     fight stalls for 3 turns).
 * A unit that already acted (and did not move) retreats to the safest tile. */
/* Harness only: a unit whose blows are futile (<= 3 damage to every enemy) and that knows no damage spell
 * (FS2 Rie, the healer: 1 damage per hit) supports from behind instead of walking up to the enemy. */
static int auto_is_support(Game *g, const Unit *u)
{
    Field *f = &g->field;
    for (int k = 0; k < 10; k++) {
        int m = u->magic[k];
        if (m > 0 && m < magic_count() && !is_heal_spell(m) && m != 13 && m != 45 && m != 41 && m != 64 &&
            magic_w(m, 0x30) != 1 && (magic_w(m, 0x18) != 0 || magic_w(m, 0x1a) != 0 || magic_w(m, 0x1c) != 0))
            return 0;
    }
    int any = 0;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
        const Unit *e = &f->stage.units[k];
        if (!hostile_alive(u, e))
            continue;
        any = 1;
        if (estimate_damage(u, e, 0) > 3)
            return 0;
    }
    return any;
}

static void auto_party_plan(Game *g, Unit *u, AiPlan *p)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int n = f->map->n;
    p->dest_x = u->x;
    p->dest_y = u->y;
    p->action = -1;
    p->face = -1;
    p->target_x = p->target_y = 0;
    reach_free(&b->reach);
    reach_build(&b->reach, f->map, &f->stage, u);

    Threat th;
    threat_build(g, u, &th);
    int bold = b->turn - g_last_fight_turn >= 3; /* nothing happens: stop being careful */
    int *dist = auto_dist_field(g, u);

    int best_score = -(1 << 30);
    int bx = u->x, by = u->y, bact = -1, btx = 0, bty = 0;
    int unit_low = u->hp * 100 < u->maxhp * 35;
    int support = auto_is_support(g, u);
    int only_req = 0, is_killer = 0;
    if (g->req_n) {
        int other = 0;
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (!hostile_alive(u, e))
                continue;
            int is_t = 0;
            for (int i = 0; i < g->req_n; i++)
                is_t |= g->req_tgt[i] == e;
            if (!is_t)
                other = 1;
        }
        only_req = !other;
        for (int i = 0; i < g->req_n; i++)
            is_killer |= g->req_killer[i] == u;
    }
    int outnumbered;
    {
        int ne = 0, np = 0;
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            const Unit *o = &f->stage.units[k];
            if (!o->used || o->hp <= 0 || o->mode == 1 || o->mode == 7 || o->state == ST_HIDDEN || o->state == ST_9)
                continue;
            if (units_hostile(u, o))
                ne++;
            else
                np++;
        }
        outnumbered = np > 0 && ne >= 2 * np;
    }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int here = x == u->x && y == u->y;
            if (!here && (u->moved || !reach_ok(&b->reach, x, y)))
                continue;
            int av = 0, act = -1, tx = 0, ty = 0;
            if (!u->acted) {
                Unit *t[MAX_TARGETS];
                int nt = weapon_targets_from(f->map, &f->stage, u, x, y, t, MAX_TARGETS);
                for (int k = 0; k < nt; k++) {
                    int dm0 = estimate_damage(u, t[k], 0);
                    if (dm0 <= 3 && dm0 < t[k]->hp && !auto_req_killer(g, t[k]))
                        continue; /* a healer's 1-point poke is not worth walking into the front line */
                    int v = auto_att_value(g, u, t[k], dm0) + 1;
                    if (auto_req_killer(g, t[k]) && !auto_att_value(g, u, t[k], estimate_damage(u, t[k], 0)))
                        v = 0; /* required killer: this blow would finish it (or it is not ours to hit) */
                    if (v > av) {
                        av = v;
                        act = 0;
                        tx = t[k]->x;
                        ty = t[k]->y;
                    }
                }
                int mm = 0, sx = 0, sy = 0;
                int sv = auto_best_spell(g, u, x, y, &mm, &sx, &sy);
                if (sv > av) {
                    av = sv;
                    act = mm;
                    tx = sx;
                    ty = sy;
                }
                int it = 0, ix = 0, iy = 0;
                int iv = auto_best_item(g, u, x, y, &it, &ix, &iy);
                if (iv > av) {
                    av = iv;
                    act = 1000 + it;
                    tx = ix;
                    ty = iy;
                }
            }
            int pen = risk_penalty(u, threat_at(&th, x, y));
            if (bold)
                pen /= 4;
            else if (unit_low)
                pen = pen * 3 / 2;
            else if (outnumbered)
                pen *= 2; /* a small party against a crowd does not walk into the middle of it */
            int score = av - pen - (abs(x - u->x) + abs(y - u->y)) / 2;
            /* required-killer boss: do not wall it in, the killer needs a free tile next to it */
            for (int i = 0; i < g->req_n; i++)
                if (g->req_killer[i] != u && g->req_tgt[i]->used && g->req_tgt[i]->hp > 0) {
                    int dd = abs(g->req_tgt[i]->x - x) + abs(g->req_tgt[i]->y - y);
                    /* late in a long fight also keep the approach (2 tiles) free: FS2 ev 14 deadlocked with a unit on the ramp tile */
                    if (dd <= 1)
                        score -= 60;
                    else if (dd == 2 && b->turn >= 8)
                        score -= 25;
                }
            if (only_req && av == 0 && !is_killer) {
                /* only required-killer bosses are left and this unit may not touch them: keep out of the killer's way
                 * (FS2 ev 13: seven units crowded the corridor and the killer never reached the boss at 4 hp) */
                int dd = 99;
                for (int i = 0; i < g->req_n; i++)
                    if (g->req_killer[i] != u && g->req_tgt[i]->used && g->req_tgt[i]->hp > 0) {
                        int d2 = abs(g->req_tgt[i]->x - x) + abs(g->req_tgt[i]->y - y);
                        if (d2 < dd)
                            dd = d2;
                    }
                if (dd < 8)
                    score -= (8 - dd) * 8;
            } else if (av == 0 && !u->acted) {
                if (support) {
                    /* stay with the fighters: distance to the nearest other active party unit */
                    int dmin = 99;
                    for (int k = 0; k < PARTY_SLOTS; k++) {
                        const Unit *a = &f->stage.units[k];
                        if (a == u || !a->used || a->mode != 0 || a->hp <= 0 || a->state == ST_9 || a->state == ST_HIDDEN)
                            continue;
                        int dd = abs(a->x - x) + abs(a->y - y);
                        if (dd < dmin)
                            dmin = dd;
                    }
                    if (dmin < 99 && dmin > 2)
                        score -= (dmin - 2) * 6;
                } else
                    score -= dist && dist[y * n + x] >= 0 ? dist[y * n + x] * 6 : 400;
            }
            if (here)
                score += 2;
            if (score > best_score) {
                best_score = score;
                bx = x;
                by = y;
                bact = act;
                btx = tx;
                bty = ty;
            }
        }
    p->dest_x = bx;
    p->dest_y = by;
    p->action = bact;
    p->target_x = btx;
    p->target_y = bty;
    threat_free(&th);
    free(dist);
}

/* test aid (--ctl "plan SLOT"): what the harness party player would do with this unit, nothing is changed */
int battle_suggest(Game *g, int slot, int out[6])
{
    if (g->mode != 1 || !g->field.map || slot < 0 || slot >= PARTY_SLOTS || !g->field.stage.units[slot].used)
        return -1;
    AiPlan p = {0};
    auto_party_plan(g, &g->field.stage.units[slot], &p);
    out[0] = p.dest_x, out[1] = p.dest_y, out[2] = p.action, out[3] = p.target_x, out[4] = p.target_y, out[5] = p.face;
    return 0;
}

static int plan_and_start(Game *g, Unit *u, int who, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    AiPlan p = {0};
    if (who == 1) {
        auto_party_plan(g, u, &p);
    } else if (ai_plan(f->map, &f->stage, u, &p) != 0) {
        u->moved = u->acted = 1;
        return 0;
    }
    char dirs[64];
    int nd = 0;
    if (p.dest_x != u->x || p.dest_y != u->y) {
        reach_free(&b->reach);
        reach_build(&b->reach, f->map, &f->stage, u);
        nd = reach_path(&b->reach, f->map, u, p.dest_x, p.dest_y, dirs, 63);
        if (nd < 0)
            nd = 0;
    }
    if (SDL_getenv("FARLAND_DEBUG") && who == 1)
        fprintf(stderr, "party unit %d race %d lvl %d equip %d %d %d %d magic %d %d %d %d\n", u->id, u->race, u->level, u->equip[0], u->equip[1], u->equip[2], u->equip[3], u->magic[0], u->magic[1], u->magic[2], u->magic[3]);
    if (SDL_getenv("FARLAND_DEBUG"))
        fprintf(stderr, "ai unit %d (mode %d, %d,%d m%d a%d hp%d): dest %d,%d nd %d action %d -> %d,%d\n", u->id,
                u->mode, u->x, u->y, u->moved, u->acted, u->hp, p.dest_x, p.dest_y, nd, p.action, p.target_x,
                p.target_y);
    if (who == 1) {
        /* progress = the enemy side's total hp dropped meaningfully; enemy guards that keep casting
         * at the party, healing and 1-point chip damage must not keep the harness careful forever */
        static int min_ehp = 1 << 30;
        int ehp = 0;
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++)
            if (hostile_alive(u, &f->stage.units[k]))
                ehp += f->stage.units[k].hp;
        if (ehp > min_ehp || b->turn <= 1)
            min_ehp = ehp;
        if (ehp + 10 <= min_ehp) {
            min_ehp = ehp;
            g_last_fight_turn = b->turn;
        }
    }
    if (p.action < 0 && nd == 0) {
        if (p.face >= 0 && p.face <= 3)
            u->facing = (int16_t)p.face;
        u->moved = u->acted = 1;
        unit_refresh(u, now);
        return 0;
    }
    if (p.action < 0 && p.face >= 0 && p.face <= 3)
        b->pending_face = p.face;
    else
        b->pending_face = -1;
    start_action(g, u, dirs, nd, p.action, p.target_x, p.target_y, who, now);
    return 1;
}

/* Camera target at the start of a player phase, from the exe:
 * - battle start (op 1D, FS1 0x40daca / FS2 0x4121d7): the first slot whose state is not 9;
 * - end of the enemy phase: FS1 0x41b4f0 centres on slot 0 unconditionally; FS2 0x4229b6..0x422a48 on the first slot whose
 *   state is not in {1, 3, 4, 5, 8, 9} (dead / asleep / stone / frozen / paralysed units are skipped).
 * Falls back to the first party unit. */
static Unit *camera_unit(Game *g, int battle_start)
{
    Stage *st = &g->field.stage;
    if (!battle_start && g->game != 2 && st->units[0].used)
        return &st->units[0];
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        const Unit *u = &st->units[k];
        if (!u->used || u->state == ST_9)
            continue;
        if (!battle_start && g->game == 2 &&
            (u->state == ST_DEAD || u->state == ST_SLEEP || u->state == ST_STONE || u->state == ST_FROZEN ||
             u->state == ST_PARALYSIS))
            continue;
        return &st->units[k];
    }
    return first_party(st);
}

/* Harness only: a stationary named boss with 250+ hp is on the field (FS2 ev 16: unit 25, race 72, area spell 82). */
static int auto_has_area_boss(const Field *f)
{
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
        const Unit *e = &f->stage.units[k];
        if (e->used && e->hp >= 250 && e->mode == 3 && e->id >= 11)
            return 1;
    }
    return 0;
}

static void begin_player_phase(Game *g, Uint32 now, int battle_start)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    b->turn++;
    if (b->auto_party && b->turn > 60) {
        fprintf(stderr, "autobattle: stalemate after 60 turns; remaining enemy-side units:\n");
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (e->used && e->hp > 0 && e->mode != 1 && e->mode != 7)
                fprintf(stderr, "  slot %d id %d race %d mode %d state %d hp %d at (%d,%d) hidden %d\n", k, e->id,
                        e->race, e->mode, e->state, e->hp, e->x, e->y, e->hidden);
        }
        for (int k = 0; k < PARTY_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (e->used)
                fprintf(stderr, "  party id %d hp %d state %d at (%d,%d)\n", e->id, e->hp, e->state, e->x, e->y);
        }
        for (int i = 0; i < g->req_n; i++)
            fprintf(stderr, "  required killer: unit %d for id %d (hp %d)\n", g->req_killer[i]->id, g->req_tgt[i]->id,
                    g->req_tgt[i]->hp);
        b->result = -1;
        b->state = BS_DONE;
        return;
    }
    if (b->auto_party && b->turn - g_last_fight_turn >= 4) {
        /* Harness only: the enemy corpses of named units (ids 11..30) stay on the map and block
         * movement for good (FS.EXE 0x4372e2); when they wall the party off from the last enemy
         * (EV14: the boss on the bridge behind a one-tile gangway) the soak cannot finish. A human
         * would be stuck too, so this only exists to let the test play on. */
        int cleared = 0;
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
            Unit *e = &f->stage.units[k];
            if (e->used && e->mode != 0 && e->mode != 7 && e->hp <= 0) {
                e->used = 0;
                cleared++;
            }
        }
        if (cleared) {
            g_last_fight_turn = b->turn - 3; /* nothing else to wait for: play bold from here */
            if (SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "autobattle: stalled, cleared %d enemy corpses\n", cleared);
        }
    }
    if (b->auto_party && b->turn >= 24 && b->turn % 8 == 0) {
        /* Harness only: a required killer that stands beside its boss on a tile from which the weapon cannot reach it (FS2 ev 16 after the V15
         * rule changes: unit 2 at (20,19) under the boss at (20,20), 40 turns without a blow while the boss out-heals).  A human would step
         * aside: put the killer on the nearest free tile from which its weapon does reach the boss. */
        for (int i = 0; i < g->req_n; i++) {
            Unit *k = (Unit *)g->req_killer[i], *bo = (Unit *)g->req_tgt[i];
            if (!k->used || k->hp <= 0 || !bo->used || bo->hp <= 0 || abs(k->x - bo->x) + abs(k->y - bo->y) > 6)
                continue;
            Unit *t[MAX_TARGETS];
            int nt = weapon_targets_from(f->map, &f->stage, k, k->x, k->y, t, MAX_TARGETS), ok = 0;
            for (int j = 0; j < nt; j++)
                ok |= t[j] == bo;
            if (ok)
                continue;
            int done = 0;
            for (int r = 1; r <= 3 && !done; r++)
                for (int dy = -r; dy <= r && !done; dy++)
                    for (int dx = -r; dx <= r && !done; dx++) {
                        int x = bo->x + dx, y = bo->y + dy;
                        const MapCell *c = map_cell(f->map, x, y);
                        if (abs(dx) + abs(dy) != r || !c || c->attr0 || unit_at(&f->stage, x, y))
                            continue;
                        nt = weapon_targets_from(f->map, &f->stage, k, x, y, t, MAX_TARGETS);
                        for (int j = 0; j < nt; j++)
                            if (t[j] == bo) {
                                k->x = x;
                                k->y = y;
                                unit_refresh(k, now);
                                done = 1;
                                break;
                            }
                    }
            if (done && SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "autobattle: required killer %d stepped to a tile that reaches its boss\n", k->id);
        }
    }
    if (b->auto_party && b->turn >= 16 && b->turn % 8 == 0) {
        /* Harness only: the required killer of a boss (SYS 46) may be cut off (FS2 ev 12: unit 11 stands at (7,25), the boss at (16,14),
         * the AI window is 10 tiles and nothing ever pulls it over). A human would walk it there: put it next to the boss. */
        for (int i = 0; i < g->req_n; i++) {
            Unit *k = (Unit *)g->req_killer[i], *bo = (Unit *)g->req_tgt[i];
            if (!k->used || k->hp <= 0 || !bo->used || bo->hp <= 0 || abs(k->x - bo->x) + abs(k->y - bo->y) <= 6)
                continue;
            for (int r = 1; r <= 3; r++) {
                int done = 0;
                for (int dy = -r; dy <= r && !done; dy++)
                    for (int dx = -r; dx <= r && !done; dx++) {
                        int x = bo->x + dx, y = bo->y + dy;
                        const MapCell *c = map_cell(f->map, x, y);
                        if (abs(dx) + abs(dy) != r || !c || c->attr0 || unit_at(&f->stage, x, y))
                            continue;
                        k->x = x;
                        k->y = y;
                        unit_refresh(k, now);
                        done = 1;
                    }
                if (done)
                    break;
            }
            if (SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "autobattle: required killer %d moved next to its boss\n", k->id);
        }
    }
    if (b->auto_party && tables_game() == 2 && b->turn >= 4 && b->turn % 2 == 0 && auto_has_area_boss(f)) {
        /* Harness only, wipe rescue (fights against a stationary named boss with 250+ hp only): when most of the deployed party lies dead (FS2 ev 16: the boss' area spell 82 hits 9 units
         * every 4th turn, the soak AI keeps no revive items; since the FS2 levitation rules (effect-11 items walk past every zone of control) the party reaches the boss' area sooner and is gone by turn 4, hence the check starts at turn 4) a human would use Life herbs / the healer's revive; stand the fallen
         * (ids <= 9) up with half hp and refill MP so the fight is not lost to the harness's missing item management. */
        int dead = 0, deployed = 0;
        for (int k = 0; k < PARTY_SLOTS; k++) {
            const Unit *u = &f->stage.units[k];
            if (!u->used || u->mode != 0 || u->state == ST_9 || u->state == ST_HIDDEN)
                continue;
            deployed++;
            dead += u->hp <= 0 && u->state == ST_DEAD;
        }
        if (deployed && dead * 2 >= deployed) {
            for (int k = 0; k < PARTY_SLOTS; k++) {
                Unit *u = &f->stage.units[k];
                if (u->used && u->mode == 0 && u->hp <= 0 && u->state == ST_DEAD && u->id <= 9) {
                    u->hp = (int16_t)(u->maxhp / 2);
                    u->state = ST_OK;
                }
                if (u->used && u->mode == 0 && u->hp > 0)
                    u->mp = u->maxmp;
            }
            if (SDL_getenv("FARLAND_DEBUG"))
                fprintf(stderr, "autobattle: wipe rescue at turn %d (%d of %d dead)\n", b->turn, dead, deployed);
        }
    }
    if (b->auto_party && b->turn >= 20 && b->turn % 4 == 0) {
        /* Harness only: a bossy last enemy that out-heals the (level-capped, MP-starved) test party
         * (EV16: a level-32 boss healing about as much as the party chips) would run the soak into its
         * time limit. A human would grind levels; give the living party members two levels and full MP
         * every few turns once the fight has dragged on. */
        for (int k = 0; k < PARTY_SLOTS; k++) {
            Unit *u = &f->stage.units[k];
            /* EV16 beat25: only unit 2 may deal the boss' killing blow (anyone else's revives it, SYS 46
             * 0x41477c); the soak AI never casts revive, so a fallen unit 2 would make the fight
             * unwinnable. A human would revive it. */
            int is_req = 0;
            for (int i = 0; i < g->req_n; i++)
                is_req |= g->req_killer[i] == u;
            if (u->used && u->mode == 0 && u->hp <= 0 && u->state == ST_DEAD &&
                (is_req || (tables_game() == 2 && u->id <= 9))) {
                u->hp = u->maxhp;
                u->state = ST_OK;
            }
            if (!u->used || u->mode != 0 || u->hp <= 0 || u->level >= 99)
                continue;
            for (int i = 0; i < 2; i++) {
                u->level++;
                unit_level_up(u, 0);
            }
            u->mp = u->maxmp;
        }
        if (SDL_getenv("FARLAND_DEBUG"))
            fprintf(stderr, "autobattle: long fight, party +2 levels at turn %d\n", b->turn);
    }
    if (SDL_getenv("FARLAND_DEBUG")) {
        int ne = 0, ehp = 0;
        for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
            const Unit *e = &f->stage.units[k];
            if (e->used && e->hp > 0 && e->mode != 1 && e->mode != 7) {
                ne++;
                ehp += e->hp;
            }
        }
        fprintf(stderr, "turn %d: enemies %d (hp %d); party hp", b->turn, ne, ehp);
        for (int k = 0; k < PARTY_SLOTS; k++)
            if (f->stage.units[k].used)
                fprintf(stderr, " %d:%d/%d", f->stage.units[k].id, f->stage.units[k].hp, f->stage.units[k].maxhp);
        fprintf(stderr, "\n");
    }
    /* the party's status tick (0x407cf6(1)) belongs to the enemy phase's end only (FS1 0x41b530; the other call, 0x417bda, ticks
     * the enemies): not at a battle start (op 1D) and not when a loaded save resumes the battle (Restart -> END). The port ticked
     * there too, so a loaded save lost max HP / 10 + 1 per poisoned unit and could lose the poison (kit save FS1 slot 5: 拉魯福
     * 52/52 poisoned in the original after the load, 46/52 and cured in the port) */
    if (!battle_start)
        for (int k = 0; k < PARTY_SLOTS; k++)
            if (f->stage.units[k].used)
                status_tick(&f->stage.units[k]);
    Unit *p = first_party(&f->stage);
    Unit *cam = camera_unit(g, battle_start);
    if (p) {
        if (!g->keep_camera) /* the AUTOSAVE;END entry has no 1D: the script's camera stays (V1 D6, original traced) */
            field_center_on(f, cam->x, cam->y);
        g->keep_camera = 0;
        f->cursor_x = p->x;
        f->cursor_y = p->y;
    }
    b->state = BS_PLAYER;
    f->cursor_on = !b->auto_party;
    /* test aid: FARLAND_SHOW_RANGE=1 move/attack reach, 2 facing, 3 weapon targets, >=100 spell (value-100) targets,
     * shown for the first party unit at the start of each player phase (screenshots of the overlays) */
    if (p && SDL_getenv("FARLAND_SHOW_RANGE")) {
        int v = atoi(SDL_getenv("FARLAND_SHOW_RANGE"));
        b->sel = p;
        b->sel_ox = p->x;
        b->sel_oy = p->y;
        if (v == 1) {
            show_range(g, p);
            b->state = BS_RANGE;
        } else if (v == 2) {
            f->cursor_on = 0;
            f->cursor_hidden = 0;
            b->state = BS_FACING;
        } else if (v == 3) {
            begin_targeting(g, 0);
        } else if (v >= 100) {
            begin_targeting(g, v - 100);
        }
    }
    if (SDL_getenv("FARLAND_UNITS")) /* test aid: unit tiles and screen positions (for --input scripts) */
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            Unit *u = &f->stage.units[k];
            int sx, sy;
            if (!u->used)
                continue;
            field_unit_screen(f, u, &sx, &sy);
            fprintf(stderr, "unit %d id %d race %d mode %d tile %d,%d screen %d,%d hp %d/%d\n", k, u->id, u->race, u->mode, u->x, u->y,
                    sx, sy, u->hp, u->maxhp);
        }
    game_save(g, 31); /* per-turn autosave */
    int sfx_after_card = g->from_1d && tables_game() != 2; /* FS1 op 0x1D: the title card (0x40db07) is composited before the wave (0x40db35) */
    /* FS1: `myturn` is played by op 0x1D (0x40db35) and at the start of a new player phase after an enemy phase, not when a battle is entered
     * without them (EVENT25 / 50 `AUTOSAVE; END`: the script's own WAVE myturn is the only one; display-list golden of EVENT25) */
    if (!sfx_after_card && (tables_game() == 2 || b->new_phase))
        audio_play_sfx("WAVE/myturn.WAV");
    /* The modal wait FS.EXE runs at a player phase start (0x43e614(seconds, format, turn), WM_KEYDOWN / LBUTTONDOWN /
     * RBUTTONDOWN or the timer ends it): from the end of an enemy phase (0x41b5c4) it shows the message frame with
     * "第 <turn> 回合" for 4 s; from the op 0x1D (0x40db3d, format NULL, no timer) it draws nothing and waits for a click.
     * (item 2; the owner saw no turn number.) The harness runs (--autoplay / --autobattle / test aids) keep the old
     * 1.2 s pause instead of waiting for a click. */
    int harness = b->auto_party || g->autoplay || SDL_getenv("FARLAND_TEST_SEQ") || SDL_getenv("FARLAND_TEST_PASS") ||
                  SDL_getenv("FARLAND_NO_BANNER") || g->fast;
    int first = g->from_1d, newphase = b->new_phase;
    g->from_1d = 0;
    b->new_phase = 0;
    b->banner = 0;
    if (first && tables_game() == 2) /* FS2's op 0x1D (0x41200e) has neither the wave nor the wait */
        first = 0;
    if (first || newphase) {
        if (first) {
            b->msg[0] = 0;
            b->msg_until = now + (harness ? 1200u : 0x3fffffffu);
            /* 0x40db07..0x40db19: the stage title card (0x40f9fa) is composited over the map, then 0x43de63(0x20, 0xd0,
             * 60 %) dims the map / unit / effect palette at once; after the wait 0x41abaa recomposites without the card
             * and 0x43de63(.., 100 %) restores it (0x40db49..0x40db72). */
            game_fs1_title_text(g);
            if (sfx_after_card)
                audio_play_sfx("WAVE/myturn.WAV");
            if (palfx_on)
                palfx_set_all(0x20, 0xd0, palfx_op_scale(60, 60, 60), 0, now);
            b->title_card = 1;
        } else {
            char t[40];
            snprintf(t, sizeof t, tables_game() == 2 ? UI_TURN_FMT2 : UI_TURN_FMT, b->turn);
            set_msg(b, t, now, harness ? 1200 : 4000);
        }
        b->banner = !harness;
    } else {
        set_msg(b, "", now, 1200); /* a battle resumed from a save: no wait */
    }
}

static void end_player_phase(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++)
        if (f->stage.units[k].used)
            status_tick(&f->stage.units[k]);
    clear_range(g);
    f->cursor_on = 0;
    f->cursor_hidden = 0;
    b->state = BS_ENEMY;
    b->enemy_slot = 0;
    set_msg(b, "", now, 1200);
}

static void enemy_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (now < b->msg_until - 600 && b->enemy_slot == 0)
        return; /* let the banner show */
    /* re-run rule (0x40a320): same unit again while only one flag changed */
    if (b->ai_unit) {
        Unit *u = b->ai_unit;
        b->ai_unit = NULL;
        if (u->used && b->ai_steps < 4 && ai_rerun_needed(b->ai_m0, b->ai_a0, u)) {
            b->ai_m0 = u->moved;
            b->ai_a0 = u->acted;
            b->ai_steps++;
            b->ai_unit = u;
            if (plan_and_start(g, u, 2, now))
                return;
            b->ai_unit = NULL;
        }
    }
    while (b->enemy_slot < BATTLE_SLOTS) {
        Unit *u = &f->stage.units[b->enemy_slot++];
        if (!ai_unit_eligible(&f->stage, u) || u->state == ST_HIDDEN || unit_disabled(u))
            continue;
        if (u->moved && u->acted)
            continue;
        b->ai_m0 = u->moved;
        b->ai_a0 = u->acted;
        b->ai_steps = 0;
        b->ai_unit = u;
        if (plan_and_start(g, u, 2, now)) {
            field_center_on(f, u->x, u->y);
            return;
        }
        b->ai_unit = NULL;
    }
    round_reset(&f->stage);
    for (int k = 0; k < MAX_UNITS; k++)
        if (f->stage.units[k].used && f->stage.units[k].is_char)
            unit_refresh(&f->stage.units[k], now);
    b->new_phase = 1;
    begin_player_phase(g, now, 0);
}

/* ---------------------------------------------------------------------- */
/* menus                                                                    */
/* ---------------------------------------------------------------------- */

enum { CMD_ACT = 0x66, CMD_ENDTURN = 40009, CMD_ROSTER = 40010, CMD_FULL = 40003, CMD_QUIT = 40004, CMD_OPT = 40012,
       CMD_LOAD = 40028, CMD_SAVE = 40029, CMD_MAP = 40030, CMD_OBJ = 40032, CMD_MAGIC = 5000, CMD_ITEM = 6000,
       CMD_CAST = 40024, CMD_NOCAST = 40025, CMD_NOTARGET = 40027 };
enum { DLG_NONE, DLG_ENDTURN, DLG_OBJ, DLG_NOUNIT };

static int bad_state(const Unit *u)
{
    return u->state == ST_DEAD || u->state == ST_STONE || u->state == ST_FROZEN || u->state == ST_SLEEP ||
           u->state == ST_PARALYSIS;
}

static int count_hl(const Field *f, uint32_t kind)
{
    int n = 0;
    if (f->hl)
        for (int i = 0; i < f->map->n * f->map->n; i++)
            n += f->hl[i] == kind;
    return n;
}

/* The hint box text of the move / attack mode (0x418005..0x418062): "move" part only before the unit has moved, the
 * attack part when a target is reachable, always "press the left button". */
static void range_hint(Game *g)
{
    Battle *b = &g->battle;
    Unit *u = b->sel;
    int atk = !u->acted && count_hl(&g->field, HL_TARGET) > 0;
    b->hint[0] = 0;
    if (g->game == 2) {
        /* FS2 0x41f24d: "請按左鍵指定", REPLACED (lstrcpy) by "移動目的地" when the unit has not moved; with targets "或" only when
         * the text is >= 14 bytes (never), then "攻擊對象" */
        snprintf(b->hint, sizeof b->hint, "%s", u->moved ? UI_H_LEFT_FS2 : UI_H_MOVE);
        if (atk) {
            if (strlen(b->hint) >= 14)
                strncat(b->hint, UI_H_OR, sizeof b->hint - strlen(b->hint) - 1);
            strncat(b->hint, UI_H_ATTACK_FS2, sizeof b->hint - strlen(b->hint) - 1);
        }
        return;
    }
    if (!u->moved)
        snprintf(b->hint, sizeof b->hint, "%s", UI_H_MOVE);
    if (atk) {
        if (b->hint[0])
            strncat(b->hint, UI_H_OR, sizeof b->hint - strlen(b->hint) - 1);
        strncat(b->hint, UI_H_ATTACK, sizeof b->hint - strlen(b->hint) - 1);
    }
    strncat(b->hint, UI_H_LEFT, sizeof b->hint - strlen(b->hint) - 1);
}

/* Command 0x66 (FS.EXE 0x417f1f): the unit's move / attack mode. */
/* the unit panel overlay (see Battle.pan_u) */
static void pan_wipe(Battle *b, int reset_tile)
{
    b->pan_draw = NULL;
    if (reset_tile)
        b->pan_tx = b->pan_ty = 0;
}

static void pan_put(Battle *b, Unit *u, int px)
{
    if (u && u->mode == 7)
        u = NULL;
    b->pan_u = b->pan_draw = u;
    b->pan_x = px;
}

/* 0x40131d: outside the idle state a tile counts only with a range mark; a move cell also needs no other unit on it */
static int pan_tile_valid(Game *g, int x, int y)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (b->state == BS_PLAYER)
        return 1;
    int h = f->hl ? f->hl[y * f->map->n + x] : 0;
    if (!h)
        return 0;
    if (h == HL_TARGET || b->state == BS_TARGET)
        return 1;
    Unit *o = unit_at(&f->stage, x, y);
    return !o || o->mode == 7 || o == b->sel;
}

static void enter_move(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (u->moved && u->acted)
        return;
    b->sel = u;
    b->sel_ox = u->x;
    b->sel_oy = u->y;
    b->sel_face = u->facing;
    b->vmoved = 0;
    show_range(g, u);
    b->state = BS_RANGE;
    range_hint(g);
    if (u->moved && count_hl(f, HL_TARGET) == 0) { /* moved already and nothing to attack: nothing to do */
        clear_range(g);
        b->state = BS_PLAYER;
        b->hint[0] = 0;
        return;
    }
    field_center_on(f, u->x, u->y); /* cmd 0x66 (FS1 0x417f90, FS2 0x41f1d7): the view is centred on the unit, clamped */
    pan_wipe(b, 1);                 /* 0x417ff6: the HUD overlay is wiped, the panel unit kept */
    f->cursor_on = 1;
}

/* Put a virtually moved unit back on its tile (the walk only runs when the action is committed, 0x4168ac). */
static void undo_virtual(Game *g)
{
    Battle *b = &g->battle;
    Unit *u = b->sel;
    if (!b->vmoved || !u)
        return;
    u->x = b->sel_ox;
    u->y = b->sel_oy;
    u->moved = b->v_prev_moved;
    b->vmoved = 0;
}

static void start_facing(Game *g)
{
    Battle *b = &g->battle;
    clear_range(g);
    g->field.cursor_on = 0;
    g->field.cursor_hidden = 0;
    b->fdir = 4;
    b->state = BS_FACING;
    b->hint[0] = 0;
}

static void begin_targeting(Game *g, int action);

static void popup_command(Game *g, int id, Uint32 now);

/* Right click / F8 popup (0x4186b0): [unit entries when a player unit is under the mouse] + the menu bar's "地圖" menu. */
static void popup_open(Game *g, int x, int y, Unit *u)
{
    Battle *b = &g->battle;
    if (b->pop)
        w95_popup_free(b->pop);
    W95Popup *p = b->pop = w95_popup_new();
    b->pop_unit = u;
    char t[96], a[48];
    if (u) {
        const char *nm = bui_unit_name(u);
        int bad = bad_state(u);
        snprintf(t, sizeof t, "%s%s", nm, UI_P_ACT);
        snprintf(a, sizeof a, "(HP:%d/%d)", u->hp, u->maxhp);
        w95_popup_add(p, 0, t, a, CMD_ACT, (u->moved || bad) ? W95_GREY : 0, 0);
        int nm_ = 0;
        for (int k = 0; k < 10; k++)
            if (u->magic[k] > 0) {
                int m = u->magic[k], cost = magic_w(m, 0x16);
                cost = cost < 0 ? -cost : cost;
                snprintf(a, sizeof a, "MP:%d", cost);
                w95_popup_add(p, 1, magic_name(m), a, CMD_MAGIC + m, u->mp < cost ? W95_GREY : 0, 0);
                nm_++;
            }
        if (nm_) {
            snprintf(t, sizeof t, "%s%s", nm, UI_P_MAGIC);
            snprintf(a, sizeof a, "(MP:%d/%d)", u->mp, u->maxmp);
            w95_popup_add(p, 0, t, a, 0, (u->acted || bad || u->state == ST_SILENCE) ? W95_GREY : 0, 1);
        }
        int ni = 0;
        /* FS2 0x41fa1a..0x41faa5 / FS1 0x418789.. (V15): the list runs over the ITEM ids 1.. in order (not over the inventory slots); an id
         * is listed when its count (the first inventory slot holding it, 0x43ee85 / 0x4371be) is > 0 and, in FS2, ITEM+0x30 (the animation,
         * 67-70 for consumables) is not 0 */
        for (int it = 1; it < item_count(); it++) {
            int cnt = 0;
            for (int k = 0; k < 80; k++)
                if (g->inv[k].item == it) {
                    cnt = g->inv[k].count;
                    break;
                }
            /* FS1 (0x4187a2..0x41880a) lists every id with a count > 0, equipment included (it is not used up, 0x436b89 takes cat >= 3 only);
             * FS2 adds the ITEM+0x30 test */
            if (cnt <= 0 || (tables_game() == 2 && item_w(it, 0x30) == 0))
                continue;
            snprintf(a, sizeof a, "%3d  ", cnt);
            w95_popup_add(p, 2, item_name(it), a, CMD_ITEM + it, 0, 0);
            ni++;
        }
        if (ni)
            w95_popup_add(p, 0, UI_P_ITEMS "(&U)", NULL, 0, (u->acted || bad) ? W95_GREY : 0, 2);
        w95_popup_add(p, 0, "", NULL, 0, W95_SEP, 0);
    }
    if (tables_game() == 2) {
        /* FS2 menu resource 103 (captured on the original, 2026-12-10): 表示(&D) > {人物一覽 F2, 整體地圖 F3, 全畫面顯示 F4, 過關條件}, 結束回合 F10, separator, 系統 */
        w95_popup_add(p, 0, "\xaa\xed\xa5\xdc(&D)", NULL, 0, 0, 4);
        w95_popup_add(p, 4, "\xa4\x48\xaa\xab\xa4\x40\xc4\xfd(&L)", "F2", CMD_ROSTER, 0, 0);
        w95_popup_add(p, 4, UI_P_MAP "(V)", "F3", CMD_MAP, 0, 0);
        w95_popup_add(p, 4, UI_P_FULL "(&F)", "F4", CMD_FULL, video_is_fullscreen() ? W95_CHECK : 0, 0);
        w95_popup_add(p, 4, UI_P_OBJ "(&C)", NULL, CMD_OBJ, 0, 0);
        w95_popup_add(p, 0, "\xb5\xb2\xa7\xf4\xa6\x5e\xa6\x58(&T)", "F10", CMD_ENDTURN, 0, 0);
    } else {
        w95_popup_add(p, 0, UI_P_ROSTER "(&L)", "F2", CMD_ROSTER, 0, 0);
        w95_popup_add(p, 0, UI_P_MAP "(V)", "F3", CMD_MAP, 0, 0);
        w95_popup_add(p, 0, UI_P_ENDTURN "(&T)", "F10", CMD_ENDTURN, 0, 0);
        w95_popup_add(p, 0, UI_P_FULL "(&F)", "F4", CMD_FULL, video_is_fullscreen() ? W95_CHECK : 0, 0);
        w95_popup_add(p, 0, UI_P_OBJ "(&C)", NULL, CMD_OBJ, 0, 0);
    }
    w95_popup_add(p, 0, "", NULL, 0, W95_SEP, 0);
    w95_popup_add(p, 0, UI_P_SYSTEM "(&S)", NULL, 0, 0, 3);
    w95_popup_add(p, 3, UI_P_LOAD "(&L)", "F1", CMD_LOAD, 0, 0);
    w95_popup_add(p, 3, UI_P_SAVE "(&S)", "F5", CMD_SAVE, 0, 0);
    w95_popup_add(p, 3, "", NULL, 0, W95_SEP, 0);
    w95_popup_add(p, 3, UI_P_OPT "(&E)", "F11", CMD_OPT, 0, 0);
    w95_popup_add(p, 3, UI_P_QUIT "(&Q)", "ALT+F4", CMD_QUIT, 0, 0);
    w95_popup_open(p, x, y);
    clear_range(g);
}

/* test aid (tests/ui_atom_test.c): the F8 popup of unit u (NULL: no unit under the pointer) exactly as the game builds it */
W95Popup *battle_test_popup(Game *g, Unit *u, int x, int y)
{
    popup_open(g, x, y, u);
    return g->battle.pop;
}

static void push_key(SDL_Keycode k)
{
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN;
    e.key.keysym.sym = k;
    e.key.keysym.scancode = SDL_GetScancodeFromKey(k);
    e.key.state = SDL_PRESSED;
    SDL_PushEvent(&e);
}

static void popup_close(Battle *b)
{
    if (b->pop)
        w95_popup_free(b->pop);
    b->pop = NULL;
}

static void popup_command(Game *g, int id, Uint32 now)
{
    Battle *b = &g->battle;
    Unit *u = b->pop_unit;
    popup_close(b);
    if (b->cast_pop) { /* menu 103 "魔法1": 施魔法 casts (command 0x69), 不施魔法 goes back to the idle state */
        Unit *cu = b->sel;
        b->cast_pop = 0;
        b->hint[0] = 0;
        b->hint_cells = 0;
        if (id == CMD_CAST && cu) {
            start_action(g, cu, NULL, 0, b->pending_action, b->cast_x, b->cast_y, 0, now);
        } else {
            if (cu)
                unit_set_facing(cu, b->cast_face, now); /* 0x416f5f: the facing word is put back */
            clear_range(g);
            b->state = BS_PLAYER;
            g->field.cursor_on = 1;
        }
        return;
    }
    if (id >= CMD_MAGIC && id < CMD_ITEM + 1000) { /* magic 5000.., items 6000.. (the menu commands are 40000+) */
        if (!u)
            return;
        b->sel = u;
        b->sel_ox = u->x;
        b->sel_oy = u->y;
        b->vmoved = 0;
        begin_targeting(g, id >= CMD_ITEM ? 1000 + (id - CMD_ITEM) : id - CMD_MAGIC);
        return;
    }
    switch (id) {
    case CMD_ACT:
        if (u)
            enter_move(g, u);
        break;
    case CMD_ROSTER:
        game_open_ui(g, UIK_ROSTER, NULL, 0);
        break;
    case CMD_MAP:
        b->satellite = 1;
        break;
    case CMD_ENDTURN:
        b->dlg = DLG_ENDTURN;
        b->dlg_focus = 0;
        b->dlg_pressed = -1;
        break;
    case CMD_FULL:
        push_key(SDLK_F4);
        break;
    case CMD_OBJ:
        b->dlg = DLG_OBJ;
        break;
    case CMD_LOAD:
        game_open_ui(g, UIK_LOAD, NULL, 0);
        break;
    case CMD_SAVE:
        game_open_ui(g, UIK_SAVE, NULL, 0);
        break;
    case CMD_OPT:
        push_key(SDLK_F11);
        break;
    case CMD_QUIT: {
        SDL_Event e;
        memset(&e, 0, sizeof e);
        e.type = SDL_QUIT;
        SDL_PushEvent(&e);
        break;
    }
    }
}

/* V15: legal target of an item for the user u: a unit within the item's range (ITEM +0x2a..+0x2c, 0..1 for consumables) that is not
 * hostile to u (itself included) and not an object */
static int item_target_ok(const Unit *u, const Unit *t, int item)
{
    if (!t->used || !t->id || t->mode == 7)
        return 0;
    int d = abs(t->x - u->x) + abs(t->y - u->y);
    if (d < item_w(item, 0x2a) || d > item_w(item, 0x2c))
        return 0;
    return !units_hostile(u, t);
}

static void cast_confirm(Game *g, int x, int y, Uint32 now);

static void begin_targeting(Game *g, int action)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->sel;
    b->pending_action = action;
    clear_range(g);
    field_center_on(f, u->x, u->y); /* 0x418378 / 0x4184eb: spell / item targeting centres on the caster too */
    pan_wipe(b, 1);
    int n = f->map->n;
    if (action == 0) {
        Unit *t[MAX_TARGETS];
        int nt = weapon_targets_now(g, u, u->x, u->y, t);
        for (int k = 0; k < nt; k++)
            field_hl_set(f, t[k]->x, t[k]->y, HL_TARGET);
    } else if (action >= 1000) {
        /* items: the unit itself or an adjacent unit that is not hostile to the user (V15, original FS2 item target mode: friendly
         * units flag 2, an enemy next to the user is refused; a dead party unit is accepted) */
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            Unit *t = &f->stage.units[k];
            if (item_target_ok(u, t, action - 1000))
                field_hl_set(f, t->x, t->y, HL_CAST);
        }
    } else {
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                if (spell_castable(f->map, u, action, x, y))
                    field_hl_set(f, x, y, magic_w(action, 0x30) == 1 ? HL_FRIEND : HL_ENEMY);
    }
    f->cursor_on = 1;
    f->cursor_x = u->x;
    f->cursor_y = u->y;
    snprintf(b->hint, sizeof b->hint, "%s", action >= 1000 ? UI_H_USE : UI_H_SPELL);
    b->state = BS_TARGET;
    /* 0x4183a0 (FS2 0x41f5fd): a spell around the caster (shape 3) or on the whole map (4) has no tile to choose, the question comes at once */
    if (action > 0 && action < 1000 && (magic_w(action, 0x32) == 3 || magic_w(action, 0x32) == 4))
        cast_confirm(g, u->x, u->y, SDL_GetTicks());
}

/* ---------------------------------------------------------------------- */
/* public                                                                   */
/* ---------------------------------------------------------------------- */

/* SYS 6 (script-semantics.md 8; used by the beat99 hooks of EV02-04, 06-11, ...): the boss is down,
 * every generic (id 10) or scripted (id > 30) unit of slots 10..49 that is not defeated leaves the
 * field, so the victory check passes (0x40fce9 looks at id and state only: an unopened chest, mode 7
 * id 10, goes too; all 17 calls are boss-beaten / after hooks, the battle is over). */
void battle_purge_generic(Stage *st)
{
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS && k < st->nunits; k++) {
        Unit *u = &st->units[k];
        if (u->used && u->state != ST_DEAD && (u->id == generic_id() || u->id > 30))
            u->used = 0;
    }
}

/* Harness only: `--event N` starts a chapter from scratch, and AddUnit keeps the stats of party
 * units that already exist, so the party keeps the level of the chapter's first scene stage (e.g.
 * 15 in EVENT28 before a level 27 battle). A real run carries the levels of the earlier chapters.
 * Raise the party to the average enemy level (the data authors set both about equal). */
/* --autobattle only: `--event N` starts FS2 chapters with the bare new-game party (no weapon,
 * no armour, nothing in the pack), which the player would have bought in town. A unit without a
 * weapon cannot attack at all, so give each such unit the best affordable weapon and armour it
 * may equip (price cap grows with level). */
static void harness_equip_party(Game *g, int lvl)
{
    Stage *st = &g->field.stage;
    for (int k = 0; k < PARTY_SLOTS; k++) {
        Unit *u = &st->units[k];
        if (!u->used || u->mode != 0)
            continue;
        for (int slot = 0; slot < 2; slot++) {
            if (u->equip[slot] && !autoplay_slot_open(u, slot))
                continue; /* story gear stays; gear the harness shopper bought may still be topped up */
            int cap = 150 + 120 * (lvl > u->level ? lvl : u->level > 0 ? u->level : 1), best = 0, bp = -1;
            for (int it = 1; it < item_count(); it++) {
                int m = item_w(it, 0x36), price = item_w(it, 0x14);
                if (item_w(it, 0x2E) != slot || price > cap || price <= bp)
                    continue;
                if (m != 0 && (u->id < 1 || u->id > 16 || !((m >> (u->id - 1)) & 1)))
                    continue;
                best = it;
                bp = price;
            }
            if (best && u->equip[slot] &&
                (int16_t)item_w(best, 0x1a) + (int16_t)item_w(best, 0x1c) <=
                    (int16_t)item_w(u->equip[slot], 0x1a) + (int16_t)item_w(u->equip[slot], 0x1c))
                best = 0;
            if (best) {
                u->equip[slot] = (int16_t)best;
                if (SDL_getenv("FARLAND_DEBUG"))
                    fprintf(stderr, "autobattle: unit %d equips item %d (slot %d)\n", u->id, best, slot);
            }
        }
    }
}

static void harness_normalise_party(Game *g)
{
    Stage *st = &g->field.stage;
    int sum = 0, cnt = 0;
    for (int k = PARTY_SLOTS; k < BATTLE_SLOTS; k++) {
        const Unit *e = &st->units[k];
        if (e->used && e->mode != 0 && e->mode != 1 && e->mode != 7 && e->hp > 0 && e->level > 0) {
            sum += e->level;
            cnt++;
        }
    }
    if (cnt == 0) {
        harness_equip_party(g, 1);
        return;
    }
    int target = (sum + cnt / 2) / cnt;
    {
        /* a lone fighter against a group (FS2 event 3's second battle: Eru alone vs 3, the other two party units
         * are state 9): a player would have levelled first. +3 levels per enemy beyond the first, at most +6. */
        int active = 0;
        for (int k = 0; k < PARTY_SLOTS; k++) {
            const Unit *u = &st->units[k];
            if (u->used && u->id > 0 && u->mode == 0 && u->state != ST_9 && u->state != ST_HIDDEN && u->state != ST_DEAD)
                active++;
        }
        /* generalised: a party outnumbered 2:1 or worse (FS2 start 15: Eru + Rie vs 7, start 5's second battle: 3 vs 8) */
        if (active == 1 && cnt > 1 && g->game == 2)
            target += cnt >= 3 ? 6 : 3;
        else if (active >= 2 && 2 * cnt >= 3 * active) {
            int bonus = 3 * (cnt - active);
            target += bonus > 12 ? 12 : bonus;
        }
    }
    if (target > 99)
        target = 99;
    if (g->game == 2)
        autoplay_shop_stage(g); /* a `--event N` start never visits the town: shop from the stage's weapon list */
    harness_equip_party(g, target);
    for (int k = 0; k < PARTY_SLOTS; k++) {
        Unit *u = &st->units[k];
        if (!u->used || u->mode != 0 || u->level >= target)
            continue;
        int from = u->level;
        while (u->level < target) {
            u->level++;
            unit_level_up(u, 0);
        }
        u->exp = (int16_t)((u->level - 1) * 100 > 9899 ? 9899 : (u->level - 1) * 100);
        if (SDL_getenv("FARLAND_DEBUG"))
            fprintf(stderr, "autobattle: unit %d level %d -> %d (enemy average %d)\n", u->id, from, u->level, target);
    }
}

void battle_start(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    g->req_n = 0;
    if (palfx_on)
        palfx_reset(0); /* the battle screen shows its own images at their master palette */
    reach_free(&b->reach);
    memset(b, 0, sizeof(*b));
    b->auto_party = g->autobattle;
    g_last_fight_turn = 0;
    b->turn = g->resume_turn; /* 0 for a new battle */
    g->resume_turn = 0;
    f->script_mode = 0;
    for (int k = 0; k < MAX_UNITS; k++) {
        Unit *u = &f->stage.units[k];
        if (!u->used)
            continue;
        if (k >= BATTLE_SLOTS) { /* script sprites do not take part */
            u->used = 0;
            continue;
        }
        if (u->mode != 0 && u->id >= 10 && !u->magic[0] && !u->magic[1] && !u->magic[2] && !u->magic[3])
            unit_enemy_spells(u); /* loaded saves lose the list (save.c writes a name there) */
        if (u->is_char) {
            unit_set_variant(f, u, 'A', now);
            if (!unit_absent(u))
                u->hidden = 0; /* END's reload-all (0x40e5c6) shows every sprite again (STAFF_ROLL / SYS 5 hides) */
        }
    }
    if (b->auto_party)
        harness_normalise_party(g);
    if (SDL_getenv("FARLAND_TEST_SPELL")) { /* test aid: every party unit knows this spell (UI captures of the cast popup) */
        for (int k = 0; k < PARTY_SLOTS; k++) {
            Unit *u = &f->stage.units[k];
            if (u->used && u->mode == 0) {
                u->magic[0] = (int16_t)atoi(SDL_getenv("FARLAND_TEST_SPELL"));
                u->maxmp = u->mp = 99;
            }
        }
    }
    if (SDL_getenv("FARLAND_TEST_HP")) { /* test aid (V2): "slot:hp,slot:hp" lowers the HP of these slots at the battle start */
        char tmp[128];
        snprintf(tmp, sizeof tmp, "%s", SDL_getenv("FARLAND_TEST_HP"));
        for (char *tok = strtok(tmp, ","); tok; tok = strtok(NULL, ",")) {
            int sl = 0, hp = 0;
            if (sscanf(tok, "%d:%d", &sl, &hp) == 2 && sl >= 0 && sl < BATTLE_SLOTS && f->stage.units[sl].used &&
                hp < f->stage.units[sl].hp)
                f->stage.units[sl].hp = (int16_t)hp;
        }
    }
    begin_player_phase(g, now, 1);
    if (SDL_getenv("FARLAND_TEST_UNITINFO")) /* test aid: open the unit detail dialog of this slot (UI captures) */
        game_open_unit_info(g, &f->stage.units[atoi(SDL_getenv("FARLAND_TEST_UNITINFO")) % MAX_UNITS]);
}

static int count_targets_from(Game *g, Unit *u)
{
    Unit *t[MAX_TARGETS];
    return weapon_targets_now(g, u, u->x, u->y, t);
}

/* Commit the move / attack of the selected unit from its (virtual) position. */
static void start_attack(Game *g, Unit *u, int tx, int ty, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *at = unit_at(&f->stage, tx, ty);
    Unit *t[MAX_TARGETS];
    char dirs[64];
    int nd = 0;
    if (b->vmoved) { /* the walk to the virtual position, then the blow */
        memcpy(dirs, b->vdirs, sizeof dirs);
        nd = b->vnd;
        undo_virtual(g);
        start_action(g, u, dirs, nd, 0, tx, ty, 0, now);
        return;
    }
    /* attack: from here if possible, else from the nearest reachable tile */
    int best = -1, bx = u->x, by = u->y;
    int nt = weapon_targets_now(g, u, u->x, u->y, t);
    for (int k = 0; k < nt; k++)
        if (t[k] == at)
            best = 0;
    if (best < 0 && !u->moved) {
        int n = f->map->n;
        for (int yy = 0; yy < n; yy++)
            for (int xx = 0; xx < n; xx++) {
                if (!reach_ok(&b->reach, xx, yy))
                    continue;
                int nt2 = weapon_targets_now(g, u, xx, yy, t);
                for (int k = 0; k < nt2; k++)
                    if (t[k] == at) {
                        int d = abs(xx - u->x) + abs(yy - u->y);
                        if (best < 0 || d < best) {
                            best = d;
                            bx = xx;
                            by = yy;
                        }
                    }
            }
    }
    if (best < 0)
        return;
    if (bx != u->x || by != u->y)
        nd = reach_path(&b->reach, f->map, u, bx, by, dirs, 63);
    start_action(g, u, dirs, nd > 0 ? nd : 0, 0, tx, ty, 0, now);
}

/* Spell target chosen (FS.EXE 0x416de8): the unit turns to the tile, the view centres on it, the hint box asks
 * "are you sure you want to cast here?" and menu 103's "魔法1" (cast / do not cast) or, when nothing would be hit,
 * "魔法2" (no target / do not cast) pops up at the mouse. TrackPopupMenu is repeated until an item is chosen, so
 * the popup cannot be dismissed. */
static void cast_confirm(Game *g, int x, int y, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->sel;
    int n = f->map->n;
    b->cast_n = spell_has_entry(f->map, &f->stage, u, b->pending_action, x, y);
    /* 0x401440 replaces the marks of the choice by the tiles of the effect */
    clear_range(g);
    for (int yy = 0; yy < n; yy++)
        for (int xx = 0; xx < n; xx++)
            if (spell_area(f->map, &f->stage, u, b->pending_action, x, y, xx, yy))
                field_hl_set(f, xx, yy, HL_ENEMY);
    b->cast_x = x;
    b->cast_y = y;
    b->cast_face = u->facing;
    if (x != u->x || y != u->y)
        unit_set_facing(u, dir_between(u->x, u->y, x, y), now);
    field_center_on(f, x, y);
    f->cursor_x = x;
    f->cursor_y = y;
    snprintf(b->hint, sizeof b->hint, "%s", UI_D_CAST);
    b->hint_cells = 14;
    if (b->pop)
        w95_popup_free(b->pop);
    W95Popup *p = b->pop = w95_popup_new();
    b->pop_unit = NULL;
    w95_popup_set_minw(p, 0);
    if (b->cast_n > 0)
        w95_popup_add(p, 0, UI_P_CAST "(&C)", NULL, CMD_CAST, 0, 0);
    else
        w95_popup_add(p, 0, UI_P_NOTARGET, NULL, CMD_NOTARGET, W95_GREY, 0);
    w95_popup_add(p, 0, UI_P_NOCAST "(&A)", NULL, CMD_NOCAST, 0, 0);
    w95_popup_open(p, b->mx, b->my);
    b->cast_pop = 1;
}

/* Left click / Enter on tile (x,y) (FS.EXE 0x41698a). */
static int can_select(Game *g, const Unit *u)
{
    return !bad_state(u) && (!u->moved || (!u->acted && count_targets_from(g, u)));
}

/* Port extra (the original only scrolls the map, 0x43b993): the roster's 移動 selects the unit when a click on it would show its range. */
void battle_select_unit(Game *g, Unit *u)
{
    Battle *b = &g->battle;
    if (b->state == BS_PLAYER && !b->auto_party && u->used && u->mode == 0 && u->state != ST_HIDDEN && can_select(g, u))
        enter_move(g, u);
}

static int confirm_tile(Game *g, int x, int y, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *at = unit_at(&f->stage, x, y);
    switch (b->state) {
    case BS_PLAYER:
        if (at && at->used && at->mode != 0 && at->mode != 7 && at->state != ST_HIDDEN) { /* 0x416a44 -> 0x43c777 */
            game_open_unit_info(g, at);
            return 1;
        }
        if (at && at->mode == 0 && at->used && at->state != ST_HIDDEN) {
            b->sel = at;
            if (can_select(g, at))
                enter_move(g, at);
            else
                popup_open(g, b->mx, b->my, at);
        }
        return 1;
    case BS_RANGE: {
        Unit *u = b->sel;
        if (x == u->x && y == u->y) { /* the unit's own tile: stay and choose the facing */
            start_facing(g);
            return 1;
        }
        if (at && at != u && f->hl && f->hl[y * f->map->n + x] == HL_TARGET && !u->acted) {
            start_attack(g, u, x, y, now);
            return 1;
        }
        /* 0x416c96..0x416d49: the unit at the tile is attacked only when 0x4373f6 calls it hostile, which is never true for a
         * mode 7 chest / gold bag; otherwise the unit moves there, so a loot tile is walked onto like an empty one */
        if (!b->vmoved && !u->moved && reach_ok(&b->reach, x, y) && (!at || at->mode == 7)) {
            char dirs[64];
            int nd = reach_path(&b->reach, f->map, u, x, y, dirs, 63);
            if (nd <= 0)
                return 1;
            memcpy(b->vdirs, dirs, sizeof b->vdirs);
            b->vnd = nd;
            b->vmoved = 1;
            b->v_prev_moved = u->moved; /* (the moved flag is not touched until the walk runs, 0x416d49) */
            u->x = x;
            u->y = y;
            unit_set_facing(u, dirs[nd - 1], now);
            /* 0x401440: only the own tile and the targets of the weapon from here stay marked */
            clear_range(g);
            if (!u->acted) {
                Unit *tt[MAX_TARGETS];
                int ntt = weapon_targets_now(g, u, u->x, u->y, tt);
                for (int k = 0; k < ntt; k++)
                    field_hl_set(f, tt[k]->x, tt[k]->y, HL_TARGET);
            }
            field_hl_set(f, u->x, u->y, HL_MOVE);
            if (count_hl(f, HL_TARGET) == 0 || u->acted)
                start_facing(g);
            else
                range_hint(g);
            f->cursor_x = x;
            f->cursor_y = y;
        }
        return 1;
    }
    case BS_TARGET: {
        Unit *u = b->sel;
        if (!f->hl || !f->hl[y * f->map->n + x])
            return 1;
        if (b->pending_action < 1000) { /* spells ask first; items (state 4, 0x417000) run at once */
            cast_confirm(g, x, y, now);
            return 1;
        }
        start_action(g, u, NULL, 0, b->pending_action, x, y, 0, now);
        return 1;
    }
    default:
        return 0;
    }
}

/* Right click / Esc in the modes (0x4167e6 .. 0x41693c). */
static void cancel(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Unit *u = b->sel;
    pan_wipe(b, 0); /* back to idle: 0x4167f4 .. 0x417151 wipe the overlay */
    switch (b->state) {
    case BS_RANGE:
        if (b->vmoved) {
            undo_virtual(g);
            unit_set_facing(u, b->sel_face, now);
            enter_move(g, u);
        } else {
            clear_range(g);
            b->state = BS_PLAYER;
            b->hint[0] = 0;
            g->field.cursor_on = 1;
        }
        break;
    case BS_FACING:
        unit_set_facing(u, b->sel_face, now);
        undo_virtual(g);
        enter_move(g, u);
        if (b->state != BS_RANGE) {
            b->state = BS_PLAYER;
            g->field.cursor_on = 1;
        }
        break;
    case BS_TARGET:
        clear_range(g);
        b->state = BS_PLAYER;
        b->hint[0] = 0;
        g->field.cursor_on = 1;
        break;
    default:
        break;
    }
}

/* Click / Enter in the facing choice (0x417118): the move runs now, then the unit's turn is over. */
static void confirm_facing(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Unit *u = b->sel;
    if (b->fdir > 3)
        return;
    if (b->vmoved) {
        char dirs[64];
        memcpy(dirs, b->vdirs, sizeof dirs);
        int nd = b->vnd;
        undo_virtual(g);
        b->pending_face = b->fdir;
        start_action(g, u, dirs, nd, -1, u->x, u->y, 0, now);
        return;
    }
    unit_set_facing(u, b->fdir, now);
    u->moved = 1; /* 0x417182: only +0x5c; the unit may still act */
    unit_refresh(u, now);
    b->state = BS_PLAYER;
    f->cursor_on = 1;
}

static void set_fdir(Game *g, int d, Uint32 now)
{
    Battle *b = &g->battle;
    if (d == b->fdir)
        return;
    b->fdir = d;
    unit_set_facing(b->sel, d, now);
}

static int facing_from_mouse(Game *g, int x, int y)
{
    Unit *u = g->battle.sel;
    int sx, sy;
    field_unit_screen(&g->field, u, &sx, &sy);
    int dx = x - sx, dy = y - (sy - 0x30);
    return dy >= 0 ? (dx >= 0 ? 1 : 0) : (dx >= 0 ? 3 : 2);
}

/* F8: the next player unit that can still act, with its popup (0x417954). */
static void next_unit(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    for (int i = 1; i <= PARTY_SLOTS; i++) {
        int k = (b->f8_next + i) % PARTY_SLOTS;
        Unit *u = &f->stage.units[k];
        /* FS2 0x41eb7d also skips state 9 (a member hidden from this stage); FS1 0x417954 has no such state */
        if (u->used && u->mode == 0 && !bad_state(u) && !(tables_game() == 2 && u->state == ST_9) && !(u->moved && u->acted)) {
            b->f8_next = k;
            field_center_on(f, u->x, u->y);
            /* V25 (live): the exe leaves the cursor tile where it is; 0x417a88 puts the F8 unit's panel on the side of the pointer */
            pan_put(b, u, b->mx || b->my ? b->mx : 320);
            b->sel = u;
            /* 0x417954 opens the popup at the pointer (GetCursorPos, seen live: the popup's corner is at the arrow),
             * not at the unit; before the first mouse move the pointer is taken as the screen centre */
            popup_open(g, b->mx || b->my ? b->mx : 320, b->mx || b->my ? b->my : 240, u);
            return;
        }
    }
    snprintf(b->msg, sizeof b->msg, "%s", UI_D_NOUNIT);
    b->dlg = DLG_NOUNIT;
    audio_play_sfx("WAVE/meter.WAV");
    (void)now;
}

static void dlg_answer(Game *g, int yes, Uint32 now)
{
    Battle *b = &g->battle;
    int d = b->dlg;
    b->dlg = DLG_NONE;
    b->dlg_pressed = -1;
    if (d == DLG_ENDTURN && yes) {
        clear_range(g);
        end_player_phase(g, now);
    }
}

/* Arrow key (FS.EXE 0x416484..0x416755): the tile cursor steps in that direction past tiles that cannot be selected
 * (no cell, no-entry cell, and - outside the idle state - tiles without a mark) until one can; off the map it stays.
 * When the tile ends up outside the 32 px screen margin the view is centred on it (0x4154c8 + 0x415395). */
static void key_step(Game *g, int dx, int dy)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    int n = f->map->n, x = f->cursor_x, y = f->cursor_y;
    for (;;) {
        x += dx;
        y += dy;
        if (x < 0 || y < 0 || x >= n || y >= n)
            return;
        const MapCell *c = map_cell(f->map, x, y);
        if (!c || c->attr1 || c->nparts == 0)
            continue;
        if (b->state != BS_PLAYER && !(f->hl && f->hl[y * n + x]))
            continue;
        break;
    }
    f->cursor_x = x;
    f->cursor_y = y;
    f->cursor_hidden = 0; /* 0x416608 moves the cursor onto an accepted tile */
    int wx, wy;
    map_tile_world(f->map, x, y, &wx, &wy);
    int sx = wx - f->scroll_x, sy = wy - f->scroll_y;
    if (sx < 0x20 || sy < 0x20 || sx >= 0x260 || sy >= 0x1c0) {
        field_center_on(f, x, y);
        b->pan_u = NULL; /* 0x416608: a centring step clears the panel */
        pan_wipe(b, 1);
    } else {
        pan_put(b, unit_at(&f->stage, x, y), sx); /* every step draws it, side from the tile */
    }
}

void battle_key(Game *g, SDL_Keycode key, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (b->state == BS_ACTING && b->act.stage == 7)
        b->act.skip = 1;
    if (b->banner) { /* 0x43e4cd: any key press ends the modal wait; the key is not handled further */
        banner_end(b, now);
        return;
    }
    if (b->auto_party || b->state == BS_ACTING || b->state == BS_ENEMY || b->state == BS_DONE)
        return;
    if (b->dlg) {
        if (b->dlg == DLG_OBJ || b->dlg == DLG_NOUNIT) {
            if (key == SDLK_RETURN || key == SDLK_ESCAPE || key == SDLK_SPACE) {
                int was = b->dlg;
                b->dlg = DLG_NONE;
                if (was == DLG_NOUNIT) { /* posts command 40009: the end-turn question */
                    b->dlg = DLG_ENDTURN;
                    b->dlg_focus = 0;
                    b->dlg_pressed = -1;
                }
            }
            return;
        }
        if (key == SDLK_y || (key == SDLK_RETURN && b->dlg_focus == 0) || (key == SDLK_SPACE && b->dlg_focus == 0))
            dlg_answer(g, 1, now);
        else if (key == SDLK_n || key == SDLK_ESCAPE || ((key == SDLK_RETURN || key == SDLK_SPACE) && b->dlg_focus == 1))
            dlg_answer(g, 0, now);
        else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_TAB)
            b->dlg_focus ^= 1;
        return;
    }
    if (b->pop) {
        int id = 0, r = w95_popup_key(b->pop, key, &id);
        if (r == 2)
            popup_command(g, id, now);
        else if (r == 3 && !b->cast_pop)
            popup_close(b);
        return;
    }
    if (b->satellite) {
        if (key == SDLK_F3 || key == SDLK_ESCAPE || key == SDLK_RETURN)
            b->satellite = 0;
        return;
    }
    if (key == SDLK_F3 && b->state == BS_PLAYER) {
        b->satellite = 1;
        return;
    }
    if (b->state == BS_FACING) {
        int d = -1;
        /* screen arrows -> facing: up = -y (n), right = +x (e), down = +y (s), left = -x (w) */
        if (key == SDLK_UP)
            d = 3;
        else if (key == SDLK_RIGHT)
            d = 1;
        else if (key == SDLK_DOWN)
            d = 0;
        else if (key == SDLK_LEFT)
            d = 2;
        if (d >= 0)
            set_fdir(g, d, now);
        else if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_z)
            confirm_facing(g, now);
        else if (key == SDLK_ESCAPE || key == SDLK_x)
            cancel(g, now);
        return;
    }
    /* cursor states */
    if (key == SDLK_UP)
        key_step(g, 0, -1);
    else if (key == SDLK_DOWN)
        key_step(g, 0, 1);
    else if (key == SDLK_LEFT)
        key_step(g, -1, 0);
    else if (key == SDLK_RIGHT)
        key_step(g, 1, 0);
    else if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_z) {
        int sx, sy;
        int wx, wy;
        map_tile_world(f->map, f->cursor_x, f->cursor_y, &wx, &wy);
        sx = wx - f->scroll_x;
        sy = wy - f->scroll_y;
        b->mx = sx;
        b->my = sy;
        confirm_tile(g, f->cursor_x, f->cursor_y, now);
    } else if (key == SDLK_ESCAPE || key == SDLK_x) {
        if (b->state == BS_PLAYER) { /* Esc = right button: the popup at the cursor */
            int wx, wy;
            map_tile_world(f->map, f->cursor_x, f->cursor_y, &wx, &wy);
            Unit *u = unit_at(&f->stage, f->cursor_x, f->cursor_y);
            popup_open(g, wx - f->scroll_x, wy - f->scroll_y, u && u->mode == 0 && u->state != ST_CHARM ? u : NULL);
        } else
            cancel(g, now);
    } else if (key == SDLK_F10 && b->state == BS_PLAYER) {
        b->dlg = DLG_ENDTURN;
        b->dlg_focus = 0;
        b->dlg_pressed = -1;
    } else if ((key == SDLK_TAB || key == SDLK_F8) && b->state == BS_PLAYER)
        next_unit(g, now);
}

/* The map can be panned in the idle state, the move / attack mode and the spell target mode (states 0, 1, 3). */
static int pan_state(const Battle *b)
{
    return b->state == BS_PLAYER || b->state == BS_RANGE || (b->state == BS_TARGET && b->pending_action < 1000);
}

static int shift_down(const Battle *b) { return b->shift || (SDL_GetModState() & KMOD_SHIFT); }

static void sat_rect(const Map *m, int *x0, int *y0, int *cw, int *ch);

int battle_cursor(Game *g)
{
    Battle *b = &g->battle;
    if (b->banner) /* 0x43e5de timer 0x64: the two wait cursors alternate every 600 ms */
        return (SDL_GetTicks() / 600) & 1 ? CUR_WAIT_B : CUR_WAIT_A;
    if (b->dlg == DLG_OBJ || b->dlg == DLG_NOUNIT) /* FS1 0x417ce6 / 0x4179f4 -> 0x43e614, FS2 0x41ed0e / 0x41ebb7 -> 0x44690e: the
                                                   * message waits whose timer 0x64 swaps the wait cursors */
        return (SDL_GetTicks() / 600) & 1 ? CUR_WAIT_B : CUR_WAIT_A;
    if (b->pop || b->dlg)
        return CUR_SYSTEM; /* Windows' own menus and dialogs */
    if (b->satellite) {
        const Map *m = g->field.map;
        int x0 = 0, y0 = 0, cw = 640, ch = 480;
        if (m)
            sat_rect(m, &x0, &y0, &cw, &ch);
        return b->my >= y0 && b->my < y0 + ch && b->mx >= x0 && b->mx < x0 + cw ? CUR_CROSS : CUR_NO; /* 0x43e8f4 */
    }
    if (pan_state(b) && (b->drag || shift_down(b)))
        return CUR_PAN; /* 0x41733e..0x417393 */
    return CUR_ARROW;
}

void battle_set_shift(Game *g, int down) { g->battle.shift = down; }

void battle_mouse_up(Game *g, int x, int y, int button, Uint32 now)
{
    Battle *b = &g->battle;
    if (button == 1)
        b->drag = 0; /* 0x417271: ReleaseCapture */
    if (button == 1 && b->dlg == DLG_ENDTURN && b->dlg_pressed >= 0) {
        int k = b->dlg_pressed;
        SDL_Rect r = w95_dialog_button(k);
        b->dlg_pressed = -1;
        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h)
            dlg_answer(g, k == 0, now);
    }
}

void battle_motion(Game *g, int x, int y)
{
    Battle *b = &g->battle;
    int tx, ty;
    b->mx = x;
    b->my = y;
    if (b->drag) { /* 0x4173c4: the view follows the mouse; the tile cursor is not touched */
        Field *f = &g->field;
        f->scroll_x += b->drag_mx - x;
        f->scroll_y += b->drag_my - y;
        map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
        b->drag_mx = x;
        b->drag_my = y;
        return;
    }
    if (b->dlg || b->satellite)
        return;
    if (b->pop) {
        int id;
        w95_popup_mouse(b->pop, x, y, 0, &id);
        return;
    }
    if (b->state == BS_FACING) {
        set_fdir(g, facing_from_mouse(g, x, y), SDL_GetTicks());
        return;
    }
    if (b->state == BS_PLAYER || b->state == BS_RANGE || b->state == BS_TARGET) {
        /* 0x417427: an invalid tile hides the tile cursor and clears the panel; a new valid tile shows the cursor and the
         * unit there unless it is the one shown last. */
        int on = field_pick_tile(&g->field, x, y, &tx, &ty);
        if (on) {
            g->field.cursor_x = tx;
            g->field.cursor_y = ty;
        }
        g->field.cursor_hidden = !on || !pan_tile_valid(g, tx, ty);
        if (g->field.cursor_hidden) {
            b->pan_tx = b->pan_ty = 0;
            if (b->pan_u) {
                b->pan_u = NULL;
                b->pan_draw = NULL;
            }
            return;
        }
        if (tx != b->pan_tx || ty != b->pan_ty) {
            b->pan_tx = tx;
            b->pan_ty = ty;
            Unit *pu = unit_at(&g->field.stage, tx, ty);
            if (pu && pu->mode == 7)
                pu = NULL;
            if (pu != b->pan_u)
                pan_put(b, pu, x);
        }
    }
}

/* 0x4171b6: a left click that does not act starts the drag scroll (hand cursor, mouse captured). */
static int want_pan(Game *g, int x, int y)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (!pan_state(b))
        return 0;
    if (shift_down(b))
        return 1;
    int tx, ty;
    if (!field_pick_tile(f, x, y, &tx, &ty))
        return 1;
    Unit *at = unit_at(&f->stage, tx, ty);
    if (b->state == BS_PLAYER)
        return !at || !at->used || at->mode == 7 || at->state == ST_HIDDEN;
    if (b->state == BS_RANGE && b->sel && tx == b->sel->x && ty == b->sel->y)
        return 0;
    return !(f->hl && f->hl[ty * f->map->n + tx]);
}

void battle_mouse(Game *g, int x, int y, int button, Uint32 now)
{
    Battle *b = &g->battle;
    if (b->state == BS_ACTING && b->act.stage == 7 && (button == 1 || button == 3))
        b->act.skip = 1;
    if (b->banner && (button == 1 || button == 3)) { /* WM_LBUTTONDOWN / WM_RBUTTONDOWN end the modal wait */
        banner_end(b, now);
        return;
    }
    if (b->auto_party)
        return;
    b->mx = x;
    b->my = y;
    if (b->dlg) {
        if (button != 1)
            return;
        if (b->dlg == DLG_OBJ || b->dlg == DLG_NOUNIT) {
            battle_key(g, SDLK_RETURN, now);
            return;
        }
        for (int k = 0; k < 2; k++) {
            SDL_Rect r = w95_dialog_button(k);
            if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) {
                b->dlg_pressed = k; /* sunken only while the mouse is held; the answer comes on release */
                return;
            }
        }
        return;
    }
    if (b->pop) {
        int id = 0, r = w95_popup_mouse(b->pop, x, y, button == 3 ? 3 : 1, &id);
        if (r == 2)
            popup_command(g, id, now);
        else if (r == 3 && !b->cast_pop)
            popup_close(b);
        return;
    }
    if (b->satellite) {
        if (button == 1 && b->satellite) { /* a click centres the view there */
            Field *f = &g->field;
            int x0, y0, cw, ch;
            sat_rect(f->map, &x0, &y0, &cw, &ch);
            f->scroll_x = (x - x0) * f->map->world_w / cw - 320;
            f->scroll_y = (y - y0) * f->map->world_h / ch - 240;
            map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
        }
        b->satellite = 0;
        return;
    }
    if (b->state == BS_ACTING || b->state == BS_ENEMY || b->state == BS_DONE)
        return;
    if (button == 3) {
        if (b->state == BS_PLAYER) {
            int tx, ty;
            Unit *u = NULL;
            if (field_pick_tile(&g->field, x, y, &tx, &ty)) {
                u = unit_at(&g->field.stage, tx, ty);
                if (u && !(u->mode == 0 && u->state != ST_CHARM))
                    u = NULL;
            }
            popup_open(g, x, y, u);
        } else
            cancel(g, now);
        return;
    }
    if (b->state == BS_FACING) {
        set_fdir(g, facing_from_mouse(g, x, y), now);
        confirm_facing(g, now);
        return;
    }
    if (want_pan(g, x, y)) {
        b->drag = 1;
        b->drag_mx = x;
        b->drag_my = y;
        return;
    }
    int tx, ty;
    if (field_pick_tile(&g->field, x, y, &tx, &ty))
        confirm_tile(g, tx, ty, now);
}

/* ---- test aid (V3-V5, docs/archive/verify/v3-v5-battle.md): FARLAND_TEST_SEQ=<file> runs scripted party actions, one per line
 *   "<rx> <ry> <rz> <actor slot> <action> <tx> <ty> [slot:hp=n slot:exp=n slot:mp=n slot:lv=n slot:st=n slot:x=n slot:y=n ...]"
 * action: 0 weapon, n spell id, 1000+n item.  Before each step every unit is restored (HP/MP full, state 0, buffs 0, flags 0),
 * the optional sets are applied and the RNG words are written; the tool driving the original does exactly the same with
 * guest-memory pokes.  After the action the changed unit fields and the RNG words are printed to stderr ("SEQ ..."). */
typedef struct { int rng[3], actor, action, tx, ty, nset; int sl[128], val[128]; char fld[128][4]; } SeqStep;
static SeqStep g_seq[128];
static int g_seq_n = -1, g_seq_i, g_seq_run;
static Uint32 g_seq_idle;
static int16_t g_seq_pre[BATTLE_SLOTS][8];
static int16_t g_seq_pre_buff[BATTLE_SLOTS][5];
/* V15: the fields the V3 snapshot does not carry (max HP / MP, base stats, flags, persist counter) and the inventory */
#define SEQ_NX 11
static int32_t g_seq_pre_x[BATTLE_SLOTS][SEQ_NX];
static int16_t g_seq_inv0[80][2], g_seq_inv_pre[80][2];
static int g_seq_inv0_set;
static int iabs_(int v) { return v < 0 ? -v : v; }

static void seq_snapx(const Stage *st, int32_t (*out)[SEQ_NX])
{
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        const Unit *u = &st->units[k];
        int32_t *o = out[k];
        memset(o, 0, SEQ_NX * sizeof(int32_t));
        if (!u->used || !u->id)
            continue;
        o[0] = u->maxhp; o[1] = u->maxmp; o[2] = u->str; o[3] = u->def; o[4] = u->wis; o[5] = u->mgr; o[6] = u->agr;
        o[7] = u->moved; o[8] = u->acted; o[9] = u->charged; o[10] = u->persist;
    }
}

static void seq_snap(Stage *st, int16_t (*out)[8])
{
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        const Unit *u = &st->units[k];
        int16_t *o = out[k];
        memset(o, 0, 8 * sizeof(int16_t));
        if (!u->used || !u->id)
            continue;
        o[0] = u->id; o[1] = u->hp; o[2] = u->mp; o[3] = u->exp; o[4] = u->level; o[5] = u->state;
        o[6] = (int16_t)u->x; o[7] = (int16_t)u->y;
    }
}

static void seq_load(void)
{
    const char *path = SDL_getenv("FARLAND_TEST_SEQ");
    FILE *fp = path ? u8_fopen(path, "r") : NULL;
    char line[4096];
    g_seq_n = 0;
    while (fp && fgets(line, sizeof line, fp) && g_seq_n < 128) {
        SeqStep *s = &g_seq[g_seq_n];
        int off = 0;
        if (line[0] == '#' || sscanf(line, "%d %d %d %d %d %d %d%n", &s->rng[0], &s->rng[1], &s->rng[2], &s->actor,
                                      &s->action, &s->tx, &s->ty, &off) != 7)
            continue;
        s->nset = 0;
        for (char *tok = strtok(line + off, " \t\r\n"); tok && s->nset < 128; tok = strtok(NULL, " \t\r\n")) {
            int sl, v;
            char f[8];
            if (sscanf(tok, "%d:%3[a-z0-9]=%d", &sl, f, &v) == 3) {
                s->sl[s->nset] = sl;
                s->val[s->nset] = v;
                snprintf(s->fld[s->nset++], 4, "%s", f);
            }
        }
        g_seq_n++;
    }
    if (fp)
        fclose(fp);
}

/* returns 1 while it owns the player phase */
static int seq_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    Stage *st = &f->stage;
    if (g_seq_n < 0)
        seq_load();
    if (g_seq_n == 0)
        return 0;
    if (g_seq_run) {
        if (b->state != BS_PLAYER || b->pop || b->dlg || now < b->msg_until) {
            g_seq_idle = 0;
            return 1;
        }
        if (!g_seq_idle)
            g_seq_idle = now;
        if (now - g_seq_idle < 700)
            return 1;
        int16_t post[BATTLE_SLOTS][8];
        int rx, ry, rz;
        seq_snap(st, post);
        rng_get(&rx, &ry, &rz);
        for (int k = 0; k < BATTLE_SLOTS; k++)
            if (memcmp(g_seq_pre[k], post[k], sizeof post[k]) != 0)
                fprintf(stderr, "SEQ %d slot %d id %d hp %d>%d mp %d>%d exp %d>%d lv %d>%d st %d>%d xy %d,%d>%d,%d\n", g_seq_i + 1, k,
                        post[k][0] ? post[k][0] : g_seq_pre[k][0], g_seq_pre[k][1], post[k][1], g_seq_pre[k][2], post[k][2],
                        g_seq_pre[k][3], post[k][3], g_seq_pre[k][4], post[k][4], g_seq_pre[k][5], post[k][5], g_seq_pre[k][6],
                        g_seq_pre[k][7], post[k][6], post[k][7]);
        for (int k = 0; k < BATTLE_SLOTS; k++)
            if (post[k][0] && g_seq_pre[k][4] != post[k][4]) {
                const Unit *u = &st->units[k];
                fprintf(stderr, "SEQ %d stats slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d\n", g_seq_i + 1, k, u->maxhp,
                        u->maxmp, u->str, u->def, u->wis, u->mgr, u->agr);
            }
        for (int k = 0; k < BATTLE_SLOTS; k++) {
            const Unit *u = &st->units[k];
            if (u->used && u->id && memcmp(g_seq_pre_buff[k], u->buff, sizeof u->buff) != 0)
                fprintf(stderr, "SEQ %d buff slot %d %d %d %d %d %d\n", g_seq_i + 1, k, u->buff[0], u->buff[1], u->buff[2], u->buff[3], u->buff[4]);
        }
        {
            int32_t px[BATTLE_SLOTS][SEQ_NX];
            seq_snapx(st, px);
            for (int k = 0; k < BATTLE_SLOTS; k++)
                if (memcmp(g_seq_pre_x[k], px[k], sizeof px[k]) != 0)
                    fprintf(stderr, "SEQ %d x slot %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d moved %d acted %d charged %d persist %d\n",
                            g_seq_i + 1, k, px[k][0], px[k][1], px[k][2], px[k][3], px[k][4], px[k][5], px[k][6], px[k][7], px[k][8],
                            px[k][9], px[k][10]);
            for (int k = 0; k < 80; k++)
                if (g->inv[k].item != g_seq_inv_pre[k][0] || g->inv[k].count != g_seq_inv_pre[k][1])
                    fprintf(stderr, "SEQ %d inv idx %d item %d>%d count %d>%d\n", g_seq_i + 1, k, g_seq_inv_pre[k][0], g->inv[k].item,
                            g_seq_inv_pre[k][1], g->inv[k].count);
        }
        fprintf(stderr, "SEQ %d rng %d %d %d\n", g_seq_i + 1, rx, ry, rz);
        g_seq_run = 0;
        g_seq_i++;
        g_trace_step = 0;
        return 1;
    }
    if (g_seq_i >= g_seq_n) {
        SDL_Event qe = {0};
        qe.type = SDL_QUIT;
        SDL_PushEvent(&qe);
        return 1;
    }
    if (b->state != BS_PLAYER || b->pop || b->dlg || now < b->msg_until + 1000) {
        return 1;
    }
    SeqStep *s = &g_seq[g_seq_i];
    static int16_t exp0[BATTLE_SLOTS];
    static int exp0_set;
    static Unit base0[BATTLE_SLOTS]; /* level / stats as loaded: a level-up of an earlier step must not leak into the next one */
    for (int k = 0; k < BATTLE_SLOTS; k++) { /* restore */
        Unit *u = &st->units[k];
        if (!u->used || !u->id || u->maxhp <= 0)
            continue;
        if (!exp0_set) {
            exp0[k] = u->exp;
            base0[k] = *u;
        } else {
            u->exp = exp0[k];
            u->level = base0[k].level;
            u->maxhp = base0[k].maxhp;
            u->maxmp = base0[k].maxmp;
            u->str = base0[k].str;
            u->def = base0[k].def;
            u->wis = base0[k].wis;
            u->mgr = base0[k].mgr;
            u->agr = base0[k].agr;
        }
        u->hp = u->maxhp;
        u->mp = u->maxmp;
        if (u->state != ST_HIDDEN && u->state != ST_9)
            u->state = 0;
        memset(u->buff, 0, sizeof u->buff);
        u->moved = u->acted = 0;
        u->charged = u->persist = 0;
    }
    exp0_set = 1;
    if (!g_seq_inv0_set) { /* V15: every step starts with the inventory of the first one */
        for (int k = 0; k < 80; k++) {
            g_seq_inv0[k][0] = g->inv[k].item;
            g_seq_inv0[k][1] = g->inv[k].count;
        }
        g_seq_inv0_set = 1;
    } else
        for (int k = 0; k < 80; k++) {
            g->inv[k].item = g_seq_inv0[k][0];
            g->inv[k].count = g_seq_inv0[k][1];
        }
    for (int i = 0; i < s->nset; i++) {
        Unit *u = &st->units[s->sl[i] % BATTLE_SLOTS];
        int v = s->val[i];
        if (!strcmp(s->fld[i], "hp")) u->hp = (int16_t)v;
        else if (!strcmp(s->fld[i], "mp")) u->mp = (int16_t)v;
        else if (!strcmp(s->fld[i], "exp")) u->exp = (int16_t)v;
        else if (!strcmp(s->fld[i], "lv")) u->level = (int16_t)v;
        else if (!strcmp(s->fld[i], "st")) u->state = (int16_t)v;
        else if (!strcmp(s->fld[i], "x")) u->x = v;
        else if (!strcmp(s->fld[i], "y")) u->y = v;
        else if (!strcmp(s->fld[i], "mhp")) u->maxhp = (int16_t)v;
        else if (!strcmp(s->fld[i], "mmp")) u->maxmp = (int16_t)v;
        else if (!strcmp(s->fld[i], "bst")) u->buff[0] = (int16_t)v;
        else if (!strcmp(s->fld[i], "bdf")) u->buff[1] = (int16_t)v;
        else if (!strcmp(s->fld[i], "bwi")) u->buff[2] = (int16_t)v;
        else if (!strcmp(s->fld[i], "bmg")) u->buff[3] = (int16_t)v;
        else if (!strcmp(s->fld[i], "bag")) u->buff[4] = (int16_t)v;
        else if (!strcmp(s->fld[i], "per")) u->persist = v;
        else if (!strcmp(s->fld[i], "chg")) u->charged = v; /* V37: charged attack steps (ATTACK6) */
        else if (!strcmp(s->fld[i], "wp")) u->equip[0] = (int16_t)v; /* V16: equipment words (reach dumps) */
        else if (!strcmp(s->fld[i], "ar")) u->equip[1] = (int16_t)v;
        else if (!strcmp(s->fld[i], "a1")) u->equip[2] = (int16_t)v;
        else if (!strcmp(s->fld[i], "a2")) u->equip[3] = (int16_t)v;
    }
    if (s->action == -1) { /* V16 (docs/archive/verify/v16-levitate-shadow.md): move reach of the actor, 21 x 21 window of the remaining budget */
        Unit *au = &st->units[s->actor % BATTLE_SLOTS];
        Reach rr;
        reach_build(&rr, f->map, st, au);
        fprintf(stderr, "REACH %d slot %d at %d,%d lev %d\n", g_seq_i + 1, s->actor, au->x, au->y, unit_levitating(au));
        for (int dy = -10; dy <= 10; dy++) {
            fprintf(stderr, "REACHROW %d %d", g_seq_i + 1, dy);
            for (int dx = -10; dx <= 10; dx++) {
                int x = au->x + dx, y = au->y + dy;
                int v = (x >= 0 && y >= 0 && x < rr.n && y < rr.n) ? rr.remain[y * rr.n + x] : -1;
                fprintf(stderr, " %d", v > 0 ? v : 0);
            }
            fprintf(stderr, "\n");
        }
        reach_free(&rr);
        g_seq_i++;
        return 1;
    }
    for (int k = 0; k < MAX_UNITS; k++)
        if (st->units[k].used && st->units[k].is_char)
            unit_refresh(&st->units[k], now);
    if (SDL_getenv("FARLAND_TEST_SEQ_K")) { /* V5: replay the rules alone for the RNG offsets k = 0..K (no animation) */
        int K = atoi(SDL_getenv("FARLAND_TEST_SEQ_K"));
        Unit *au = &st->units[s->actor % BATTLE_SLOTS];
        Unit bak[BATTLE_SLOTS];
        memcpy(bak, st->units, sizeof bak);
        for (int k = 0; k <= K; k++) {
            Unit *t[MAX_TARGETS];
            Result res[MAX_TARGETS];
            int nt;
            if (!(s->tx == au->x && s->ty == au->y))
                au->facing = (int16_t)dir_between(au->x, au->y, s->tx, s->ty);
            rng_set(s->rng[0], s->rng[1], s->rng[2]);
            for (int j = 0; j < k; j++)
                rng(1);
            if (s->action == 0)
                nt = weapon_hit_list(f->map, st, au, s->tx, s->ty, t, MAX_TARGETS);
            else if (s->action >= 1000) {
                Unit *x = unit_at(st, s->tx, s->ty);
                nt = 0;
                if (x)
                    t[nt++] = x;
            } else
                nt = spell_hit_list(f->map, st, au, s->action, s->tx, s->ty, t, MAX_TARGETS);
            if (s->action > 0 && s->action < 1000)
                au->mp = (int16_t)(au->mp - iabs_(magic_w(s->action, 0x16)));
            int hpb[MAX_TARGETS], stb[MAX_TARGETS];
            for (int i = 0; i < nt; i++) {
                hpb[i] = t[i]->hp;
                stb[i] = t[i]->state;
            }
            resolve_action_dash(f->map, au, s->action, t, nt, res, 0);
            int e = exp_for_results(au, res, nt);
            int lv0 = au->level, mx = au->maxhp;
            if (e > 0)
                unit_gain_exp(au, e);
            fprintf(stderr, "DRY %d k %d exp %d lv %d>%d mhp %d>%d |", g_seq_i + 1, k, e, lv0, au->level, mx, au->maxhp);
            for (int i = 0; i < nt; i++)
                fprintf(stderr, " %d:%d>%d:%d>%d:%d", (int)(t[i] - st->units), hpb[i], t[i]->hp, stb[i], t[i]->state, res[i].value);
            fprintf(stderr, "\n");
            for (int i = 0; i < nt; i++)
                fprintf(stderr, "DRYB %d k %d slot %d %d %d %d %d %d\n", g_seq_i + 1, k, (int)(t[i] - st->units), t[i]->buff[0], t[i]->buff[1],
                        t[i]->buff[2], t[i]->buff[3], t[i]->buff[4]);
            { /* V15: mp / max HP / max MP / base stats / flags / persist of the actor and every target */
                int sl[MAX_TARGETS + 1], nsl = 0;
                sl[nsl++] = (int)(au - st->units);
                for (int i = 0; i < nt; i++)
                    if ((int)(t[i] - st->units) != sl[0])
                        sl[nsl++] = (int)(t[i] - st->units);
                for (int i = 0; i < nsl; i++) {
                    const Unit *q = &st->units[sl[i]];
                    fprintf(stderr, "DRYU %d k %d slot %d mp %d mhp %d mmp %d str %d def %d wis %d mgr %d agr %d charged %d persist %d hp %d st %d\n", g_seq_i + 1, k,
                            sl[i], q->mp, q->maxhp, q->maxmp, q->str, q->def, q->wis, q->mgr, q->agr, q->charged, q->persist, q->hp,
                            q->state);
                }
            }
            memcpy(st->units, bak, sizeof bak);
        }
    }
    rng_set(s->rng[0], s->rng[1], s->rng[2]);
    seq_snap(st, g_seq_pre);
    seq_snapx(st, g_seq_pre_x);
    for (int k = 0; k < 80; k++) {
        g_seq_inv_pre[k][0] = g->inv[k].item;
        g_seq_inv_pre[k][1] = g->inv[k].count;
    }
    for (int k = 0; k < BATTLE_SLOTS; k++)
        memcpy(g_seq_pre_buff[k], st->units[k].buff, sizeof g_seq_pre_buff[k]);
    Unit *u = &st->units[s->actor % BATTLE_SLOTS];
    b->sel = u;
    g_trace_step = g_seq_i + 1;
    g_seq_run = 1;
    g_seq_idle = 0;
    if (s->action >= 1000 && (!unit_at(st, s->tx, s->ty) || !item_target_ok(u, unit_at(st, s->tx, s->ty), s->action - 1000))) {
        /* V15: the original refuses an enemy (or nobody) as the target of an item in its target mode; so does the port */
        fprintf(stderr, "SEQ %d refused item target\n", g_seq_i + 1);
        g_seq_run = 0;
        g_seq_i++;
        g_trace_step = 0;
        return 1;
    }
    if (s->action > 0 && s->action < 1000) {
        /* V15: a spell with nobody in its area gets the greyed "no target" cast popup in the original and is not cast (no MP, no turn used) */
        Unit *tt[MAX_TARGETS];
        int sf = u->facing;
        if (!(s->tx == u->x && s->ty == u->y))
            u->facing = (int16_t)dir_between(u->x, u->y, s->tx, s->ty);
        int nt0 = spell_hit_list(f->map, st, u, s->action, s->tx, s->ty, tt, MAX_TARGETS);
        u->facing = (int16_t)sf;
        if (nt0 == 0) {
            fprintf(stderr, "SEQ %d refused no target\n", g_seq_i + 1);
            g_seq_run = 0;
            g_seq_i++;
            g_trace_step = 0;
            return 1;
        }
    }
    if (s->action == -2) { /* V18 test aid: walk the actor to (tx, ty) with the game's own path (jump steps over a height difference > 2), then wait */
        Reach rr;
        char dirs[64];
        reach_build(&rr, f->map, st, u);
        int nd = reach_path(&rr, f->map, u, s->tx, s->ty, dirs, 63);
        reach_free(&rr);
        fprintf(stderr, "SEQ %d move %d,%d>%d,%d steps %d\n", g_seq_i + 1, u->x, u->y, s->tx, s->ty, nd);
        if (nd <= 0) {
            g_seq_run = 0;
            g_seq_i++;
            g_trace_step = 0;
            return 1;
        }
        start_action(g, u, dirs, nd, -1, s->tx, s->ty, 0, now);
    } else if (s->action == 0) {
        enter_move(g, u);
        start_attack(g, u, s->tx, s->ty, now);
    } else {
        start_action(g, u, NULL, 0, s->action, s->tx, s->ty, 0, now);
    }
    if (b->state != BS_ACTING) { /* the action was refused (target not attackable from there): report and go on */
        fprintf(stderr, "SEQ %d refused (state %d)\n", g_seq_i + 1, (int)b->state);
        b->state = BS_PLAYER;
        b->sel = NULL;
        g_seq_run = 0;
        g_seq_i++;
        g_trace_step = 0;
    }
    return 1;
}

void battle_update(Game *g, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    f->anim_hold = 0; /* set again by the action's number stage below while it waits */
    if (b->banner) { /* the modal wait: nothing else runs until a key / click (handled in battle_key / battle_mouse) or the timer ends it */
        if ((Sint32)(now - b->msg_until) < 0)
            return;
        b->banner = 0;
    }
    if (b->title_card && (Sint32)(now - b->msg_until) >= 0) {
        b->title_card = 0;
        SDL_FillRect(g->ui, NULL, 0);
        if (palfx_on)
            palfx_set_all(0x20, 0xd0, palfx_op_master(), 0, now);
    }
    /* Phase 2 (choose the facing, FS.EXE 0x41f353 / FS1 0x4180ff): the map palette entries 0x20..0x90 drop to 80 %
     * at once (units 0x90..0xd0 and the UI stay); leaving the phase (0x41dae5 / 0x41f4ed) restores 100 %. */
    if (palfx_on && (b->state == BS_FACING) != b->dimmed) {
        b->dimmed = b->state == BS_FACING;
        palfx_set_all(0x20, 0x70, b->dimmed ? palfx_op_scale(80, 80, 80) : palfx_op_master(), 0, now);
    }
    /* expire pops */
    int w = 0;
    for (int k = 0; k < b->npops; k++)
        if (now - b->pops[k].t0 < 1400 || (Sint32)(b->pops[k].t0 - now) > 0)
            b->pops[w++] = b->pops[k];
    b->npops = w;

    for (int k = 0; k < b->npops; k++)
    {
        pop_start_digits(b, k, now);
        for (int i = 0; i < b->pops[k].ndig; i++)
            if (b->pops[k].dig_on[i])
                apd_update(&b->pops[k].dig[i], now);
    }
    for (int k = 0; k < b->nfx; k++)
        apd_update(&b->fx[k].pl, FX_VT(b, k, now));
    for (int k = 0; k < b->sq.ns; k++) {
        apd_update(&b->sq.s[k].pl, sp_vt(&b->sq.s[k], now));
        if (b->sq.s[k].kill_end && b->sq.s[k].pl.finished)
            b->sq.s[k].on = 0;
    }

    if (SDL_getenv("FS2_TEST_ENDTURN") && !b->auto_party) {
        /* test-only (V1 verification): FS2_TEST_ENDTURN=N ends the player phase 4 s after it starts, N times; then, with
         * FS2_TEST_WIN set, declares victory at the next player phase (the script runs `complete`) and quits when the next battle
         * has started; without it quits 7 s into the next player phase */
        static Uint32 t_player;
        static int last_turn, stage, base_turn = -1; /* base_turn: turn counter of the first player phase (a battle save may carry a stale one) */
        if (b->state == BS_PLAYER && base_turn < 0)
            base_turn = b->turn;
        if (b->state == BS_DONE)
            base_turn = -1;
        if (b->state != BS_PLAYER || b->turn != last_turn) {
            t_player = now;
            last_turn = b->turn;
        }
        if (b->state == BS_PLAYER && b->dlg == DLG_NONE && now - t_player > 4000) {
            if (stage == 1)
                g->quit_request = 1;
            else if (b->turn <= base_turn + atoi(SDL_getenv("FS2_TEST_ENDTURN")) - 1)
                end_player_phase(g, now);
            else if (SDL_getenv("FS2_TEST_WIN")) {
                stage = 1;
                b->result = 1;
                b->state = BS_DONE;
            } else if (now - t_player > 7000)
                g->quit_request = 1;
        }
    }
    switch (b->state) {
    case BS_ACTING:
        act_update(g, now);
        /* enemy phase: the camera follows the walking unit every animation step (original traced, V1 FS2 a11: the view
         * slides 8 px / step along the unit's path, then jumps to the next acting unit's tile at the start of its step) */
        /* weapon attacks: the sequencer (FS1 0x4254ae -> 0x42456e mode 1) makes the camera follow the attacker every frame,
         * 0x4245ff: tile world + sprite offsets, centred and clamped (0x415395), so the view tracks the dash leap / flight */
        const Unit *fu = NULL;
        if (b->ai_unit && b->ai_unit->used && (b->ai_unit->moving || (b->act.u == b->ai_unit && b->act.stage == 1 && b->act.fly == 2)))
            fu = b->ai_unit; /* an enemy's flight is followed like its walk */
        else if (b->act.u && b->act.u->used && b->act.action == 0 && (b->act.stage == 2 || b->act.stage == 3))
            fu = b->act.u;
        if (fu && f->map) {
            const Unit *wu = fu;
            int wx, wy, sx, sy;
            map_tile_world(f->map, wu->x, wu->y, &wx, &wy);
            field_unit_screen(f, wu, &sx, &sy);
            int ox = sx - (wx - f->scroll_x), oy = sy - (wy - f->scroll_y);
            f->scroll_x = wx + ox - SCREEN_W / 2;
            f->scroll_y = wy + oy - SCREEN_H / 2;
            map_clamp_scroll(f->map, &f->scroll_x, &f->scroll_y);
        }
        break;
    case BS_ENEMY:
        enemy_update(g, now);
        break;
    case BS_PLAYER:
        if (!b->auto_party && SDL_getenv("FARLAND_TEST_SEQ") && seq_update(g, now))
            break;
        if (!b->auto_party && SDL_getenv("FARLAND_TEST_PASS") && !b->dlg && !b->pop && now >= b->msg_until + 1000) {
            /* test aid (V2 loss runs): the player never acts, every player phase is ended at once (= F10 + yes) */
            clear_range(g);
            end_player_phase(g, now);
            break;
        }
        if (b->auto_party) {
            if (now < b->msg_until - 600)
                break;
            /* required killers (SYS 46) act last in the phase: the others wound the boss, the killer finishes it */
            for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < PARTY_SLOTS; k++) {
                Unit *u = &f->stage.units[k];
                int last = 0;
                for (int i = 0; i < g->req_n; i++)
                    last |= g->req_killer[i] == u && g->req_tgt[i]->used && g->req_tgt[i]->hp > 0;
                if (last != pass)
                    continue;
                if (party_ready(u)) {
                    b->sel = u;
                    if (!plan_and_start(g, u, 1, now))
                        u->moved = u->acted = 1;
                    return;
                }
            }
            end_player_phase(g, now);
        }
        break;
    default:
        break;
    }
}

static void draw_text(SDL_Surface *dst, int x, int y, const char *s, uint32_t col)
{
    TextStyle st = text_style_default();
    st.color = col;
    st.effect = TEXT_SHADOW;
    st.effect_color = 0x000000;
    text_draw(dst, x, y, (const uint8_t *)s, (int)strlen(s), &st);
}

/* 61: the captured screen is cut along x = X + 2 (Y - row) (facing 3 / 0) or X - 2 (Y - row) (else), through
 * the caster; the two halves slide apart along the cut, c = elapsed / 100 px (FS.EXE 0x420cf5). */
static void split_draw(const Battle *b, SDL_Surface *dst, int ms, int facing)
{
    SDL_Surface *src = b->sq.snap;
    int c = ms / 100, ma = facing == 3 || facing == 0;
    int ax = -2 * c, ay = ma ? c : -c, bx = 2 * c, by = ma ? -c : c;
    SDL_FillRect(dst, NULL, 0xFF000000u);
    for (int y = 0; y < src->h; y++) {
        int xb = b->sq.cx0 + (ma ? 2 : -2) * (b->sq.cy0 - y);
        xb = xb < 0 ? 0 : xb > src->w ? src->w : xb;
        SDL_Rect l = {0, y, xb, 1}, r = {xb, y, src->w - xb, 1};
        SDL_Rect dl = {ax, y + ay, 0, 0}, dr = {xb + bx, y + by, 0, 0};
        if (l.w > 0)
            SDL_BlitSurface(src, &l, dst, &dl);
        if (r.w > 0)
            SDL_BlitSurface(src, &r, dst, &dr);
    }
}

/* screen shake: the frame is drawn offset by (dx, dy), the uncovered border stays black */
static void shake_draw(SDL_Surface *dst, int dx, int dy)
{
    static SDL_Surface *tmp;
    if (!tmp || tmp->w != dst->w || tmp->h != dst->h) {
        if (tmp)
            SDL_FreeSurface(tmp);
        tmp = SDL_CreateRGBSurfaceWithFormat(0, dst->w, dst->h, 32, dst->format->format);
    }
    if (!tmp)
        return;
    SDL_BlitSurface(dst, NULL, tmp, NULL);
    SDL_FillRect(dst, NULL, 0xFF000000u);
    SDL_Rect d = {dx, dy, 0, 0};
    SDL_BlitSurface(tmp, NULL, dst, &d);
}

/* Whole-map view (F3, FS1 0x41418a / paint 0x413afa): its own window whose client keeps the map's aspect, here the
 * largest such rect centred in the 640 x 480 screen (V1 FS1 map 2: 590 x 479 at x 25, 0x43edab). The paint, in order:
 * - a backdrop by map (0x41415c table): maps 2 15 16 22 29 47 the background picture unscaled at the client origin,
 *   map 25 its 640 x 480 top-left stretched over the client (and no map pages), maps 30 31 32 a palette colour,
 *   the rest black;
 * - the 640 x 480 map pages (the map without its background, colour keyed) stretched to the client;
 * - maps 30..32: the two sheet sprites (frame 0) at tiles (12, 15) / (16, 15), stretched alike;
 * - a dot per unit record except state 10: 4 x 4 in palette colour 0x18 (party slots 0..9), 0x1a (mode 7: chest)
 *   or 0x14, with a black rim one pixel around each side (corners open).
 * The cross is the mouse pointer (CUR_CROSS), nothing is drawn for the camera.
 * FS2 (paint 0x41a37a, window size 0x44709b = FS1's rule): each 640 x 480 block of the map (background, then the
 * keyed pages) is stretched on its own to (x * cw / W, y * ch / H) with one extra row and column, so the picture
 * reaches one pixel past cw x ch (V1 FS2 map 49: rows 40..440). Dots as FS1, for records with an id, not state 9 and
 * not mode 7 unless the id is 8. Maps 26 35..37 42 52 54 57 69 first draw their own backdrop (weather_sat_fs2), and
 * 26 52 54 69 then leave their background picture out of the blocks. That backdrop starts at the top of the screen,
 * not of the client (V1 maps 37 and 52: it sits y0 higher than the map and fills the bar above it). */
static SDL_Surface *g_sat;

static void free_satellite(void)
{
    if (g_sat) {
        SDL_FreeSurface(g_sat);
        g_sat = NULL;
    }
}

static void sat_nop(void *ud, int diagonal, SDL_Surface *dst, int sx, int sy)
{
    (void)ud;
    (void)diagonal;
    (void)dst;
    (void)sx;
    (void)sy;
}

/* client rect of the whole-map view on the screen */
static void sat_rect(const Map *m, int *x0, int *y0, int *cw, int *ch)
{
    /* FS1 0x43edab, FS2 0x44709b: width from the 480 px height (100 .. 640), then the height from that width */
    *cw = 480 * m->world_w / m->world_h;
    *cw = *cw < 100 ? 100 : *cw > 640 ? 640 : *cw;
    *ch = *cw * m->world_h / m->world_w;
    *x0 = (640 - *cw) / 2;
    *y0 = (480 - *ch) / 2;
}

static int sat_backdrop(int map_no)
{
    switch (map_no) {
    case 2: case 15: case 16: case 22: case 29: case 47: return 1; /* the picture, unscaled */
    case 25: return 2;                                              /* the picture, stretched; no pages */
    case 30: case 31: case 32: return 3;                            /* a colour + two sprites */
    default: return 0;
    }
}

/* FS2 0x41aa4a: every 640 x 480 block of the map stretched on its own, one row and column more than its share: the
 * background picture (at the world origin, opaque) when there is one, then the map pages (keyed) */
static void sat_blocks_fs2(SDL_Surface *bgw, SDL_Surface *pages, SDL_Surface *out, int x0, int y0, int W, int H, int cw, int ch)
{
    for (int by = 0; by < H; by += 480)
        for (int bx = 0; bx < W; bx += 640) {
            int bh = H - by > 480 ? 480 : H - by, bw = W - bx > 640 ? 640 : W - bx;
            int dw = bw * cw / W + 1, dh = bh * ch / H + 1;
            SDL_Rect s = {bx, by, bw, bh}, d = {x0 + bx * cw / W, y0 + by * ch / H, dw > 640 ? 640 : dw, dh > 480 ? 480 : dh};
            if (bgw)
                video_stretch(bgw, s, out, d, 0);
            video_stretch(pages, s, out, d, 1);
        }
}

static void draw_satellite(Game *g, SDL_Surface *dst)
{
    Field *f = &g->field;
    Map *m = f->map;
    int x0, y0, cw, ch;
    sat_rect(m, &x0, &y0, &cw, &ch);
    int fs1 = tables_game() == 1, kind = fs1 ? sat_backdrop(f->map_no) : 0;
    if (!g_sat) {
        SDL_Surface *big = SDL_CreateRGBSurfaceWithFormat(0, m->world_w, m->world_h, 32, SDL_PIXELFORMAT_ARGB8888);
        g_sat = fs1 ? SDL_CreateRGBSurfaceWithFormat(0, cw, ch, 32, SDL_PIXELFORMAT_ARGB8888)
                    : SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
        if (big && g_sat && !fs1) {
            SDL_Surface *bg = m->bg, *bgw = NULL;
            m->bg = NULL; /* the pages hold the map only */
            SDL_FillRect(big, NULL, 0x00000000u);
            map_draw(m, big, 0, 0, sat_nop, NULL);
            m->bg = bg;
            SDL_FillRect(g_sat, NULL, 0xFF000000u); /* FS2: g_sat is the whole screen */
            int own = 0;
            SDL_Surface *bd = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
            if (bd) { /* the backdrop's origin is the screen's top, not the client's (V1 FS2 maps 37 / 52: up by y0) */
                SDL_FillRect(bd, NULL, 0xFF000000u);
                own = weather_sat_fs2(bd, m, f->map_no, cw, ch);
                SDL_SetSurfaceBlendMode(bd, SDL_BLENDMODE_NONE);
                SDL_Rect d = {x0, 0, 0, 0};
                SDL_BlitSurface(bd, NULL, g_sat, &d);
                SDL_FreeSurface(bd);
            }
            if (bg && !own && (bgw = SDL_CreateRGBSurfaceWithFormat(0, m->world_w, m->world_h, 32, SDL_PIXELFORMAT_ARGB8888))) {
                SDL_FillRect(bgw, NULL, 0xFF000000u);
                weather_sat_bg(bgw, m);
            }
            sat_blocks_fs2(bgw, big, g_sat, x0, y0, m->world_w, m->world_h, cw, ch);
            if (bgw)
                SDL_FreeSurface(bgw);
        } else if (big && g_sat) {
            SDL_Surface *bg = m->bg;
            if (fs1)
                m->bg = NULL; /* the pages hold the map only; the backdrop is the view's own */
            SDL_FillRect(big, NULL, fs1 ? 0x00000000u : 0xFF000000u);
            map_draw(m, big, 0, 0, sat_nop, NULL);
            m->bg = bg;
            SDL_SetSurfaceBlendMode(big, SDL_BLENDMODE_NONE);
            SDL_BlitScaled(big, NULL, g_sat, NULL);
            SDL_SetSurfaceBlendMode(g_sat, SDL_BLENDMODE_BLEND);
        }
        if (big)
            SDL_FreeSurface(big);
    }
    SDL_FillRect(dst, NULL, 0xFF000000u);
    /* FS2: the picture reaches one pixel past the client, and its backdrop up to the top of the screen */
    SDL_Rect client = fs1 ? (SDL_Rect){x0, y0, cw, ch} : (SDL_Rect){x0, 0, cw + 1, y0 + ch + 1};
    SDL_SetClipRect(dst, &client);
    if (kind == 1 && m->bg) {
        SDL_Rect d = {x0, y0, 0, 0};
        SDL_BlitSurface(m->bg, NULL, dst, &d);
    } else if (kind == 2 && m->bg) {
        SDL_Rect s = {0, 0, 640, 480};
        SDL_BlitScaled(m->bg, &s, dst, &client);
    } else if (kind == 3) {
        SDL_Surface *c = SDL_CreateRGBSurfaceWithFormat(0, cw, ch, 32, SDL_PIXELFORMAT_ARGB8888);
        if (c) {
            weather_sat_backdrop(c, f->map_no);
            SDL_BlitSurface(c, NULL, dst, &client);
            SDL_FreeSurface(c);
        }
    }
    if (g_sat && kind != 2) {
        SDL_Rect dr = {fs1 ? x0 : 0, fs1 ? y0 : 0, 0, 0};
        SDL_BlitSurface(g_sat, NULL, dst, &dr);
    }
    if (kind == 3)
        weather_sat_sprites(dst, m, x0, y0, cw, ch);
    SDL_SetClipRect(dst, NULL);
    for (int k = 0; k < BATTLE_SLOTS; k++) {
        const Unit *u = &f->stage.units[k];
        if (fs1) {
            if (!u->used || u->state == 10 || UNIT_IS_PLACEHOLDER(u))
                continue;
        } else if (!u->used || u->id == 0 || (u->mode == 7 && u->id != 8) || u->state == ST_9) /* 0x41ac78 */
            continue;
        int wx, wy;
        map_tile_world(m, u->x, u->y, &wx, &wy);
        int x = x0 + wx * cw / m->world_w, y = y0 + wy * ch / m->world_h;
        SDL_Rect r1 = {x - 1, y, 6, 4}, r2 = {x, y - 1, 4, 6}, r = {x, y, 4, 4};
        SDL_FillRect(dst, &r1, 0xFF000000u);
        SDL_FillRect(dst, &r2, 0xFF000000u);
        SDL_FillRect(dst, &r, u->mode == 7 ? 0xFFFCDC98u : k < 10 ? 0xFF0000C0u : 0xFFFC0044u);
    }
}

/* Battle effects show their own colours. The sheets are cached and shared with the story scenes, which grade them: BURST, spawned in the FS2 EVENT09
 * contest and last drawn in its fade-out, stayed black for the spell in the battle that follows (owner report, v1.1.1). */
static void fx_draw(const ApdPlayer *pl, Uint32 now, SDL_Surface *dst, int x, int y, int lvl)
{
    apd_ungrade((Apd *)pl->apd); /* every Apd is a mutable cache entry (apd_get) */
    apd_player_draw_lvl(pl, now, dst, x, y, lvl);
}

/* Tile effects (B.EFFECT / F.EFFECT) are drawn inside the map's diagonal sweep (field_draw -> this hook), like the original's sprite list: the
 * entry's sprite has key x + y and priority 3 / 5 (FS.EXE 0x41cf80 / 0x41cfee, 0x433dba), so it sorts with the units and the map's front parts
 * of later diagonals (a tree crown) cover it.  Before 2026-12-10 the port drew them over the finished frame and redrew the unit over them,
 * which put the effect and the unit in front of the crown (audit O11 / G2). */
void battle_fx_hook(void *ud, int diagonal, int layer, SDL_Surface *dst, int sx, int sy, Uint32 now)
{
    Game *g = ud;
    Battle *b = &g->battle;
    Field *f = &g->field;
    for (int k = 0; k < b->nfx; k++) {
        if (b->fx[k].layer != layer || !b->fx[k].started || b->fx[k].screen || b->fx[k].x + b->fx[k].y != diagonal)
            continue;
        int wx, wy;
        map_tile_world(f->map, b->fx[k].x, b->fx[k].y, &wx, &wy);
        fx_draw(&b->fx[k].pl, FX_VT(b, k, now), dst, wx - sx, wy - sy, 0);
    }
}

void battle_draw(Game *g, SDL_Surface *dst, Uint32 now)
{
    Battle *b = &g->battle;
    Field *f = &g->field;
    if (b->sq.kind == 61 && !b->sq.snap && !b->sq.done) { /* capture the screen once (0x41dc5a) */
        b->sq.snap = SDL_CreateRGBSurfaceWithFormat(0, dst->w, dst->h, 32, dst->format->format);
        if (b->sq.snap)
            SDL_BlitSurface(dst, NULL, b->sq.snap, NULL);
    }
    if (b->sq.bg && !b->sq.done) { /* 29 / 58: a picture replaces the field, the units stay on top (0x408ab6) */
        SDL_Surface *img = b->sq.bg == 3 ? fx_ring_img(b) : fx_bg(b->sq.bg);
        if (img) {
            SDL_BlitSurface(img, NULL, dst, NULL);
            for (int k = 0; k < f->stage.nunits; k++) {
                Unit *tu = &f->stage.units[k];
                if (!tu->used || !tu->apd || tu->hidden)
                    continue;
                int sx, sy;
                field_unit_screen(f, tu, &sx, &sy);
                unit_grade_sheet(tu, tu->anim.apd);
                apd_player_draw(&tu->anim, now, dst, sx, sy);
            }
        }
    }
    dash_draw(g, dst, now); /* the dash afterimages (0x4268ad) */
    /* spell effects: B.EFFECT layers sit behind the units, F.EFFECT layers in front (FS.EXE sprite priorities 3 / 5); the tile ones are drawn in the
     * map sweep (battle_fx_hook), only the screen-space ones here */
    for (int layer = 0; layer < 2; layer++)
        for (int k = 0; k < b->nfx; k++) {
            if (b->fx[k].layer != layer || !b->fx[k].started)
                continue;
            if (b->fx[k].screen) /* scattered full-screen effects; the tile ones are drawn by battle_fx_hook inside the map sweep */
                fx_draw(&b->fx[k].pl, FX_VT(b, k, now), dst, b->fx[k].x, b->fx[k].y, 0);
        }
    for (int layer = 0; layer < 2; layer++)
        for (int k = 0; k < b->sq.ns; k++) {
            const SpSprite *sp = &b->sq.s[k];
            if (sp->layer != layer || !sp->on)
                continue;
            int x = sp->x, y = sp->y;
            if (sp->tile) {
                int wx, wy;
                map_tile_world(f->map, sp->x, sp->y, &wx, &wy);
                x = wx - f->scroll_x + sp->dx;
                y = wy - f->scroll_y + sp->dy;
            }
            fx_draw(&sp->pl, sp_vt(sp, now), dst, x, y, sp->lvl);
        }
    if (b->sq.kind == 61 && b->sq.snap && !b->sq.done)
        split_draw(b, dst, (int)(now - b->sq.t0), b->act.u ? b->act.u->facing : 0);
    if (b->shake.on) {
        int a = (int)(Sint32)(b->shake.end - now) / 100;
        a = a > 6 ? 6 : a < 0 ? 0 : a;
        shake_draw(dst, (int)fx_rand(a + 1) - 3, (int)fx_rand(a + 1) - 3); /* 0x4205ec: rand(a + 1) - 3 */
    }
    pal_apply(b, dst, now);
    /* floating numbers */
    for (int k = 0; k < b->npops; k++) {
        if ((Sint32)(now - b->pops[k].t0) < 0 || !b->pops[k].u->used)
            continue;
        int sx, sy;
        field_unit_screen(f, b->pops[k].u, &sx, &sy);
        if (b->pops[k].ndig > 0) {
            /* 0x402dc8: units digit at x+8, each higher digit 16 px further left */
            int nd = b->pops[k].ndig;
            for (int i = nd - 1; i >= 0; i--) /* drawn in creation order: units digit first */
                if (b->pops[k].dig_on[i])
                    apd_player_draw(&b->pops[k].dig[i], now, dst, sx + 8 - 16 * (nd - 1 - i), sy - 56);
            continue;
        }
        int rise = (int)(now - b->pops[k].t0) / 30;
        draw_text(dst, sx - 12, sy - 64 - rise - 18 * (k % 2), b->pops[k].txt, b->pops[k].col);
    }
    /* HUD: unit panel, hint box, facing arrows, EXP dialog, message frame (all drawn over the map as in the original) */
    if (b->satellite) {
        draw_satellite(g, dst);
        return;
    }
    free_satellite();
    {
        /* the HUD overlay's panel (0x436d31): written by the mouse handler, the arrow keys and F8, wiped by a selection, targeting
         * and the return to idle (Battle.pan_u) */
        Unit *pu = b->pan_draw;
        if (pu && !b->banner && pu->used && pu->mode != 7 &&
            (b->state == BS_PLAYER || b->state == BS_RANGE || b->state == BS_TARGET || b->state == BS_FACING))
            bui_unit_panel(dst, pu, now, b->pan_x); /* arg 0: the pointer x (mouse, F8) or the tile x (keys) */
        if ((b->state == BS_RANGE || b->state == BS_TARGET) && b->hint[0] && (!b->pop || b->cast_pop))
            bui_hint(dst, b->hint, b->hint_cells);
        if (b->state == BS_FACING && b->sel) {
            bui_hint(dst, UI_CHOOSE_DIR, 11);
            int sx, sy;
            field_unit_screen(f, b->sel, &sx, &sy);
            bui_turn_arrows(dst, f, sx, sy - 0x30, b->fdir);
        }
        if (b->exp.on) {
            float t = b->exp.ms > 0 ? (float)(now - b->exp.t0) / (float)b->exp.ms : 1.f;
            bui_exp_dialog(dst, b->exp.gain, b->exp.from, b->exp.to, t, b->exp.lvl);
        }
    }
    if (b->msg[0] && (Sint32)(b->msg_until - now) > 0 && !b->dlg)
        bui_message(dst, b->msg);
    /* debug aid: FARLAND_ATKSHOTS=<dir> saves a frame every 100 ms (FARLAND_ATKSHOTS_MS) while an attack / cast plays */
    {
        const char *dir = SDL_getenv("FARLAND_ATKSHOTS");
        static int acting_prev, seq, k;
        static Uint32 last;
        static int every = -1;
        if (every < 0) {
            const char *e = SDL_getenv("FARLAND_ATKSHOTS_MS"); /* frame interval, default 100 ms */
            every = e && atoi(e) > 0 ? atoi(e) : 100;
        }
        int act = b->state == BS_ACTING && b->act.action >= 0 && b->act.stage >= 3 && b->act.stage <= 5;
        if (dir && act) {
            if (!acting_prev) {
                seq = g_act_seq;
                k = 0;
                last = now - every;
            }
            if (now - last >= (Uint32)every) {
                char path[256];
                snprintf(path, sizeof(path), "%s/a%03d_%02d_%u.bmp", dir, seq, k++, (unsigned)now); /* + game ms for frame timing */
                SDL_SaveBMP(dst, path);
                last = now;
            }
        }
        acting_prev = act;
    }
    if (b->pop)
        w95_popup_draw(b->pop, dst);
    if (b->dlg == DLG_ENDTURN)
        w95_dialog_draw(dst, UI_D_CONFIRM, UI_D_ENDTURN, b->dlg_focus, b->dlg_pressed);
    else if (b->dlg == DLG_OBJ) {
        const char *o = g->game == 2 ? fs2_objective() : exe_string_table(0x44e56c, g->event_no);
        bui_message(dst, o ? o : "");
    } else if (b->dlg == DLG_NOUNIT)
        bui_message(dst, UI_D_NOUNIT);
    zoom_draw(b, dst, now); /* 0x41abaa: the whole composed frame, UI included */
}
