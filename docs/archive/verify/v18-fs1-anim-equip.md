# V18 - FS1 jump steps, spells 29 / 35 palette effect, equipment used as an item (2026-12-02)

Three open items of V3 / V15 checked against the original (hidden-desktop DOSBox instance, guest RAM, `tools/origtrace`), FS1 event 15 battle save (9 party members).

Evidence (logs, traces, captures) stays under `out/v18/` (git-ignored).

Result:

- Item 3 matches the original in all 34 steps after one port fix.
- Item 2 had four timing / sequence differences, all fixed.
- Item 1 was a missing feature (the port never played JUMP / DOWN anims). It is implemented from the exe and checked on the anim names, patterns and durations of the original.

## 1. FS1 jump steps (V3 "moves with a jump arc")

What the exe does (FS1 `0x428096` / `0x42821a` / `0x42fed9` / `0x42fc14`):

- A battle unit's walk step is plain `RUN1/2` when `|height difference * 8| <= 0x10`. The height difference is `0x426876` = 8 * (h(cell A) - h(cell B)), tested at `0x4281c4`.
- Otherwise there are **three chained anims on the actor's separate sprite**:
  1. `JUMP1` (a single pattern),
  2. then `JUMP2` when the step goes up / `DOWN2` when it goes down (a single pattern),
  3. then `DOWN1`.
- The composite is built by `0x42fed9` with the arc of `0x42fc14`: `N + 1` points, point c: `x = dx c / N`, `y = dy c / N + 4 H (N/2 - c)^2 / N^2 - H` (dx / dy = screen delta of the two tiles). It is called with `H = 8`, `N = 4`, 70 ms per point.
- Races whose CHAR_xxB has no `JUMP1 / JUMP2 / DOWN1 / DOWN2` (CHAR_02 / 06 have `JUMP` / `DOWN`) cannot do it.
- Party races climb 4 / drop 4..6 (RACE `+0x3a` / `+0x3c`), so FS1 maps have such steps for every party unit.

Original, driven by `tools/origtrace/v18jump.py`: the unit is placed on a tile and selected, the destination is chosen with the cursor words + ENTER, then ENTER on the facing question. The walk plays when the action is confirmed.

It was recorded with a **sprite-table trace** (all 128 entries at ~250 Hz). The walking actor is sprite 31, not the unit's own sprite. The unit rows of the state trace show only the destination.

| step | original (actor sprite) | port before | port now |
|---|---|---|---|
| up, dh = +4 (facing north: `B.`) | `B.JUMP1` pat 12 (~140 ms), `B.JUMP2` pat 13 (4 ticks of ~70 ms, 0.29 s), `B.DOWN1` pat 15 (~140 ms): 0.58 s | `B.RUN1` 0.17 s | `B.JUMP1` p12 166 ms, `B.JUMP2` p13 267 ms, `B.DOWN1` p15 167 ms = 0.60 s |
| down, dh = -4 (facing south: `F.`) | `F.JUMP1` p4, `F.DOWN2` p6 (4 ticks), `F.DOWN1` p7: 0.57 s | `F.RUN1` | `F.JUMP1` p4, `F.DOWN2` p6, `F.DOWN1` p7: 0.60 s |
| plain, dh = 0 | `F.RUN1` p0 p1, 0.17 s | same | same, 0.17 s |

The pattern numbers are CHAR_10B's (`F.JUMP1: P4`, `F.JUMP2: P5`, `F.DOWN2: P6`, `F.DOWN1: P7`; back: 12 / 13 / 14 / 15).

Not visible in the trace: the sprite's pixel path during the arc. The offsets live in the composed pattern list, not in the sprite entry's x / y. The arc is therefore the exe's formula, not a measured curve.

Port (`src/field.c` `jump_begin` / `jump_update`, `Unit.jump_ok` set by the battle sequencer for its `run` paths only):

- JUMP1 held 140 ms,
- 4 ticks of 70 ms along the arc,
- DOWN1 held 140 ms,
- tile committed at the end.

Event-script paths are not changed.

`tools/uiflow/monitors.py`: INV-walk-smooth / INV-walk-step-ms skip jump steps (they are neither smooth nor one APD step long). Test aid: `FARLAND_TEST_SEQ` action `-2` (walk the actor to tx, ty).

## 2. Spells 29 and 35: the palette effect against guest palette reads

`v15drive.py --palwatch` (new) spins on the exe's effect buffer (FS1 `0x45d040`: 91 RGBQUADs, tick counter `0x45d440`, clock `0x45d4cc`) and logs every change with the wall time. The port prints `FXT` lines (`FARLAND_FXTRACE=1`, one per palette step).

Steps c29-a / c35-a of the V15 layout, clean run (no capture thread: a capture every 1.2 s stalls the guest).

**35 QUAKE ripple** (original, since the cast confirmation):

- Ripple starts 1.45 s (s = 2). s runs 2..91 in **1.80 s = 20.2 ms per tick** (89 ticks).
- Entry 90 reaches red 254. Then the tail of 127 ticks (red 254 -> 0, 2 per tick) takes **0.405 s (3.2 ms per tick: one per game-loop pass)**, then s := -1 and the shake stage.
- Port: the 20 ms rule matched; **the tail took 2.13 s** (one tick per 16 ms frame).
- Fixed: the tail is paced at 3.2 ms per tick (port now 0.417 s).

**29 MEICIA** (original):

- The field fades to black and **stays black while TOUCH_DOWN descends** (capture 1.16 s after the buffer fill: black field, units, the angel mid-air).
- The picture with the angel appears at the landing, which is **1.47 s after TOUCH_DOWN started** (the port's entry-10 rule gave 0.95 s).
- From the landing, the 64 palette entries `0x20..0x5f` rotate by one every **~10 ms (median 9.95 ms)** until **landing + 4.005 s** (MAGIC13, end). The angel stays on screen (captures at landing + 1.7 s and + 4.2 s).
- Port before: the picture was visible from the start of TOUCH_DOWN, the rotation ran once per 16 ms frame (60 / s instead of 100 / s), and it **stopped when the TOUCH_DOWN anim finished, 0.7 s after the landing** (the 4 s cycle lasted 0.7 s).
- Fixed (`battle.c` case 29): black until the landing (at least 1470 ms after TOUCH_DOWN started), the picture and the cycle from the landing, the cycle time-based (`k = elapsed / 10 ms`), kept up to 4000 ms. `docs/engine/battle-fx.md` rows 29 / 35 corrected.

Descent (V18b): the angel's APD delays reach the landing frame (entry 10) after **0.95 s** (port FXT `29 anim idx 10`). The original needs 1.47 s. TOUCH_DOWN is now played at 646 / 1000 of real speed (`SpSprite.kmil`, `sp_vt()`), so the whole descent is stretched evenly and the landing frame appears at 1.48 s (FXT: idx 10 after 1483 ms, landing at 1.47 s as before).

The pose in between is a linear stretch. The original's per-frame positions were not sampled. Still mid-air at 1.16 s is consistent: 1.16 / 1.47 x 0.95 = 0.75 s of APD time.

## 3. Equipment used as an item (FS1) - V15's open item

FS1's battle item list has no `ITEM+0x30` filter, so swords / armour in the pack are listed and usable.

34 steps (`tools/origtrace/v18equip.py` -> `v15drive.py` -> `v13port.py --game 1` -> `v15cmp.py`): every distinct effect class:

- weapon with no status for each use group 0..5,
- armour categories 1 / 2,
- status weapons (`+0x34` = 2 poison, 3 sleep, 6 silence, 7 charm, 8 paralysis) on a target in that state / another state / dead,
- ranges 1..1, 1..2, 1..3, 1..5, 1..7 and 2..2,
- the user itself (refused),
- an enemy (refused).

**34 / 34 match** (HP, MP, EXP, state, buffs, inventory, actor flags):

- Equipment has no HP / MP / stat fields, so only the state code does anything:
  - state == `+0x34` -> cleared (target 0 EXP, the user earns the support 7),
  - else a miss (user 7 EXP),
  - code 0 -> nothing happens, no EXP.
- The item is **never used up** (inventory unchanged). The user's `acted` is set. A dead target is a miss.
- Range = the weapon's own range (`0x2a..0x2c`: a sword refuses the user, 195 (2..2) refuses a friend at distance 1).
- **Port fix (animation)**: the exe passes `ITEM+0x30` to the cast sequence as the spell id (`0x404398`). The cast pose depends on that spell's learner mask:
  - consumables (67-70) have none,
  - a weapon of group 1..5 is spell 1..5 (mask 4), so the user plays `CAST1A / CAST1B` and the effect of BURST / HEAT / HEAT / EXPLODE / FLASH (original: `F.CAST1A` 1.4 s, `F.CAST1B`, back to stand),
  - group 0 shows nothing.
  - The port skipped the pose for every item (`action < 1000` gate). Fixed (`battle.c`).
- The 0.7-0.9 s difference after the effect was traced in V18b (section 5): it is the result-digit phase, now matched.

## 4. Driver fixes (v15drive.py)

- **Refused item target** (the V15 stall): FS1 ignores ESC in target mode, and equipment refuses the user too. Consumables accept range 0..1, so "use it on the user" worked for them only, and the old exit stalled.
  - The range map is built when the mode starts, so moving a friend does not help.
  - A **second injected item command (item 1) restarts the mode with range 0..1**, and ENTER on the user leaves it (`escape_target`; the layout must hold item 1).
- **Cast dialogs** (FS1 29 / 35 flaked): state-driven loop instead of a fixed sequence (question -> C -> target mode -> ENTER -> second question -> C -> animation):
  - unreadable memory -> C,
  - UI 3 -> cursor + ENTER,
  - mode word >= 2 -> started.
- `--palwatch` (palette buffer log), `v18jump.py` (moves + sprite-table trace), `tdist` step field (items at distance > 1), `v13port.py --trace / --turbo 0` (port trace in real time with renumbered steps, `FXT` lines kept).
- A capture thread (`--shots`) must not run while keys are sent (it presses Ctrl+F5). It is fine inside the animation wait only.

## 5. Other bugs found

- `docs/engine/battle-fx.md` said the 29 picture is shown "only until the anim has finished": wrong (captured), fixed with the port.
- The effect timing of 29 in the port started the picture and the sound 0.5 s early (landing at entry 10 = 0.95 s). The sound still plays at the landing, now at 1.47 s.
- `tools/check_all.sh`: under this agent's shell its two gcc steps return rc 127 (pkg-config not found through `timeout`). Built and run by hand: rules_test 3602 checks, ai_test OK.

## 6. Gates

- Build (MSYS2 UCRT64) ok.
- rules_test **3602 / 0**, ai_test OK, regress smoke PASS.
- `tools/regress.py --full`: **68 runs, 0 not-ok** (lost 0, stalemates 0, won 594 -> 589). **27 of 68 digests changed against the base commit** (22 with the same won / turn sequence). A jump step takes 0.58 s instead of 0.17 s, so five runs (fs1_05, 11, 22, 28, 29) finish one battle fewer inside the fixed 30-minute virtual limit, and the others shift the time-limit cut. The equipment pose and the palette timing do not run in autobattle.
- `python tools/uiflow/run_all.py`: **466 check cells passed, 0 failed** (two walk invariants adapted for jump steps).

## 7. Files

- `tools/origtrace/v18equip.py` (equipment layout), `v18jump.py` (jump probe), `v15drive.py` (`--palwatch`, `escape_target`, state-driven cast, `tdist`), `v13port.py` (`--trace`, `--turbo`, `FXT`), `tools/uiflow/monitors.py`.
- Port: `src/field.c`, `src/stage.h`, `src/battle.c`.

## 5. V18b: time after the effect, the spell wave gate, scene 8 (2026-12-02)

Tools:

- `v18poll.py`: v15drive + a 250 Hz poll of the effect wave buffer, battle mode word and the result state word (`0x45099c` / FS2 `0x4628f4`).
- `v18post.py`: original vs port, per phase.
- `v18cast.py` / `v18cast2.py`: cast pose spans.
- Port `FARLAND_FXTRACE=1` now also prints `FXT <ms> 0 STAGE n abs <ms>` for every stage change of the action.

Run: 9 steps FS2 (c4, c12 x2, c19, c28, c39, items 1, 6, 155) and 9 steps FS1 (c4, c12, c28, c29, c35, c58, items 1, 6, 175). Original instances 140 / 141, port `v13port.py --turbo 0 --trace` (real time, audio dummy driver).

**Phases after the effect** (original, state word): effect buffer released -> rs0 (+0.05 - 0.15 s) -> rs1 / rs2 (digit sprites revealed, **0.70 s** until rs3) -> rs3 = the 1 s wait -> rs7 -> rs8 (the EXP meter, 0.09 - 0.45 s by gained EXP) -> **mode word 7 = the modal 4.0 s wait** -> rs9 / rs10.

Port stages: 4 (`POST_ACTION_MS` 2030) -> 5 (meter) -> 7 (modal 4 s).

Totals (effect end -> turn handed back, s):

| step | original | port before | d | step | original | port before | d |
|---|---|---|---|---|---|---|---|
| FS2 c4 | 6.46 | 6.40 | -0.06 | FS1 c4 | 6.18 | 6.17 | -0.02 |
| FS2 c12 | 6.01 / 6.00 | 6.10 | +0.09 | FS1 c12 | 6.10 | 6.10 | 0.00 |
| FS2 c19 | 6.05 | 6.10 | +0.05 | FS1 c29 | 6.30 | 6.22 | -0.08 |
| FS2 **c28** (silence on 7 friends) | **5.77** | 6.48 | **+0.71** | FS1 **c28** | **5.75** | 6.50 | **+0.75** |
| FS2 c39 | 6.43 | 6.40 | -0.03 | FS1 c35 | 6.17 | 6.17 | 0.00 |
| FS2 item 1 / 6 / 155 | 6.23 / 6.28 / 6.30 | 6.18 | -0.05 / -0.09 / -0.12 | FS1 c58 | 6.15 | 6.17 | +0.01 |

The 0.7 - 0.9 s of V15 / V17 / V18 is the **digit phase**. A cast whose results are only plain statuses (`RES_STATUS`) has no digit sprites, so the original goes from the release to the 1 s wait in 0.2 s and reaches rs8 after 1.25 s (1.89 - 2.06 s with a number or a message such as STR UP). The meter, the 4 s modal and the digits-present path already matched (+-0.12 s: item 1 meter 0.17 vs 0.15, etc.).

**Fixed** (`battle.c` stage 4): in real time, a spell / item whose results are all `RES_STATUS` waits 740 ms less (`--turbo` keeps its short fixed wait, so the digests do not move). After: FS2 c28 5.73 (-0.04), FS1 c28 5.77 (+0.02).

Weapon attacks were not measured and keep the old wait. Messages (item 6 = STR UP) count as digits (original 2.03 s).

**Effect windows that are not equal** (effect buffer set -> released, original vs port). These are **resolved in V19 (`v19-effect-windows.md`)**: generic effects cover the whole area, wave start / restart rules, FS2 APD scripts parsed wrong, FS2 spells 19 / 39 are their own sequences. The numbers below are the V18b state.

- FS2 19: 8.18 vs 5.78 (-2.40; FS2 19 is not FS1's MERMAID).
- FS2 39: 7.43 vs 4.75 (-2.68; three targets, the original runs the per-target animation in sequence).
- FS1 4: 7.04 vs 4.77 (-2.28, three targets).
- FS1 35: 7.65 vs 6.92 (-0.73).
- FS1 29: 6.72 vs 6.20 (-0.52 before the descent fix).
- FS2 c4 +0.31, FS2 c28 -0.35 (2.36 vs 2.02).
- FS2 items 3.00 / 2.90 / 2.98 vs 2.68 / 2.70 / 2.68 (-0.2 - -0.3).
- FS1 items equal (+0.01 / -0.15).

Spells 12 and 58 (the long waves) match (-0.06 / -0.04 / -0.01), so the wave gate (v17 doc) is wired but binds nowhere in these runs.

**Scene 8** (FS1 STAFF_ROLL): see the V10 table note in `v17-credits-voice.md`. Modelled for n8 only.

**`WAVE "*name"`**: implemented from the 16-slot table of FS2 `0x40e010`, see `v17-credits-voice.md` item 3.
