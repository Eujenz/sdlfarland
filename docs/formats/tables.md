# Farland Saga data tables (FS and FS2)

Scope: the record-based tables in `gamedata\FS\DATA` and `gamedata\FS2\DATA`, the
description files (`*COM.DAT`), the save slots, and the plain-text files.
Source data is read-only. Everything below was derived from the files themselves;
the game executables were only grepped for file-name strings.

Dumper: `tools/dump_tables.py` (Python 3.12, stdlib). Run it with no arguments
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

Fields (offsets are within the 56-byte record). **Confirmed against the battle code** (`docs/battle.md`, FS.EXE 0x40448a, 0x401440, 0x402066) unless tagged otherwise.

| Offset | Type | Name | Confidence | Evidence |
|---|---|---|---|---|
| 0x14 | s16 | price | likely | Rises within every family. Swords 60, 150, 300 ... FS2 max 8000. Shop code not traced. |
| 0x16 | s16 | HP restore (consumables) | **confirmed** | `藥草` = 20; battle code heals `min(value, maxHP-HP)`. |
| 0x18 | s16 | MP restore (consumables) | **confirmed** | `妖精的眼淚` = 40 HP + 10 MP. |
| 0x1a | s16 | ATK bonus (adds to STR) | **confirmed** | Damage formula sums it over weapon + 2 accessory slots. |
| 0x1c | s16 | DEF bonus | **confirmed** | Summed over armour + 2 accessory slots. |
| 0x1e | s16 | WIS bonus (magic power) | **confirmed** | Staves. Summed over all 4 slots. |
| 0x20 | s16 | MGR bonus (magic resist) | **confirmed** | Summed over all 4 slots. |
| 0x22 | s16 | AGR bonus (agility, signed) | **confirmed** | Armour -1 .. -10, bows -3; used in hit/crit/dodge rolls. |
| 0x24, 0x26, 0x28 | s16 | element affinity 0, 1, 2 (signed) | **confirmed** (meaning of the 3 elements: likely 0 fire(+)/ice(-), 1 thunder-wind(+)/earth(-), 2 light(+)/dark(-)) | Element step of the damage formula; rings +-5, dark weapons -20. |
| 0x2a | s16 | **minimum range** | **confirmed** | Weapons 1, consumables 0 (self allowed). Replaces the old "equip flag" guess. |
| 0x2c | s16 | **maximum range** | **confirmed** | Sword/claw 1, spear 2, staff/club 3, bows 5-7, consumables 1. Replaces the old "sub-kind" guess. |
| 0x2e | u16 | category | **confirmed** | 0 weapon, 1 body armour, 2 accessory, 3 consumable. |
| 0x30 | u16 | weapon: attack animation group (0..5); consumable: MAGIC record number (67-70) whose animation is shown | likely | Used only by the animation code. |
| 0x32 | u16 | **weapon class** | **confirmed** | 0 single target, 1 straight line ahead (spears/clubs, pierces), 2 3-tile arc in front, 3 bow (single, ignores height). Consumables: 1..14, meaning unknown. |
| 0x34 | u16 | **status code** | **confirmed** | Weapon: state inflicted with a 20% roll (2 poison, 3 sleep, 6 silence, 7 charm, 8 paralysis). Consumable: state it cures; 1 = revives the dead (興奮劑, 白蘭地, 銘酒). |
| 0x36 | u16 | equip mask | guess | Values 1, 2, 4, 8, 16, 32, 64, 128, 256 follow weapon families; likely who may equip. Read by the equip dialog (0x4393fa), not traced. |

Slot usage: unit equipment words are +0x14 weapon, +0x16 armour, +0x18 and +0x1a accessories (all ITEM indices). Weapon ATK counts for the weapon and both accessories, DEF for armour and both accessories.

Descriptions for equipment include a line of the form 所有的人都可以裝備 (anyone can equip) or 只適於女性 (women only). That is a further hint that the mask controls who may equip an item.

### 3.2 ITEMCOM.DAT (description text)

- Format: a table of little-endian u32 offsets, zero-padded to 0x400. Entry k is the start of string k. The last non-zero entry equals the file length and acts as an end sentinel. Strings are NUL-terminated Big5 with CR/LF line breaks inside them. Confirmed from the file structure.
- String 0 is empty and string 1 is the herb, so index 0 corresponds to `ITEM[0]` (none). Confirmed.

### 3.3 MAGIC.DAT (spells)

- **Record size is 54 bytes in FS and 64 bytes in FS2.** Confirmed by the ASCII IDs, which sit at the same offset (0x22) in both, and by the 54- and 64-byte spacing of the ID strings.
- **Name** at 0x00, Big5, about 10 bytes. Record 0 is Shift-JIS `なし`. Some names carry trailing non-Big5 bytes.
- **ASCII ID** at 0x22, 8 bytes. Confirmed as an animation key: e.g. `BURST`, `HEAT`, `PHOENIX`, `BLIZZARD`, `RESTORE`. In FS, 62 of the 89 non-empty IDs have a matching `SPRITE\<ID>.APD` or `.BMP`. The rest are either ID-less or have differently named sprites.

Fields (FS1 54-byte record; **confirmed against the battle code**, `docs/battle.md` 2.3). The earlier "MP cost / power / secondary / target kind / group / flags" labels were wrong.

| Offset | Type | Name | Confidence | Evidence |
|---|---|---|---|---|
| 0x14 | s16 | **learn level** | **confirmed** | LevelUp teaches the spell when `0 < value <= level`; also gives the area tier (`level - learn`: <10 -> 0, <20 -> 1, else 2). 鳳凰 = 20. |
| 0x16 | s16 | **MP cost** (negative = physical skill: STR/DEF formula, cost = absolute value) | **confirmed** | Menu greys the entry when MP < cost; `強打 -20`, `鳳凰 80`. |
| 0x18, 0x1a, 0x1c | s16 | **power per element 0/1/2** (signed) | **confirmed** | The first non-zero one gives the spell strength `abs(v)` added to WIS (or STR); sign = element direction. 鳳凰 +20 (e0), 暴風雪 -10 (e0), 搖曳閃電 +10 (e1), 石尖 -5 (e1), 月光 -20 (e2). |
| 0x1e | s16 | **range min** | **confirmed** | Distance from caster. |
| 0x20 | s16 | **range max** | **confirmed** | 3..9. |
| 0x22 | ascii8 | animation ID | confirmed | See above. |
| 0x2a, 0x2c | s16 | unused (always 0) | confirmed | |
| 0x2e | s16 | sound effect number (`wave\magic%02d.wav`, 1..24) | likely | Used in the spell animation code. |
| 0x30 | s16 | **target side** | **confirmed** | 0 enemies, 1 allies, 2 both. |
| 0x32 | s16 | **area shape** | **confirmed** | 0 single tile, 1 radius by level tier, 2 line ahead of the caster, 3 diamond around the caster, 4 whole field, 5 row/column through the caster along its facing. |
| 0x34 | u16 | **learner mask** | **confirmed** | Bit `(party id - 1)`: 1 Ralph skills, 2 boxer skills, 4 fire, 8 sacrifice/sweep, 16 thunder/songs, 32 holy, 64 dark, 128 ice/water, 256 earth, 512 monsters. |

- Records 67-70 are pseudo spells used only for item animations; 71-89 are monster abilities (learn level 0).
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

Fields (**confirmed against LoadStageUnits, LevelUp, the move code and the damage code**, `docs/battle.md` 2.1). Words are s16.

| Offset | Name | Confidence | Evidence |
|---|---|---|---|
| 0x00 | name[20], Big5 | confirmed | |
| 0x14 | **EXP value** of the race (kill/hit EXP base) | **confirmed** | 0 for party classes and chests, 14..26 for enemies; `醜小鬼` 16, `狼犬` 14. |
| 0x16 / 0x18 | **base HP** / HP per level | **confirmed** | |
| 0x1a / 0x1c | base MP / MP per level | **confirmed** | |
| 0x1e / 0x20 | base STR / per level | **confirmed** | |
| 0x22 / 0x24 | base DEF / per level | **confirmed** | |
| 0x26 / 0x28 | base WIS / per level | **confirmed** | |
| 0x2a / 0x2c | base MGR / per level | **confirmed** | |
| 0x2e / 0x30 | base AGR / per level | **confirmed** | |
| 0x32, 0x34, 0x36 | element affinity 0, 1, 2 (signed) | **confirmed** | Element step of damage; knights +10 e2, vampires -20 e2. |
| 0x38 | size class 1..4 (shadow sprite) | likely | Was "unknown 0..4". |
| 0x3a | **max climb** (height step up allowed) | **confirmed** | 2/3/4/8, 99 = unlimited (fliers). Was "values 0,4,8,99". |
| 0x3c | **max drop** | **confirmed** | 4/6/8, 99 = unlimited. |
| 0x3e + 2*t, t = 0..7 | **move cost per terrain t** | **confirmed** | Budget is 30 per move; 99 = impassable; fliers 90 on t=0; ghosts 4 everywhere. The "99 recurs at 0x3C..0x4C" note was this table. |
| 0x4e | 8-byte short name (copied to unit name for ids >= 10) | **confirmed** | |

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

Status as of 2026-12-03: 4 resolved, 3 open.

1. IMPLEMENTED（未對原版確認）: the port reads the equip mask `0x36` as the set of party ids allowed to equip (0 = anyone; bit `id-1`, `can_equip` in `src/ui.c`) and takes the icon cell from its lowest set bit (`w95_item_icon_cell` in `src/bui.c`). ITEM `0x32` is the weapon class (section 3.1), and for item types other than 0 and 1 the port uses `0x32 + 9` as the icon cell (`w95_item_icon_cell`); the consumable meaning of `0x32` is not characterised.
2. RESOLVED: the MAGIC power sign gives the element direction and the strength is `abs()` of the first non-zero power word `+0x18` / `+0x1A` / `+0x1C` (`docs/battle.md` section 2.3; `resolve_magic_one` in `src/rules.c`). Records 67..70 are pseudo spells for item anims and 71..89 are monster abilities (`docs/formats/tables.md` section 3.3). OPEN（不影響遊戲）: record 66, and whether FS2 records 66..83 are monster abilities, are not characterised (the port reads records by index). Needed to close: a trace of how `FS.EXE` and `FS2.EXE` read MAGIC records 66 and 66..83 (the spell or ability use of each).
3. RESOLVED: see 3.4. Remaining: nothing known for RACE.
4. OPEN（不影響遊戲）: SAMPLE.DAT: whether the engine reads it at all, and what its u16 arrays are (the port never reads SAMPLE.DAT and both games run to the end). Needed to close: whether `FS.EXE` references `SAMPLE.DAT` at all (a name search or a file-open trace in DOSBox).
5. OPEN（不影響遊戲）: FS2 GRPLIST.DAT: confirm that it is unused, or find the real FS2 graphic list (the port loads GRPLIST only for FS1 scene numbers 0..11 in `scene_open`, `src/scenes.c`; the FS2 staff-roll pictures load by name as `BMP/<name>.BMP`, and the port does not read `DATA/VSLLST.DAT`). Needed to close: a file-open trace of `FS2.EXE` in DOSBox for `GRPLIST.DAT` and `VSLLST.DAT`.
6. RESOLVED: `/M` marks a line whose scroll position changes the background picture, and `/L` draws that line at font size x1.2 (`docs/system-ui.md` section 7.3 markup table; `src/credits.c`).
7. RESOLVED: the engine saves to `save\saveNN.dat` (`docs/engine-exe.md` SAVE entry). Windows file names are case-insensitive, so `Save13.dat` is the same file as `SAVE13.DAT`; the port writes `SAVE%02d.DAT` and reuses an existing spelling (`slot_path` in `src/save.c`).
