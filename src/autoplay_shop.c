/* Test harness only (--autoplay / --autobattle): shop like a sensible player. See autoplay_shop.h. */
#include <stdio.h>
#include <string.h>
#include <SDL.h>
#include "autoplay_shop.h"
#include "rules.h"
#include "script.h"

#define RESERVE 100 /* gold kept for healing items */

static int s_stage = -1, s_gold = 0;
static int16_t s_bought[32][2]; /* by unit id: item the shopper put into weapon / armour slot */

int autoplay_slot_open(const Unit *u, int slot)
{
    if (!u->equip[slot])
        return 1;
    return u->id > 0 && u->id < 32 && slot < 2 && s_bought[u->id][slot] == u->equip[slot];
}

static int can_equip(const Unit *u, int item)
{
    int m = item_w(item, 0x36);
    if (m == 0)
        return 1;
    int bit = u->id - 1;
    return bit >= 0 && bit < 16 && ((m >> bit) & 1);
}

static int gain_of(int item) { return (int16_t)item_w(item, 0x1a) + (int16_t)item_w(item, 0x1c); }

static int free_pack(const Unit *u)
{
    for (int k = 0; k < 4; k++)
        if (u->pack[k] == 0)
            return k;
    return -1;
}

/* best upgrade for (u, slot) from the list within `cap` gold; 0 = none */
static int best_for(const Unit *u, int slot, const int *items, int n, int cap)
{
    int cur = u->equip[slot] ? gain_of(u->equip[slot]) : 0, best = 0, bg = cur, bp = 0;
    for (int i = 0; i < n; i++) {
        int it = items[i];
        if (it <= 0 || it >= item_count() || item_w(it, 0x2E) != slot || !can_equip(u, it))
            continue;
        int price = item_w(it, 0x14), gn = gain_of(it);
        if (price > cap || price <= 0)
            continue;
        if (gn > bg || (gn == bg && best && price < bp)) {
            best = it;
            bg = gn;
            bp = price;
        }
    }
    return best;
}

static void buy_equip(Game *g, Unit *u, int slot, int it)
{
    g->gold -= item_w(it, 0x14);
    if (u->equip[slot]) { /* the old piece goes to the pack when there is room (the roster would do the same) */
        int f = free_pack(u);
        if (f >= 0)
            u->pack[f] = u->equip[slot];
    }
    u->equip[slot] = (int16_t)it;
    if (u->id > 0 && u->id < 32 && slot < 2)
        s_bought[u->id][slot] = (int16_t)it;
    if (SDL_getenv("FARLAND_SHOPLOG"))
        fprintf(stderr, "autoplay shop: unit %d buys item %d (slot %d), gold left %d\n", u->id, it, slot, g->gold);
}

void autoplay_shop(Game *g, const int *items, int n)
{
    Stage *st = &g->field.stage;
    for (int pass = 0; pass < 2; pass++) {
        int bought = 1;
        while (bought) {
            bought = 0;
            /* pass 0: each unit may spend only its fair share of what is above the reserve; pass 1: anything left */
            int want = 0;
            for (int k = 0; k < PARTY_SLOTS; k++) {
                const Unit *u = &st->units[k];
                if (u->used && u->id > 0 && u->mode == 0 &&
                    (best_for(u, 0, items, n, 1 << 30) || best_for(u, 1, items, n, 1 << 30)))
                    want++;
            }
            for (int k = 0; k < PARTY_SLOTS; k++) {
                Unit *u = &st->units[k];
                if (!u->used || u->id <= 0 || u->mode != 0)
                    continue;
                for (int slot = 0; slot < 2; slot++) {
                    int avail = g->gold - RESERVE;
                    if (slot == 0 && !u->equip[0])
                        avail = g->gold; /* a unit without a weapon cannot attack: no reserve */
                    int cap = pass == 0 && want > 1 ? avail / want : avail;
                    int it = best_for(u, slot, items, n, cap);
                    if (it) {
                        buy_equip(g, u, slot, it);
                        bought = 1;
                    }
                }
            }
        }
    }
    s_gold = g->gold;
}

/* mini interpreter of the show_weapon chain: VAR_CMP / IF_LT / GOTO / RETURN until a PARTY_SELECT */
static int list_from(Script *sc, const char *label, Game *g, int *items, int max)
{
    int pc = script_find_label(sc, label), lt = 0;
    for (int guard = 0; pc >= 0 && pc < sc->ninsts && guard < 200; guard++) {
        const Inst *in = &sc->insts[pc++];
        if (in->op == OP_VAR_CMP && in->args[0] >= 0 && in->args[0] < 26)
            lt = g->vars[in->args[0]] < in->args[1];
        else if (in->op == OP_IF_LT) {
            if (lt == (in->args[0] != 0))
                pc = script_find_label(sc, in->strs[0]);
        } else if (in->op == OP_GOTO)
            pc = script_find_label(sc, in->strs[0]);
        else if (in->op == OP_PARTY_SELECT) {
            int n = 0;
            for (int k = 0; k < in->nargs && in->args[k] > 0 && n < max; k++)
                items[n++] = in->args[k];
            return n;
        } else if (in->op == OP_RETURN || in->op == OP_END)
            break;
    }
    return 0;
}

int autoplay_weapon_list(Game *g, int *items, int max)
{
    int n = 0;
    for (int tier = 0; tier < 2 && n == 0; tier++) {
        Script *sc = script_load(tier == 0 ? g->vars[0] : 0, 2);
        if (!sc)
            continue;
        n = list_from(sc, "show_weapon", g, items, max);
        script_free(sc);
    }
    return n;
}

void autoplay_shop_stage(Game *g)
{
    int items[SCRIPT_MAX_ARGS];
    int n = autoplay_weapon_list(g, items, SCRIPT_MAX_ARGS);
    if (n > 0)
        autoplay_shop(g, items, n);
}

int autoplay_shop_wanted(Game *g)
{
    if (g->gold < 150 + RESERVE)
        return 0;
    if (g->vars[0] != s_stage || g->gold >= s_gold + 400) {
        s_stage = g->vars[0];
        return 1;
    }
    return 0;
}
