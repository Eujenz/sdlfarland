# STAGEnnn.DAT format (unit placement)

No header. File = array of **28-byte (0x1c) little-endian records**, count = size / 28. Loader: FS.EXE 0x437f3d
`LoadStageUnits(n)` (see `docs/engine/engine-exe.md`): each record is memcpy'd into the first 0x1c bytes of a zeroed 0x7c-byte
runtime unit. Same size in FS2 (`STAGE001.DAT` = 2 records). Parser: `tools/parse_stage.py`; all 185 files (FS 126, FS2 59,
2516 records) parse; every size is a multiple of 28.

Which file is used: script op `0B` (LOAD_UNITS) selects `STAGEnnn.DAT` and `0A` (LOAD_MAP) selects `MAP\STAGEnn.MAP`
(numbers can differ: e.g. map 88 + units 2..29; 902/912/916 = special battles).

| word | off | field | meaning | conf |
|---|---|---|---|---|
| 0 | 0 | unit_id | id used by scripts: 1-9 party slots (hero first), 10 anonymous enemy, 11-29 named enemies/NPC, 90-102 special, 1000 object | C (exe) |
| 1 | 2 | race | RACE.DAT index (73 records of 0x56 bytes). Party: FS1 race = 2*(id-1), FS2 race = id-1; 69 = treasure chest | C/L |
| 2 | 4 | level | unit level; tracks story stage (stage 1 -> 1 ... stage 50 -> 45); 0 for chests | C |
| 3 | 6 | side | team 0..3 (4 = special per exe). Party rows usually 2 (stage1), enemies 1/0/3 | L |
| 4-5 | 8 | x | i32 tile x (high word always 0) | C |
| 6-7 | 0xc | y | i32 tile y | C |
| 8 | 0x10 | state | runtime +0x10: exe says 0 normal, 1 = starts dead; data also 9 (76x) and 10 (212x, chests/generic) | G |
| 9 | 0x12 | mode | exe: 0 = copy stats from race, 7 = skip. Data: 0 for all party, 2/3/4/6 on enemies, 7 on chests. Likely AI behaviour class | L |
| 10 | 0x14 | equip0 | ITEM index, weapon (party: 10*id + k; enemies 141-154) | L |
| 11 | 0x16 | equip1 | ITEM index, armour (100-137) | L |
| 12 | 0x18 | equip2 | ITEM index (accessory; 138/139 on party; **chest = contents item**, up to 185) | L |
| 13 | 0x1a | equip3 | exe: second accessory. Data: 0 in 96%, else up to 3280 (500, 2000, 240, 980, 1250...), too large for an item index: looks like gold/reward on some enemies | G (conflict) |

## Observations

- Rows are ordered party first (1-9), then enemies, then chests (race 69, mode 7).
- Coordinates are bounded by MAP header: for the 120 (map, stage) pairs found in scripts max(x), max(y) <= the second int
  at MAP+0x38 (e.g. map 01: 38 vs x 31,y 34; map 16: 68 vs 62,57). MAP header ints at +4..: width-like `a`, bound `b`, `c`
  with b = a + c-ish (iso/staggered grid) (see [map.md](map.md)).
- STAGE ids 1-57, 62, 64, 76-125 and 150-385, 902-916 exist in FS1; extra hundreds (`1nn`, `2nn`, `3nn`) are alternate
  encounters of the same map (e.g. 0A 2 with 0B 2 / 102 / 902), consistent with `battleNN` variants.
- Party size per stage grows from 3 rows (stage 1) to 9.

## Answers (EXE; see `engine-exe.md` "M1 answers")
- word 3 is the **facing code**, not a team: 0 = +y (F.), 1 = +x (F. + hflip), 2 = -x (B. + hflip), 3 = -y (B.), 4 = none.
- x,y are engine tile coordinates `(a,b)`, valid iff `|x-y|<=W-1 && W-1<=x+y<=W+2H-3`; screen = `(32(x-y)+OX, 16(x+y)+OY-8h)`.
- word 1 (race) = sprite number (`char_%02dA.apd`); state 10 without mode 7 = invisible placeholder; race 68 = no sprite. Word 13 still unresolved.

