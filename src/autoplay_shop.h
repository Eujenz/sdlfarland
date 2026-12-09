/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Eujenz <https://github.com/Eujenz/sdlfarland> */
/* Test harness only (--autoplay / --autobattle): a sensible shopper. Never called in a normal run. */
#ifndef FARLAND_AUTOPLAY_SHOP_H
#define FARLAND_AUTOPLAY_SHOP_H

#include "game.h"

/* Buys, from the shop list `items`, the best equipment upgrades (ATK+DEF gain per the ITEM table, equipable by that
 * unit) for the party members and equips them; keeps a small gold reserve for healing items. */
void autoplay_shop(Game *g, const int *items, int n);

/* 1 when (u, slot) is empty or still holds what the harness shopper bought there (the battle-start gear fill may upgrade it). */
int autoplay_slot_open(const Unit *u, int slot);

/* FS2: the weapon shop's list for the current story stage (the show_weapon chain of the episode event / EVENT00),
 * evaluated like the script does. Returns the item count (0 = none found). */
int autoplay_weapon_list(Game *g, int *items, int max);

/* FS2 autobattle without a town visit (`--event N` starts): shop from the current stage's weapon list. */
void autoplay_shop_stage(Game *g);

/* FS2 autoplay town route: 1 when a visit to the weapon shop is worthwhile now (new story stage, or much more gold). */
int autoplay_shop_wanted(Game *g);

#endif
