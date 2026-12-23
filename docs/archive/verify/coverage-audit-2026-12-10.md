# Verification coverage audit (2026-12-10)

Read-only audit of what the three verification layers actually check, which draw / input paths exist in `src/`, where the holes are, and what the port may be copying from a flawed original. Nothing under `src/` was touched; nothing committed. Basis: `tools/check_all.sh`, `tools/regress.py`, `tools/uiflow/`, `tools/origtrace/`, `tests/`, `docs/verify/*`, plus a read of the draw and event code. The in-process input sweep / `bar_test` are being merged (they sit in a worktree, `src/selftest_input.c` + `tests/bar_test.c`); they are **not** counted below, and I did not review them.

Legend for "vs original": **ORIG** = compared against the original's RAM / pixels / exe constants; **SELF** = compared only against the port's own earlier output, a rule written by us, or a hand-made expectation; **NONE** = no check.

## 1. What is checked today

### 1.1 Gate (`tools/check_all.sh`, runs every commit; all fast, headless)

| Step | What it checks | Cases | Speed | vs original |
|---|---|---|---|---|
| lint, lint_selftest | repo hygiene, doc links, flags documented | n/a | seconds | n/a |
| rules_test | `rules.c` formulas on STAGE001 vs `docs/engine/battle.md` s12 numbers (values taken from the exe) | 91 CHECKs | ms | ORIG (exe constants, one stage only) |
| ai_test | AI plan of the first enemy phase of stage 1 prints plans, 5 asserts | 1 stage | ms | SELF (prints; the AI itself was diffed against the original in V4) |
| config_detect_test | game folder / CUE auto-detect | ~30 | ms | SELF |
| video_map_test | real mouse event window -> 640x480 mapping | 31 | ms | SELF (maths) |
| desc_fit_test | every ITEMCOM / MAGICCOM text fits the description box | 10 asserts over all texts | seconds | SELF (fit rule; box size from original captures) |
| wave_loop_test, wave_scan, se_probe | WAV decode, loop release, footstep / attack sound events | all WAVs | seconds to minutes | SELF |
| regress --smoke | first battle of every start event (FS1 1-50, FS2 0-17), `--nodraw --autoplay --autobattle`: won / lost / stall / crash / timeout, digest of results, data folder untouched | 68 runs | ~minutes, parallel | SELF (diff against `prev.json`; "lost / stall" are absolute failures) |

Not in the gate: `save_test` (113 lines, not wired), uiflow, origtrace, any pixel comparison, any `--draw` run (smoke uses `--nodraw`, so **no draw code runs in the gate except in uiflow / desc_fit**).

### 1.2 Layer 1: state (the strong layer)

| Tool | What | Cases | Speed | vs original |
|---|---|---|---|---|
| `tools/origtrace` + `diff.py` | original in DOSBox, RAM read at 30 Hz, JSONL aligned by scene (dialogue page) and battle snapshot (turn start / enemy phase end). Per scene: unit set, tile, facing, state, HP/MP/lv/exp, visible, anim name (+pattern), face id, BGM, script vars, gold, camera (tol 24 px), map, palette grade per class, **sprite feet screen pos `sx sy` (tol 6 px)**; plus timing, BGM timeline, palette excursions, battle actions | FS1 events 1-50 (V1, V20), FS2 events 0-17 (V21), spells / items 153 of 163 measured (V35), scripted defeats, AI, RNG sync | minutes per event (92 s Win95 boot + 40-300 s), manual / on demand | ORIG |
| `tools/origfarm` (V28-V35) | effect-window lengths, WAVE restart schedule, per-phase clocks, AVI audio | 143 of 153 spells / items | slow, batch | ORIG |
| `tools/regress.py --full` | FS1 1-50 (30 min virtual) + FS2 0-17 (60 min) soak | 68 | tens of minutes | SELF (outcomes) |
| `--verify-nodraw` | proves `--nodraw` changes nothing | n | minutes | SELF |

Weaknesses of this layer that matter for the player reports: the trace samples **stable states** (dialogue waits, turn boundaries), never a frame mid-walk, mid-effect or mid-popup; it compares unit **sprite position and pattern**, never what is drawn *over* the sprite. The depth key the original sorts by is not in the trace schema.

### 1.3 Layer 2: presentation (pixels)

| Tool | What | Cases | Speed | vs original |
|---|---|---|---|---|
| `tools/pixdiff.py`, `palcmp.py`, `v22cmp/v22reg` (DAC-corrected) | one-off screen captures (`C+F5` in DOSBox) vs port `--shots`; used in V6-V9, V14, V22, V25 for title, save list, F8 popup, popup titles, shop, roster pages, F10 box, town, shadow, bars, staff roll n31 / n33 | roughly 40-60 screens, once each, results in markdown | minutes each, manual | ORIG, but **one-time**: no stored golden, `private/` captures not in repo, no regression re-run |
| uiflow `PIX-*`, `DLG-buttons-vs-original`, `PIX-roster-*` | a few cells compare against `out/dosref/compare/*.png` | ~6 cells | with uiflow | ORIG-derived, **silently skipped if `out/dosref` missing** |
| uiflow monitors (`INV-*`) | per-frame invariants on state and text boxes (`INV-text-box`, `INV-visible`, `INV-overlay-idle`, walk smoothness) | every frame of every flow | with uiflow | SELF |
| `desc_fit_test` | text fits box | all item / spell texts | seconds | SELF |
| `scenesdump` | scene render demo | manual | - | NONE (no assert) |

There is **no automated pixel test of the map draw order, of the HUD bars, of dialogs, or of any screen in the gate**. Everything marked ORIG above was a human-driven comparison in a given session.

### 1.4 Layer 3: input

| Tool | What | Cases | Speed | vs original |
|---|---|---|---|---|
| uiflow (`flows.py`, `extra_flows.py`, `manual_*.py`; 36 flows) | scripted mouse / key flows through `--ctl` on kit saves: popup (every item and sub-menu), F8, end-turn box, move / attack / cancel / undo, spell / item casting, roster (stats, equip, items, skills), enemy identity, F-keys and F3 map, save / load, scroll limits, FS1 shop, FS2 town hub and shops, boss view, dash attack, loot | 427 check cells, ~75 s all, one process per session | slow-ish (process spawn, Pillow, kit saves, not in gate) | mostly SELF; the expected values for some come from the original (`A+o` in `manual-remaining.md`: geometry from the exe, DOSBox keyboard captures) |
| V22 / V25 `MOrig.mouse`, timer stub | synthetic mouse into the original: FS2 town menu, battle popup titles, shop, modal dialogs | ~10 screens | 92 s boot each | ORIG, one-time |
| `video_map_test` | window-to-game coordinate mapping | 31 | ms | SELF |
| (merging) in-process input sweep + `bar_test` | not yet counted | - | ms | - |

The original cannot receive real mouse input (host mouse never reaches the Win95 guest), so every mouse behaviour is verified against exe analysis or the single synthetic-click harness, never by recording a live human session.

## 2. Rendering and input surface

Status: **ORIG** = compared against the original (at least once, with a record in `docs/verify`); **SELF** = self-consistency / invariant only; **NONE** = no check; "(ORIG-1x)" means a one-time manual compare, no regression.

### 2.1 Draw paths

| Draw path (src) | Status | Evidence / gap |
|---|---|---|
| Map ground / parts, layer order `map_draw` (`map.c`) | SELF + ORIG-1x | order rule from disassembly (`engine-exe.md` 0x4357ef / 0x4157db); only EVENT25 stars and see-through (V14) frame-compared. **No per-stage check.** |
| Unit sprite draw order, depth key `unit_depth` (`field.c`) | SELF | trace has `sx sy pat` but not the draw key; walk-to-+x/+y destination-tile rule is port logic |
| Tile height / water / unit feet offset (`map_tile_world`) | ORIG (via `sx sy` at scene snapshots, tol 6 px) | covers stable frames only |
| Unit shadow (`shadow_draw`, `fx_shadow_draw`) | ORIG-1x (FS1 / FS2 saves) + uiflow `shadow` | `fx_shadow_draw` (script sprites) still on the old alpha path, not compared |
| Highlights / cursor / status overlay (`draw_hl_tile`, `status_overlay_draw`) | SELF | cycle phase from exe; no pixels compared |
| FS2 see-through dither (`draw_cell_dither`) | ORIG-1x (V14 layer 0) | layer 1 and Shift path "code-only" |
| Background parallax, weather (rain / snow / storm / stars / bolts, `weather.c`) | ORIG-1x partial | EV25 stars, bg bolt / candle / pal (origtrace bg*.py); storm battle flash "code-matched only" |
| Battle effects / pops / spell layers (`battle_draw`: fx layers, `sq` sprites, shake, split, zoom, satellite) | ORIG timing only (V19-V35 windows) | **pixels never compared**; B.EFFECT "unit redrawn over effect" draws the unit **without** the map's front parts (see gap G2) |
| Floating damage numbers | SELF | position / digits not compared |
| Battle HUD unit panel + HP / MP bars (`bui.c bui_unit_panel`, `bar`) | ORIG-1x (V22 measured 1 px / MP; eb97788 re-did) | no regression; the MP-bar halving escaped once; bar_test pending |
| Hint box, message frame, turn arrows, EXP dialog (`bui_hint / message / turn_arrows / exp_dialog`) | ORIG-1x (message string via `INV-turn-banner`, arrows / EXP: V3 anim windows) | pixels SELF |
| Win95 popup menu (`bui.c` W95Popup, F8, right-click, sub-menus) | ORIG-1x (V7 / V22 / V25 popup titles, positions) | geometry cells in uiflow (`popup_geometry`) SELF |
| Win95 dialogs (end-turn, confirm, `w95_dialog_draw`) | ORIG-1x (F10 box 0.10) + uiflow `DLG-buttons-vs-original` (skipped if capture absent) | |
| Event dialogue box, text, portraits (`game_draw` -> `g->ui`, `face[]`) | state ORIG (face id, page text) / pixels NONE | box frame art and portrait crop (176 rows) never pixel-compared |
| Picture / blank / fade (`g->picture`, `blank`, `palfx`) | ORIG (palette grade per class, `palcmp`) | pixels NONE |
| Shop (`ui.c shop_draw`, `qty_draw`) | ORIG-1x (V8 captured, V22 / V25 numbers) | "port keeps own skin"; bold numerals, FS2 header not measured |
| Roster 4 pages, stats, unit sheet (`roster_draw`, `unit_draw`, `stats_draw`) | ORIG-1x (scores 0.16-0.22) | description frame bug escaped |
| Save / load slots, overwrite box (`slots_draw`, `slots_ask`) | ORIG-1x text; uiflow `save_load` | overwrite-box click escaped; draw SELF |
| Lists: BGM, episode chooser, identity (`list_draw`, `who_draw`, `menu_draw`) | NONE / code-only | "not reachable in original" (V8) |
| Title, launcher (`launch.c`), options (`options.c`) | title ORIG-1x (0.99 = deliberately re-skinned); launcher + options = port-only UI | no original exists |
| Opening / ending / FS2 scenes (`scenes.c` f2g / f2o / f2end, `credits.c`) | ORIG timing + ~21 frames (V14 0.0x scores), V17 per-scene timers | pixels of most scenes SELF |
| FS2 town map (`fs2.c draw_town`, hover labels, menus, EXP) | ORIG-1x idle frame (0.044) | hover labels / right-click menus "unverified live"; uiflow `town_hub` expected values from exe |
| Text rendering (`text.c`, glyph, outline, bold, big5 / codepage) | NONE vs original | `+` vs `十` reached the player; hinting listed as "remaining difference" |
| Video scaling / DPI / fullscreen (`video.c`) | SELF (`video_map_test` covers input only) | |
| Cursors (`cursors.c`) | uiflow `cursor_shapes` ids | shapes SELF |

### 2.2 Input handlers

| Handler | Status |
|---|---|
| Main loop dispatch (`main.c` ~740-815: F-keys, F11 options, F12 quit, swap mouse, shift drag) | uiflow SELF (`fkeys_and_map`) |
| `battle_key` / `battle_mouse` / `battle_mouse_up` / `battle_motion` | uiflow SELF; ORIG only for keyboard (V2 note: original ignores arrows after first command) |
| W95 popup mouse / key (`w95_popup_mouse / key`) | uiflow every item (SELF) + ORIG-1x geometry |
| End-turn / confirm dialogs | uiflow SELF + ORIG-1x look |
| `ui_event`: who, leave, menu, qty, shop, roster, unit, slots_ask, slots, list | uiflow SELF for roster, shop FS1, save/load; qty / list / who partly; **double-click on shop rows, hover cursors, wheel: not verified live (V22 s7)** |
| FS2 `fs2_town_event`, `exp_event`, `menu_event` | uiflow `town_hub / town_shops` SELF (hotspots from the exe) |
| `options_event` | port-only UI, no uiflow flow found |
| `quit_dlg_event` | no flow found |
| Script click advance (`game_click`, any key advances dialogue, Ctrl fast-forward) | `--autoplay` bypasses real input; uiflow plays a few |
| Scenes / credits input skip | NONE |
| Real SDL window mouse mapping (`video_map_event`) | video_map_test SELF |
| Launcher (`launch.c` events) | `config_detect_test` covers detection, not the dialog |

## 3. Gaps ranked by player-visible risk and the fast check for each

Cost = writing it once; run = per full run. All proposals are in-process (link `map.c`, `field.c`, `res.c`, `apd.c`, `bui.c` etc. as `bar_test` does) or extend the existing `--ctl` / trace so a case costs milliseconds.

| # | Gap | Why it ranks here | Proposed fast check | Cost / speed | Compares against |
|---|---|---|---|---|---|
| G1 | Map draw order / sprite occlusion (the FS1 tree-crown report; same class: units behind cliffs, bridges, gates, units redrawn over front parts) | Drawn in every battle and event frame; every stage has trees / walls; nothing checks it; the original's key is not in the trace | **`draworder_test`**: for every FS1 stage (64 maps) and FS2 map (~100), put a probe sprite (the real unit pattern bbox) on every tile and render it twice: with `map_draw` + `draw_sprites`, and with an independent reference painter that sorts all (cell parts, sprites) by the documented key `(x+y, part-flag / priority)` from `engine-exe.md`. Assert pixel equality, and **report for each tile the number of sprite pixels covered by a front part and the id of the covering part** so reviewers can scan tiles where a unit stands on low ground (water, height 0) behind a tall crown. Then extend with unit pairs on adjacent diagonals and with a walking unit (`dx`, `dy` = +-1 mid-step, uses `unit_depth` destination rule). Add the field `dk` (draw key) and `prio` to the origtrace unit record (original: sprite instance sort words) so scene snapshots diff the key too: this turns it into **ORIG** for key + position, and the reference painter's rule becomes data-checked | ~300 lines C, 1-2 days. Per case ~1-2 ms (640x480 blit); full tile sweep = 160k tiles = minutes, or restrict to tiles where a front part bbox overlaps the unit bbox (~5-10 % of tiles) = seconds. Fits the gate with a stage subset | SELF vs the exe-derived rule; ORIG for the key once `dk` is traced |
| G2 | Effects / pops / satellite draw: layer order of fx vs map front parts vs units (`battle_draw` redraws the unit on the effect tile over everything, and effect layers draw above tree crowns) | Every spell; the unit redraw at line ~6808 ignores the map's front parts, so a unit hit by a B.EFFECT spell on a tile behind a tree can pop in front of the crown for the effect's duration | Extend `draworder_test`: render frame with effect active on tile T (use the APD of a spell with B.EFFECT layer) and assert that the pixels where the map front parts cover the tile are identical with / without the effect redraw. One in-process case per (stage, effect layer): ~2 ms. Original side: one-time capture of one spell cast behind a tree to settle which is correct (V3-style DOSBox, 92 s) | 0.5 day after G1; ms per case | SELF now, ORIG after one capture |
| G3 | Dialogs / text boxes / popups / HUD pixel layout (overwrite-save, description frame, MP bar, `+` glyph all landed here) | 4 of the 5 player reports; one-time manual captures only, no regression, `out/dosref` skip on absence | **Golden pixel table for UI atoms**, built once from existing original captures (the DAC-corrected `private/verify` PNGs) and stored as small *hashes / rect lists* (not images) in the repo: for each atom (HUD frame, bar at HP / MP = 0, 1, 50, 149, 150, 151, 999; description frame; message frame; popup list; confirm dialog; slots_ask box; roster pages; shop frames), render in-process (offscreen surface, `bar_test` style) and assert row / column occupancy profiles (first / last lit pixel per row, count per row) match the original's within tolerance. `+` / `十`: assert the glyph bitmap of each full-width symbol vs the original font rendering of the same code (render in the original once via guest GDI call, or from the exe's font table) | 1 day per family, mostly reading the existing captures; run = ms per atom, whole suite < 2 s | ORIG (profiles extracted once from the original, stored as data) |
| G4 | Input coverage of modal screens and rarely reached branches (overwrite-save click, shop rows, qty, lists, options, quit dialog, town hover) | uiflow is per-flow and slow; the owner finds these by clicking | **Input sweep in-process** (the merging work): for every screen state, enumerate its hot rects (from `p.rects` / the `uilog_rect` hooks) and click the centre and 4 corners of each, plus every key (arrows, Enter, Esc, Space, F1-F12, Y / N, digits), asserting: no crash, state changed or stayed *per a table of the exe's accelerators*, and **every drawn control rectangle is hit-testable and vice versa** (rect drawn <=> rect clickable). Add the "no dead rectangle" check across ALL draw functions via `uilog_rect`. | ms per input, whole screen set < 1 s; table of expected reactions 1-2 days | SELF; expected table from exe + `manual-remaining.md` |
| G5 | Text rendering fidelity (full-width symbols, bold, outline, hinting, line break rules) | `+` vs `十`, punctuation at line start, bold shop numerals: each a different glyph / metric bug | **Glyph audit**: for every code point used in any game string (EVENT*.DAT, ITEM / MAGIC tables, UI strings; ~3-5 k distinct) render with `text_draw` and assert: width == expected from the original's metrics (font table), no blank glyph for a mapped code, ink count within bounds of the same glyph in the original font, and a pairwise table of "visually confusable" pairs (`+`/`十`, `0`/`O`, wide/narrow) that must differ in ink-shape hash. Original side: dump the original's rendered glyph widths once with the origtrace guest reader (GDI `GetCharWidth`) | 0.5-1 day; ~5 k glyphs x 50 us = < 1 s | ORIG (widths, ink) for the metrics, SELF for confusables |
| G6 | Frames mid-motion (walk, effect, popup open) vs the original | trace only at stable states; V22 notes the original cannot be driven with the mouse | Sample the original at 30 Hz during a scripted battle action (sampler already runs) and let `diff.py` compare the **per-frame `sx sy anim pat`** for the actor with a tolerance; today it compares only scene snapshots. Fast on the port side (`--nodraw`); original side is the existing slow path but run once and stored as a small JSONL in `out/` | 0.5 day; port side seconds | ORIG |
| G7 | Scenes (opening, endings, FS2 f2g / f2o) pixels | player sees them once, but they are the "ending", highest emotional cost of a bug; only timings and ~21 frames compared | Take 5-10 keyframes per scene from the original once (C+F5), store `palette-histogram + 16x12 downsample` (not full images); `scenesdump` renders the same time offsets in-process and asserts a distance bound | 1-2 days; ms per keyframe | ORIG |
| G8 | Draw code never runs in the gate (`--nodraw` smoke) | A draw crash or a NULL surface after a refactor is only found by uiflow / by hand | Add `regress --smoke --draw` for 6 representative events (one per map family / weather) with `--shots` every N s checking "not all black, not identical to previous, no NaN": cheap smoke for the draw path | 1 hour; ~1-2 s per event | SELF |

Smaller items: `save_test` is not wired into `check_all.sh`; uiflow is not in the gate (75 s, needs kit saves + Pillow); `fx_shadow_draw` on the old alpha path; FS2 map 78 / 35-37 storm flash "code-matched only".

### 3.1 On the occlusion example, from the code (not a diagnosis; another agent owns that)

- The port follows the documented rule exactly: per diagonal `t`, parts with flag 0, then sprites with key `t`, then parts with flag 1 (`map.c map_draw`). A unit one diagonal behind a tree is therefore covered by the crown's flag-1 parts if the crown's part bbox reaches down to the unit's feet. That is also what the original does (it has no see-through in FS1).
- What can still differ and is **not** guarded: (a) the **unit's depth key** (`unit_depth`: destination tile when walking to +x / +y) vs the original's sprite sort key; (b) the **tile height used for the unit's y** (water tiles; `map_tile_world`) vs which diagonal the crown cells sit on; (c) a unit redrawn after the map (battle effects, see G2); (d) which flag a part gets in the loader for tall tree cells. G1's reference painter + `dk` trace field would catch (a), (c), (d) mechanically and expose (b) in the tile report.

## 4. Places where the ORIGINAL looks buggy or poor, and the port copies it (owner decides; nothing changed)

| # | Observation | Evidence | Port behaviour | Class |
|---|---|---|---|---|
| O1 | **FS1 has no see-through**: units behind tree crowns, cliffs, walls lose their body (only FS2 got the `EnablePermiation` option) | `engine-exe.md` order rule; `map.c` see-through is FS2-only | copied (FS1 hides the body); the FS1 event report is likely this | design flaw; a port-side FS1 see-through option would be an owner decision |
| O2 | FS1 EVENT50 staff list is black for the whole 121 s (stale layer order list read off the stack) | `v17-credits-voice.md` | **already deviates** (draws the crawl), listed in README | real original bug (fixed by choice) |
| O3 | AI quirks: runs the weapon-range scoring for units out of reach (own-tile +10 base); spell casters only walk and turn, then the unit is run again; `0x40a4a3` leaves the nearest-distance counter uninitialised so stationary enemies never turn (FS2 not traced) | `ai.c` "(quirk)" lines 181 / 570, `battle.md` 665, `v3-v5-battle.md` 112 | copied on purpose | balance / AI behaviour |
| O4 | After the first command of a unit the original ignores arrow keys (last-tile words cleared) | `v2-scripted-defeats.md` 27 | copied | input quirk |
| O5 | Effect timing depends on host CPU: e.g. FS1 c4 ripple items restart at 300 ms, with one 459 ms gap = the frame cadence of a CPU-bound draw loop; many spells differ 0.1-1.5 s between original and port and 19 FS1 windows are forced by a **fitted table** (`fx_fit_window`) | `v35-per-phase-and-coverage.md` A3, B4 | port reproduces the measured median, not a mechanism | original non-determinism; port timing is a fit, not a rule |
| O6 | Bars capped at 150 px: HP / MP above 150 draw identically, so a unit at 151 and 400 looks the same | `eb97788` (exe 0x436d31 / FS2 0x43ea2e) | copied | UX limit |
| O7 | `SPR_OFFSET` places a script sprite at an absolute **screen** pixel (ignores the scroll) while the unit keeps its tile record; SYS 16 / 17 effect units share unit 9's pixel but keep junk tiles | `v6-v11.md` V6 | copied | script semantics; breaks if the camera moves |
| O8 | Walking sprite in FS1 hops 32 px every 160 ms (no interpolation), FS2 slides | `ui-flows.md` s5 (`INV-walk-smooth`), FS1 only | status after the later fixes not re-read; if still so, copied | animation roughness |
| O9 | FS2 EVENT3 second battle: unit 2 fights alone with 1 and 3 hidden; winnable only with a better weapon; autobattle (no shopping) loses | `fs2-verify-report.md` | faithful rule (exe 0x4031fe) | difficulty spike / design |
| O10 | Original battle popup cannot be dismissed with Esc / F10 / Alt after a mouse-opened popup, and several dialogs are keyboard-only without a tile cursor until a mouse move | `v22-mouse-ui.md` s1, `system-ui.md` 10.2 | harness limit more than a game bug; port follows exe rules | likely harness artefact, flagging only |
| O11 | (Suspicion, unverified) B.EFFECT redraws the unit over the tile without the map's front parts (tree crown), so for the effect's duration the body pops in front of cover | `battle.c` ~6800 vs the exe's `0x408ab6` path | port does this; whether the original does is open (see G2) | possible original glitch or port divergence |
| O12 | (Suspicion, unverified) the depth key of a walking unit uses the destination tile only when stepping toward +x / +y, so a unit crossing behind a tree may flip in front / behind mid-step | `field.c unit_depth` | port logic, not traced | unknown until `dk` is traced |

## 5. Bottom line

- State layer: strong and original-backed, but sampled at stable points only.
- Presentation: nearly all original comparisons are one-time manual captures with notes, no stored goldens, none in the gate; the gate does not even run draw code.
- Input: uiflow is the only automation, self-referential (expected values written by us or read from the exe), slow, not in the gate; the original cannot be driven by mouse so mouse parity is exe analysis only.
- Cheapest, highest return: G1 + G2 (draw-order sweep + `dk` in the trace), G3 (UI atom profiles from existing captures), G5 (glyph audit), G4 (the in-process sweep already merging; add the "drawn rect <=> clickable rect" check).
