# Event-script runtime semantics (FS1 `EVENTnn.DAT`)

Source: static analysis of `gamedata\FS\FS.EXE` (FS1). Behaviour and formulas only; handler addresses are given so the
claims can be re-checked with `tools/re` (`dumpasm.py`, `rng.py`). Grammar and opcode table: `formats/event.md`;
interpreter structure: `engine-exe.md` section 5. FS2 was **not** checked.

Confidence: **[H]** code read and cross-checked against data files; **[M]** code read, not independently checked;
**[L]** inferred. "tile" = STAGE/script tile coordinates, "px" = `640x480` screen pixels.

## 0. Corrections to existing docs (read first)

| Doc claim | Actual behaviour |
|---|---|
| `18 HOURGLASS` draws a click-wait icon | Draws nothing. It sets a flag and swaps the **mouse cursor** between two 32x32 white arrows every 600 ms. Any key / left click / right click clears it. [H] |
| `1F` = "set unit side (not facing)" | `1F U n` sets the unit's **facing code** (unit +6, same codes as STAGE word 3: 0=+y, 1=+x, 2=-x, 3=-y; 4 = leave unchanged) and reloads the sprite at once. [H] |
| `25 COPY_POS` copies position | `25 A B` makes unit **B turn to face unit A** (direction computed from positions) and reloads B's sprite. Nothing is moved. [H] |
| SYS 5 `U I` "sprite speed" | `SYS 5 U I` = **show/hide unit** (I=0 hide, 1 show). [H] |
| `10 WAVE ""` = stop | Empty name is a no-op; nothing ever stops a voice/sfx (see 1.7). [H] |
| `08 ANIM U S I`, I = "flag" | I != 0 = **horizontal flip**. Looping is requested by a `*` prefix on the name, not by I. [H] |
| `16 OP16 a b` | `16 item count` = add item to party (see 9.2). [H] |
| `FF` vs `24` both "END" | Both end the script, but only op `24` resumes a pending battle action (see 9.4). [H] |

## 1. Dialogue UI (ops 04, 05, 06, 18; handlers `0x40c7b3`, `0x40c94f`, `0x40cb04`, `0x40d7f1`)

### 1.1 Layers and state

All UI is drawn on one `640x480` **UI surface** (colour key = index 0, cleared to 0) that is composited over the map every
frame (`0x41abaa`). No alpha, no slide, no fade: boxes/portraits appear in the frame where the op runs. [H]
Globals: `cur_face` (`0x453e74`) = id of the **last** FACE op (top or bottom); `cur_box_top` (`0x454298`) = 1 for 04, 0 for 05;
`text_x_mode` (`0x453e90`) = 34 (no portrait) or 20 (portrait loaded); `line` (`0x4542a4`) = SAY line counter, reset to 0 by FACE.
SAY always draws into whichever box the most recent FACE op addressed.

### 1.2 FACE_TOP (04) / FACE_BOTTOM (05): `U face, [letter]`

Steps (top; bottom is the mirror with the constants in brackets):

1. Read `face`. Set box flag. **Clear** the half-screen rectangle of the UI surface: top = (0,0)-(640,240) [bottom = (0,240)-(640,480)] to colour 0.
   The other box is left untouched, so after `FACE_TOP 1 a ... FACE_BOTTOM 2 g` **both boxes are on screen**. [H]
2. `face == 0` -> remember "no face" and continue. Box and portrait are gone immediately (no animation). [H]
3. If the previous face id of that box (top var `0x453e08` / bottom var `0x4542dc`) is non-zero and different from `face`, the op
   rewinds its PC and yields **one frame** (box already cleared), then runs again. Visible effect: one blank frame when the
   speaker of a box changes. Same id, new letter: no blank frame. [H] Verified in the original: a counter on the
   rewind branches (`0x40c851` / `0x40c9f0`) over EVENT02 `complete` counts 8 blanks at the same 8 FACE ops as the port's
   `FARLAND_TRACE` line `FACE blank` (8104, 8151, 8288, 8935, 9580, 10070, 10688, 10765).
4. Read the letter byte (`'a'..`), `letter-'a'` = expression index; `'*'` gives a negative value = **no portrait**.
5. Draw the dialogue frame (1.3). Set `text_x_mode` = 34.
6. If expression >= 0 (and, **bottom only**, `face < 30`): load `BMP\FACE%02d%c.BMP` (decimal id, letter lower-cased, files are
   upper case on disk; lookup case-insensitive), blit with colour key index 255 (transparent) and set `text_x_mode` = 20.
   Top box has no `face < 30` test, but there are no FACE files for ids >= 29 (files exist for ids 1-9, 12-28), so
   such ids simply show no portrait. A missing file aborts the op **before** the line counter is reset (only one FS1
   occurrence: EVENT06 `FACE_BOTTOM 99 a`). [H]
7. `line = 0`.

Portrait rectangles (portrait surface = BMP width 240 x **height 176**: the loader crops the BMP to its top 176 of 192 rows
(`0x43879b`: surface height = BMP height - 16)): [H]

| box | portrait dest (x,y) | covers | mirrored |
|---|---|---|---|
| top | (16, 0) | x 16..256, y 0..176 | no |
| bottom | (384, 304) | x 384..624, y 304..480 | no |

No mirroring, no slide/fade, transparent colour = palette index 255. Portraits overlap the frame (drawn after it).
Palette note: the loader merges the BMP's palette into the shared 256-colour palette (face-specific accent colours
BMP idx 64..89 are remapped into banks `0x90`.. / `0xD0` (top) / `0xE0` (bottom)). With a true-colour port just use each BMP's own
palette; the original lets a later portrait recolour the shared accent entries of an earlier one. [M]

### 1.3 Dialogue frame (`0x41598a` `DrawFrame(surface, x, y, wCells, hCells)`) [H]

A 9-slice built from **`SPRITE\SYSTEM.APD` / `SYSTEM.BMP`** patterns (not a BMP of its own, not GDI). Called with x=8, y=`0x14`
(top) / `0x144` (bottom), w=37, h=7 cells; the routine adds 2 to x and y:

| | top | bottom |
|---|---|---|
| frame origin | (10, 22) | (10, 326) |
| outer size | 624 x 144 (+8 px shadow strip = 152) | same |
| covers | x 10..634, y 22..174 | x 10..634, y 326..478 |

Tiles are 16 px steps (columns 16*(1+37+1) = 624; rows 1 top + 7 middle + 1 bottom = 9 rows of 16, last row tiles are 16x24):

| position | SYSTEM.APD pattern | frame rect in SYSTEM.BMP (x,y,w,h) |
|---|---|---|
| top-left / top / top-right | 2 / 5 / 6 | (0,0,16,16) / (16,0,16,16) / (48,0,16,16) |
| left / fill / right | 3 / 18 / 7 | (0,24,16,16) / (16,16,16,16) / (48,16,16,16) |
| bottom-left / bottom / bottom-right | 4 / 9 / 8 | (0,40,16,24) / (24,40,16,24) / (48,40,16,24) |

Colour key = palette index 249 (transparent). The fill tile is a **checkerboard**: palette index 82 = RGB (0,0,192) on pixels where
`(lx+ly)` is odd, transparent otherwise, i.e. a 50% dithered blue panel through which the map shows. The border is the orange/gold
art in the other tiles. Draw order: frame first, then portrait, then text. Colours are the SYSTEM.BMP palette. [H]

### 1.4 SAY (06): `S text` (handler `0x40cb04`)

No typewriter: the whole string is rasterised the frame the op executes, then the op **does not yield** (the following HOURGLASS does). [H]
Per call, with `line` = current line counter:

- Text column x0: **top** = `(38 - text_x_mode) * 16` -> **288** with portrait, **64** without; **bottom** = **48** (always). [H]
- Line y: **top** `40 + 20*line`; **bottom** `344 + 20*line`. Line pitch is **20 px** regardless of font size. [H]
- If `cur_face != 0` and `line == 0`: first draw the **speaker name** at (x0-18, y) in size 16, palette colour 26, style 1; `line++`; y += 20;
  then draw the opening bracket `「` (Big5 `A1 75`, string `0x44d348`) at (x0-18, y) in colour 30. The text itself starts at (x0, y) on this second line.
  Name source: face id 1..29 -> table `0x44e65c` (below); id >= 30 -> the unit's own name (`FindUnit(2,id)` -> `0x436c5a`). [H]
  Names (id: name): 1 雷龍, 2 拉魯福, 3 卡羚, 4 布萊伊, 5 瑪希亞, 6 發牡, 7 梨安, 8 甌菲莉亞, 9 Ｔ.Ｔ., 10 (none), 11 ？？？, 12 阿維,
  13 凱薩, 14 巴路卡, 15 剛多, 16 露西亞, 17 衛爾納, 18 亨利歐, 19 羅娜, 20 卡斯牧, 21 商店小姐, 22 優葛國王, 23 道拉格, 24 古廉,
  25 鐵拉保克, 26 帖樂卡能, 27 帖樂卡能, 28 繪蕾那, 29 女佣人.
- Subsequent SAY ops of the same page use `line` = 1,2,... (each SAY consumes one line; `line++` at the end of every SAY).
  Data maximum is 5 SAY lines per page (histogram of FS1: 1 line 1635x, 2: 711x, 3: 257x, 4: 75x, 5: 7x), so the worst case
  is name + 5 lines = y up to 140 (top) / 444 (bottom). No automatic wrapping or paging exists; line breaks are the script's SAY boundaries. [H]
- Control codes inside text: `[Snn]` font height nn (0 -> 16), `[Cnn]` palette colour index nn (0 -> 30), `[` + letter + digits + `]`;
  other letters ignored. Text is split into runs at each `[`. After each run `x = run_rect.right - 4`. After a `[Snn]` the next run's
  y is re-aligned so run bottoms match: `y = prev_run_rect.bottom - nn - 2`. The colour/size persist (globals) until changed again
  (the name call resets them to 16/30 at the start of each page). EVENT01 uses `[S24]啊－－－！？[S16]」`. [H]
- Font: GDI `CreateFont`, height = size (default 16), weight 700, charset CHINESEBIG5, face "中黑體" (Big5 a4a4 b6c2 c5e9); fall back to any bold CJK font.
  Glyphs are drawn white into a temp surface then recoloured to palette index `c` (default **30**; runtime colour measured from an original screenshot = RGB(252,252,252) white; the BMP palettes hold other values at 16/26/30); **name colour 26 = (252,220,152) light gold**; shadow 16 = (16,16,16);
  style 1 (the default, `0x43d623(size, colour, style)` sets size / colour index / style globals `0x44efc4`/c8, `0x463358`) draws a **4-neighbour outline** in palette index 16
  (SYSTEM.BMP index `0x4a`, ~ RGB(16..18,16..18,16..18)), not a drop shadow. [H, resolved: `0x43d654..0x43dc45`] The glyph function renders the string with `TextOutA` (white, transparent background, no
  anti-aliasing on the 8-bit surface) at (0, h+3) of a temp surface of (w+3) x 2(h+3) pixels filled with the colour key `0xfe`, then (styles 1 and 3) blits the text block
  with the colour key at (2,2), (2,1), (1,2), (2,3), (3,2) into the top half (`0x43d907..0x43d9b6`), moves the whole top half by (-1,-1) (blit of rect (1,1,w,h) to (0,0)),
  recolours every non-key pixel of the top half with the shadow index (16; style 2 uses `0xf8`) and of the bottom half with the text index, blits the bottom half (the glyphs) at (1,1) over the top half,
  and finally the top half to the destination (x, y). Net result relative to the glyph: copies in the shadow colour at (0,-1), (-1,0), (0,+1), (+1,0) (and (0,0) under the glyph) - a one pixel
  cross-shaped outline. Style 3 = style 1 with an italic font (CreateFont italic flag = `style == 3`), font weight 700 (`0x2bc`), CHINESEBIG5 charset (`0x88`).
  Palette values read from SYSTEM.BMP (UI text entries `0x10..0x1f` = SYSTEM.BMP indices `0x4a..0x59`: 16 -> idx `0x4a`, 26 -> `0x54` (255,221,153), 30 -> `0x58` (252,252,252)). Port: `text.c` `TEXT_SHADOW` draws exactly these four copies. [H]
  **Colour index 30 never changes by itself**: it is a normal shared-palette entry (`0x10..0x20` UI bank); only palette operations change it (FADE_OUT/IN, SYS 8 restores `0x10..0x1f`, SYS 23/41 white flashes
  touch `0x10..0xef`). No code writes entry 30 individually (the only writers of single entries are the PICTURE / FACE palette loaders, which relocate image indices `0xa`.. into `0x20`.. / `0x90`.. / `0x10`.., never `0x1e` from another image). [M]
- In picture mode (op 32 active) the UI surface is blitted onto the picture at the end of every SAY and presented immediately. [H]

### 1.5 HOURGLASS (18): `I ms` (always 0 in FS1 data; handler `0x40d7f1`. FS2 `0x411d51`: I > 0 also ends the wait at now + I ms, event05 `HOURGLASS 4000`; the original then leaves its flag set and waits for a click again, not kept)

- Sets `hourglass = 1`, starts a 600 ms Windows timer (id `0x190`), sets the mouse cursor to cursor resource **132 (RT_CURSOR id 3)**,
  and **yields**. Each timer tick (`0x41165b`) swaps the cursor between resource 132 and 141 (RT_CURSOR ids 3 and 4), but only while the
  window is active and the mouse is inside the client area. Both are 32x32 1-bpp white arrows with hotspot (10,12): a down-pointing
  arrow with a bar under it; frame B is the same arrow ~10 px lower (bobbing "press to continue"). No sprite/anim in the game surface. [H]
- The op re-yields every frame until the flag is cleared. The script window procedure (`0x40c28b`) clears it on **any `WM_KEYDOWN`
  (every key, including Ctrl/Shift), `WM_LBUTTONDOWN` or `WM_RBUTTONDOWN`**, restores the normal cursor and kills the timer. [H]
- **Fast-forward**: every frame the step function reads `GetAsyncKeyState(VK_CONTROL)`; while the hourglass is set, the window is
  active and Ctrl is held, it sends itself `WM_LBUTTONDOWN`. So **holding Ctrl auto-advances every page (~1 page/frame)**. [H]
- If `ms > 0` it also sets the wait deadline, but the flag is never cleared by the deadline, so a non-zero argument has no useful
  effect (unused). [H]

### 1.6 Page lifecycle in EVENT01 terms

`FACE_TOP 1 a` (clear top half, draw frame, portrait, line=0) -> `WAVE voice` -> `SAY`... (draw name+text) -> `HOURGLASS` (wait click) ->
next `FACE_BOTTOM 2 g` (clear bottom half only; top box and its text **stay visible**) -> ... -> `FACE_TOP 0`, `FACE_BOTTOM 0` (both halves cleared).
SAY after the page without a new FACE appends below the previous text (line counter keeps counting).

### 1.7 Voice [H]

`WAVE name` (`0x40d2fe`): `*` prefix = loop flag; empty name = **no-op** (does not stop anything); file = `WAVE\<name>.WAV` (subfolders such as `stage01\1-001`
are part of the name). It **never blocks**. `0x409df0` creates a new DirectSound buffer per call and overwrites the single "current buffer" pointer without
stopping the old one, so a new voice **overlaps** an earlier unfinished one and advancing a page does **not** stop the voice. A 1 s timer releases the
current buffer once it has finished. Missing file or `SilenceEffect` option = silent, no error. For the port: let each WAV play to the end, mix overlapping,
never cut on HOURGLASS.

### 1.8 Portrait vs unit

FACE does not touch any unit: no `f.talk`-style anim exists in FS1 data (no ANIM name containing "talk" in any EVENT file). The portrait id is only an
image index and a name-table index. For id >= 30 the name is the unit's name. [H]

## 2. Movement and sprites

### 2.1 PATH (19): `U unit, S action, S path` (handler `0x40d85f`, planner `0x41284c`, step builder `0x412d08`/`0x412e9c`, driver `0x411e25`/`0x4121a2`)

**Asynchronous**: the op returns immediately; use WAIT_UNIT (11) to wait. [H]

Direction letters (the path string is lower-cased; each char = one tile; other chars ignored):

| char | dir code | tile delta (dx,dy) | screen delta | sprite prefix | hflip |
|---|---|---|---|---|---|
| `s` | 0 | (0,+1) | (-32,+16) | `F.` | no |
| `e` | 1 | (+1,0) | (+32,+16) | `F.` | **yes** |
| `w` | 2 | (-1,0) | (-32,-16) | `B.` | **yes** |
| `n` | 3 | (0,-1) | (+32,-16) | `B.` | no |

(Delta table at `0x44d4d0`, prefixes at `0x44ed00`/`0x44d4e4`, flip mask `0x10` for dirs 1 and 2.) Same facing codes as STAGE word 3. [H]

Per step i (0-based) the animation name is **`prefix + action + (1 if i is even else 2)`**, case-insensitive, e.g. `walk` -> `F.WALK1`, `F.WALK2`,
`F.WALK1`...; `walka` -> `B.WALKA1`..; `run` -> `F.RUN1`; `roll` -> `F.ROLL1`. The action string is used verbatim (anything works as long
as the sprite has `F.<action>1/2` and `B.<action>1/2`); data uses FS1 actions: walk 129x, run 36, walka 7, walkb 6, runa 2, roll 1, back 1, eventa 2
(`fly`/`dragged` do not occur in FS1 EVENT files). Played with flags run|hflip (**non-looping**). If the sprite lacks the anim the unit simply does not move. [H]
The animation file is the unit's **script-mode sprite `SPRITE\CHAR_<race>V.APD`** (letter `v` in mode 4 for unit id < 30, id != 10, race not 66/71/72). [H]

**Speed is data-driven by the APD anim**, not by the engine: each step anim is `S<delay> P<n patterns> M<dx>,<dy>`; the sprite offset moves linearly by
`M` over the sum of the entry delays, and the engine waits for the anim to finish before the next step. Resulting time per tile (and px/ms):

| sprite (unit) | WALK | RUN | ROLL | other |
|---|---|---|---|---|
| CHAR_00V (雷龍, unit 1) | 4 x 100 = **400 ms** (0.08 px/ms x, 0.04 y) | 2 x 80 = **160 ms** (0.2 / 0.1) | - | |
| CHAR_02V (拉魯福, unit 2) | **400 ms** | 2 x 150 = **300 ms** | **400 ms** | EVENT1B..1G anims |
| CHAR_06V (布萊伊, unit 4) | **400 ms** | 2 x 80 = **160 ms** | - | WALKA/WALKB 400, RUN/RUNA 160 |

(Other V sprites: CHAR_04V walk 600, CHAR_55V 320, CHAR_10V WALKB multi-step 1600; compute `sum(entry delays)` per `M` group from the APD, see formats/apd.md.)
Each step therefore moves exactly (±32, ±16) px. Real durations add up to one render frame of end-detection latency per step. [H]

Step driver (`0x4121a2`) [H]:

1. At step start: unit tile (+8,`+0xc`) := step start tile; sprite placed at that tile's diamond centre with offset reset to 0; **lift = 8 * h(tile)** px
   (h = cell height, same -8 px/unit as M1) unless RACE word `+0x3E` == 99 (then no lift); step anim started.
2. During the step the sprite is moved only by the anim's `M`. The **depth-sort key** is the larger-(x+y) of the two tiles: `+x`/`+y` steps use the destination tile,
   `-x`/`-y` steps the source tile.
3. When the anim finishes (not running): next step. After the last step: sprite placed at the final tile, offset 0, lift = 8*h(final tile), mover freed.
4. **Height changes mid-step are not interpolated**: the lift of the new tile is applied at the step boundary (a vertical pop of 8*Δh px). A height-difference test
   (|Δh| > 2) exists but both branches build the same record: no climb/jump animation. [H]
5. The camera is **not** moved by PATH. [M]

At PATH time the unit's facing word (+6) is set to each direction char in turn, so it ends as the **last direction**. The mover shows the unit's sprite if
it was hidden (SYS 5). When the path ends the sprite **stays frozen on the last frame of the last step anim** (e.g. last frame of `F.WALK2`) at the final tile until
something reloads it: `WAIT_UNIT` (idle refresh, 2.2), `1F`, `25`, `SYS 3`, `SET_VARIANT`...

**Sprite rows are cached per race** (`0x462b70[race]`, `0x435ee0`): all units of a race share one APD row, whatever their variant letter.

- `07 SET_VARIANT U letter` (`0x40ce83` / `0x436722` / `0x40cf31`) frees that race's row, loads the new letter for U, frees U's sprite instance and creates a new one **without an animation** (vis 0, pattern `0xffff`) -- U stays invisible until an `ANIM`, `PATH` or `1F` (`0x4366a8`) starts one; every **other unit of the same race** keeps the freed row (invisible, placeholder row [1,7]) until a stance refresh (`1F`, `25`, `WAIT_UNIT`) or a reload-all (END `0x40e5c6`, CLEAR_SCENE, battle start `0x436777`) re-fetches the cache.
- Seen in FS1 EVENT01 (the four race-51 enemies vanish after `SET_VARIANT 1000 "d"` until the battle) and FS2 EVENT00 (Karen hidden from `SET_VARIANT 2 "c"` to `ANIM 2 "f.event05"`).
- Residual (FS1 EVENT01 pc 2547-2592): the traces show two of the stale race-51 units "visible" for a few pages while `ANIM 1001/1002` plays: their instance handles (`+0x70`) were freed with the old row and are handed out again to the two script sprites (lowest free instance, `0x4333f2`), so the unit table reads the script sprites' instances.
- That is a reader artefact (one instance, drawn once, at the script sprite's tile): nothing extra is drawn, so the port does not emulate it.
- Fixed in 3c0f164. [V]

**Row cache, exact port model (V1 P3 / P10, verified against the original on EVENT02/06/10/14 runs):** `Field` keeps one letter per race (`g_row_letter`).

- The first unit of a race loaded after the row was freed picks the letter by the `0x4366a8` rule (script mode, id < 30, id != generic, race not 66/71/72 -> `v`, else `a`); every later unit of the race shares that row whatever its own rule says.
- **LOAD_UNITS (`0x437f3d`) frees only the rows of races >= 18** (loop from `0x12`), so the party races keep their row (and letter) across LOAD_UNITS: EVENT14 after `SET_VARIANT 3 "f"` + `LOAD_UNITS 80` still shows unit 3 as `CHAR_04F`.
- **CLEAR_SCENE / FIELD_UI / END free all rows** (`0x438177` from `0x40de89` / `0x40e2cb` / `0x40e603`) and reload every unit, so after a battle or CLEAR_SCENE the party and story actors are `..V` again (P3).
- SET_VARIANT sets the race's letter.
- A stale unit (SET_VARIANT of another unit of its race) is invisible until a refetch (`1F`, `25`, `WAIT_UNIT`, `ANIM`, `PATH`): the refetch gets the race's *current* row, i.e. the new variant (EVENT10: `SET_VARIANT 90 "b"` then `ANIM 91 f.down1` shows `CHAR_21B`).

**Op `0x21` RELOAD_SPRITE `U`** (`0x40cf22`, shares the SET_VARIANT tail): `unit.row := [0x4542f8]` (the last loaded row: set by op 13 and by SET_VARIANT, `0x40cee0`), free the body sprite, new instance **without an animation** (invisible until ANIM / PATH).

- EVENT10 `SET_VARIANT 90 "b"; 21 91; 21 99` makes units 91 and 99 `CHAR_21B` too (any race can take the row).
- A later refresh whose anim name is missing in the row (CHAR_21B has no STAND) leaves the fresh instance without animation: the unit disappears (EVENT10 unit 99 after its `PATH`).

**SET pose rule (`0x435ee0`):** in script mode (mode 4), unit id < 30, id != generic, race not 66/71/72, mode word != 7 and both turn-done flags (`+0x5c`, `+0x60`) set -> `F./B.SET`, **whatever the sprite letter** (a `d` or `f` unit rests on SET after a PATH + WAIT_UNIT too; port: `unit_idle`, flags = `Unit.moved/acted`). CLEAR_SCENE sets both flags to 1, `SYS 3 U I` sets them to `I`. After that refresh the unit shows `F.SET`/`B.SET`
(+hflip per facing, 3.1). EVENT01 relies on this (`PATH ... ; WAIT_UNIT`).

### 2.2 WAIT_UNIT (11): `U` (`0x40d397`) [H]

Rewinds+yields every frame while any of: the unit's body anim is still running, the unit has an active mover, or its effect sprite (`+0x78`) anim is running.
When all idle it calls the unit refresh `0x4366a8` (reload sprite: same unit state/facing -> **SET** pose in script mode), flags a redraw, continues.
Unknown unit id: skipped without waiting. Note: an anim started with `*` (loop) never ends, so never WAIT_UNIT on it.

### 2.3 TELEPORT (1C): `U x y` (`0x40da73`) [H]

Sets unit tile = (x,y) and redraws all sprites at once (`0x4384bf`). No fade/anim, facing and anim unchanged.

### 2.4 SPAWN_SPRITE (13): `S sprite, I id, I x, I y` (`0x40d4f5`) / PLACE_UNIT (14): `I id, I x, I y` (shares body) [H]

- 13: loads `SPRITE\<S>.APD` into one of 20 script slots (`0x453e14`; if all 20 full, the op is skipped) and remembers it as "last sprite" (`0x4542f8`), which **survives CLEAR_SCENE** and is also set by SET_VARIANT.
  14: reuses the **last loaded** sprite (e.g. EVENT01 `13 char_02f 1001 28 19` then `14 1002 29 19` gives two instances of CHAR_02F). The unit record is created first (`0x437c0d`), the sprite attached afterwards.
  Unit slots: a script unit (flag word `+0x12` = 1) takes the first free slot of **10..49** of the 50-record table (a party record, `+0x12` = 0, 0..9); `0x437c0d` only searches for an existing record with the same id when `+0x12` == 0, so **ids may repeat** (EVENT03 holds two units 300) and EVENT03's 1 + 28 `PLACE_UNIT` NPCs all fit. Port: 40 script slots (50..89) beyond the 50 battle slots (`MAX_UNITS` 100), never reused by id. Fixed in V1 P2.
- Creates a unit record with that id, **race 68 (no sprite of its own)**, flag word `+0x12` = 1, and a sprite instance whose draw **priority word is 3**
  (ids < 4000) or 5 (ids >= 4000). Priority is the tie-break after `x+y`: 2 shadow < 3 < 4 body < 5 overlay (M1 depth rules).
- Position: `x` and `y` are applied only if **> 0** (0 or negative leaves the default 0).
- **No animation is started and the sprite is not visible** (anim id = none, visible bit clear) until an `ANIM` op (08) runs on that id.
  Door example: `13 st51c 1000 22 19` then `08 1000 close 0` (anim `CLOSE` = pattern 0 closed) ... `08 1000 open 0` (`OPEN` = pattern 1).
- The id only chooses the palette callback at load: >= 4000 / >= 1000 / else three different palette-bank setups (cosmetic). Ids >= 1000 are otherwise
  ordinary unit ids: `FindUnit(id)` finds them, `REMOVE 1001` frees them, scene-change ops free them.

### 2.5 REMOVE (15): `U` -> frees the unit and its sprites (`0x437f1c`). Unknown id: skipped. [H]

### 2.6 Related: 26 SPR_OFFSET `U dx dy` -> sets sprite pixel offset (`0x433a96`). [M]  1A NOP `U` -> consumes one unit argument, does nothing. [H]

## 3. Facing: op 1F and 25

### 3.1 1F (`U unit, I n`; `0x40dcbe`) [H]

`if n != 4: unit.facing = n`; then **always** reloads the unit's sprite (`0x4366a8`) and requests a redraw. So the anim changes **immediately**.
Codes = STAGE word 3: 0 = +y (screen down-left): `F.`, no flip; 1 = +x (down-right): `F.` + hflip; 2 = -x (up-left): `B.` + hflip; 3 = -y (up-right): `B.`, no flip;
4 = "no change" (EVENT01 uses `1F 1 4` just to refresh/idle the sprite). The pose chosen by the reload (`0x435ee0`):
script mode (game mode 4) and unit id < 30 and id != 10 and the unit's two "turn done" flags (`+0x5c`,`+0x60`) set (true after CLEAR_SCENE / LOAD_UNITS) and
unit mode word `+0x12` != 7 -> **`F./B.SET`** (single static frame, e.g. CHAR_00V `F.SET`=P4, `B.SET`=P9). Otherwise state anim `STAND`/`COMPLETE`/... (M1 Q3).
In EVENT01: `1F 2 3` = unit 2 turns to face -y (toward unit 1, who ends 3 tiles north of him); `1F 1 4` = refresh unit 1.

### 3.2 25 (`U a, U b`; `0x40df49`) [H]

Computes direction from b to a: `dx = a.x-b.x, dy = a.y-b.y`; `|dx| > |dy|` -> (dx<0 ? 2 : 1); else (dy>=0 ? 0 : 3) (ties go to the y rule). Sets b.facing, reloads b. [H]

## 4. ANIM (08) and NOP (1A)

`08 U unit, S name, I flip` (`0x40cfc2`) [H]

- flags = `1 (run)` | `0x10 (hflip)` if I != 0 | `2 (loop)` if the name starts with `*` (prefix stripped).
- The name is looked up **verbatim and case-insensitively** in the unit's current sprite APD (the engine adds **no** `F.`/`B.`): `close`, `open`, `eventa`, `event1b`,
  `f.set`, `b.event3`, `f.smile`, `b.down1` ... The anim starts **immediately** even if another anim is running (forced).
- Makes the body sprite visible (and the shadow sprite if the unit has one). Unknown unit id -> op skipped; unknown anim name -> nothing happens (sprite stays as is).
- Non-looping anims stop on their last pattern and stay there; looping only with `*`. The op does not wait (use WAIT_UNIT or WAIT).
- Anim timing/`M` accumulation: see formats/apd.md and M1 Q4 (`Sn` ms, default 200; `M` adds a linear offset; hflip negates dx).
- ANIM `S` flag usage in data: `0`= normal orientation, `1`= mirrored (e.g. `ANIM 2 "event1b" 1`).

## 5. Camera

| op | behaviour | conf |
|---|---|---|
| 0C SCROLL_TILE `x y` (`0x40d1a4`) | **instant**: world centre = tile (x,y) via the M1 tile->world formula (includes height), then clamp: `scroll = clamp(centre - (320,240), 0, world - (640,480))` | H |
| 0D SCROLL_UNIT `U` (`0x40d217`) | identical, centre on the unit's current tile (+8,`+0xc`). Unknown unit: skipped | H |
| 12 CAM_PAN `dx dy x y dur` (`0x40d43a`) | starts a **per-step pan**; see below | H |
| 22 WAIT_PAN (`0x40de6c`) | while `dur != 0` (pan active): rewind + yield | H |

CAM_PAN: stores `dx,dy` (px), target tile `(x,y)` -> target world centre (if x==0 and y==0: **no target**), prev-distance = 0,
`period = dur` (ms), `last_tick = now`. The step function (top of `0x40c3b1`) runs, whenever `period != 0 && now > last_tick + period`:
current centre += (dx,dy), re-clamp (as SCROLL), `last_tick = now`. The pan **stops** (`period = 0`) when the clamped centre did not change
in both axes, or (with a target) when the squared distance to the target, measured from the centre **before** this step, grows compared with the previous step (FS1: the step that overshoots is taken; FS2 `0x410904` puts the camera back on the centre before that step, so the overshoot is never shown: event03 outfield@8939 ends at scroll 48,239 in the original, 33 steps in ~1634 ms, port the same). The script tick runs from a PeekMessage busy loop (`0x421d3c`, no sleep), so with 1 ms timeGetTime a step comes every `dur + 1` ms; the port takes every step due since its last 60 Hz update. FS1 EVENT03 `begin` (period 10) in the original under DOSBox: same end points as the port (x 99 and 165) but 13-15 ms per step (1.47 s vs 1.10 s): the loop has no Sleep, no vertical-blank wait and no Flip (imports: PeekMessageA, timeGetTime only), so a step is max(dur + 1, one loop with its redraw) and the extra time is the emulated machine's redraw, not a rule of the game (measured: the two pans take 1.60 / 0.47 s at DOSBox `cycles=max 105%`, 1.77 / 0.57 s at `max 50%`, 2.61 / 0.77 s at `max 25%`; `ORIG_CYCLES` in tools/origtrace/inst.py); the port keeps the dur + 1 pace of a machine fast enough to redraw within it.
So **`dur` is the interval in ms between steps of (dx,dy) px, not a total duration**; the pan never snaps to the target.
EVENT01: `12 -2 1 0 0 10` = every ~10 ms move the camera (-2,+1) px, i.e. about (-200,+100) px/s (frame-quantised, strict `>`
so ~10-17 ms), no target, until the world edge stops it or `12 0 0 0 0 0` (period 0) cancels it. Pan stepping only runs while the script
step function runs (game mode 4). WAIT_PAN with a no-target pan only ends at the edge. [H]
Camera also redraws units (`0x4384bf`) after each step.

## 6. Screen, palette, music

### 6.1 FADE_IN 02 / FADE_OUT 03: `I v` (`0x40c734` / `0x40c772`) [H]

Both call `0x4087e6`(source palette, start=10, count=236 (indices 10..245), level=v, async=(v!=0)). Indices 0-9 and 246-255 are never faded.

- `v == 0`: **instant** (apply target palette now).
- `v != 0`: asynchronous cross-fade from the current palette to the target: `progress = min(128, floor(elapsed_ms / v))`, `colour = from + (to-from)*progress/128`.
  **Duration = 128 * v ms**: v=4 -> 512 ms, 8 -> **1024 ms**, 10 -> 1280, 16 -> 2048 ms. The fade does not block (`09 WAIT_FX` does).
- FADE_IN target = the master (full-brightness) palette; FADE_OUT target = all black (zero table `0x46d680`). The fade always starts from whatever the screen palette is now.
  (An FADE_IN while already bright is a no-op visually.) In a true-colour port: global brightness factor lerped over 128*v ms.
- The fade tick runs every script step (`0x4085b7`).

### 6.2 WAIT_FX 09 (`0x40d0b9`) [H]

While a palette fade is running (progress != 128) rewind and yield. Does not wait for music or CAM_PAN.

### 6.3 CLEAR_SCENE 23 (`0x40de89`), FIELD_UI 30 (`0x40e2bf`) [H]

CLEAR_SCENE: frees all unit sprites and the cached race sprites, frees the 20 script sprite slots, sets every existing unit's turn-flags (`+0x5c`,`+0x60`)=1
(so they show `SET` in script mode), reloads all unit sprites (each race row with the script-mode letter `v`/`a`, see 2.1: V1 P3). It does not change map or units (LOAD_MAP / LOAD_UNITS do; 0B also frees script sprite slots).
FIELD_UI: same teardown + reload, but the reload runs with the caller's mode word saved at script start (`0x454294`, never 4: the script end restores it before the next event's start runs), so every row loads with `a` (battle-field pose, as FS2 `0x412823` with mode 1); then restores the battle/field UI init (`0x43828e`(1)) and game mode 4 (used before returning to play from `restart`).

LOAD_MAP -1 (`0x414a8e` / FS2 `0x41b97b`): the map and its buffers are freed and nothing repaints the screen, so the last frame stays until the next PICTURE / LOAD_MAP n (gameover labels: FS1 EVENT99, FS2 event00 / event99). The port keeps that frame as a picture and frees the field; the next LOAD_MAP n loads a fresh one.

### 6.4 PICTURE 32 `S name, I v` / PICTURE_END 33 (`0x40e327` / `0x40e484`) [H]

32: loads `BMP\<name>.BMP`, installs its palette (indices 32..239), clears the back buffer, **centres** the bitmap ((640-w)/2, (480-h)/2), presents, then
fades the new palette in with the same fade as 02: **I = v, duration 128*v ms (0 = instant)**, asynchronous. Missing file: log and continue. Sets picture mode (dialogue is then drawn
over the picture). Data: `title 1` (128 ms), `gameover 16` (2 s), `vis_19a 0/4/8`, `v_09_0a 0/8`, `v_ed3_bg 16` ...
33: restores the saved palette, re-shows unit sprites (`0x438251`(1): body and shadow sprite of **every** unit record, also those hidden by SYS 5), clears buffers, picture mode off. The counterpart is **op `0x34` STAFF_ROLL** (`0x40e4cf`: `0x438251(0)` hides every unit sprite, then mode 8 = the scene): EVENT14 `34 1; 33; 34 2` leaves all units hidden on the page that follows (V1 T4, fixed; FS2 `0x43ff90`(0/1) did this already for PICTURE_END).

### 6.5 BGM 0E `I n` / BGM_FADE 0F `I a, I b` / BGM_STOP 1B [M/H]

- 0E: `n < 0` stops; else plays `MIDI\BGM%02d.MID` (the engine actually asks for the `_GS.MID` pair; CD back end: track n+2, looping except n == 21) and **sets volume to full at once**
  (`0x42c74c`(0,1)). No fade-in. [H]
- 0F `a b` (handler `0x40d2be`, `b` kept in `0x453e6c`, then `0x42c74c(a, b)`; `a` = fade time parameter in ms, `b` = target: **0 = silence, non-zero = full**). Resolved ramp [H, `0x42c74c` / timer `0x42b18c` / `0x42b641`]:
  `a == 0`: volume set at once. Otherwise a Windows timer (`SetTimer`, interval **a/50 ms**, i.e. >= 10 ms) steps a **linear** volume ramp:
  MusicDevice 0 (MCI + `auxSetVolume`, 16-bit volume 0..max `0x44e3c4`): step = ceil(distance/32) per tick, so the target is reached after **~32 ticks = 0.64 x a ms**;
  MusicDevice 1 (own `midiStream` player, per-channel CC7 scaled by 0..1000): step 50 per tick = **20 ticks = 0.4 x a ms**;
  MusicDevice 2 (cdaudio): **no fade at all** (`0x42c74c` returns without doing anything, `0x42c913` stays "idle"). Windows timers have ~15.6 ms resolution, so a = 2000 gives 0.8 s .. 1.3 s as measured. Port: `game.c` OP_BGM_FADE
  (32 equal steps, interval max(a/50,10) ms, MIDI path only through `audio_set_bgm_fade`; the CD image path ignores it like device 2); `a == 0` or fast-forward = immediate.
- 0E also resets the volume to full (`0x42c74c`(0,1)) and cancels a running fade.
- 1B (`0x40da32`): yields (rewinds the script pointer by 2 bytes, i.e. re-runs the op) while a fade is in progress (`0x42c913` = fade step counter != 0); when idle, **if the last 0F target `b` (`0x453e6c`, initially 0, never reset) is 0** it stops the music (`PlayBGM(-1)`, which also stores **-1 in the BGM variable `0x44d4f0`**: the original's trace and a save show bgm -1 after `BGM_STOP`) and resets the volume to full (`0x42c74c`(0,1)); with a non-zero last target it does nothing. [H] Port: OP_BGM_STOP (`g->bgm = -1`, fixed in V1 P7).
- Music and WAV run independently of script waits.

### 6.6 01 WAIT `I ms` (`0x40c717`) [H]

Units are **milliseconds** (`deadline = this frame's tick + ms`), the op yields. `WAIT 0` still yields exactly once (one frame). The deadline check (step function top)
is bypassed while **Ctrl is held** (`GetAsyncKeyState(0x11)`), so Ctrl skips every WAIT; mouse/keys do **not** skip a WAIT (the click handler only acts while the hourglass flag is set).

## 7. Frame loop contract (for the C interpreter)

Per frame in script mode (`0x40c3b1`), in order: (1) if a palette fade is running, advance it; (2) CAM_PAN step if due; (3) read Ctrl; if hourglass flag set and window active
and Ctrl down -> click; (4) if a wait deadline exists: still before deadline and no Ctrl -> yield, else clear it; (5) if hourglass set -> yield; (6) run ops back to back
until one yields (or END). A non-`FF` byte where a command prefix is expected ends the script. After a yield: update movers/anims (`0x411780`) and redraw (`0x41b32a`).
Yielding ops: 01 (always, once), 18 (until click), 09/11/22/1B (while busy; rewind PC by 2 and retry), SYS 45 (rewind by 3), 31 (modal dialog). **Everything else runs in the same frame.**

## 8. SYS (op 00) sub-commands

Dispatcher `0x40fb30` (n = 1..55, table `0x41157f`). Sub-commands present in FS1 EVENT01..05 (counts per file in parentheses):

| n | args | behaviour | where | conf |
|---|---|---|---|---|
| 1 | - | every **enemy-slot** unit (slots `0x463d18`..) with id >= 100 gets id := 10 (demote scripted ids such as 1000 to the generic soldier id) | EV01 (before 1D) | H |
| 2 | U | frees the unit's ground-shadow sprite (`+0x74`, `0x40fba2`): the unit has no shadow afterwards (port: `Unit.no_shadow`) | EV02 x5, EV06, EV15 | H |
| 3 | U I | unit turn flags (`+0x60` and `+0x5c`) := I, reload sprite; I=0 = "ready" (idle `STAND`), non-zero = "done" (`SET`/`COMPLETE`) | EV02 | H |
| 4 | - | plays WAVE `magic04` and dims palette `0x20..0x8F` to 60% over 16*128 ms (async) = `0x43de63(0x20,0x70,60,16)` | EV02 | H |
| **5** | **U I** | **show/hide unit: I=0 hide, I=1 show** (body, effect and shadow sprites; visible flag `0x433c31`). A later PATH/ANIM on that unit shows it again | EV01..05 (54 total) | H |
| 6 | - | purge enemy-slot units that are generic (id 10) or scripted (id > 30), except state-1 (defeated) records. Original vs port (EVENT02 battle, `beat09` run at once: exe 0x40c0f0 from a key cave / `--ctl` `hook beat09`): both remove the same 13 records, slots 10..23 incl. the two chests (mode 7); boss id 9 and the party stay | EV02..04 | H |
| 7 | - | (not in EV01-05) player units: flags 0, reload, sprite flags `0x80` | - | M |
| 8 | - | restore palette entries `0x10..0x1F` to the master palette instantly (`0x4087e6(NULL,0x10,0x10,0,0)`) | EV03..05, EV10, EV13, EV19 (19x) | H |
| 9 | I | scene tint: palette entries `0x20..0xCF` recoloured **R x1.2 (capped 255), G,B x0.8** (the doc used to say B x1.2: `0x408455` swaps the PALETTEENTRY to B,G,R order, byte +2 is R), `0x10..0x1F` and `0xD0..0xEF` from the master, cross-faded with speed I (duration 128*I ms, async); `SYS 9 16` = 2.05 s; = FS2 SYS 25 | EV04, EV05, EV11 | H |
| 11 | - | clear the back buffer to colour 0 and present (instant black screen) | EV02, EV03 | H |
| 15 | U | "solo scene" (`0x410035`): **every used unit** is set to tile (15,24), facing 2; unit U is (re)shown (`0x4366a8`), all others lose body / shadow / overlay sprites; screen redrawn; an unknown U leaves everything untouched. Verified against the original (EV27 / EV29: screen (320,296), camera (64,48)); fixed in 3c0f164 | EV03, EV27, EV29 | V |
| 24 | U | every player-slot unit (ids 1..9, != U) **turns to face unit U** (same direction formula as op 25) and reloads | EV03 | H |
| 26 | I pct, I speed | `0x43de63(0x90, 0x40, pct, speed)`: characters palette `0x90..0xCF` to `pct`% (50), fade speed `speed` (16 -> 2048 ms), async | EV05 | H |
| 33 | U | spawns the `F./B.SWEAT` anim from SYSTEM.APD (sweat drop) over the unit (also `sweat` shows `S50 P72 .. P73-80`) | other files | M |
| 35 | - | **generic-unit palette** `0xD0..0xEF` (not portraits): B x0.6, G x0.8 (cap 255), R += B'/2 (cap 255), instant (`0x410bc8`) = FS2 `palfx_op_dusk`; used for dusk scenes | EV19, EV20, EV23 (52x) | H |
| 36 | - | generic-unit palette `0xD0..0xEF`: R x1.2 (cap), G,B x0.8, instant (`0x410d1e`); used right after FACE ops in the night scenes | EV04, EV05, EV11 (26x) | H |
| 37 | - | generic-unit palette `0xD0..0xEF`: R,G x0.6, B x0.9, instant (`0x410e11`) | EV16, EV26 (28x) | H |
| 44 / 45 | - / I | 44: stores `timeGetTime` (`0x453e78`). 45: yield (script pointer -= 3 bytes) until `I` seconds have passed since the last SYS 44 (`0x41100f`) | EV26 (21x) | H |

Implemented in the port (`game.c` sys_op, FS1): **every sub-command the FS1 scripts use**, except the pieces listed under "not drawn" below. The palette sub-commands are expressed with the shared-palette emulation (`palfx.h`);
**FADE_IN (02) restores the master palette `0xa..0xf5` (`0x40a53f`), which also ends every grade**, FADE_OUT keeps it. Sub-commands used by the FS1 scripts besides the table above (handlers in `0x40fb30`, table `0x41157f`):

| n | behaviour (handler) | where |
|---|---|---|
| 7 | party slots 0..9 with an id: acted `+0x60` := moved `+0x5c` := 0, pose reloaded, sprite drawn normally (`0x40fd3f`); not in the scripts, traced in the original (script injected from a battle save, 2026-12-09); the port the same | - |
| 10 | line counter -= 1 (`0x40febe`; the next SAY overwrites the last line); also clears `0x453e74` | EV06 x2 |
| 12 | `0x40a320(1)`: resets the enemy-phase iterator `0x453df0` (battle driver internal, nothing visible) | EV99 x3 |
| 13 | shop clerk U: anim `sale1` (system date before 1996-11-22) / `sale2` (`0x40ff08`, constant date at `0x44d330`); body + shadow shown | EV99 |
| 14 | `0x437f1c` over the whole unit table: every record freed (new-game init) | EV99 |
| 16 / 17 | effect sprite U placed at unit 9's screen **pixel** position (`0x415528`; the port copies `field_unit_screen(unit 9)` into the effect unit's SPR_OFFSET slot) and dissolved in (16) / out (17) over 200 ms (`0x43414f` / `0x434357`) | EV06 x4 each |
| 18 / 19 | unit U plays `F.`/`B.` + `cast1a` / `cast1b` (`0x437477` prefix by facing, mirrored for facing 1/2), body + shadow shown; 19 also dissolves it out over 200 ms | EV07, EV16 |
| 20 | unit 9: mode 0, state 1 (defeated), hp 0, reloaded | EV08 |
| 21 / 22 | 21: unit 15 plays directional anim `event`; 22: unit 14 shown and dissolves in over 200 ms | EV09 |
| 25 | white flash `0x10..0xef`, characters `0x90..0xcf` to 20 %, WAVE `magic04` (`0x4105c1`) | EV14 x2 |
| 27 / 32 / 43 | 27: unit 9 hp := 0; 32 U: defeated record + variant `a` + reload; 43: units 26, 27 defeated (hp 0, state 1) | EV06, EV13/20/21, EV25 |
| 28 / 52 | night grade of characters `0x90..0xcf` (R,G x0.6, B x0.9), the rest from the master, speed I (52 also sets `0xd0..0xdf` to the fixed dark blue (0, 0, 30): the EV50 silhouette SYS 54 brings out) | EV16, EV50 |
| 29 | unit 7: race 13, level += 2, exp += 200, two level-up growths (`0x4376de(unit,1,0)` = `unit_level_up`) | EV16 |
| 30 | live `0x20..0x8f` copied into the master, then the master `0xa..0xf5` at once: the map keeps the colours it shows, UI and units come back | EV99 |
| 31 / 34 | 31: unit U shown with its shadow, then dissolved out over 200 ms (0x4107f3, like SYS 17 / 19); 34: dusk grade of `0x20..0xcf` at speed I, then unit 16 shown and dissolved in over 200 ms (0x410b36) | EV19..EV26 |
| 40 | I stored in `0x46d274` = fall speed of the star field of map 76 (`0x41a1c0` branch of `0x419766`: 80 stars of `MAP/STAR.BMP`, 8 cells of 16 x 16, perspective `x * 100 / (z + 100) + 320`, `z -= speed` every >= 20 ms, respawn at `z < 100`; map 25 uses speed `0x114`, map 61 speed 10; map 76 clears the screen first). Drawn by `weather.c` (`WX_STAR`) | EV25 x15 |
| 42 | stage title card on black: `Stage N` (48 px italic at (100,120); `Final Stage` for event `0x32`) and the stage name from the table `0x44e48c` (60 px, centred); UI palette `0x10..0x20` restored at speed I; the card stays until the next FADE_IN. The same card is drawn at every FS1 battle start by op `1D` (0x40db07), over the map dimmed to 60 % | EV25, EV50 |
| 46 | gold += I, clamped to 0..999999 (`0x4369cd`) | EV19, EV27 |
| 47 / 55 | (47: **SaveGame(-1) first** = the save dialog (`0x41107c` -> `0x43c409`(-1); the player is meant to save after the ending, `遊戲密技.txt`; the original traced reaches the field UI with it, fixed in 3c0f164), then) palette reset, message "ゲームを終了します。お疲れ様でした" (Shift-JIS in the exe; the port shows the Big5 text 遊戲結束。辛苦了), after the click `PostMessage(WM_DESTROY)` = quit. 55 first writes registry `main\CompleteFlag` = 1; port: `SAVE/COMPLETE.FLG` (`save_complete_flag`). FS1 never reads CompleteFlag back (it is only unlocked content in FS2's episode menu), so the value is invisible in FS1 | EV26 (47), EV50 (55) |
| 48 | `0x20..0xef` to 60 % at speed I (`0x43de63(0x20,0xd0,60,I)`) | EV26 |
| 50 | unit 7: race := 15 | EV26 |
| 51 | message frame (DrawFrame at y 210, text 18 px inside, `0x43e614(0, str)`), waits for a click | EV19, EV27 |
| 53 / 54 | 53: entries `0xe0..0xef` night grade, instant; 54: `0xd0..0xdf` R/G x0.3, B x0.6 at speed I | EV50 |

Ops and sub-commands the data never uses, traced in the original on 2026-12-09 (a script written into guest memory from the FS2 town hub / an FS1 or FS2 battle save; the port runs the same bytes through a scratch data copy with the label re-pointed; `--ctl dump`): FS1 `2B` VAR_SUB, `16`/`17` item add / take (`17` = `0x436b89` / FS2 `0x43e7ea`: equipment untouched, the first stack loses the count, refused when stack + count passes the cap), FS1 SYS 7; FS2 `16`, `17`, `1A`, `1E`, `26`, `2B`, `2D`, `38`, `39`, SYS 3, 19, 21, 99 (SYS 99 reads no argument and the script goes on at the next `FF`). Port and original end in the same variables, stock, unit flags and screens.

Done in the V6 pass (docs/archive/verify/v6-v11.md): op `0x26` SPR_OFFSET (`0x433a96`) sets the sprite instance's screen position (`Unit.px_*`, valid while the unit stays on the tile it had; used by the EVENT99 sign-board title sprites `26 SPR_OFFSET 90 320 72` ... and the EVENT02 take-off bird), SYS 16/17 at unit 9's pixel position, the SYS 40 star field.

- Not verified live: the star field's draw order (the port draws map 76's field behind the sprites, maps 25 / 61 over the finished frame).

## 9. Flow: labels, chapter changes, battle hooks

### 9.1 Entry labels

- **New game** (`0x43c5d5`): clears all units, **gold := 200 (`0xC8`)**, unloads the map, current event := **1**, runs **EVENT01 label `begin`**. Title screen
  without new game: if a stored event number > 0, `begin` of that event (`0x421d25`).
- Label lookup = `lstrcmpi` (case-insensitive) over the header table; missing label -> the open fails and the caller carries on. [H]
- `begin` always runs first in a stage. In battle stages it ends with `1D` (PLAYER_PHASE) + `FF`.

### 9.2 Misc ops used by EVENT01 around `begin`

- `16 item count` (`0x40d76a` -> `0x436a43`): item classes 0,1,2 (weapon/armour/accessory, ITEM word `+0x2E`) go into the first free equipment slot of unit slot 1;
  class >= 3 consumables go into the party inventory array (80 entries of {item,count}), count capped at 99. EVENT01 `16 1 6` = 6 x item 1 (藥草), `16 7 2` = 2 x item 7 (興奮劑). [H]
- `1D PLAYER_PHASE` (`0x40daca`): centres the camera on unit slot 1, dims-flash helper, plays WAVE `myturn`, for **every** unit: HP := maxHP, MP := maxMP/2, state := 0 (unless 10),
  turn flags (`+0x5c`,`+0x60`,`+0x64`) := 0 (ready), autosaves to slot 30 (`0x1E`), then continues to the next op. [H]
- `35 AUTOSAVE` (`0x40db7a`) does the **same per-unit refill** (HP := max, MP := max/2, state := 0 unless 10, flags := 0), then SaveGame(30) and sets the flags `0x453e64` / `0x4542e0` := 1, but does **not** scroll the camera.
  - The END that follows (`0x40e57d`) restores the mode the script was started from ([`0x454294`] -> [`0x45de6c`]) = the field battle, so `... AUTOSAVE; END` without op 1D *is* a battle entry in FS1 as well (EVENT25 `begin`, EVENT50 `begin` = the final battle; FS2 EVENT05/11/15/17).
  - First player phase: half MP, the script's camera kept.
  - Verified against the original (EV50 final battle, V1 D6), fixed in 3c0f164. [V]
- `1E RESET` (`0x40dc4d`): sets the "chapter finished" flag, clears variables a..z, frees all enemy-slot units, stage sub-state := 0, and the turn
  counter `0x45cf90` := 0 (`0x40dcaf`), so the save made after the ending (SYS 47, the "Stage 26" save) starts the hidden chapter's first battle at turn 1. [H]
- `30 FIELD_UI`, `restart` label: save-game resume (load -> `Restart` label of the saved event).

### 9.3 END handling (`0x40e52c`) [H]

Frees every sprite, the 20 script slots and the script buffer, restores the previous game mode, reloads unit sprites, clears the UI surface. Then:

- if `RESET` was executed (flag `0x4542f4`): **current event number += 1 and `begin` of the next EVENT file is opened** (e.g. EVENT01 `complete ... 1E ... END` -> EVENT02 `begin`).
  (If the registry debug value `main\ForcedStage` is set, the same event's `begin` restarts instead.)
- otherwise just returns to the field/battle UI.

### 9.4 `FF` (opcode -1 / any opcode > `0x35`) versus `24`

Both run the END handler. Only `24` (checked with the saved opcode byte) then calls `0x403f3a`(-1), which **resumes the attack/battle action that was postponed**
by a `battleNN` script. `begin` scripts end with `FF`, `battleNN` scripts end with `24`. [H]

### 9.5 Battle triggers [M]

- `battleNN` (`0x403e21`, called before an attack resolves from `0x40a7db` / `0x4182af`): for each STAGE unit record whose id != 10 and which is an opponent of the acting unit
  (`0x4373f6`; records with flag `+0x12` != 0) the label `battle<id>` is looked up in the **current** EVENT; `NN` = the record's id (or the actor's id when the record's `+0x12` is 0).
  Found -> runs it before the attack; not found -> the attack proceeds. (`battleNNa` variants are other labels looked up by hard-coded names `battle08/13/15` at `0x41d769`, `0x41e130`, `0x41f230`.)
- `beatNN` / `afterNN` (`0x403b9a`, once in the post-battle results phase): for each placed named unit (id != 10, `+0x12` != 0): **`BEAT%02d` if the unit's state is 1 (defeated)**, else **`AFTER%02d`**; NN = unit id.
- `complete` (`0x4031xx`, results phase after exp/level-up): evaluated after the battle ends. If **no player unit is alive** -> EVENT 99 label **`GAMEOVER`**. Else if **no live enemy-side unit remains** (id != 0, HP > 0, flag `+0x12` not 1 or 7) -> **`COMPLETE` of the current event**
  (the same label as `complete`). A debug/cheat path (`0x417e29`, condition word `0x45cfcc`) also jumps straight to `complete`.
- `restart` = resume of a save made in this event. `gameover`/`init`/`signboard` live in EVENT99 (EVENT99 is also opened for the stage select by the title flow).

## 10. EVENT01 `begin`, worked timeline (from the data above)

1. `2D` clear vars. `03 8` fade to black (1024 ms) from the title; `09` wait; `23` clear scene; `0A 51` map 51; `0B 51` STAGE051 units 1 (race 0, tile 23,19, facing 1), 2 (race 2, 25,25, facing 0), 4 (race 6, 25,39, facing 0).
2. `0E 1` BGM01 starts at full volume. `13 st51c 1000 22 19` door sprite (priority 3), `08 1000 close 0` shows the closed pose. `0D 1` camera instantly on unit 1 (clamped).
3. `SYS 5 1 0` hides 雷龍 (unit 1). `02 8` fade-in begins (1024 ms, async). `19 2 walk nnnsssnnnsss`: 拉魯福 (unit 2) paces 12 tiles = 12 x 400 ms = **4.8 s** (up 3, down 3, up 3, down 3) using `B.WALK1/2` then `F.WALK1/2`;
   `11 2` waits for it, then refreshes his sprite (`F.SET`, facing s).
4. `08 1000 open 0` (pose 1), `19 1 walk eesss` 雷龍 (unit 1) appears (SYS 5 hid him) and walks 5 tiles = **2.0 s** (async); `WAVE door`; `01 500`; `1F 2 3` unit 2 turns to `B.SET` (facing -y);
   `01 200`; `08 1000 close 0`; `WAVE door`; `11 1` waits for the rest of unit 1's walk (~1.3 s); `1F 1 4` refresh; `01 0` (1 frame).
5. Dialogue pages: `04 1 a` (portrait FACE01A at (16,0), top frame at (10,22), name 雷龍 at (270,40), `「` at (270,60), text from (288,60)); `05 2 g` (bottom: frame (10,326), portrait FACE02G at (384,304), name at (30,344), text from (48,364))...
   Each page waits for a key/click (Ctrl fast-forwards). `04 0` / `05 0` close both boxes.
6. `19 1 walk ssss`, `19 2 walk ssss` (1.6 s), `01 1000`, `12 -2 1 0 0 10` (camera drifts about (-200,+100) px/s), `03 8` fade out (1024 ms) + `09`, `11 1`, `11 2`, `12 0 0 0 0 0` (cancel), `0D 4` camera on unit 4, `19 1 walk e`, `11 1`, `19 1 walk sssssssss` (9 tiles, 3.6 s), `19 2 walk sssssss` (2.8 s), `02 8` fade in + `09`, ...
7. Second scene: `0F 10 0` + `03 8`, waits, `1B` (stops BGM after the fade), `16 1 6`, `16 7 2` items, `0A 1`/`0B 1` map 1 / STAGE001, `0E 2`, `07 1000 d` (unit 1000 sprite `CHAR_51D`), `08 1000 eventb 1`, `13 char_02f 1001 28 19`, `14 1002 29 19`, ... `SYS 1`, `1D`, `FF`.

## 11. Open items (resolved)

- Glyph-shadow pattern and colour index 30: **resolved**, see 1.4 (4-neighbour outline from `0x43d654`; entry 30 only changes through palette operations). Port: `text.c`.
- BGM fade ramp: **resolved**, see 6.5 (linear, 32 steps (aux volume) / 20 steps (midiStream) of interval a/50 ms; none for the CD back end). Port: OP_BGM_FADE / OP_BGM_STOP now implemented (they were a TODO / unconditional stop).
- FS1 SYS 35/36/37/45/15/9 and the palette family: **resolved** (section 8; the old 'portrait palette' reading of 35-37 was wrong, they grade the generic-unit bank `0xD0..0xEF`). The remaining unlisted sub-commands are decoded above; the ones not implemented are pure effects.
- `battleNNa` labels: **resolved, no engine rule**. The engine only builds `battle%02d` (`0x403ee8`, also the unrelated WAVE file name `battle%02d` at `0x425842`) and looks up the literal labels `battle15` (`0x41d769`), `battle08` (`0x41e130`), `battle13` (`0x41f230`). Labels such as `battle09a`, `battle14a`, `battle99a` are ordinary
  in-script jump targets (`IF_EQ_GOTO 1 "battle09a"` / `IF_LT_GOTO` inside `battle09` / `battle99`, EVENT02..11, 13); the trailing `a` is only the authors' naming for the second branch.
- FS2 differences: examined in `docs/engine/fs2.md` (different SYS numbering, extra ops 37-3F).
