# UI flow suite (tools/uiflow): scripted "human" flows + per-frame invariants

Goal: catch automatically the kind of bug the owner finds by hand. The soaks (`--autoplay` / `--autobattle`) bypass the human input path, and the original-vs-port traces sample stable states. This suite plays the **mouse / keyboard path** (click a unit, click a tile, right-click popup, F-keys, dialogs, roster, save / load screens, drag) on the manual-kit saves and checks the state, the pixels and the timing of every frame. It runs headless (`SDL_VIDEODRIVER=offscreen`, virtual clock, ~1 minute for everything, deterministic).

```bash
python tools/uiflow/run_all.py                    # all flows, FS1 + FS2, prints a pass / fail table, screenshots of failures
python tools/uiflow/run_all.py --flow popup_items --game 1
python tools/uiflow/run_all.py --list             # flows
python tools/uiflow/run_all.py --build            # cmake + ninja first
python tools/uiflow/run_all.py --keep             # keep out/uiflow/<session>/ (save copies, stderr, ctl.log with UIFLOW_LOG=1)
```

Needs `build/farland.exe` (`FARLAND_EXE=...` for another binary), Python 3.12 + Pillow + numpy, the game data (`gamedata/FS`, `gamedata/FS2`: found by walking up from the repo, or `FARLAND_GAMEDATA`) and the kit saves (`manual_verify/saves/fs1|fs2`, or `FARLAND_KIT`). The kit saves are **copied** per session into `out/uiflow/<session>/saves` and handed to the engine with `FARLAND_SAVE_DIR`; nothing under `gamedata/`, `manual_verify/` or `extracted/` is written. Failure screenshots: `out/uiflow/fail/<check>__<session>.png`; machine-readable result: `out/uiflow/results.json`. Exit code 1 when a check fails.

## 1. Layout

| file | what |
|---|---|
| `tools/uiflow/run_all.py` | runner: every flow x (game, save), result table, failure screenshots |
| `tools/uiflow/harness.py` | `Session`: spawns `farland --turbo --ctl` on a save copy; `click / down / up / move / key / run / shot / setu / tile_xy`; records every frame and feeds the monitors |
| `tools/uiflow/helpers.py` | human building blocks: select, move toward an enemy, face, open popup, click a popup item (+ sub-menu), `ready_all`, `walk_pixels` ... |
| `tools/uiflow/monitors.py` | always-on invariants (section 3) |
| `tools/uiflow/flows.py`, `extra_flows.py` | the scripted flows (section 4) |
| `src/main.c` | `--ctl` (stdin / stdout driver) and `ev_push` (shared with `--input`); `set` / `tile` / `shot` / `textlog` commands |
| `src/trace.c` | `trace_probe()`: the trace record + a `"p"` probe object (popup items and rects, dialog state, overlays, floating numbers, text and control rectangles) |
| `src/text.c`, `src/bui.c` | log hooks (`uilog_text`, `uilog_rect`, `w95_popup_dump`), active only while `textlog 1` / probing; no behaviour change |
| `src/save.c` | `FARLAND_SAVE_DIR` now also applies to *loading* (it already applied to saving) |

### The `--ctl` protocol

`farland <game dir> [--fs2] --load N --turbo --ctl`: one command per stdin line, replies on stdout start with `@ `.

```text
run N emit        run N frames, one JSON state record per frame (trace schema + "p"), then "@ done"
state             one record now
click|down|up L|R X Y   move X Y   key|keydown|keyup NAME      queue input (consumed by the next frame, exactly as SDL events)
shot PATH         save the screen as BMP          textlog 0|1   record text / control rectangles (p.texts, p.rects)
tile X Y          screen centre of a tile ("@ T sx sy")
set SLOT FIELD V  test hook: hp mp st x y f moved acted charged (also in the town; the pose is refreshed when a map is up)    quit
dclick L|R X Y    double click (the second press has clicks = 2)       cam X Y   put the view at scroll X Y (clamped like the exe)
dump              test hook: vars, stock and the party records' moved / acted / pack ("@ vars ... inv ... units ...")
hook LABEL        test hook: run a battle hook label now, like the exe's 0x40c0f0 (event, label) ("@ 1" when it exists); hook EV:LABEL runs another event's label (FS2: leaves the town map first, as a location click)
```

Time is the virtual clock (`--turbo`: one frame = 16 ms), so a flow is reproducible to the frame. `--input FILE` (timed script) still works.

## 2. Reading the results

`PASS`: the check ran and held in every session of that game. `FAIL`: failed at least once (message + screenshot under the table). `n/a`: no flow reached the situation (it is **not** a pass). Checks are named `AREA-what`; `INV-*` are the always-on monitors.

## 3. Invariants (monitors.py, every frame of every flow)

| id | invariant | owner bug it targets |
|---|---|---|
| `INV-visible` | idle player phase: every alive unit with a sprite has vis=1, an animation and a pattern (not stale / hidden) | units invisible after loading a save |
| `INV-hp` | after an action the target's HP changed by exactly the number shown (damage -, heal +); base = HP the frame before the action started | HP not reduced after a hit |
| `INV-dead-target` | a weapon attack never names a unit that was already at 0 HP | dead unit still targeted |
| `INV-dead-pose` | HP 0 => state "dead" and, at rest, DOWN_DAMAGE pose | dead unit pose |
| `INV-overlay-idle` | blue / red tile overlays only while no unit walks and no action runs | red tiles while walking |
| `INV-dlg-button` | an open end-turn dialog's default button is not "pressed" unless a mouse button is held (`dlg_pressed`) | default button drawn pressed |
| `INV-walk-smooth` / `INV-walk-step-ms` | per-frame screen displacement of a walker (no stutter); tile step duration = the APD step time (exe: the step waits for the anim end; docs/engine/script-semantics.md: 160 / 300 ms run anims) | walk animation tick |
| `INV-text-box` | with `textlog`: every UI text line lies inside the smallest window / bevel control that holds its middle line | 身份 text wrap, roster text overflow |
| `INV-turn-banner` | 2 frames after a phase starts (player phase incl. after a load, enemy phase) the battle message is non-empty (`msg` / `msgleft`) | no turn banner |

Pixel checks inside flows: `DLG-buttons-vs-original` (the two buttons' bevel + focus ring against `out/dosref/compare/state9_confirm.png`), `PIX-f8-popup-*` (F8 popup of unit 2 against `f8_popup_at_pointer_original.png`), `PIX-roster-*` (roster sprites / stats against `state8_roster.png`), `INV-walk-pixels` (a screenshot per frame near the walker: the picture must change nearly every frame).

The reference captures are looked up under `out/dosref/compare` (found from the repo root); a missing capture skips that check.

## 4. Flows (flows.py / extra_flows.py) -- (game, save slot)

- `popup_items` (FS1 0, 6; FS2 2, 5): right-click a unit, click **every** item and sub-menu item, each must run its own command (action, spell, item, roster, map, end turn, objective, load, save, options), greyed items stay inert, hover opens sub-menus.
- `popup_f8_keys`, `popup_pixels`.
- `endturn_dialog_f10_first` / `_popup_first` (the first dialog of a fresh game shows a stale `dlg_pressed`): default button state / pixels, 否, Esc, Y.
- `move_attack`, `move_face_wait` (select, move, attack by clicks; move + facing + walk with a screenshot per frame), `cancel_undo` (right-click levels, wait + facing), `item_after_move` (item before moving; item after moving + facing), `cast_spell` (spell > range > confirm popup > 不施魔法 > again > 施魔法), `roster` / `roster_pixels` (F2 + tabs + text boxes), `enemy_identity` (click enemies, text vs dialog, Esc / Enter close), `fkeys_and_map` (F1 F2 F3 F5 F8 F10, whole-map click jump, drag scroll), `enemy_phase` (3 rounds: human attack, F10 + Y, whole enemy phase: walks / hits / targets / banner), `dead_units` (kill a 1 HP enemy by clicks; a dead party unit next to an enemy through enemy phases), `save_load` (F5 save screen row + button writes the file; F1 load screen restores it), `kit_flags` (do the kit saves load with the unit flags the checklist describes).

## 5. Results on master 1cb1f7f (+ the uncommitted fixes of the other agents are NOT included)

`python tools/uiflow/run_all.py`: 158 check cells pass, 15 fail, 0 flow errors, ~60 s. Failing checks:

| check | FS1 | FS2 | meaning |
|---|---|---|---|
| `DLG-buttons-vs-original` | FAIL | FAIL | dialog 是(Y) / 否(N) frame differs from the original capture in ~50% of its ring pixels (**the default button looks pressed**; matches the original only while the stale `dlg_pressed` is set) |
| `DLG-default-raised-state`, `INV-dlg-button` | FAIL | FAIL | the first end-turn dialog of a session has `dlg_pressed = 0` (never reset: `CMD_ENDTURN` / F10 set `dlg_focus` only) |
| `INV-turn-banner` | FAIL | FAIL | no message at player / enemy phase start (`set_msg(b, "", ...)`), also after a load |
| `INV-walk-smooth`, `INV-walk-pixels` | FAIL | pass | FS1: a walker's screen position is constant inside a tile step and hops 32 px every 160 ms (picture changes in 9 of 35 frames); FS2 slides |
| `ITEM-after-move-enabled` | FAIL | FAIL | after move + facing the unit has moved = acted = 1 and 使用道具 is greyed (per the owner's report this must stay usable) |
| `PIX-roster-sprites` | FAIL | n/a | roster sprites face the viewer, the original shows them from the back / side (39% of the box differs) |
| `KIT-flags` | FAIL | FAIL | kit saves load with every party unit moved = acted = 1 (FS1 3, 4; FS2 3, 5, 6; also FS2 2 and FS1 2, 7, 9) although the checklist needs the units ready (see docs/archive/manual-remaining.md) |

Owner bugs and what the suite says on master: default button pressed **detected**; no turn banner **detected**; walk tick not smooth **detected (FS1)**; item after move + facing **detected**; roster sprite facing **detected**; popup commands (fixed in 2532d3d) **detected on a mutated build** that reverts that fix (`POP-dispatch`: roster item did nothing); dead unit pose / dead target, units invisible after load, red tiles while walking, intermittent HP, 身份 wrap, roster text overflow: **not reproduced** on master by these flows (the checks pass, so they are fixed, or only occur in situations the flows do not reach; `INV-hp` was validated with a mutation that skips the HP change of odd hits, `INV-text-box` fired on a 1 px overflow before its containment rule was refined).

## 6. Limits / known quirks

- Not automated: sound / music and the *look* of animations (timing, fade, palette and pixels at fixed points are checked). Cursor ids, pointer warps, the FS2 town hub, the FS1 shop, the roster's menus and the dash attack are covered since 2026-12-02 (section 7). See docs/archive/manual-remaining.md.
- The first click after a modal screen closed is sometimes not seen by the battle; `open_popup` retries once (not a flow failure).
- Failure screenshots of monitor checks are taken when the current frame batch ends (a few frames later).
- Original-side recording (tools/origtrace) was **not** run for this suite: the original is keyboard-only and a DOSBox run costs minutes. Original reference values used instead: APD step times (docs/engine/script-semantics.md: run 160 / 300 ms), the existing captures (`out/dosref/compare/*.png`). For a state-timeline comparison of the same flow use `tools/origtrace` (docs/testing/state-trace.md section 11: injected WM_COMMAND for popup commands, cursor-word pokes) and diff against `farland --trace` of the same `--ctl` flow.
- Add a flow: write `def flow_x(s)` in `flows.py` using `helpers`, call `s.check(id, ok, msg, desc)`, list it in `FLOWS` with its (game, slot) pairs. Add a monitor: a class with `feed(sess, frame)` / `finish(sess)` in `monitors.py`, register it in `default_monitors()`.

## 7. Manual-checklist flows (2026-12-02): `tools/uiflow/manual_*.py`

The owner's manual verification checklist (34 items + 8 re-checks) is mostly answered by these flows; the per-item disposition is docs/archive/manual-remaining.md.

| module | flows |
|---|---|
| `manual_flows.py` | `identity_button` (pointer warp, button press / release), `cursor_shapes` (cursor ids, drag follows the pointer) |
| `manual_battle.py` | `popup_geometry`, `f8_order`, `click_moved_acted`, `turn_banner` |
| `manual_map.py` | `f3_map` (dots, cross, click jump, key behaviour), `scroll_limits` (drag / Shift-drag / whole-map click vs the exe clamp), `roster_move` |
| `manual_cast.py` | `cast_confirm` (no-target popup, undismissable popup, cast animation timing / fade / ripple / palette / EXP dialog), `item_use`, `dash_attack` |
| `manual_shop.py` | `shop_fs1` (needs the kit's `manual_verify/port` data copy) |
| `manual_roster.py` | `roster_equip`, `roster_items`, `roster_skills` (ITEM.DAT price / 2, resource-dialog button texts) |
| `manual_town.py` | `town_hub` (hotspots read from the original exe), `town_shops` |
| `manual_boss.py` | `boss_view` |

New probe fields: `p.cid` (current cursor id), `p.ptr` ([x, y, number of warps]), `p.world` (map size), rectangle order in `p.rects`. A flow can set `flow.kit_port = True` (run on the kit data copy) or `flow.env = {...}` (extra environment, e.g. `FARLAND_DEBUG=1`, whose `attack: ... dash N` log line `dash_attack` reads).

Run: `python tools/uiflow/run_all.py` (427 check cells at the time of writing, ~75 s).

## 8. In-process checks (2026-12-10): input sweep and bar test

Two checks that cover the failure classes uiflow was slow at, in one process each (no Python, no screenshots):

- **Input sweep**: `farland.exe <game dir> [--fs2] --turbo --selftest-input` (`tools/input_sweep.sh <1|2>` prepares a throw-away copy of the kit saves; `src/selftest_input.c`). One process opens every screen and modal box of one game (save / load / title list, the 確認 overwrite box, the save-failed retry box, roster tabs, shop, FS2 shop > roster child, unit dialog small / big, BGM / episode list, F12 quit box, F10 end-turn box, F11 options, the battle F8 popup with its sub-menus, the FS2 town popup, the FS2 yes / no questions, F1 / F2 / F5) and, for every enabled registered button (ui.c `g_btn`, the Yes / No box registry of bui.c, the popup items, the options OK / Cancel), on a freshly opened screen: (1) presses and releases the left button at its centre through main.c's own `dispatch_event` and asserts that the logical state changed (greyed popup items: that nothing changed); (2) presses on it and releases outside / on another button: nothing may happen; (3) where the button has a keyboard accelerator, the key must give the same state as the click. Output `input-sweep: N buttons, F fail` plus one line `screen/button: expected X got Y` per failure; exit 1 on failure. The hooks are `ui_test_*`, `w95_popup_items`, `bui_test_dialog_buttons`, `options_test_buttons`, `fs2_test_*`; the flag refuses to run without `FARLAND_SAVE_DIR` (it writes saves). Known and asserted differently: the port's own F11 options screen acts on the mouse press, not the release (printed as a `note:`).
- **Bar / number boundary test**: `bar_test <game dir> [--fs2]` (`tests/bar_test.c`, links the whole game minus main.c): renders the battle HUD panel, the roster rows and the EXP meter offscreen for the value pairs {0, 1, half, max, 149, 150, 151, 300, value > max, max = 0} and reads the lit / track lengths back from the pixels (the original's rule: lit = min(v, 150), track = min(max, 150), EXP 3 px per percent capped at 300); also the `%3d/%3d` fields of the roster stat page and the unit dialogs at 999 / 999.

Both run from `tools/check_all.sh`.
