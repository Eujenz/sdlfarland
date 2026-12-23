# Save files (FS.EXE, FS1 build)

Reverse-engineered from `SaveGame` 0x43c409, `LoadGame` 0x43c590 and the slot dialog proc 0x43bbd9
(dialog resource 0x8f). Implemented in `src/save.c`.

## Files

- Path: `<exe dir>\save\save%02d.dat` (format string table 0x44f0cc, index 0x13; NT is case-insensitive,
  the shipped files are `SAVE00.DAT`..`SAVE29.DAT`, `Save13.dat`, `Save14.dat`, `Save30.dat`, `Save31.dat`).
  The shipped files are **all 0 bytes** (templates; 32 files, slots 00-31). Empty/missing = unused slot.
- Size: **0x194 + 50 * 0x7c = 6604 bytes**, no checksum, no compression, little endian.
- Slots: 0..29 manual (the save dialog offers only these 30), 30 = autosave by script op 0x35
  (call at 0x40dc2c, `push 0x1e`), 31 = per-turn autosave (0x41b5a1, `push 0x1f`, done at the start of a
  player phase, then the turn counter 0x45cf90 is incremented). The load dialog lists all 32.
- Save: a slot < 0 opens the dialog (mode "save"); CreateFileA(CREATE_ALWAYS) retried via a message box;
  writes header then units. Load: dialog result -2 = "new game" (clears units, gold = 200, runs label
  `begin` of EVENT 1), -1 = cancel; failure to read file -> retry message box.

## Header (0x194 bytes)

| off | size | field | runtime address |
|---|---|---|---|
| 0x00 | u32 | header size = 0x194. Load copies this many bytes; units start at file offset = this value | |
| 0x04 | u16 | **current EVENT/stage number** (shown as "Stage NN"; selects title from string table 0x44e48c) | 0x45cf8c |
| 0x06 | u16 | **battle turn counter**, 0-based (menu shows +1, capped 999) | 0x45cf90 |
| 0x08 | 25 x i16 | script variables (copy of 0x32 bytes; **25 words, a..y**, not 26) | 0x46d240 |
| 0x3a | SYSTEMTIME (16) | local time of the save: year, month, day-of-week, day, hour, minute, second, ms | GetLocalTime |
| 0x4a | i16 | current BGM track; after load, if > 0 it is started (0x41606e) | 0x44d4f0 |
| 0x4c | i32 | gold (max 999999) | 0x44eb94 |
| 0x50 | 0x144 | inventory blob = 80 x {i16 item, i16 count} (0x140 bytes, item 0 = free entry, count 1..99), then 4 unused bytes | 0x462c98 |

After loading, the engine runs label `Restart` of EVENT[event] (string 0x44ef9c) to rebuild the scene.
No field holds a description string or checksum.

## Unit records (50 x 0x7c at file offset 0x194)

Raw dump of the runtime table 0x463840 (slots 0-9 party, 10-49 others), layout identical to
`docs/engine/battle.md` section 3. Slot with id 0 = empty. Fields 0x6c..0x7b (sprite cache and handles) are
pointers/handles meaningful only at run time; the original writes whatever is in memory, the port writes
zeros and ignores them on load. Bytes 0x20..0x23 are unused. For id >= 10 the first 8 bytes of the magic
area (+0x38) are the unit's short name (Big5).

## Slot list (dialog 143)

For each slot the dialog reads the whole file (copies `min(hdr,0x194)` bytes) and shows one line:

`"%2d: Stage%2d:Turn%-3d  %s"` = slot+1, header+4, min(header+6 + 1, 999), string 0x44e48c[header+4]
(stage title), then at x+0x160 `"%2d/%2d %2d:%2d"` = month, day, hour, minute from the SYSTEMTIME. An empty
slot shows `"%2d:         <empty>"`. The default selection is the slot with the newest SYSTEMTIME
(compared via SystemTimeToFileTime); in save mode, empty slots stay selectable, in load mode the Load
button is disabled for an empty slot.

## Port behaviour

`save_write` stamps the current local time; `save_read` accepts any header size >= 0x50 with 50 records
after it. 25 variables only: variable `z` is not persisted by the original either.
