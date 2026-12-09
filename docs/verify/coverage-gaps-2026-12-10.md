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
