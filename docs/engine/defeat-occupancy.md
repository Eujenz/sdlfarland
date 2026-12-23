# Defeated units: state, occupancy, removal (FS1 vs FS2)

Research note (static RE only, nothing was run). Addresses: FS1 = `extracted\TGL\FS\FS.EXE`, FS2 = `extracted\TGL\FS2\FS.EXE`.

Unit slot = `0x7c` bytes: `+0x00` id, `+0x02` race, `+0x08`/`+0x0c` x/y, `+0x10` state, `+0x12` mode, `+0x1c` loot item, `+0x1e` loot gold.

## 1. What the original does when HP reaches 0 [H]

HP 0 sets `state = 1` (dead). The post-action state machine (state 2 of `0x402f51` FS1 / `0x403277`-ish block at `0x4032b2..0x4033dc` FS2) then loops over the action results (array at `0x450120`, count `0x450990` in FS1; `0x462078` / `0x4628e8` in FS2). For each result unit with `state == 1 && mode != 0` (`cmp [u+0x10],1` / `cmp [u+0x12],0` at FS1 `0x402fc7..0x402fdb`, FS2 `0x4032f3..0x403307`):

| loot (`+0x1c` item or `+0x1e` gold nonzero) | outcome |
|---|---|
| yes | unit becomes a pickup object: `state = 0`, `mode = 7` (FS1 `0x40302b`, FS2 `0x403357`), race = chest/gold bag. FS1: `0x46 - (item != 0)` = **69 (item) / 70 (gold)** (`0x40303e`); FS2: `9 - (item != 0)` = **8 (item) / 9 (gold)** (`0x40336a`). Mode 7 units are ignored by occupancy. |
| no, and the id is the *generic* id or `id > 30` | slot removed: `0x437f1c` (FS1) / `0x43fc5b` (FS2) frees the sprites and `memset(slot, 0, 0x7c)`, so id = 0, the tile is free |
| no, any other id (named 11..30, party-id units that are on an enemy mode) | **nothing**: unit stays with `state = 1`, `mode != 0`, same x/y, sprite kept (only `0x4366a8` / `0x43e311` refreshes sprite props; the `DEAD` overlay anim of system.apd is shown) |

The generic-id test differs by game (this is the important difference):

- FS1 `0x402fff`: `cmp ecx, 0xa` then `cmp eax, 0x1e; jle` -> remove iff `id == 10 || id > 30`.
- FS2 `0x40332b`: `cmp eax, 8` then `cmp edx, 0x1e; jle` -> remove iff **`id == 8 || id > 30`**.

FS2 stage data confirms it: across all FS2 `STAGE*.DAT`, enemy-side records (mode not 0/7) are id 8 x306 (the generic grunt), ids 11, 18-29 (named), 90-99 (script); **id 10 never occurs**. FS1 has id 10 x628. So **in FS2 id 8 is the generic enemy, not a named one**; the whole "generic" notion moved from 10 to 8.

The same constant shows up in about as many compare sites in FS2 as `10` does in FS1, i.e. beatNN/afterNN hook skip, status immunity, EXP doubling, sprite props etc. all use 8 in FS2 (sites compared by shape; only the removal site was read in detail):

- FS1 compare sites: `0x402fff 0x40367a 0x403a31 0x403b81 0x403e86 0x403e97 0x404a09 0x404caf 0x404e7b 0x405058 ...`
- FS2 compare sites: `0x40332b 0x4038fe 0x403cb5 0x403d87 0x404295 0x4042a6 0x404ef2 0x40519d ...`

Sprite props `0x4366a8` (FS1): `id == 10 || id >= 30` or race 0x42/0x47/0x48 selects a different value (0x61 vs 0x76); the FS2 twin `0x43e311` is the same with 8.

## 2. Does movement treat a corpse tile as blocked? Yes, in both games [H]

- Unit lookup by position: `0x4374eb(5, x, y)` (FS1) / `0x43f208(5, x, y)` (FS2). Type 5 scans the 50 slots (`0x463840..0x465078`, stride 0x7c; FS2 table `0x462078`-based) and returns the first with `id != 0` and `+8 == x && +0xc == y` (`0x43763f..0x43765b`). **No state test, no mode test.**
- Step cost `0x4372e3` (FS1; FS2 twin at about `0x43efc0`, same code): `t = attr1 ? 0 : terrain`; then `u = lookup(5,x,y)`; `if (u && u->mode != 7) t = 0` (`0x437336..0x43734a`); cost = `RACE[+0x3e + 2*t]`, and `99` when cell `attr0 != 0`. Terrain 0 costs 99 for ordinary ground races, so the flood (budget 30) can neither enter nor cross the tile. Only races with a cheap terrain-0 cost (ghost-like, ids 8/60/61/65 in FS1 RACE.DAT) pass.
- Zone of control (`0x402893`) skips states in set D, which contains dead, so a corpse exerts no ZOC, but that is unrelated to occupancy.
- The AI tile validity test (`docs/engine/battle.md` 8.x.2) also says "dead units included".

Therefore a dead unit that is not removed and not turned into a chest blocks its tile for every player and AI unit in the original, in FS1 and FS2 alike. A human player in the original is only unblocked when (a) the unit was generic or `id > 30` (removed), or (b) it carried loot (chest/bag, mode 7), or (c) a script `0x15` (remove unit) or a purge (SYS 6) removes it.

Owner question 2026-12-04 ("is a fallen party unit an obstacle?"): yes. The step cost `0x4372e3` (dumped again: `0x437321..0x43734a`) forces
terrain 0 for any unit found by `0x4374eb(5,x,y)` whose mode is not 7, with no state test, so a fallen party unit (state 1, mode 0) can be neither
entered nor crossed by a ground unit, in the original as in the port (`rules.c` `step_cost` / `reach_build`). No change. Dropped loot (mode 7) is
the one exception: see `docs/engine/system-ui.md` section 10 (click on a chest tile = move).

## 3. By unit class (original behaviour, both games unless noted)

| class | defeated, no loot | defeated, with loot |
|---|---|---|
| party ids 1-9, mode 0 | `state 1`, stays (blocks); game over test counts them | not applicable (mode 0 skipped by the `mode != 0` test) |
| generic enemy (FS1 id 10, **FS2 id 8**) | removed | chest / gold bag |
| named enemy ids 11..30 (FS1 12-17, 25-27; FS2 11, 18-29) | **stays as corpse, blocks** | chest / gold bag |
| scripted enemy-side id > 30 (90-102, 1000...) | removed | chest / gold bag |
| FS1 enemy-side units with ids 1-9 (FS1 stage data has a few: ids 1-6, 8, 9) | stays, blocks | chest |

So "named enemies stay as corpses and block" is faithful for ids 11..30 without loot. The reported FS2 case (id 8 corpse) is not: id 8 is generic in FS2 and must be removed.

## 4. Our code

- `src/rules.c` `unit_at()` / `step_cost()` (lines ~173, ~203): any live slot that is not mode 7 blocks, regardless of state. This **matches** `0x4374eb` + `0x4372e3` for both games.
- `src/battle.c` ~1609-1620: `t->state = ST_DEAD`; with `mode != 0`: loot -> mode 7 object; else `if (t->id == 10 || t->id > 30) t->used = 0`. This matches **FS1 only**. The loot race numbers are also FS1-only (69/70; FS2 uses 8/9).
- Other FS1-only "generic = 10" sites that the exe flips to 8 in FS2: `battle.c` 1278, 1596 (beatNN/afterNN skip), 2580 (`battle_purge_generic`); `rules.c` 604, 720, 731, 752 (status immunity, `mode == 0 || id == 10`), 934 (EXP doubling); `field.c` 144 and `game.c` 369 (script-mode visibility, not verified in the FS2 exe).

Consequence in FS2: every id-8 grunt that dies without loot stays as a blocking corpse (the observed gangway block), generic grunts are wrongly status-immune and wrongly fire `beat08/after08` hooks, `battle_purge_generic` (SYS 6) never purges them, and loot chests get race 69/70 (wrong sprites) instead of 8/9.

## 5. Change that matches the original

1. Add a per-game generic id: `generic_id = fs2 ? 8 : 10` and a helper `unit_is_generic(u)` (stage/rules). Replace every `id == 10` / `id != 10` in the sites above with it (the removal test becomes `generic || id > 30`). Keep "named" = `mode != 0 && !generic && id <= 30`.
2. Chest/gold race for a looted death: FS1 69 / 70, FS2 8 / 9.
3. Do **not** change occupancy in `rules.c`: corpses of named ids 11..30 (no loot) must keep blocking, because the original does. Do not special-case "dead tiles are free": no code in either exe does that.
4. If, after (1), some FS2 event still leaves a named (11..30) unit dead on a single-tile gangway, that is original data behaviour; the original resolves it through the event script (`0x15` remove unit, or beatNN hook, e.g. `beat11` etc.), so check that our hook `beatNN` fires for it (battle.c 1596 skips only the generic id) rather than adding a tile-free rule. Verify with the FS2 event 14 script which label it calls for the boss-side named unit.

Verification suggestion for the owner: run FS2 event 14 and check no dead id-8 unit remains in the slot list after the fight, and a looted id-8 kill shows race 8 (FS2 chest).
