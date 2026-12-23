# FM2 map format (`MAP\STAGExx.MAP`)

Little-endian. Verified by parsing and rendering all 64 (FS) + 76 (FS2) maps: 140/140 parse with exact record lengths, no missing sheets. Tool: `tools/render_map.py`.

## Layout

| off | size | field | conf |
|---|---|---|---|
| 0x00 | 4 | magic `"FM2\0"` | confirmed |
| 0x04 | i32 | W (logical columns) | confirmed |
| 0x08 | i32 | H (logical rows) | confirmed |
| 0x0C | i32 | nSheets (0..10) | confirmed |
| 0x10-0x1F | 16 | stale editor memory (often fragments of "St0xA.bmp"); ignore | confirmed junk |
| 0x20 | i32 | A (usually 1; 3,4,6 on some maps) | unknown |
| 0x24 | i32 | B (usually 1; 4,8,12,16,24,32 when A>1) | unknown (animated/ambient layer params? guess) |
| 0x28,0x2C | i32,i32 | signed pair (0,0 usual; e.g. -10,-16 / 30,20) | unknown (guess: scroll/camera or light offset) |
| 0x30 | i32 | signed small (-14..14) | unknown |
| 0x34,0x38,0x3C | i32 x3 | (p,q,r); **q = p + r - [0x30]** holds in every map checked | likely bounding/camera-clamp extents; semantics unknown |
| 0x40 | 16 x nSheets | sheet filenames, NUL-padded, then padded with `.` (e.g. `St01A.bmp..`): strip trailing dots; case-insensitive match to `MAP\*.BMP` | confirmed |
| 0x40+16n | 4 x N | offset table (absolute file offsets) | confirmed |
| first offset | ... | N variable-length cell records, back to back, to EOF | confirmed |

N = W*H + (W-1)*(H-1)  (confirmed on all 140 files; first offset == 0x40+16n+4N). Nothing follows the last record.

## Cell record

```text
i16 height   signed, mostly even, about -58..70, 0 for most cells   (likely terrain elevation; NOT baked into part offsets)
u8  attr0    0/1  (1 on water cells in ST01)                         (unknown; guess water/blocked flag)
u8  attr1    0/1  (1 on void/edge-decoration cells)                  (unknown; guess impassable flag)
u8  terrain  0..7                                                    (likely terrain class, see LAY.LST)
u8  nParts
part[nParts], 14 bytes each:
  u8  sheet     index into the filename list
  u8  flag      0/1 (1 on the right half of split wide sprites, e.g. cliffs)  (guess)
  u16 x0,y0,x1,y1   source rect in the sheet, x1/y1 exclusive
  i16 ox, oy    offset of rect top-left from the cell anchor
```
Record length = 6 + 14*nParts (checked everywhere). Parts are listed back-to-front (draw in order). Cells are drawn in file order.

## Geometry (confirmed visually, ST01/ST02/ST16)
Tile art is 64x32 iso diamonds (2:1) on a **half-tile lattice**. Cells are stored as rows of an anti-diagonal scan over lattice points (i,j), 0<=i<2W-1, 0<=j<2H-1, i+j even:
```text
for s in 0,2,4,...,(2W-2)+(2H-2):                 # file order
  for i in max(0, s-(2H-2)) .. min(s, 2W-2):  j = s-i  -> next cell
screen anchor = (16*(i-j), 8*(i+j));  sprite top-left = anchor + (ox,oy)
```
Row sizes are 1,3,5,..,2*min(W,H)-1, plateau, then shrinking, which is why N = WH+(W-1)(H-1). Cells with i,j both even are the W*H tile centres (ground diamond 64x32 centred on the anchor: ox=-32, oy=-16); (odd,odd) cells are in-between vertices and also carry sprites (cliff sides, decoration, fill). Same-parity neighbours are 32 px apart horizontally, 16 px vertically, so diamonds overlap. Tall sprites (trees, cliffs) simply extend upward (oy up to -48..-140), or downward for edge pieces (oy up to +128).
Rim cells are often empty (no parts, terrain 0, attr1 maybe 1) = outside the map; they form the left/upper borders.
Caveat: orientation. I draw each row left to right with x=(i-j); a mirror image would also look plausible (terrain is mostly symmetric); the EXE should settle which axis is W.

## Sheets / palette
Sheets are 8-bit BMPs (mostly 640x464 tile atlases). Transparent colour is a **palette index that varies per sheet** (252 blue in many, 249 red, 4 navy in others). It is not stored in the map; render_map picks the most common index at the corners of the referenced rects. Other `MAP\*.BMP` (RAIN, SNOW, 640x480 pictures) are not referenced by FM2 (backgrounds/weather; stage scripts).

## `FS2\MAP\LAY.LST`
Shift-JIS text, 9 lines: 進入禁止 (no entry), 空 (sky), 道 (road), 平地 (flat), 草原 (grass), 茂み (thicket), 荒れ地 (wasteland), 浅瀬 (shallows), 床 (floor); ends with 0x1A. Almost surely terrain-class names matching the `terrain` byte (values seen 0..7). Mapping unconfirmed: value 0 coincides with void/water cells, which fits "no entry" at index 0, but value 1 (most common, ordinary ground) would then be "sky", which is odd.

## Open questions (EXE answers in `engine-exe.md` "M1 answers")

Status as of 2026-12-03: 4 resolved, 1 open.
1. RESOLVED: +0x10 = background picture name; +0x20/+0x24 = parallax divisors, +0x28/+0x2C = bg anchor (tiles); +0x30..0x3C = (L,T,R,B) corner cells -> world origin/size and scroll clamp.
2. RESOLVED: attr0 = move cost 99 (water/rough), attr1 = no entry / not selectable; terrain (0..7) indexes table `0x44eb98`, and the per-race move cost is RACE.DAT word `+0x3E + 2*terrain` (`docs/engine/engine-exe.md` M1 answers, Q1; `step_cost` in `src/rules.c`). OPEN（不影響遊戲）: LAY.LST mapping unconfirmed (the port never reads LAY.LST and works from the terrain index alone). Needed to close: whether `FS.EXE` opens `LAY.LST` at all (a file-name search or a file-open trace in DOSBox).
3. RESOLVED: height is applied, `wy -= 8*height`, to terrain parts and unit sprites.
4. RESOLVED: sheet colour key = top-left pixel of the sheet (FS1); FS2 (`0x420531`): that pixel when it is a system colour (index < 0x0a or >= 0xf6), else 0xf9 (the system red, used for holes: maps 26 42); part `flag` = layer (0 behind / 1 in front of units on the same x+y diagonal).
5. RESOLVED: every cell is a tile `(a,b)` = unit `(x,y)`; screen `(32(a-b)+OX, 16(a+b)+OY-8h)`. **The Geometry section above (diamond lattice, 16/8 steps) is superseded; use the engine layout.** `tools/render_map.py` still uses the old layout; `tools/m1_debug_units.py` uses the correct one.

## Cross-check with FS.EXE (docs/engine/engine-exe.md)
- Loader `LoadMap` 0x414a8e: magic, +4/+8/+0xC and tile-set names at +0x40 (16 bytes each) agree with this document; offset table at 0x40+16*T agrees.
- The exe allocates a runtime cache of `(w+h-1)^2` words (0x45cfa8): the number of lattice rows in this format is exactly (2W-1 + 2H-1)/2 + 1 = W+H-1, consistent with the diagonal-row storage above (the cache is likely indexed by row/column of that diamond). The exe's 16-byte tile-attribute element (0x45ccdc) is not the 6-byte cell header here; EXE team: check whether it is a per-sheet table.
- The exe did not decode the cell data, so the cell/part layout here comes from the data only (verified by exact record lengths and renders).
