# V16 - FS2 levitate (state 11), shadow parity at an odd camera, FX shadow (2026-12-02)

Three open items of v13 / v14 closed against the original.

Evidence (captures, reach maps, traces) is kept locally under `out/v16/` (git-ignored, not published).

## 1. State 11 (spell 35 LEVITATE): what it does besides the pose

### 1.1 What the exe does

Static analysis of FS2 `FS.EXE`: all readers of the unit state word `+0x10` were searched.

`0x43e8bd(unit, code)` is **not** a sprite switch (v13 guessed so). It returns 1 when one of the four equipment slots of the unit (`+0x14`, `+0x16`, `+0x18`, `+0x1a` = weapon, armour, accessory 1, 2) holds an item whose ITEM word `+0x34 == code`.

- FS2 ITEM.DAT, effect 11: 飛鳥手杖 (68), 魔杖 (75), 天使羽衣 (109), 神怪手鐲 (126).
- FS2 ITEM.DAT, effect 10: 披風 (96), 高級護身衣 (99), 神怪法衣 (103), 疾風戒指 (122).
- FS1 has no such test (its cost function `0x4372e2` reads only the race table).

The test "levitating" appears 13 times in the FS2 exe, always in the same form:

```text
mode word 0x47020c == 1 (field / battle) && RACE+0x3e == 99 (ordinary ground race) &&
(state == 11 || 0x43e8bd(unit, 11))
```

| address | function | effect of "levitating" |
|---|---|---|
| `0x4011a6` / `0x401247` | path builder `0x401000` | climb / drop limit `RACE+0x3a` / `+0x3c` replaced by 99 (unlimited) |
| `0x4028a9` / `0x402935` | range flood (BuildRange) | the same for the flood: any height step is allowed |
| `0x402a4b` | zone-of-control test `0x402a15` | returns 0: **no zone of control** |
| `0x404422` | dash-attack test (docs/engine/battle.md 6.2) | **no dash attack** (no pre-set crit) |
| `0x405874` | spell 35 itself | in battle: only ground races; **fails (message `0x15f96`) when the target carries an effect-11 item** (v13 had only the race test); success: `+0x68 := level * 5 + 20`, `state := 11` |
| `0x417939` / `0x417da6` / `0x417ea4` / `0x4194e2` | script-path sprite stepping (`0x417xxx`) | `0x43b67e(sprite, 0, cell height << 3)`: sprite offset (presentation) |
| `0x42d3a2` / `0x42dd63` | unit move UI | flag `[0x47046c]` / choice of `0x4302e5` vs `0x42e2fc` (walk presentation) |

The cost function **`0x43efa9`** (FS2; FS1 `0x4372e2`) additionally reads the items, never the state:

- `cost = RACE+0x3e+2t`.
- Effect 11 with `t == 0` (water, occupied tile): `cost := RACE+0x40` (the terrain-1 cost). The unit walks over water and through other units.
- Effect 10: `cost -= 1` on every step.

So state 11 changes:

- height limits (climb / drop unlimited),
- zone of control (none),
- dash attack (none),
- pose (F./B.LEVITATE),
- and it ends by the per-round tick (v13).

It does **not** change step costs, water (attr1) passability, terrain defence, damage, target selection or falling damage. The exe has none of these; no other reader of `+0x10` tests the value 11.

The items add the cost rules on top.

### 1.2 Live check (original vs port, 15 cases, cell by cell)

Method:

- `tools/origtrace/v16reach.py`: served instance of the v13 layout, FS2 event 14 on the ship map, unit 0 or 3 poked to a tile / state / equipment word, real ENTER on the unit, the move range map `[0x46290c]` (21 x 21 cells of {reach value, mark}) read from guest RAM, ESC to leave.
- `tools/origtrace/v16port.py`: same cases on the port through `FARLAND_TEST_SEQ` action -1 = reach dump, `src/battle.c`.
- Map: a 2-high deck next to a 14-high platform behind a 10-high cliff, water on all sides, 5 / step on terrain 7.

| case | original | port before | port after |
|---|---|---|---|
| base (state 0) | 34 cells | match | match |
| state 11 | 48 cells: the cliff / ledge / platform are reached (5 per step), water is NOT | ledge not reached | **match** |
| item 126 (acc 1, effect 11) | 57 cells: ledge and water (cost 5 over water) | not reached | **match** |
| item 96 (effect 10) | 4 per step (26, 22, ...) | 5 per step | **match** |
| weapon 68 (effect 11 in the weapon slot) | = item 126 | - | **match** |
| ZOC: enemy two tiles away, state 0 / state 11 / item 11 | 29 / 45 / 57 cells (state 0: the tiles next to the enemy are dead ends) | state 11 stayed ZOC-bound | **match** |
| on the platform, state 0 / 11 (drop) | 30 / 35 cells | state 11 stayed on the platform | **match** |
| other units as obstacles, state 0 / item 11 / item 10 | 28 / 57 / 51 cells | - | **match** |
| a different ground race (slot 3) state 0 / 11 | 57 / 77 cells | - | **match** |

15 of 15 cases identical (every one of the 441 cells).

A frame of the original shows the levitating unit raised in its F.LEVITATE pose. The port draws the same anim (v13).

### 1.3 Port changes

- `rules.c`:
  - `unit_item_effect()` (`0x43e8bd`), `unit_levitating()`.
  - `step_cost()` (effect 11 on terrain 0, effect 10).
  - `reach_build()` / `reach_path()` (climb = drop = 99, no ZOC).
  - Spell 35 misses on an effect-11 item.
- `battle.c`: no dash attack; the AI's auto-move BFS uses the same limits.
- Test aids:
  - `FARLAND_TEST_SEQ` action -1 dumps the reach window.
  - Set fields `wp / ar / a1 / a2` (equipment).
  - A line may hold 128 sets (4096 chars). The earlier 32 sets / 512 chars limit silently dropped the tail of long lines.
- `tests/rules_test.c`: 14 new checks (synthetic 11 x 11 map: ledge, water, drop, items 10 / 11, ZOC, flier, spell 35 on an item-11 unit).

## 2. Unit shadow at an odd camera (x + y)

**Result: the pattern is anchored to the sprite (= to the world), not to the screen.** The v14 world formula was right for a static unit, but the mechanism is different, and the formula was wrong for a moving one.

- The exe creates the shadow sprite with the anim name `<SMALL|MIDDLE|LARGE|HUGE>` + `".M"` (`0x43e1b8..0x43e24e`, string `0x4602ac`) and draws it with the ordinary colour-keyed Blt (`0x40aebb`, dither level 0).
- The ".M" frames of SYSTEM.BMP (HUGE.M at 48,64 48x32; LARGE.M 144,64; MIDDLE.M 240,72; SMALL.M 304,72; the same in FS1) **contain the checkerboard** (pixel `i + j` even in the frame). The plain frames of the same names are the solid ellipses the port used.
- The port drew the solid frame and dithered it with `(camera x + camera y + screen x + screen y) even`. This gives the same picture whenever the frame origin has an even world parity, i.e. for every static unit. But a unit that moves by an odd number of pixels (walk steps) made the port's pattern crawl, while the original's stays rigid.
- Live check (`tools/origtrace/v16cam.py`, `v16portcam.py`): the scroll words `0x46f0e0` / `0x46f0e4` poked to +0 / +1 / +2 / +3 px, with the screen words of every unit sprite (`+0x2e` / `+0x30`; the exe's scroll routine updates them, a raw poke does not and leaves the sprites behind) shifted along, Ctrl+F5 at each.
  - Original: the shadow bounding box moves 1 px per camera pixel, and **all 73 dark pixels are at `(x + y + cam x + cam y)` even at every camera, odd sums included**.
  - Port (after the fix): all 73 / 73 / 69 / 69 / 63 original dark pixels reproduced at the 5 cameras (colour (5,5,5) vs (4,4,4): the usual 6-bit DAC offset).
- Fix (`field.c`): `shadow_draw` draws the `<SIZE>.M` frames as they are (no parity formula). The colour logic of v14 is unchanged.
- The see-through dither of `map.c` is world-anchored by construction (`0x41b705`: `camera x + camera y + dest x + dest y + row`; the exe adds the camera words explicitly): hole where `(camera x + camera y + X + Y)` is odd. The port's expression is the same.
  - No live odd-camera capture of it: the kit saves with a see-through situation have even cameras, and the scroll poke would need the same sprite fix-up.
  - The code reading is exact, nothing changed.
- Regression check: uiflow flow `shadow_cam` (FS1 + FS2). The dark mask around a unit's feet at camera + (1,0) / (0,1) / (1,1) / (3,2) (and the negative steps where the edge clamps) equals the mask at the first camera, shifted with the unit.

## 3. FX shadow (SYS 2, LARGE.M of script-spawned sprites)

`0x4132d7`: a normal sprite from SYSTEM.APD, anim `LARGE.M` (string `0x45e51c`), flags `0x80` / loop, level 0, shown with `0x43b72c`. This is the same baked checkerboard frame and the same plain Blt as the unit shadows.

The port's `fx_shadow_draw` set an SDL surface alpha on the colour-keyed sheet. That is ignored by sdl2-compat; where honoured it would have blended the already dithered frame to 25 %. It now plots the frame like `shadow_draw` (colour (17,17,17), SYSTEM.BMP's index 10, as before).

A live scene comparison was **not obtained**. The injected test scene (EVENT13 tail with `SPAWN_SPRITE "npc_24" 100 12 29; SYS 2 100 1`, `tools/origtrace/v16fxport.py` for the port) ran in the original without showing the sprite. The script probably needs more of the event's set-up. The colour of the FX shadow of non-character sprites (palette group of the spawning range `0x20` / `0xd0`) is therefore unverified.

## 4. Other findings

- `FARLAND_TEST_SEQ` truncated long lines (512 chars / 32 sets): fixed (test aid only).
- **Not fixed, to look at:** the FS2 ship map of event 14 (the battle, both after `--load` of a port-written battle save and in a normal `--event 14` run). The sea is drawn **dark navy / black with a few blue wave lines** in the port. The original shows a bright blue water texture on the same frame (compare `out/v16/img/o_cam_0_0.png` with `p_cam_0_0.png`, top-left and bottom).
  - It is not the shadow code. The cause (palette entries of the sea range, the parallax background picture's palette, a fade state) was not investigated.
- The FS2 autobattle harness changes (section 1.4): not a bug, a consequence of the rule.

### 1.4 Regression digests

`tools/regress.py --full` (68 runs): every run `ok`. Against the previous build **12 FS2 runs change** (fs2_04, 05, 07, 08, 09, 10, 11, 12, 13, 14, 15, 16). FS1 and fs2_00..03 / 06 do not change.

Cause: the party mage id 7 (race 6) wears weapon 68 (飛鳥手杖, effect 11) from the early FS2 events on, so he now levitates in every battle (unlimited climb / drop, no zone of control, no dash attack). Found with a temporary trace of `unit_levitating()` (the only unit that matched in fs2_16 was id 7, state 0, weapon 68).

In fs2_16 the first battle (boss id 25, L32, stationary, a four-target spell 82) used to be won after 58 turns. With the levitating mage the trajectory differs, and the soak party dies in 5 turns to the boss's spell 82 (`L5`, GAME OVER). The harness therefore reports 1 lost battle for fs2_16 (a changed trajectory of the auto-played party, not an engine fault).

This is the original's behaviour (the live check of section 1.2 includes weapon 68), not a harness fault. The run itself completes.

## Gates

Build (MSYS2 UCRT64, Ninja, `build3`) ok.

- `rules_test` 3580 checks / 0 failed (3566 before + 14 new).
- `ai_test` ok (run with the data directory as argument: inside a git worktree `tools/check_all.sh` cannot find the default `../extracted/TGL/FS`; everything else in it passes).
- `tools/regress.py --full` 68 runs, all `ok`, one lost battle (fs2_16, section 1.4), 12 FS2 digests changed with the cause given there, FS1 unchanged. A second run of the new build is identical to the first.
- `tools/uiflow/run_all.py` 466 cells passed, 0 failed (462 + the new flow `shadow_cam`).
