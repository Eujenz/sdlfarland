# Canonical captures of the original (where they are, what they show)

Look here and run `python tools/capture_index.py` (writes `out/captures.tsv`: path, game, scene guess, size, mtime, origin, flag; `--grep TEXT`, `--scene S`, `--game 1|2`, `--origin orig` filter the printout) **before** booting the original again. A boot costs about 800 MB of disk and 1.5 to 2 minutes; the files below cost nothing.

All images are 640 x 480 unless noted. They live under git-ignored `out/` (not in the repo, so they exist only on the developer machine), except the golden data in `tests/data/`. Scene names in the TSV are guesses from file names; the tables below were checked by name and by the reports that cite them (`coverage-gaps-2026-12-10.md`, `v7v8` in `v6-v11.md`, `v28`..`v32`). Game column: 1 = FS1, 2 = FS2, "?" = not in the name (the report says which).

## Captures by screen (original game, one frame each)

| Screen | Game | File (under `out/`) | Used by |
|---|---|---|---|
| Yes / no box, end turn | 1 | `dosref/compare/yesno_endturn_original.png`, `state9_confirm.png` | `ui_atom_test` atom `yesno_endturn` |
| Yes / no box, end turn | 2 | `dosref/compare/fs2_yesno_original.png`, `v32/fs2cap/yesno.png` | atom `yesno_endturn_fs2` |
| F8 popup menu | 1 | `dosref/compare/f8_popup_at_pointer_original.png`, `state7_popup_menu.png` | atom `popup_f8` |
| F8 popup menu | 2 | `dosref/compare/fs2_popup_original.png`, `v32/fs2cap/popup.png` | atom `popup_f8_fs2` |
| Roster (F2) as it opens, stats / equip / skill / items pages | 1 | `dosref/compare/roster_open_original.png`, `roster_open_tab1_original.png`, `roster_kit5_original.png`, `state8_roster.png`, `v32/fs1cap/r*.png` (pages and tabs); side by side with the port: `dosref/compare/v7v8/roster_{stats,equip,skill,items}_orig_port_diff.png` | atoms `roster_*` |
| Roster | 2 | `dosref/compare/roster_fs2_kit6_original.png`, `v32/fs2cap/roster.png`, `v7v8/fs2_town_f2_orig_port_diff.png` | atom `roster_stats_fs2` |
| Save list / load list (empty slots) | 1 | `dosref/compare/v7v8/ingame_save_*`, `ingame_load_*`, `fs1_title_list_*` | atoms `slots_*` |
| Save list with used slots, load list with used slots | 1 | `dosref/compare/save_used_row1_original.png`, `save_used_row3_original.png`, `load_used_row3_original.png` | atom `slots_load_used` |
| Save overwrite ask | 1 | `dosref/compare/save_overwrite_original.png` (the older "no original capture" note in coverage-gaps predates this file) | not an atom yet |
| Save / load list, town | 2 | `dosref/compare/v7v8/fs2_town_save_*`, `fs2_town_load_*`, `fs2_title_list_*` | atom `slots_save_fs2` |
| Shop list and quantity box | 1 | `dosref/compare/shop_fs1_list_original.png`, `shop_fs1_qty_original.png`, `v32/shop1/f00..f05.png` (frames) | atoms `shop_fs1_*` |
| Shop | 2 | none usable: `v32/fs2shop/s0..s5.png` show the Win95 desktop (the injected-save route falls out of the game) | see `agent-map.md` s4 for the `v29shop.py` route |
| Battle HUD, unit panel, enemy panel | 1 | `dosref/compare/battle_idle_pointer_original.png`, `battle_f10_before_original.png`, `state3_4_enemy_panel.png`, `v32/fs1cap/b0.png` | HUD atoms, `bar_test` |
| Battle HUD | 2 | `v32/fs2cap/b0.png` | |
| Move / attack range hint, EXP dialog, facing arrows | 1 | `dosref/compare/state1_2_move_attack_hint.png`, `state5_exp_dialog.png`, `state6_facing.png` | recorded, not an atom (ornate art) |
| Whole map (F3) | 1 | `dosref/compare/f3_whole_map.png` | |
| Win condition (objective) popup | 1 | `v32/fs1cap/objective.png`: a map view only, the message did not appear (`bui_message` not reachable) | |
| Options (F11) | 1 / 2 | `dosref/compare/v7v8/options_*`, `fs2_town_options_*` | |
| FS2 town map | 2 | `dosref/compare/v7v8/fs2_town_orig_port_diff.png` | |
| Field / dialogue frame | 1 | `dosref/compare/v7v8/field_orig_port_diff.png` | |
| Mouse cursors | 1 | `dosref/compare/cursors_exe_vs_original.png` | `src/cursors.c` |
| Win95 desktop / launcher | 1 / 2 | `dosref/capture/boot_*.png`, `origtrace/inst*/capture/boot_*.png` (junk, see below) | |
| Owner screenshots of mouse-only states | 1 | `dosref/user_shots*/*.png` (the TSV tags them "port" from the folder name; they are the owner's screenshots), `../Screenshots/` | mouse-only states |

Other frames that are **port** output, not the original: `out/review*`, `out/after_ui`, `out/hud`, `out/boss`, `out/uidump`, `out/draw_smoke`, `out/demo/shots*`, `out/origfarm/pshots`.

## Event scenes (not images)

The original's event scenes are state traces, not screenshots; see `docs/testing/state-trace.md` and the evidence references in `v1-*.md`, `v2-scripted-defeats.md`, `v21-fs2-story.md`.

| Data | Where | Notes |
|---|---|---|
| Per-event original traces (JSONL) | `out/origfarm/cmp/*.jsonl` (compare dumps, `g1_N` / `g2_N`), `out/demo/orig.jsonl`, `private/archive/verify/v2-evidence/*.jsonl.gz` | the V1 `oN.jsonl` of `v1run.py` / `multi.py` go to `out/v1/`, `out/multi/` (absent now) |
| Kit saves (original format, one per event) | `../manual_verify/saves/`, `private/verify/saves/SAVE01..25.DAT` | used by input sweep, uiflow, `make_manual_kit.py` |
| Effect-window measurements of spells / items | `out/origdb/*.json`, `origdb_v34`, `origdb_v35`, `origdb2`, `origdb1w`, `origdb4w` (171 to 177 files each, mergedb merges) | `compare.py` |
| Walk-key measurement | `out/v31/walk*.jsonl` | O12 |
| DOSBox save states of the original in battle | `out/origfarm/snaps/{fs1-battle,fs1-t1,fs2-battle,fs2-t2}` (about 1 GB each) | `origfarm/run.py` |

## Golden data in the repo

| File | Content |
|---|---|
| `tests/data/ui_atoms.txt` | UI geometry (rectangles, text bands, pixel probes) extracted from the captures above by `tools/extract_ui_profiles.py`; read by `ui_atom_test` |
| `tests/data/ui_atoms_exceptions.txt` | the named differences between port and original (each is documented or left for the owner) |
| `docs/archive/verify/v2-evidence/` | gzip traces cited by `v2-scripted-defeats.md` |

## Missing (do capture these, once)

| Screen | Status |
|---|---|
| `bui_message` box (chest found, cannot carry, turn banner) | not reachable by keyboard in the saves on hand; no capture |
| FS2 shop frame and quantity box | route exists (`v29shop.py`) but no PNG on disk |
| Description box in the shop, FS2 popup on a unit, hint box | no capture |
| Yes / no focused left button frame | the cited 2026-12-06 captures are not on disk (exception `YESNO-DEFAULT-FRAME-LEFT`) |

## Duplicates and junk (reported by `capture_index.py`, nothing deleted)

Run date 2026-12-10: 5,225 files and 1.29 GB scanned under `out/`, `docs/`, `tests/data/`, `private/`; 1,833 duplicate files (506 MB); 4,217 files flagged junk (1.09 GB). The bulk: `out/demo/shots*` (3,752 PNG frames of a demo, 645 MB), `out/draw_smoke` (A / B runs, regenerated by the gate, 151 MB), `out/origfarm/pshots` (296 MB), Win95 boot frames (`boot_*.png`, 85), `out/origtrace/inst177|178/capture`, `out/v32/fs2shop` (desktop fallback), `out/ok1.bmp` / `ok2.bmp` / `pkg_ok1.bmp`.
