# Coverage gaps G8, G5 and G3: what the gate checks now (2026-12-10)

Follows `coverage-audit-2026-12-10.md`.  Every check is wired into `tools/check_all.sh`; none takes a screenshot flow.  Numbers are from the run on the
development machine (16 cores, unoptimised build).

| Check | What | Cases | Time |
|---|---|---|---|
| `draw_smoke` (G8) | `tools/draw_smoke.py`: FS1 events 7, 8, 12 and FS2 events 14, 15 run **with drawing** (offscreen, `--turbo`), twice each, up to the first battle: clean exit, battle reached, no blank frame, the frames change, run A and run B hash-identical | 5 events x 2 runs, 168 checks | ~8 s (parallel) |
| `save_test` | save round trip, 5 slots + the original `SAVE` folder (existing test, now a CMake target in the gate; its `Unit.name` check was stale: the name is not in the save record) | 1310 checks | 0.3 s |
| `glyph_audit` (G5) | every code point of every displayed string at its face and size (see below) + the confusable-pairs table | 8389 strings, 50 contexts, 17657 (context, code point) cases, 35305 checks | 0.9 s |
| `ui_atom_test` (G3) | UI atoms rendered in-process, compared with geometry extracted once from the original's captures (see below) | 8 atoms, 1430 cases | 0.4 s |

## G5 glyph audit

`tests/glyph_audit.c` (hooks: `text_decode_char`, `text_glyph_probe`, `credits_line_info`).  Sources and the face / size they are drawn at:
event SAY / speaker / title / objective / FS2 SYS text of both games (game font, 16 px and every `[Snn]` size), ITEMCOM / MAGICCOM (roster 12 px and shop
16 / 13 px boxes of `desc_box.h`), RACECOM, item / magic / race names, OPENING / ENDING / STAFFLST / STAFF.LST at the sizes `credits.c` lays them out, and
every Big5 literal written with hex escapes in `src/` (209).  Asserted per character: it decodes, some face provides it and it leaves ink, the advance of
`text_measure`, a one-character `text_wrap` line and `text_draw` equal the advance the wrapper uses, a full-width character is one cell wide, the ink stays within the cell
(3 px).  Result: 0 missing, 0 empty, 0 advance, 0 overhang.  Named data exceptions (reported, not failures): a stray `0xFF` byte starts the FS1 EVENT06
SAY at 0x79b (drawn as one blank cell), DOS EOF `0x1A` at the end of FS1 ENDING.TXT and FS2 STAFFLST.TXT, a tab in FS2 STAFF.LST (drawn as a blank cell the
size of the line).  The advance is checked against the port's own face metric, not against the original's GDI widths (no original width dump exists).

### Confusable pairs (data; nothing but plus / ten is asserted and nothing was changed)

Faces: g = game font, p = PMingLiU (UI face 1), m = MingLiU fixed pitch (UI face 2), then the pixel size.  "identical" = same bitmap, offsets and advance;
"within 2 px" = at most 2 pixels differ.  Full table with the number of differing pixels per face: `out/glyph_audit/confusables.txt` after a run.

| Pair | Identical at | Within 2 px at |
|---|---|---|
| ＋ U+FF0B / 十 U+5341 | none (asserted) | none |
| 一 U+4E00 / ー U+30FC | none | g12 g13 g14 g16 p12 m12 |
| 一 / － U+FF0D | none (same ink, other position: p12 m12) | p13 m13 |
| ー / － | none | none |
| 一 / ─ U+2500 | none | p12 p13 m12 m13 |
| 一 / — U+2014 | **p12 m12** | p13 p20 m13 |
| 一 / ― U+2015 | none | p12 p13 m12 m13 |
| 0 / O | **m12 m15** | none |
| 0 / Ｏ U+FF2F, O / Ｏ, 0 / ０ U+FF10 (same ink at m16), O / ０, ０ / Ｏ, 0 / ○ | none | none |
| 口 U+53E3 / ロ U+30ED | none | none |
| 二 U+4E8C / ニ U+30CB | none | none |
| 卜 U+535C / ト U+30C8 | **p12 m12** | none |
| 力/カ, 夕/タ, 工/エ, 八/ハ, 三/ミ | none | none |
| l / I | **g13** | g14 g15 g20 p12 m12 m15 |
| l / 1, I / 1 | none | m12 m13 m15 m16 (l/1), m13 (I/1) |
| half-width digits 0-9 / full-width ０-９ | none (０ has the same ink as 0 at m16 only) | none |

Owner decision list: 0 / O at the 12 and 15 px MingLiU strikes (FS2 dialogs), 卜 / ト and 一 / — at the 12 px strikes of both UI faces are the same bitmap in the font itself
(like ＋ / 十 was).  Whether the strings of the game ever put these side by side was not checked.

## G3 UI atom profiles

`tools/extract_ui_profiles.py` was run once on the captures (`out/dosref/compare`: the pure originals `f8_popup_at_pointer_original.png`, `state9_confirm.png`
right half, `v7v8/*` left third) and wrote `tests/data/ui_atoms.txt` (~900 lines, no images): solid chrome-colour rectangles (black / dark grey / white / navy,
sides >= 8 px; the capture's 6-bit DAC gives white = 0xFC), text bands, the HP bar.  `tests/ui_atom_test.c` links the whole engine except `main.c`,
draws the same atoms with the port's own functions, offscreen, on a magenta ground, extracts the same way and demands: every original rectangle exists
exactly, the port has no other one, every text band is exactly where the original's is.  Differences that are documented or unresolved are named in
`tests/data/ui_atoms_exceptions.txt`; atoms with unresolved differences have a **baseline** (the count may not grow; the list is written to `out/ui_atom/<atom>.txt`).

| Atom | Capture | Result |
|---|---|---|
| F8 popup menu (frame, separators, check, sub-menu arrow, 10 text bands) | f8_popup_at_pointer_original | exact after the fix below |
| yes / no box (end turn) | state9_confirm right half | exact except 2 named findings |
| unit panel, right side | f8_popup_at_pointer_original | HP bar exact (x, y, length, rows); the panel's text and ornate frame are not chrome-class colours, not covered |
| roster stats / equipment / skills / items | v7v8 `roster_*` left third | baseline 46/47, 28/28, 29/24, 44/37 missing / extra rectangles |
| save list (30 empty slots) | v7v8 `ingame_save` left third | baseline 10 / 9 |
| description box (roster) | the three roster pages above | the documented padding is the named exception `DESC-PADDING` |

### Fixed: popup sub-menu arrow

The original's arrow (F8 capture, the 使用道具 and 系統 rows) is 4 columns of 7 / 5 / 3 / 1 rows at x 487..490, y 265..271 for a row at 261; the port drew 8 / 6 / 4 / 2 rows, 1 px
right and 1 px low.  `bui.c`: `ax = box.x + box.w - 13`, `ay = ry + 4`, heights `7 - 2k`.  Guarded by the popup atom (the arrow is a text band of the atom).

### Mismatches left for the owner (nothing changed)

1. **Yes / no box, focused left button**: both original captures show the black focus frame without its left column (x 278); the port draws the full frame.  The 2026-12-06 note in
   `bui.c` says 278..343 was captured, those captures are not on disk.  Needs a fresh capture before anyone touches it (named exception `YESNO-DEFAULT-FRAME-LEFT`).
2. **Hot-key underline of push buttons**: the original underlines 9 px (yes / no box 否(N): x 391..399; save list buttons: 9 px at y 393); the port draws 8 px from x 392 (394 in the save list), i.e. 1 px
   narrower, and 1 px low in the save list.  The offsets differ per button, so no single change fixes it (named exception `YESNO-UNDERLINE-9PX`; the save-list part is in its baseline).
3. **Roster pages** (equipment / skills / items): the four slot boxes of the equipment page are 1 px shorter than the original's and the fourth one starts 1 px low
   (pitch 39, 39, 40 against the original's 39, 39, 39); the 持有物 box of the equipment page and its twin on the other pages show the same 1 px; the 角色一覽 caption is 3 px narrower in the port (bold face).
   Tab labels and the 移動 / 關閉 labels differ by 1 px in a few strokes.  Roster stats: the name / race frame is 2 px wider in the port and its right edge 1 px off, the tab row differs
   in the selected / focused tab frame (the capture's focus state is not known).  All counted in the baselines; the lists are in `out/ui_atom/`.
4. **Save list**: the bottom white edge of the list is 1 px longer in the port; the port draws a white scroll-bar edge (x 526) the original does not.

### Missing captures (not invented)

| Atom | State |
|---|---|
| message box (`bui_message`, centred frame at y 210) | no capture of the original on disk |
| save-slot overwrite ask | the port's own render is in `out/review2`, no original capture (the box reuses the yes / no box geometry, which is checked) |
| shop frame (FS1 / FS2), quantity box | V8 / V22 numbers are in the markdown reports only; no image of the original on disk |
| FS2 versions of the roster, popup and yes / no box (`roster_fs2_kit6_original.png`, `fs2_town_*`) | the capture exists but is not extracted yet (FS1 first) |
| hint box, EXP dialog, facing arrows, unit panel text and frame | captures exist (`state1_2`, `state5`, `state6`, right halves) but are ornate frame art / white-on-texture text, outside the chrome-colour method; not covered |
| description box inside the shop | no capture |
| load list with used slots | the capture's slots are empty (same as the save list) |

## Closure pass (2026-12-10, later)

### 1. Geometry mismatches against the captures: fixed (port bugs)

All measured on the original captures, guarded by `ui_atom_test` (baselines shrunk; reverting any fix makes the atom fail with "differences grew").

| Atom | Port bug | Fix |
|---|---|---|
| roster equipment page | the four slot boxes were 23 px high with pitch 39, 39, 40 | 24 px high, pitch 39 (`r_eq_row`); the 持有物 box starts at y 229, 85 high |
| roster skill / item pages | header box (332, 74, 248 x 22), list box (333, 106, 247 wide) and the wall texture 1 px inside | header (332, 73, 249 x 24), list (332, 106, 249 x 185 / 205), the list's wall starts inside the 2 px edge; the wall texture now lines up pixel for pixel |
| roster item page | 販賣 button 296 / 70 x 23 | 70 x 24 (chrome now exact) |
| roster stats page | the name / race, stat, EXP and element frames used a plain two-square frame | `etched()` is now DrawEdge(EDGE_ETCHED) with the mitred corners (white corner pixel top right, grey inner right edge from the second row): exact; the unit detail dialog uses the same function and gets the same corner pixels |
| save list | white right edge and a bottom edge 1 px too long | right outer edge is the face grey (as captured), so the white bottom edge ends 1 px short; the white scroll-bar-side column is gone |
| hot-key underline | 8 px; yes / no box started 1 px right, save list 1 px low | 9 px wide (letter + 1); yes / no from x 391; save list one row higher (`ty + 11`) |

Left in the baselines (not chrome, or unknown): tab-row frames (the capture's tab focus state is not known: recorded, not changed); text strokes that differ by 1 px between the original's GDI bitmap
glyphs and the port's strike (button labels 移動 / 關閉, the 12 px captions, digits); the roster left list rows in the capture show a selected row the test state does not have.
The yes / no `(N)` underline is exact; the one remaining run difference is the `(` glyph's bottom pixel, one pixel right of the original's (exception `YESNO-PAREN-GLYPH`).
Decided: the 「角色一覽」 bold title is 3 px narrower in the port because the port draws the caption with its own bold strike; the original uses GDI synthetic bold of the system face. A 3 px caption width
difference on a title bar is not worth a hand-made glyph path; recorded, no change.

### 7. Confusable glyph pairs: no action

Scanned every string `glyph_audit` walks (event text, ITEMCOM / MAGICCOM, RACECOM, names, credits, the Big5 literals of `src/`) for the code points of the identical pairs, per face and size:
- 0 / O (identical at MingLiU 12 / 15): no MingLiU-drawn string contains an ASCII `O` (the `O` hits in `ui_strings.h` are Big5 trail bytes of 力 / 是 / 可, not letters); `0` occurs only inside number fields.  In the game font (staff list) the two are not identical.
- 卜 / ト (identical at PMingLiU / MingLiU 12): `ト` occurs (item 23 of FS1, magic 79 of FS2, OPENING line 3) but `卜` occurs nowhere, so there is no pair to confuse.
- 一 / — U+2014 (identical at PMingLiU / MingLiU 12): `—` occurs only in event SAY text drawn with the game font at 16 / 24 px, where the two are not identical.
Decision: no action, no player-visible occurrence.

### 5. G1: map draw order / occlusion (`draworder_test`)

`tests/draworder_test.c` (CMake target `draworder_test`, a `check_all.sh` step) paints every map of both games (64 FS1 stages, 76 FS2 maps) twice: with `map_draw()` and with an independent painter
that collects every part of every cell from the tile record (`m->cells`, not the per-diagonal lists `map_draw` walks) and every probe sprite as an item with
`rank = 5 * key + {0 layer-0 part, 1 B.EFFECT, 2 unit body, 3 F.EFFECT, 4 layer-1 part}`, sorted by (rank, x, id).  The rule is the original's (redraw loop `0x4357ef`, `0x4157db`; key = tile record x + y;
priorities shadow 2 < chest 3 < body 4 < overlay 5).  Pixel equality is required.

| Case | What | Count (FS1 / FS2) |
|---|---|---|
| sweep | a 28 x 46 probe on **every** tile with a cell (two interleaved classes per camera position so probes do not touch) | 74638 / 57469 probe tiles |
| pairs | two probes: next / previous diagonal, same diagonal (id order), same tile | 539 / 646 frames |
| walk (O12) | a unit stepping from a tile to each neighbour in four sub-steps, key from the real `unit_depth()` | 1140 / 1364 frames |
| effect (G2) | B.EFFECT / F.EFFECT probes through `field_draw()` and its effect hook | 159 / 190 frames |

Total 5162 frames, 5790 checks, about 5 s.  Result: **no mismatch**: `map_draw` equals the rule on all 140 maps (the "increasing x within one diagonal" tie rule included).
Data printed with it: how much of the probes stays visible (FS1: 15790 of 74638 tiles partly covered, 3189 mostly, 6837 nearly hidden; FS2: 7637 / 1956 / 2784), see the sweep table in `occlusion.md`.
The ugly cases (a unit nearly hidden behind a crown on low ground) are the original's own look (the original's rule is the one tested) and are not changed.

Proof the check bites: moving the sprite callback after the layer-1 parts in `map_draw` fails 487 frames; making `unit_depth` ignore the destination tile fails 350; a reference painted with every key one too high must differ (built-in self-check).

Walking unit (O12): the real `unit_depth()` equals the larger of the two tile keys in all 1140 + 1364 frames (documented port rule).  Whether the original uses the same key during a step toward -x / -y is **not verified**
(it needs the sprite's `+0x46` word traced during a walk; `dk` is not in the origtrace record).  The frames show it matters: sorting by the nearer tile instead changes pixels in 182 of 1140 (FS1) and 34 of 1364 (FS2) frames.
Left open, no change.

### 6. G2: effects layer, fixed (port divergence)

Static evidence from both executables (no capture was needed): the effect entry code (FS1 `0x41cf80` / `0x41cfee`, FS2 `0x424c9e` / `0x424d0d`) creates the F.EFFECT sprite with priority **5** and the B.EFFECT sprite with priority **3**,
then calls the position setter (FS1 `0x433dba`, FS2 `0x43b8b5`) which stores the tile's x + y at `+0x46`.  So the effect sprites sit in the same sorted list as the units: a front part (tree crown) of a later diagonal covers them.
The port drew them over the finished frame and redrew the unit over the B layer, which put both in front of the crown.
Fix: `field_draw` calls an effect hook per diagonal (B after the shadows, F after the bodies; `battle_fx_hook` in `battle.c`); `battle_draw` keeps only the screen-space effects and no longer redraws the unit.
Check: the `effect` frames of `draworder_test` (equality with the reference painter); the old order differs in 59 of 159 (FS1) and 15 of 190 (FS2) frames, and disabling the hook fails 218 frames.
Decided: static proof from FS.EXE instead of a DOSBox capture (the code path is explicit; a capture would only repeat it).  Script-sequence sprites (`sq`, tile mode) still draw over the frame; they were not part of O11 and are not changed.

### 4. FS2 save format (`save_test`)

`save_test` now also round-trips the FS2 layout (header `0x1d4`, title, stage, episode, turn at `+0x1b0`, town block of 180 bytes, size `0x1af0` = 6848) through slots 0 / 13 / 29 / 30 / 31 (every header field, inventory, 50 unit records,
the town block byte for byte, the slot list line), a negative `stage` (town hub) and a turn of 0, and reads the original FS2 `SAVE` folder.  Now 2638 checks (was 1310), 0.3 s.
Proof it bites: moving the FS2 reader's gold offset from `+0x6c` to `+0x6e` fails 5 checks.
Found while doing it (not changed): `gamedata/FS2/SAVE/SAVE02.DAT` is a 6604-byte file dated 2026-12-02, i.e. an FS1-layout save sitting in the FS2 data folder (the other 31 slots are the original 0-byte files).
It is not an original file; most likely an older port test run wrote it there.  The game data folder is read-only for us, so the owner may want to restore it from the pristine copy.

### 2. Yes / no default-button left frame: recaptured, port fixed

Recapture with the reference driver (`tools/origtrace/uicap.py`, FS1 original SAVE30 injected, F10 in battle, hidden-desktop DOSBox, one PNG): the focused 是 button has a black frame on top, right and bottom only; the pixel column x 278
(the button's first column) is face grey, the white bevel edge is at x 279.  So the 2026-12-06 note ("278..343 captured") was wrong and the two earlier captures were right.  The overwrite ask (below) shows the same column grey on the
**unfocused** 是 button too (its white left bevel edge is gone as well): a static text control of the original overlaps the button's first column.  `bui.c w95_dialog_draw` now paints the left button's first column face grey in every state.
Check: `yesno_endturn` (now taken from the new capture, the named exception is gone) and `yesno_overwrite`; removing the fix fails 10 checks.  The same dialog code serves FS2 (no FS2 yes / no capture exists; unchanged assumption).
The `(N)` underline is exact; the remaining run difference is the `(` glyph pixel (exception `YESNO-PAREN-GLYPH`, both atoms).

### 3. Missing original captures

Captured with the reference driver this session (the FS1 original SAVE02 / SAVE30 / SAVE31 injected; F5 / F1 / A+D keys), extracted by `tools/extract_ui_profiles.py` into `tests/data/ui_atoms.txt`, drawn by `ui_atom_test`:

| Atom | Capture | Result |
|---|---|---|
| `slots_save_used` (save list, used slots, row 3 selected) | `save_used_row3_original.png` | 8 / 8 baseline; text bands exact except the date column (below) and two 1 px digit starts |
| `yesno_overwrite` (the overwrite ask, 否 focused) | `save_overwrite_original.png` | exact except the `(N)` paren pixel; found and fixed the left button column (see 2) |
| `slots_load_used` (load list, newest save selected) | `load_used_row3_original.png` | 21 / 20 baseline; two port bugs found and fixed (next two paragraphs) |
| `roster_stats_fs2` (FS2 town F2 roster, stat page) | existing `v7v8/fs2_town_f2` | 73 / 17 baseline (measured, not fixed) |
| `slots_save_fs2` (FS2 save list) | existing `v7v8/fs2_town_save` | 97 / 23 baseline (measured, not fixed) |

`ui_atom_test` takes `--fs2` for the FS2 atoms (the gate runs both: `ui_atom_test_fs1`, `ui_atom_test_fs2`); the slot lists read only a scratch folder (`FARLAND_SAVE_DIR`), never the data folder's SAVE.

Found and fixed in the load list: (a) two saves with the same time: the original opens on the **later** slot (row 32 of 31 / 32); the port opened on the first (`>=` instead of `>`).  (b) The list's wall texture scrolls with the rows in the original
(tile grid anchored at the first row's offset); the port kept it fixed (`w95_wall_at`).  Both guarded by `slots_load_used` (reverting (a) fails the atom: 41 / 41 differences against the baseline).

**Decision for the owner (player-visible, not a clear bug):** the FS1 save / load list date.  The original draws it at x 0x160 of the row (x 470) where the time is clipped by the scroll bar, so the list shows `12/ 2`; the port appends the whole
`12/ 2  1:08` to the title (documented in `save.c`, a deliberate improvement).  Recorded as exceptions `SAVE-LIST-DATE-COLUMN` (defined in `tests/data/ui_atoms_exceptions.txt`); nothing changed.
**Owner decision (2026-12-10): intentional difference, kept; listed under the known differences of README.md, README.en.md and README.ja.md.**

Not captured, and why:
- **message box (`bui_message`)**: it is shown by script / battle events (chest found, cannot carry); no keyboard-reachable state exists in the available saves, and the mouse does not reach the guest.
- **shop frame, quantity box, shop description box (FS1 and FS2)**: they need a save inside a shop scene.  The shop events are only reachable by playing to a town (or by a patched EVENT via `mkinject.py`, not done); there is no shop save, and mouse clicks do not reach the guest for the quantity box.
- **FS2 yes / no and popup menu**: no FS2 capture of them exists and the FS2 runs (new 2-minute boots) were not made; the FS2 roster and save list atoms above are what the existing captures support.
- Findings from the FS2 atoms (not fixed, in the baselines): the FS2 save window is 1 px taller / the right edge 1 px wider than the capture's, its buttons 1 px taller, and the list bottom edge differs; the FS2 roster differs in frame details.

## Follow-up pass (2026-12-10, third)

### O12: walking-unit depth key measured on the original: port rule confirmed, no change

`tools/origtrace/v31walk.py` (served FS1 instance, original `Save30.dat`, real ENTER on the unit, ENTER on the destination, ENTER on the facing question, which is when the walk plays) polls the whole sprite table (`[0x45ee14]`, 128 x 0x60) at about 250 Hz and logs every change of a sprite's screen position (`+0x2e / +0x30`), tile (`+0x42 / +0x44`) and sort word (`+0x46`); `v31sum.py` summarises one walker.  The unit's own sprite does not move during a battle walk (it jumps to the destination); a separate **walker sprite** (handle 50) carries the step anims and its tile / key words change at every step boundary.  12 steps in all four directions:

| step | walker tile / key during the step | rule |
|---|---|---|
| +x, 36 -> 39 (3 steps) | 37 / 66, 38 / 67, 39 / 68 | destination key (A + 1) |
| -x, 39 -> 36 (3 steps) | 39 / 68, 38 / 67, 37 / 66 | source key (A) |
| +y, 31 -> 33 and 30 -> 31 (3 steps) | 32 / 66, 33 / 67, 31 / 65 | destination key |
| -y, 33 -> 31 and 31 -> 30 (3 steps) | 33 / 67, 32 / 66, 31 / 65 | source key |

So the original's key is the larger of the two tile keys, exactly `unit_depth()`; the O12 suspicion is closed.  Priority: the whole 0x60 record was kept in the jsonl (`raw`) but no priority word could be told apart from the flag bytes `+0x56..+0x59` without more static work; the priority order of the passes is already derived from the exe (G1 / G2), so it was not pursued.  No tall object was needed: the key word is the whole rule (a frame next to a tree would only repeat the key through the already-verified map sweep).
Check: `draworder_test` `original_walk_rule()` (12 traced steps, asserted against `unit_depth`, runs first).  Proof it bites: making `unit_depth` add the step also toward -x / -y (`dx + dy != 0`) fails the 6 table steps and 282 checks in all; restored.
Decided: no code change (port equals the original); the draworder walk frames keep using the larger-key rule, now backed by a trace.

### FS2 UI geometry (items 2, 3, 4, 5 of the pass): pixel probes, fixes, new captures

New exact check: **pixel probes** (`tools/extract_ui_profiles.py` `PROBES`, `probe` lines of `tests/data/ui_atoms.txt`, compared in `ui_atom_test`): the class of every pixel (K D W N and the face grey L, `.` = not compared) of small regions of the captures: window corners, scroll-bar buttons / arrows / dither, list corners.  The rect method only sees solid runs of K / D / W / N of 8 px or more; the probes see what it cannot.  First run against the old code: 20 of the probes failed (8 FS1, 12 FS2), i.e. real bugs of **every** window in both games, all fixed:

| Finding (measured on the captures) | Fix |
|---|---|
| the outer top / left edge of every window and box is the face grey (192), not the light grey (223): the 256-colour screen maps the 3D light grey DFDFDF to C0C0C0 | `bui.c C_LIGHT` = C0C0C0 (windows, raised / sunken edges) |
| scroll-bar arrows are centred on bar x + 8 (the port drew them 1 px right) | `sbar95` |
| the scroll-bar track dither is anchored at the origin of the **list control** (white where `(x - list x) + (y - list y)` is odd): FS1 slots, FS1 shop and FS2 slots all fit, the port's own anchor flipped the FS2 phase | `sbar95` takes the anchor |
| the FS2 save list keeps its white right edge (x 559); the face-grey right edge is FS1 only | `slots_draw` |
| FS1 shop: the scroll bar covers the list frame's right edge (bar x 509..526, D / K at the top rows, grey at the second bottom row) | `shop` draw |
| FS1 shop: while the quantity box is open the main window is inactive: 購買(B) shows no default frame | `push95(..., !qty.active)` |
| FS1 quantity box: the line 藥草持有N個 is 2 px lower, the 持有金 / 金額 lines 1 px higher, the spin box digit 1 px up-left of the port's | `qty_draw` |
| **FS2 battle popup (F8) has another structure**: 行動 / separator / 表示(D) > {人物一覽 F2, 整體地圖 F3, 全畫面顯示 F4, 過關條件} / 結束回合(T) F10 / separator / 系統(S) > (menu resource 103 of the FS2 exe, confirmed by the capture); the port built the FS1 flat menu | `popup_open` (battle.c): FS2 branch; `bui.c` popups get a fifth list.  Found with it: the first version wrote list 4 into a 4-list array (heap corruption, intermittent segfaults in the new atom): `PL_MAX` = 5 |

Captured this pass (reference driver, hidden DOSBox, `tools/origtrace/uicap.py` / `v30shop1.py` / `v31walk.py`; images stay under `out/`, only the extracted tables are committed): FS1 shop list and quantity box (the FS1 EVENT03 shop injected with `mkinject.py`, Enter presses), FS2 end-turn box and F8 popup (an FS2 event 14 battle save written by the port, injected), FS1 roster as it opens, FS1 original popup.

| Atom | Result |
|---|---|
| `shop_fs1_list` (frame, list frame, bar, description box, gold, buttons) | exact (0 baseline); the description box is the shop's `DESC-PADDING` intentional difference, its text is not compared |
| `shop_fs1_qty` (quantity box over the list) | exact; the dialog caption's glyphs differ at font level (below) and are masked |
| `yesno_endturn_fs2` | exact except 4 glyph strokes (`YESNO-FS2-GLYPH`) |
| `popup_f8_fs2` | frame, separators, arrows, width exact; 11 glyph strokes (`FS2-POPUP-GLYPH`) |
| `roster_open` (the roster as it opens, FS1) | 13 / 8, all text strokes (below) |
| `roster_stats_fs2`, `slots_save_fs2` | 73 / 17 and 97 / 23 became 35 / 17 and 37 / 17 after the fixes above and after masking what is not the dialog (the town map behind the window, the wall texture speckle); what remains is text strokes, map-merge artefacts of the rect extractor and the capture's party |

**Tab-row focus state (item 4): resolved.** The FS1 roster as it opens (F2, no key since) has the default button 關閉(C) focused and **no focus on the tab row**: with that known state the port's tab row matches the capture at chrome level (not one tab frame rect differs; only text strokes).  Tab moves the focus 移動 -> 關閉; Ctrl+Tab does not switch the pages (the tabs are not a property sheet).  The old `roster_*` baselines compared against a capture of an unknown state.
**Text-stroke 1 px differences (item 5): font level, not an origin error.**  `tools/glyph_origin_probe.py` (new) cuts a region into tiles and compares every tile at its place and at all 24 shifts of the port's tile: a wrongly placed string would have a clear minimum at a non-zero shift.  Over the roster pages (FS1 + FS2), the shop, the FS2 save list, the FS2 end-turn box and the popup: the large majority of the differing tiles have no shift that helps (tab labels, 移動 / 關閉, captions: the original's GDI glyph bitmaps are slightly bolder / differently hinted: the 12 px 請 of the quantity box caption has other strokes, not another position); the few tiles that name a shift are state differences (the capture's hint line, the FS2 `否(N)` label tile where only that one glyph moves).  Using the fixed-pitch MingLiU face for FS2 dialog text made the FS2 end-turn box worse, not better.  Recorded, no code change.
**Message box (`bui_message`): not reached.**  In the original the 過關條件(C) item of the F8 popup (the port's DLG_OBJ message) executes (the popup closes, the tile cursor appears) but no box is in the capture taken 0.3, 1 and 3 s later; the other callers are timed battle messages and the chest / cannot-carry cases that need a played battle.  No capture, no atom.
**FS2 shops: still blocked.**  The port-written `--fs2 --event 0 --label store` save with the label-patched EVENT00 (the V28 method) was tried again with the FS2 save format of this session (town block): the guest loads the slot, falls back to the title's load dialog and then the Win95 desktop (the game exits).  The FS1 shop is covered instead.
**Walk key (O12): closed**, see above.  Decisions taken: the F8 popup structure of FS2 and the face-grey window edge are clear port bugs (the originals are measured), fixed; the glyph-level differences are named exceptions, not changed.
