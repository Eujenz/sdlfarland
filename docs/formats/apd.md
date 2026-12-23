# APD animation format (`SPRITE\*.APD`)

Little-endian. All 618 files parse (FS: 288 `3DPA` + 18 `2DPA`; FS2: 311 `3DPA` + 1 `2DPA`). Tool: `tools/dump_apd.py` (frame contact sheets + composited pattern sheets). Checked visually: CHAR_00A frames and CHARM sparkle patterns.

## Layout (sequential; counts come from the header, not the file size)
```text
0x00 char[4]  "3DPA" | "2DPA"
0x04 u32      declared size   (unreliable; stale tail data may follow the real end)
0x08 u16 nBmp        number of sheet names (1 or 2)
0x0A u16 nFrames
0x0C u16 nPatterns
0x0E u16 nAnims
0x10 char[256] x nBmp    sheet filename (case-insensitive; trailing '.' padding possible)
Frame[nFrames]       20 bytes each
Pattern[nPatterns]   520 bytes (3DPA) / 72 bytes (2DPA)
Anim[nAnims]         36 bytes each
script text          length = sum of anim lengths
```
All confirmed by consistent offsets in every file. The buffers are raw memory dumps: bytes after a NUL in names/script are garbage (e.g. `F.DEAD\0DAMAGE`), and CHARM.APD has ~15 KB stale leftovers after the real end.

## Frame (20 bytes) - confirmed
```text
u8  sheet      index into name list (Char_xxA + xxD = 2 sheets: normal/alternate)
u8  key        transparent palette index for this frame (0xFF or 0xF9 seen)
u16 x,y,w,h    rect in the sheet (width/height, not right/bottom)
i16 ox,oy      anchor: draw rect top-left at (pos.x+ox, pos.y+oy); ~(-w/2, -h) = feet at pos
6 bytes zero
```

## Pattern - composition confirmed, header fields guesses
```text
u16 h0       0 mostly
i16 h1       small signed (0,8,16,-8)  likely extra y/z offset of the whole pattern (guess; not applied in my dump)
u16 h2       0x20 / 0x14 / 0x18 / 0     unknown
u16 count
u16 frames[256 (3DPA) | 32 (2DPA)]   first `count` are used
```
A pattern is a set of frames drawn together at the same origin using each frame's (ox,oy): multi-part effects (CHARM pattern 0 = 6 sparkles) or one frame for characters. "3D" vs "2D" only changes the slot capacity (256 vs 32); nothing else differs structurally.

## Anim (36 bytes) + script
```text
char name[32]   "F.STAND","B.STAND","F.RUN1","F.DEAD","F.S/DAMAGE","F.LEVEL_UP","F.EFFECT",...  (F/B = front/back facing, likely)
u16 start, u16 len   byte range into the concatenated script text
```
Script = CRLF-separated lines (blank lines occur):
- `Sn`: set step delay n (50/100/200; unit unknown, likely ms-ish ticks) - likely
- `Pa`, `Pa-b`, `Pa-b,c`: show pattern index list in order, ranges expand (ids are PATTERN indices) - confirmed
- `Mx,y`: move sprite by (x,y) pixels (e.g. `M0,-16` rising effect) - likely

Examples: ARROW F.RUN1 = `P23`; CHARM F.EFFECT = `S50 P16 M0,0 P0-7 M0,-16 M0,-16 P8-15,16 M0,-9`; 2DPA LEVEL_UP = `S200 P0 M0,0 S100 P1 M0,-12 M0,-4 ...`. The exact pairing of P and M lines into timed steps is not determined.

## Palette notes
BMPs share a system-style palette tail: 249=red, 250=green, 252=blue, 253=magenta, 254=cyan, 255=white. Sprites use the per-frame key byte; map sheets have no explicit key (see map.md). Some APDs reference missing BMPs (FS: HEART.BMP? FS2: Tornado, Char_11e, Char_29d) - those frames are skipped by the tool.

## Open questions (EXE answers in `engine-exe.md` "M1 answers")

Status as of 2026-12-03: 4 resolved, 0 open.
1. RESOLVED (port fixed after an audit of the attack anims): pattern lists may carry modifiers in front of a number (`P22-A(10)24`, `P(7)2,3`): they never change the pattern list; `Nn` pads the step to n entries by cycling its entries (0x42e350, delays copied; tagged entries repeat too), `@name` compiles the named anim (a later one in the file) in place (0x42eb58). `Sn` = ms (default 200, sticky); `P` entries, `M` closes a step and accumulates, `N` pads, `@` includes, `A(n)/B(n)` modifiers; loops iff play flag 2. **V19:** the compiler (0x42dd21) is a character machine, a command letter selects the meaning of the following numbers until the next letter, across spaces and line breaks: `P1-6M0,0`, `S50P48,48`, `P11-13,12,N8` are legal (FS2: 50 scripts in 16 APDs, FS1: `P100-102N8`) and a pattern list may continue on the next line without a `P` (`P20,22,\r\n 40,42`, `S50 P32-62\r\n,0`); `apd.c` cuts a token at the next M / N / S / P / @ and continues a list over lines. The old reader took `P14,15,0M0,-40` for the patterns 14, 15, 0, 0, 1..40.
2. RESOLVED: pattern h0,h1 ignored; h2 = vertical lift (draw y = pos.y - h2).
3. IMPLEMENTED（未對原版確認）: the facing and state mapping is RESOLVED (`docs/engine/engine-exe.md` M1 answers, Q3: facing code 0..3 gives `F.`/`B.` with flip; state 0/6/7 gives `STAND`, 1/2/3/8/9 `DOWN_DAMAGE`, 4 `S/DAMAGE`, 5 `A/DAMAGE`, 10 `HIDE`). The 2nd sheet: `apd_draw_pattern_lvl` in `src/apd.c` draws each frame from `a->sheets[fr->sheet]`, so a frame that names sheet 1 is drawn from it; whether the original does the same was not checked. RESOLVED (`S.` prefix): the `S.DEFENSE` / `S.DOWN_DAMAGE` / `S.STAND` anims in CHAR_51A, CHAR_52A and CHAR_54A (FS1) are never selected; the only `S.` the exe builds is `S.TURN_<dir>` (`0x417737`, SYSTEM.APD). See `docs/engine/battle-fx.md` section 5, item 5.
4. RESOLVED: declared size at +4 is never read.

## Cross-check with FS.EXE (docs/engine/engine-exe.md)
- Loader `LoadAPD` 0x431564; magic `'0DPA'..'3DPA'` (variant k = ASCII digit). Observed data only contains 2DPA and 3DPA; my finding is that the variant selects pattern slot capacity (32 vs 256 u16, record size 72 vs 520), so 0DPA/1DPA presumably use smaller/other sizes.
- DISCREPANCY with the exe notes: they read header +8 as "version" and +0xA/+0xC as "cell w/h (24x24 in ARROW)". The data show +8 = number of bitmap names (1 or 2; Char_xxA/xxD have 2, and the 256-byte name slots follow immediately), +0xA = nFrames, +0xC = nPatterns, +0xE = nAnims. ARROW's 24/24 are frame and pattern counts (24 frames, 24 one-frame patterns), not a cell size. The layout offsets only work out with this reading (every file ends exactly at text end, 618/618).
- Palette: the exe treats indices 10..245 as game-owned and 0-9/246-255 as system colours. Sprite colour keys seen (249, 255) and map sheet keys (252, 249, 4) fall in the system ranges, so they are presumably never remapped; the text key 0xFE is a separate convention (not seen in sprite data).
