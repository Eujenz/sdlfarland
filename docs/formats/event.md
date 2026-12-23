# EVENT*.DAT format (FS1 `EVENTnn.DAT`, FS2 `eventnn.dat`)

Scripts are **byte-code**, not text. Corroborated from two sides: data analysis (this doc) and the FS.EXE
disassembly (`docs/engine/engine-exe.md` section 5; `tools/re/evdis.py`). Parser: `tools/parse_event.py`.
Confidence tags: **[C]** confirmed (exe or exact data cross-check), **[L]** likely, **[G]** guess.

Files: FS1 has 51 (`EVENT01..50`, `EVENT99`), FS2 has 20 (`event00..17`, `98`, `99`). All 71 parse to the last byte with
`parse_event.py --selftest` (0 failures). Three data defects are reported as anomalies, see 7.

## 1. Container [C]

```text
header : repeat { label ASCII, NUL, u32 LE absolute file offset }   until the next byte is 0xFF
body   : repeat { 0xFF, opcode, args... }                            (the 0xFF that ends the header is the first
                                                                      command prefix; first label offset == header size)
```
- Labels are looked up case-insensitively. Several labels may share an offset or appear twice (`complete` twice in one
  file); order is arbitrary (EVENT99 starts with `gameover`, `init`, `begin`).
- A block ends with opcode `0xFF` (bytes `ff ff`) or `0x24`; the interpreter simply continues to the next command if a
  block has no terminator, so labels are entry points into one linear stream.
- **Number** `I`: one byte = signed int8 (so `0xFF` = -1, `0xFE` = -2), or `0x80` followed by int32 LE (used for values
  outside 0..99, e.g. `80 e8 03 00 00` = 1000). **String** `S`: bytes up to NUL.
- Because -1 is a plain `ff` byte, **splitting a file on 0xFF is wrong**; parse sequentially with the per-opcode grammar.
- "walk", "door", "open", "close", "begin", "restart" are not keywords: they are string arguments (animation names,
  WAVE names, goto labels).

## 2. Entry labels (names are looked up by the engine) [C for exe-called ones]
`begin` (stage intro script, ends with 0x1D `PLAYER_PHASE` to start the battle), `complete` (victory), `restart`
(save-game resume), `battleNN` / `battleNNa` (battle start / in-battle hook), `beatNN` / `afterNN` (when unit/boss NN is
defeated), `gameover`, `init`, `start`, `stageNN`, `signboard` (EVENT99 stage select). Town scripts (EVENT03.., FS2) add
hub labels (`guild inn weapon store church outfield goodnight fraud ...`) reached via `GOTO`/`CALL`/`IF_EQ_GOTO`.

## 3. Opcodes
Name = our mnemonic. Counts are for both games combined (71 files). `I` int, `S` string, `U` unit id (int, unknown id =>
command silently skipped), `L` one-letter string.

| op | name | args | n | meaning | conf |
|---|---|---|---|---|---|
| 00 | SYS | I sub, then sub-specific | 1535 | sub-dispatcher, see 4 | C (shape) |
| 01 | WAIT | I ms | 2660 | wait milliseconds (500/1000/2000 typical) | C |
| 02 | FADE_IN | I v | 599 | palette/screen level of main layer; always followed by 09; v = speed 8/16/10/4/0 | C shape, L meaning |
| 03 | FADE_OUT | I v | 763 | same for second palette set; precedes scene change; 0 = instant | C shape, L meaning |
| 04 | FACE_TOP | I face [L] | 3025 | portrait + dialogue box at top; 0 hides (no L); else L = expression letter | C |
| 05 | FACE_BOTTOM | I face [L] | 3708 | same, bottom | C |
| 06 | SAY | S text | 6184 | one text line (Big5); several in a row form one page | C |
| 07 | SET_VARIANT | U L | 187 | change unit sprite variant letter | C |
| 08 | ANIM | U S I | 1485 | play named animation (`f.set`, `b.sit`, `f.talk`, `open`, `close`, `event1b`...) on unit; `*` prefix flag; I = flag | C |
| 09 | WAIT_FX | - | 1348 | wait for fade/screen effect | C |
| 0A | LOAD_MAP | I n | 414 | load `MAP\STAGEnn.MAP` | C (also verified: STAGE data coords fit map) |
| 0B | LOAD_UNITS | I n | 241 | load `DATA\STAGEnnn.DAT` | C |
| 0C | SCROLL_TILE | I x I y | 136 | camera to tile | C |
| 0D | SCROLL_UNIT | U | 394 | camera to unit | C |
| 0E | BGM | I n | 380 | play `MIDI\BGMnn.MID`, -1 = none (values -1..25 match the 26 BGM files) | C |
| 0F | BGM_FADE | I a I b | 218 | music fade/volume | C shape |
| 10 | WAVE | S | 4488 | play `WAVE\<S>.WAV` (dialogue voice or sfx); `*` prefix = loop; empty = stop | C |
| 11 | WAIT_UNIT | U | 701 | wait until unit idle | C |
| 12 | CAM_PAN | I dx dy x y dur | 159 | timed pan | C |
| 13 | SPAWN_SPRITE | S spr I id I x I y | 312 | create unit from `SPRITE\<S>.APD` (`npc_NN[a]`, `char_NN`, `st51c`...) | C |
| 14 | PLACE_UNIT | I id x y | 110 | place already-loaded graphic (ids >=1000 are map objects/doors) | C |
| 15 | REMOVE | U | 88 | remove unit | C |
| 16 | OP16 | I I | 2 | unit-table op 0x436a43; only EVENT01 before first LOAD_MAP, args (1,6),(7,2) | G |
| 18 | HOURGLASS | I | 4091 | arg always 0 in dialogue; sits after the last SAY of a page (click wait) | C shape, L meaning |
| 19 | PATH | U S S | 544 | action + path string of `n e s w` one tile each (`walk`,`run`,`walka`,`walkb`,`fly`,`roll`,`dragged`...) | C |
| 1A | NOP | U | 1 | | C |
| 1B | BGM_STOP | - | 212 | | C |
| 1C | TELEPORT | U x y | 475 | place party member at tile | C |
| 1D | PLAYER_PHASE | - | 78 | ends `begin`: start player phase/battle | C |
| 1E | RESET | - | 50 | end of `complete`; reset units and variables | C |
| 1F | SET_SIDE | U I | 700 | set unit side/team (not facing; values 0..4) | C |
| 20 | GOTO | S label | 109 | | C |
| 21 | RELOAD_SPRITE | U | 9 | | C |
| 22 | WAIT_PAN | - | 131 | | C |
| 23 | CLEAR_SCENE | - | 343 | | C |
| 24 / FF | END | - | 46 / 566 | end script, return to engine | C |
| 25 | COPY_POS | U U | 218 | copy position/side between units (data: e.g. (1,2),(2,1)) | C shape |
| 26 | SPR_OFFSET | U I I | 5 | | C |
| 27 / 28 | IF_EQ_GOTO / IF_LT_GOTO | I S | 153 / 25 | jump if flag state equals I (flags from 2C) | C |
| 29 | VAR_SET | var, value | 67 | variables `a`..`z` (i16). var written either as 1-letter string or small int; value int or letter | C shape |
| 2A / 2B | VAR_ADD / VAR_SUB | var, I | 86 / 0 | | C |
| 2C | VAR_CMP | var, I | 136 | sets EQ and LT flags | C |
| 2D | VARS_CLEAR | - | 2 | | C |
| 2E / 2F | CALL / RETURN | S / - | 7 / 11 | one-level call | C |
| 30 | FIELD_UI | - | 104 | restore field UI after scene | C |
| 31 | PARTY_SELECT | I... , 0-terminated | 22 | party selection list; also FS2 shop item lists (ids = ITEM index, 0x80-escaped >=100) | C |
| 32 | PICTURE | S I | 105 | full-screen `BMP\<S>.BMP` (`title`, `gameover`, `Town00`, `vis_19a`); I transition | C |
| 33 | PICTURE_END | - | 124 | | C |
| 34 | STAFF_ROLL | I n | 23 | ending/staff roll | C |
| 35 | AUTOSAVE | - | 11 | slot 30 | C |
| 37, 3A | FS2_37, FS2_3A | I I | 34, 24 | FS2 16-bit flag ops (`Flag[%d]=`) | C (exe) shape |
| 3B | FS2_TITLE | S I | 76 | FS2 stage/episode title text (`Episode:%s`) e.g. "公會會長" | C/L |
| 3C | FS2_3C | I S | 138 | label after title, mostly `town` | G |
| 3D | FS2_SPEAKER | S | 68 | FS2 speaker name shown for portrait-less speaker (`FACE n "*"`) e.g. "船員", "強盜Ａ" | L |
| 3E | FS2_OBJECTIVE | S | 33 | FS2 victory-condition text ("消滅所有的強盜！") | L |
| 3F | FS2_3F | I | 7 | | G |
| 36 | OP36 | - | 6 | FS1-table opcode 0x36 in FS2? (exe table 0x00-0x3F) | G |
| 2B | (see above) | | | | |

Unused/never seen: 17, 2B, 38, 39. FS1 opcodes 0x00-0x35 are the same numbers in FS2.

Pre-dialogue idiom (confirmed by exe + data): `0E bgm; 0A map; 0B units; 30; 02 v; 09` sets up a scene; every battle `begin` ends
`... 1D` then `FF`.

## 4. SYS (opcode 0) sub-commands
`FF 00 <I n> <args per n>`. FS1: n = 1..55, exact arg shapes in `tools/re/evdis.py` `SUB` (my parser agrees on all 51 files:
0 differing command boundaries). FS2 has 57 sub-commands and a **different numbering/shape table** (e.g. FS1 sub 4 takes 0
args, FS2 sub 4 takes 2 args and is the common "location n enable/disable" call: `00 04 n 1`); parse_event uses a lookahead
boundary rule for SYS so it works for both. Data-side facts:
- FS1 frequent: sub 5 (`U I`, x54, sprite speed), 11 (x44, redraw), 35/36/37 (no args, visual effects), 6 (x17), 24 (`U`, x29),
  45 (`I`, x21), 33 (`I`, x19).
- FS2 frequent: 4 (`I I` x197), 15 (`I I` x123), 5 (`I` x102), 1 (x71), 16 (x67), 2 (`I I` x60), 11 (x45), 12, 24.
- Strings: FS1 sub 51 `S`; FS2 sub 8 `S` ("+" + Big5 system text), sub 51, 26 (`I S`).
- Money/reward pattern (FS1 EVENT19): `SYS 46(sic) 20000` then `SYS <string "獲得20,000GOLD">`.
- FS2 `SYS 0x63` (22x) has no counterpart in exe table of 57; likely a mis-assigned numeric (needs EXE).
Semantic names are not assigned (exe analysis says "scripted visual effects, flashes, shakes, weather").

## 5. Dialogue [C]
Typical page:
```text
FF 04 <face> <letter>\0        portrait at top  (or FF 05 for bottom); face id also = unit id for ids >= 30
FF 10 "stage01\1-048"\0        voice  -> WAVE\stage01\1-048.WAV
FF 06 "line 1"\0               one or more lines
FF 06 "line 2"\0
FF 18 00                       wait for click (page end)
```
- Portrait file `BMP\FACE%02d%c.BMP` = decimal face id + **uppercase** expression letter (`a`..`j`). 3772 of 4117 occurrences
  exist as files; the rest use letter `*` (no portrait, text only, FS2 shows name via op 3D) and a few ids 90/99.
- `FACE n` with n = 0 clears the box. Speaker identity is implied by the face id; there is no name field in FS1.
- Voice file names are `stageNN\N-MMM` (chapter-based numbering, runs across several EVENT files), FS2 adds
  `stage02\shop\07`, `stage01\hotel\01`, `stage02alice\hamster\03`. Same opcode (0x10) also plays sfx (`door`, `howl`, `levelup`, `myturn`).
  `WAVE\` has per-stage subfolders. Voice is optional (lines without voice use an empty or missing WAV; 16 distinct names missing: all `*sfx` loop names and a few typos).
- Text: Big5 (cp950) **with Shift-JIS fragments**: 1097 of 6184 lines end with `A1 76 81 76` (Big5 」 then SJIS 」),
  11 lines contain a truncated 2-byte lead. `decode_text` falls back to cp932 per character. One line in EVENT06 starts with
  `ff ff` (see anomalies). Control codes `[Snn]` font size (16 default; 12,14,16,20,24,32,48 seen; 0 -> 16) and `[Cnn]`
  colour index (C30, C205). `[32]`, `[24]`, `[16]` (no letter) appear 3 times and are ignored by the engine (typos).
  Several SAY commands between two waits are successive lines of one page.

## 6. Cross-file facts
- `LOAD_MAP`(0A) / `LOAD_UNITS`(0B) pairs verified: every STAGEnnn.DAT unit x/y lies inside the paired MAP header
  (second int after magic at +0x38 is an upper bound; max x/y <= that value in all 120 pairs). Scenes in the `5x`..`9x`
  range reuse maps for story cutscenes; battle stage data 0B differs from map id 0A (e.g. 0A 88 + 0B 2..29).
- EVENT99 `stage2/stage12/stage16` set 0A=2/12/16 and 0B=902/912/916: STAGE9xx.DAT are special battles.

## 7. Anomalies (data defects, tolerated)
- EVENT06 label `S8` points into the middle of a SAY string (never used by the engine).
- EVENT06 has `FF 06 FF FF B6 E2 A1 76 00` (text starting with two 0xFF bytes).
- FS2 event07 block `roof_fall` has stray bytes `3a 00` after a GOTO, before END.
- FS2 event15 `rush`: a `1F` with one argument (`ff 1f 00`) followed by a WAIT with no `ff` prefix (6 bytes skipped). The tolerant parser emits a `GARBAGE` node and resyncs on the next `ff <valid opcode>`.

## 8. Open questions for EXE analysis

Status as of 2026-12-03: 4 resolved, 1 open.
1. RESOLVED: the SYS sub-commands are tabled in `docs/engine/script-semantics.md` section 8 (FS1) and `docs/engine/fs2.md` section 2 (FS2: 4 = town location enable, 15 = show/hide unit sprites, 5 = solo scene, 1 = free script sprites, 16 = party turns to face unit U).
2. OPEN（不影響遊戲）: 0x17 meaning (never seen in the scripts, per the opcode notes above; the port ignores it). RESOLVED: 0x16 = add an item to the party (`game_inventory_add`, reached from `run` in `src/game.c`; `docs/engine/script-semantics.md` section 1 table); 0x36 = FS2 town-map mode (`docs/engine/fs2.md` section 3, `fs2_op` in `src/fs2.c`); 0x37 / 0x3A = set / test a `Flag[]` bit (`fs2_op`); 0x3C = RunEvent(ev, label); 0x3F = wait for the unit, then refresh it (`docs/engine/fs2.md` section 3); 0x3B..0x3E draw as listed in `docs/engine/fs2.md` section 3. Needed to close: a search of every `EVENT*.DAT` in both games for opcode `0x17`, or a trace of the original's handler for it in `FS.EXE` / `FS2.EXE`.
3. IMPLEMENTED（未對原版確認）: the port's decoder (`decode_one` in `src/script.c`) emits a GARBAGE node and resyncs on the next `ff <valid opcode>`, so the stray bytes are skipped (`docs/formats/event.md` section 7); the original's behaviour was not traced.
4. RESOLVED: a missing WAV is silent with no error, and a `*` prefix sets the loop flag (`docs/engine/script-semantics.md` section 1.7; the port logs each missing file once and carries on, `warn_missing_once` in `src/audio.c`).
5. RESOLVED: a FACE id >= 30 gets no portrait file (the bottom box tests `face < 30`, and no FACE files exist for ids >= 29), and its name is the unit's name (`docs/engine/script-semantics.md` sections 1.2 and 1.8).
