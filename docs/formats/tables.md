# Farland Saga data tables (FS and FS2)

Scope: the record-based tables in `gamedata\FS\DATA` and `gamedata\FS2\DATA`, the
description files (`*COM.DAT`), the save slots, and the plain-text files.
Source data is read-only. Everything below was derived from the files themselves;
the game executables were only grepped for file-name strings.

Printer: `port\tools\dump_tables.py` (Python 3.12, stdlib). Run it with no arguments
to dump both games. Use `--legend` for field tables, `--stats` for per-offset
statistics, `--raw` for hex, and `--game FS2 --table ITEM` to narrow the output.

Confidence tags: **confirmed** = directly visible in the bytes or names;
**likely** = consistent across many records or matched to description text;
**guess** = a pattern without an established meaning.

---

## 1. Conventions shared by all tables

- Little-endian integers. Records are fixed-size; there is no header. `file size mod record size` is 0 for every table.
- Names are NUL-terminated and zero-padded inside a fixed field. Unused records are named `預備` (reserved) or `缺號` (missing).
- **Text encoding is mixed.** Most name and description text is **Big5** (code page 950). Some entries are **Shift-JIS** (code page 932):
  MAGIC record 0 (`なし`), all SAMPLE.DAT names, and some FS2 enemy item names (`«爪»«Ａ»` in the dump).
  Descriptions in ITEMCOM/MAGICCOM/RACECOM are Big5. FS descriptions use ASCII digits; FS2 descriptions use full-width digits (`２０點`).
- The dump tool decodes Big5 first, then Shift-JIS, and marks Shift-JIS pairs with `«»`. A byte pair that decodes in neither is printed as `[hh]`.

## 2. Table inventory

| File | FS record size x count | FS2 record size x count | Notes |
|---|---|---|---|
| ITEM.DAT | 56 x 200 (11200 B) | 56 x 180 (10080 B) | confirmed |
| ITEMCOM.DAT | offset table + text (16014 B) | offset table + text (12845 B) | 191 / 170 strings |
| MAGIC.DAT | 54 x 90 (4860 B) | 64 x 84 (5376 B) | record size differs by game |
| MAGICCOM.DAT | offset table + text (4858 B) | offset table + text (4152 B) | 66 strings in both |
| RACE.DAT | 86 x 73 (6278 B) | 86 x 74 (6364 B) | |
| RACECOM.DAT | offset table + text (4584 B) | offset table + text (4761 B) | 74 / 75 strings; index is shifted by +1 |
| GRPLIST.DAT | 30 x 165 (4950 B) | 30 x 165 (4950 B) | FS2 copy is byte-identical; probably unused in FS2 (see 3.6) |
| SAMPLE.DAT | 74 x 18 (1332 B) | not present | Shift-JIS class names |

Not covered here: `EVENTnn.DAT`, `STAGEnnn.DAT`, `VSLLST.DAT` (FS2), which have their own layouts and were out of scope.

## 3. Per-table findings

### 3.1 ITEM.DAT (56-byte records)

- **Name** at 0x00, up to 20 bytes, Big5. Record 0 is `沒有` (none). Confirmed.
- **Reserved slots** are named `預備` with price 0: FS indices 50, 71, 72, 80, 90.
- **ITEMCOM alignment:** `ITEMCOM[i]` describes `ITEM[i]` with shift 0. Checked on `藥草` (1), `妖精的眼淚` (3) and others.
  FS has 191 description slots (indices 0..190), so items 191..199 have no description. FS2 has 170 (0..169) of 180.

Fields (offsets are within the 56-byte record):

| Offset | Type | Name | Confidence | Evidence |
|---|---|---|---|---|
| 0x14 | u16 | price | likely | Rises within every family. Swords 60, 150, 300, 500, 800, 1300, 1800, 2400, 3200, 4500 (FS). FS2 max 8000. |
| 0x16 | u16 | HP restore | likely | `藥草` = 20 and its text says 可恢復體力20點. |
| 0x18 | u16 | MP restore | likely | `妖精的眼淚` = 40 HP and 10 MP, matching its text 可恢復體力40點，魔力10點. |
| 0x1A | u16 | attack | likely | Weapon power 5, 10, 15, 20 ... 50 across the sword family, in order of price. |
| 0x1C | u16 | defense | likely | Armor and gloves, 4 up to 46, monotonic with price. Also small values on a few weapons. |
| 0x1E | u16 | magic bonus | guess | Staves (杖) run 4, 8, 12 ... 40 in FS. Also nonzero on some other items. |
| 0x22, 0x24, 0x26, 0x28 | s16 | modifiers | guess | Signed values, for example -2 to -10 on swords and -20 to +15 on some armor. Meaning not established. |
| 0x2A | u16 | equip flag | likely | FS: 0 on 20 records (none, the consumables, and key items such as 百科辭典 and 護身符), 1 on 178 equipment records, 2 on two records, `南瓜a/南瓜b` (FS) and `爪A/爪B` (FS2), probably monster-only. |
| 0x2C | u16 | sub-kind | guess | 1 = sword and armor, 2 = spear, 3 = club or rod, 5-7 = bows. |
| 0x2E | u16 | category | likely | 0 = weapon, 1 = body armor, 3 = consumable (19 records in FS, 15 in FS2). |
| 0x30 | u16 | grade / icon | guess | Weapons 0..5, rising with tier. Consumables 67..70. |
| 0x32 | u16 | unknown | guess | 0..15. |
| 0x34 | u16 | unknown | guess | Mostly 0. |
| 0x36 | u16 | equip mask | guess | Values 1, 2, 4, 8, 16, 32, 64, 128, 256 follow the weapon families in list order. Some armor uses 9, 185, 187. Likely a bitmask of usable classes, but the bit-to-class mapping is not established. |

Descriptions for equipment include a line of the form 所有的人都可以裝備 (anyone can equip) or 只適於女性 (women only). That is a further hint that the mask controls who may equip an item.

### 3.2 ITEMCOM.DAT (description text)

- Format: a table of little-endian u32 offsets, zero-padded to 0x400. Entry k is the start of string k. The last non-zero entry equals the file length and acts as an end sentinel. Strings are NUL-terminated Big5 with CR/LF line breaks inside them. Confirmed from the file structure.
- String 0 is empty and string 1 is the herb, so index 0 corresponds to `ITEM[0]` (none). Confirmed.

### 3.3 MAGIC.DAT (spells)

- **Record size is 54 bytes in FS and 64 bytes in FS2.** Confirmed by the ASCII IDs, which sit at the same offset (0x22) in both, and by the 54- and 64-byte spacing of the ID strings.
- **Name** at 0x00, Big5, about 10 bytes. Record 0 is Shift-JIS `なし`. Some names carry trailing non-Big5 bytes.
- **ASCII ID** at 0x22, 8 bytes. Confirmed as an animation key: e.g. `BURST`, `HEAT`, `PHOENIX`, `BLIZZARD`, `RESTORE`. In FS, 62 of the 89 non-empty IDs have a matching `SPRITE\<ID>.APD` or `.BMP`. The rest are either ID-less or have differently named sprites.

Fields:

| Offset | Type | Name | Confidence | Evidence |
|---|---|---|---|---|
| 0x14 | u16 | MP cost | likely | Range 0..24 (FS). Early spells are 1 to 4. `鳳凰` (PHOENIX) = 20. |
| 0x16 | u16 | power | likely | Heal or damage amount, range 0..80 (FS). `鳳凰` = 80, `BURST` = 10, `復原` (RESTORE) = 14. Stored signed; for example 65516 = -20. |
| 0x18 | s16 | secondary | guess | Signed. `BLIZZARD` = -10. |
| 0x1E | u16 | target kind | guess | 0..2. |
| 0x20 | u16 | group | guess | 0..15. |
| 0x22 | ascii8 | animation ID | confirmed | See above. |
| 0x34 | u16 | flags | guess | Bitmask; values up to 768 (FS) or 384 (FS2). |

- **MAGICCOM alignment:** `MAGICCOM[i]` describes `MAGIC[i]` with shift 0. Checked on `火燄爆發` (1), which says 用火燄將敵人圍住 (surrounds enemies with fire), and `溶解` (2).
- MAGICCOM has 66 strings in both games, but there are 90 (FS) and 84 (FS2) records. The records past about index 65 have no description. Not verified what they are.

### 3.4 RACE.DAT and RACECOM.DAT

- **Records are 86 bytes.** FS has 73 records, FS2 has 74.
- **Names** at 0x00, Big5, about 10 bytes. The table covers playable classes and enemies (for example 南瓜精, 鬼魂, 地龍). Confirmed by the names.
- **Placeholders:** FS has 9 `缺號` entries, mostly at odd indices 1..17. FS2 has none.
- **Description alignment: `RACECOM[i+1]` describes `RACE[i]`**, a shift of +1. Confirmed on five pairs:
  - RACE 16 `幻術士` has its text at RACECOM 17 (`自稱是『用自己的愛去拯救世界上的女性』的幻術士`).
  - RACE 18 `重步兵` has its text at RACECOM 19 (穿著厚重鎧甲的兵士).
  - RACE 19 `弓兵` at RACECOM 20 (用射箭攻擊). RACE 21 `輕步兵` at RACECOM 22 (以槍為武器).
- RACECOM has 74 strings in FS and 75 in FS2, consistent with the +1 shift. RACECOM[0] is unused.

Fields (all guesses, except where noted):

| Offset | Type | Name | Confidence | Evidence |
|---|---|---|---|---|
| 0x00 | big5 | name | confirmed | |
| 0x14 | u16 | unknown | guess | 0..26. |
| 0x16 | u16 | base A | guess | 12..96. Low for mage types and high for knights, so possibly base HP. |
| 0x38 | u16 | unknown | guess | 0..4. |
| 0x3A | u16 | unknown | guess | Values 0, 4, 8, 99. 99 recurs at 0x3C..0x4C. |
| 0x4E | u16 | unknown | guess | Sparse. |

### 3.5 GRPLIST.DAT (graphic group list)

- **Record size is 30 bytes**, 165 records, in both games. The two files are byte-identical.
- 0x00 u16 group (0..7; 7 with name `NO_ENTRY` is the sentinel). Likely.
- 0x02 u16 subgroup, 0x04 u16 sequence number. Guess. Sequence numbers are monotonic within a group.
- 0x06 ASCII, 8 bytes: a BMP base name. Confirmed by matching against files.
  - **FS:** 164 of 165 names exist in `FS\BMP` (the exception is the sentinel).
  - **FS2:** 1 of 165 names exist in `FS2\BMP`. FS2 BMP files use other names (`VOP01`, `VOP02A` ...).
- 0x18, 0x1A, 0x1C: unknown. Values 0/16/32/128, 0/10, 0/112/208. The 112 and 208 may be screen positions. Guess.
- `FS.EXE` contains the string `GRPLIST`. `FS2.EXE` does not. Together with the mismatch above, the FS2 copy is probably dead data. Guess.

### 3.6 SAMPLE.DAT (FS only)

- **18 records of 74 bytes.** Confirmed by the file size.
- **Names** at 0x00, Shift-JIS. Examples: 戦士, 剣士, 闘士, 拳闘家, 魔法使, 騎士, 聖騎士, セイレーン, ワルキューレ, 王女, 神官, 少女, バンパイア, エルフ, 精霊使, 手品師, 幻術士.
  They are the Japanese class names that the Big5 RACE names translate, so SAMPLE is probably a set of 18 class templates. Likely.
- Bytes 0x0A..0x49 hold arrays of small u16 values. Repeated runs of 20 (0x14) and ascending 3, 4, 5, 6, 5, 8 patterns are visible. Not decoded.
- `FS.EXE` has no literal `SAMPLE.DAT` string. Either it is built at run time or it is unused. Unresolved.

### 3.7 Save slots (SAVE\*.DAT)

- FS has **32 slot files** and FS2 has **32 slot files**. Every one is **0 bytes**.
- They are not templates in the sense of carrying default data. They are zero-length placeholders, so the engine has to create the real contents when a game is saved. Confirmed by size.
- File names are inconsistent in case: FS has `Save13.dat`, `Save14.dat`, `Save30.dat`, `Save31.dat` alongside `SAVE00.DAT` ... `SAVE29.DAT`. FS2 has `Save14.dat` in the same way. On a case-sensitive file system these would need care. Confirmed.

### 3.8 Plain-text files

All of these are **CRLF** text. Encodings are described per file.

| File | Size | Encoding | Content and markup |
|---|---|---|---|
| FS `OPENING.TXT` | 1126 B | Shift-JIS | Prologue story, 40 lines. A line starting `/L` is the title. `/M` precedes a paragraph in the body. The text is hard-wrapped at about 20 full-width characters, with blank lines between paragraphs. |
| FS2 `OPENING.TXT` | 1126 B | Shift-JIS | Byte-identical to the FS copy. |
| FS `ENDING.TXT` | 1611 B | Mixed Big5 and Shift-JIS, ends with `0x1A` | Credits. Title `/L- ... -`. Section headings `/S...` carry Big5 role titles (for example 程式 programming), followed by Shift-JIS katakana. Name lines are indented with four spaces. Some half-width katakana lines decode as mojibake in cp932. |
| FS `STAFFLST.TXT` | 1230 B | Shift-JIS, ends with `0x1A` | Staff list. `/I/L` title. `/I/S` heading. Name lines are indented with two full-width spaces. |
| FS2 `STAFFLST.TXT` | 1153 B | Shift-JIS, ends with `0x1A` | Same `/I/` markup as FS, with romanized names. |
| FS2 `STAFF.LST` | 2103 B | Mixed Big5 and Shift-JIS | Staff roll script with a richer tag set (below). Begins with `//` comment lines. |
| FS2 `MAP\LAY.LST` | 55 B | Shift-JIS, ends with `0x1A` | Nine lines, one terrain name per line: 進入禁止 (no entry), 空, 道 (road), 平地 (flat ground), 草原 (grassland), 茂み (thicket), 荒れ地 (wasteland), 浅瀬 (shallows), 床. Likely a terrain-type legend with line index = type. The index mapping is not verified. |

**Markup, STAFF.LST:**
- A tag is `/NAME/` or `/NAME:value/`. Several tags on one line are joined with `//`, for example `/MINCHO//BOLD//LINESPACE:6//FONTCOL:243//DECOCOL:244/`.
- `//` at the start of a line is a comment (for example the file title and the 基本設定 header).
- Tags seen: `/SPACE/` (57 uses, vertical gap), `/SIZE:n/` (24 and 16, font size), `/MINCHO/` and `/GOTIC/` (font face), `/BOLD/`, `/LINESPACE:6/`, `/FONTCOL:243/`, `/DECOCOL:244/`, `/POSX:50/`, `/POSY:0/`, `/SPACESIZE:12/`.
- Color indices 243 and 244 are guesses (palette entries).

**Encoding warning.** The staff and ending files cannot be decoded with one code page. For example, the bytes `A4 48 AA AB B3 5D AD 70` decode as Big5 人物設計 (character design), while the adjacent katakana is Shift-JIS. A decoder has to choose the code page per run.

---

## 4. Open questions

1. Equip mask and the modifier bytes in ITEM (0x22..0x28, 0x36): mapping to classes and stats.
2. Whether the MAGIC power field is signed in every case, and whether MAGIC records 66..89 (or 66..83 in FS2) are monster abilities.
3. The RACE base-stat fields and the 0x3A..0x4C run.
4. SAMPLE.DAT: whether the engine reads it at all, and what its u16 arrays are.
5. FS2 GRPLIST.DAT: confirm that it is unused, or find the real FS2 graphic list.
6. The `/M` and `/L` line markers in the story text.
7. The lowercase `Save*.dat` slots: whether the engine itself uses those names.
