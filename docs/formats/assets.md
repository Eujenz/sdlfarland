# Farland Saga asset inventory (FS and FS2)

Scope: the asset folders under `gamedata\FS` and `gamedata\FS2` (BMP, MAP, SPRITE, WAVE, MIDI)
and the CD audio layout in `Win95 on DOSBox\DOSBox\ISO\*_Music.CUE`.
Counts come from scanning every file's header. Only file names and headers were read
from the CD `.BIN` images (their sizes were taken from file metadata); no audio was decoded.

Confidence tags: **confirmed**, **likely**, **guess**, as in `tables.md`.

---

## 1. Summary

| Folder | FS | FS2 | Format |
|---|---|---|---|
| BMP | 309 | 392 | 8-bit uncompressed Windows BMP (all) |
| MAP | 64 `.MAP` + 158 `.BMP` + 0 `.LST` (222 files) | 76 `.MAP` + 213 `.BMP` + 1 `.LST` (290 files) | `.MAP` = `FM2` binary, `.BMP` as above |
| SPRITE | 374 `.BMP` + 306 `.APD` (680) | 417 `.BMP` + 312 `.APD` (729) | `.APD` = `3DPA` / `2DPA` binary, paired with `.BMP` |
| WAVE | 1690 `.WAV` (recursive) | 2516 `.WAV` (recursive) | PCM RIFF |
| MIDI | 53 `.MID` | 51 `.MID` + `BACK.LZH` | Standard MIDI, format 0 or 1, 480 ticks per quarter |
| CD audio | 27 tracks (1 data + 26 audio) | 26 tracks (1 data + 25 audio) | CUE/BIN, MODE2 + CDDA |
| SAVE | 32 files, all 0 bytes | 32 files, all 0 bytes | See `tables.md` 3.7 |

Folder list of both games: `BMP`, `DATA`, `MAP`, `MIDI`, `SAVE`, `SPRITE`, `WAVE`, plus `FS.EXE` and `README.TXT`.
Both `README.TXT` files are Big5 (the first line reads 使用手冊的補足說明, "supplementary manual notes"). They were not otherwise reviewed.

---

## 2. BMP (`BMP\`)

**Format (confirmed):** every file is a Windows BMP with a 40-byte BITMAPINFOHEADER, 8 bits per pixel, uncompressed (`BI_RGB`), so each carries its own 256-entry palette. FS: 309 files. FS2: 392 files, all the same format.

**Size distribution, most common first:**
- FS: 240x192 (125 files), 440x290 (72), 440x170 (16), 240x290 (16), 159x172 (12), 204x272 (12), 640x480 (11), 200x480 (8).
- FS2: 240x192 (144), 640x480 (57), 384x480 (12), 320x448 (12), 568x368 (12), 416x480 (11), 160x240 (11), 336x240 (10).

**Naming schemes**

| Pattern | Where | Count | Confidence | Meaning |
|---|---|---|---|---|
| `FACEnnX.BMP` (nn = 01..28 with gaps; X = A..P) | both | FS 125 (26 character numbers), FS2 147 (24 numbers) | likely | Portrait or expression sheets. The letter probably selects an expression or pose. Mostly 240x192, which fits a portrait size. |
| `V_ccc_xx.BMP` (ccc = 3-digit group, xx = scene code) | FS only | 172 in total: 134 numbered groups, 36 ED, 2 OP0 | likely | Event pictures (visual scenes). The scene code is `BG` for a background, otherwise a letter and a digit pair, for example `V_010_0A`..`V_010_0P` then `V_010_1A`..`V_010_1P`. Groups match the `GRPLIST` table (`V_010`, `V_011`, `V_021`, `V_031`, `V_032`, `V_ED0`, `V_ED1`...). |
| `V_ED0_*`, `V_ED1_*`, `V_ED2_BG`... | FS | 36 | likely | Ending (ED) event pictures, consistent with the `GRPLIST` ED groups. |
| `V_OP0_01`, `V_OP0_02` | FS | 2 | likely | Opening pictures. |
| `TITLE`, `TGLLOGO`, `SHINE`, `MOON`, `WALL`, `WHAT`, `GAMEOVER`, `GEMEOVER` | FS | 8 | likely | Title, logo, and single-use screens. `GEMEOVER` looks like a misspelling of `GAMEOVER`, and both are present. |
| `VIS_19A..C` | FS | 3 | guess | Visual set 19. |
| `VOPnn[X][nn]` (for example `VOP03B08`, `VOP18G08`) | FS2 | 126 | likely | Event pictures in FS2, without underscores. The suffix digits look like frame indices. |
| `Vnn[X][nn]` (for example `V02C08`, `V11D01`) | FS2 | 76 | guess | Event pictures in a second numbering style. |
| `VEDnn[X]`, `VISnn[X]`, `TOWNnn`, `OVERn` | FS2 | 12, 11, 13, 2 | guess | Ending, visual, town and overlay pictures. |

The FS2 naming has no underscores, so the GRPLIST names (see `tables.md` 3.5) do not match FS2 files. That is why the FS2 GRPLIST is probably dead data.

---

## 3. MAP (`MAP\`)

**`STAGEnnn.MAP` (confirmed signature `FM2`).** FS 64 files, FS2 76 files. The full layout is in `docs/formats/map.md`. In short: `"FM2\0"`, then i32 width at 0x04 and height at 0x08 (confirmed), nSheets at 0x0C, and sheet names at 0x40 (16 bytes each). Examples: STAGE01 is 20 x 22 and STAGE05 is 20 x 25 in FS. File sizes: FS 3.5 KB to 61.9 KB, FS2 4.5 KB to 32.7 KB.

**Tileset and background BMPs.** Names are `STnnX.BMP`, for example `ST01A`, `ST03A..E`, `ST12A..C`, `ST125A/B`. The number is the stage, and the letter is probably a tileset variant or time of day (guess). FS: 158 files. FS2: 213 files.

**Overlay BMPs.** `RAIN.BMP`, `SNOW.BMP` (both games). FS2 also has `CLOUD0..2.BMP`. The overlays are probably weather layers (guess).

**`LAY.LST` (FS2 only).** A nine-line Shift-JIS list of terrain names. Text is described in `tables.md` 3.8.

---

## 4. SPRITE (`SPRITE\`)

**`.APD` (confirmed signature `3DPA`, or `2DPA` in 18 FS files).** Each APD sits beside a `.BMP` of the same base name, and most APD files name their sheet BMP inside the header.

Header (layout from `docs/formats/apd.md`, which parses all 618 files):
- `0x00`: signature `3DPA` or `2DPA`. Confirmed.
- `0x04`: u32 declared size, which the other doc calls unreliable.
- `0x08` nBmp (1 or 2), `0x0A` nFrames, `0x0C` nPatterns, `0x0E` nAnims. Confirmed.
- `0x10`: sheet file names, 256 bytes each. The first name was checked in its first 16 bytes: 302 of 306 FS names match a BMP in `SPRITE\` case-insensitively. The exceptions are trailing-dot artifacts (`Charm.bmp.`) or names that differ from the file (`BREATH_4.APD` names `Tornado.bmp`). FS2: 308 of 312.
- After the names come the frame, pattern, and animation tables and the script text. See `apd.md`.

**Name groups (BMP and APD counted together, FS):**

| Prefix | Files | Likely meaning |
|---|---|---|
| `CHAR_nnX` | 513 | Character sprites. `nn` = character number. `X` = variant: `apd.md` notes that `CHAR_00A` and `CHAR_00D` are a normal and an alternate sheet. |
| `NPC_nn` | 32 | NPC sprites. |
| `BREATH_n` | 10 | Breath attack effects. |
| Spell IDs (`BURST`, `PHOENIX`, `MERMAID`, `THUNDER`, `MEICIA`, `ICE`, ...) | many | Spell animations. The IDs match the MAGIC.DAT ASCII field (`tables.md` 3.3). Confirmed for 62 of 89 FS spells. |
| `OP_`, `ST`, `E_`, `VIS` | a few each | Opening, stage, enemy, and visual sprites. Guess. |

Other FS2 sprite names include `AID`, `SHADOW`, `SYSTEM`, `DRAGON2`, `MDRAGON1`, and `VOP15SP`. FS2 has 461 distinct base names (FS: 442).

---

## 5. WAVE (`WAVE\`)

All WAV files are RIFF with PCM format tag 1. The `fmt ` chunk is 18 bytes in most files (FS 1665, FS2 2340) and 16 bytes in the rest (FS 25, FS2 176). Every header was read. Durations below are estimates from file size and byte rate, assuming a 44-byte header.

**FS (1690 files, recursive)**
- 1665 mono, 8-bit, 22050 Hz.
- 25 stereo, 16-bit, 44100 Hz.
- Longest clip about 33.8 s (`ending\26-004.wav`). Median about 3.1 s.

**FS2 (2516 files, recursive)**

| Channels | Bits | Rate (Hz) | Files |
|---|---|---|---|
| 1 | 8 | 22050 | 2379 |
| 2 | 16 | 44100 | 71 |
| 1 | 16 | 22050 | 48 |
| 1 | 16 | 11025 | 9 |
| 2 | 16 | 11025 | 3 |
| 2 | 8 | 22254 | 2 |
| 1 | 16 | 44100 | 2 |
| 1 | 16 | 31472 | 1 |
| 1 | 8 | 22254 | 1 |

The 22254 Hz and 31472 Hz rates are not standard, and some files may have been resampled or recorded from other sources. Longest clip about 27.3 s (`stage02\2-050.wav`). Median about 2.7 s.

**Naming and grouping**

| Location | Pattern | Likely meaning |
|---|---|---|
| FS root | `BATTLE01..21`, `MAGIC01..25`, `LEVELUP`, `DOOR`, `KNOCK`, `CRASH`, `WHISTLE`... (75 files) | Sound effects. Name-based, confidence likely. |
| FS `stage01..stage49`, `stage17x` | `N-NNN.wav` (N = stage number, NNN = sequence, for example `1-001..1-139` in stage01) | Voice or dialogue lines per chapter. Likely. |
| FS `ending\` | `26-NNN.wav` (71 files) | Ending narration, chapter 26. Likely. |
| FS `final\` | `f-NNN.wav` (33 files) | Final-stage lines. Likely. |
| FS2 `open\` | `o-NNN.wav` (16 files) | Opening narration. Likely. |
| FS2 `stageNN\` | `N-NNN.wav` at the top level, plus subfolders per location (`guild`, `hotel`, `outdoor`, `shop`, `buki`, `church`, `coffee`, `port`, `die`, `bighouse`, `light`, ...) with `NN.wav` inside | Voice clips per stage, and per location within a stage. Likely. `yes`/`no` subfolders probably hold answers to choices (guess). |
| FS2 `stage02Alice\hamster\` | `NN.wav` | A separate character sub-set (name from the folder). Guess. |

The `stageNN` numbers in the WAVE folders probably correspond to the `STAGEnnn` numbers in MAP and DATA. Not checked.

---

## 6. MIDI (`MIDI\`)

**FS (53 `.MID`)**
- `BGM00.MID`..`BGM25.MID`: 26 plain tracks.
- `BGM00_GS.MID`..`BGM25_GS.MID`: 26 GS variants.
- `BGM99_GS.MID`: one extra track, with no plain version.
- Format 1 for 52 files and format 0 for `BGM08_GS.MID` (confirmed).
- Time base: 480 ticks per quarter note for every file (confirmed).
- Nine plain files contain a Roland SysEx header (`F0 0A 41 10 42 12`), and `BGM99_GS.MID` does not. So the `_GS` suffix does not reliably mark GS-only data (confirmed by scanning SysEx; the meaning of the difference is unresolved).

**FS2 (51 `.MID` plus `BACK.LZH`)**
- `BGM00..BGM24` (25 plain), `BGM00_GS..BGM24_GS` (25 GS), `BGM99_GS` (one).
- Format 1 and 480 ticks per quarter for every file (confirmed).
- Seven plain files carry the Roland SysEx header.

**`BACK.LZH` (FS2 only, 143,032 bytes).** An LHA archive with LH5 (`-lh5-`) members at header level 2. The members are named `BGM00.MID`..`BGM24.MID` and the `_GS` versions, 50 entries in total. The member list was confirmed with 7-Zip (50 files, 926,372 bytes unpacked). Most `_GS` members are small (about 768 bytes uncompressed; the range is 760 to 4194). Only 27 of the 50 members have an original size equal to the loose file of the same name. For example `BGM03.MID` is 54,428 bytes in the archive and 3,095 bytes loose. Verified with 7-Zip: every member is byte-identical to a loose file, only the numbering differs, so it is an earlier numbering of the same tracks (see open question 5).

---

## 7. CD audio (`Win95 on DOSBox\DOSBox\ISO\*_Music.CUE`)

Both cue sheets use a single `FILE ... BINARY` entry with `MODE2/2352` track 1 and `AUDIO` tracks after. Times are `MM:SS:FF` at 75 frames per second. Every frame field is below 75 (checked).

**FS_Music.CUE: 27 tracks**
- Track 1: `MODE2/2352` data, 00:00:00 to 00:41.8 (LBA 0 to 3131).
- Tracks 2..27: `AUDIO`. Track 2 has `PREGAP 00:02:00`, which is silence not stored in the BIN.

| Track | Start (MM:SS.hh) | LBA | Length |
|---|---|---|---|
| 02 | 00:41.76 | 3132 | 2:09.5 |
| 03 | 02:51.31 | 12848 | 2:54.7 |
| 04 | 05:46.00 | 25950 | 2:13.7 |
| 05 | 07:59.65 | 35974 | 1:36.6 |
| 06 | 09:36.29 | 43222 | 2:05.3 |
| 07 | 11:41.56 | 52617 | 1:49.3 |
| 08 | 13:30.87 | 60815 | 1:52.9 |
| 09 | 15:23.80 | 69285 | 2:00.2 |
| 10 | 17:23.97 | 78298 | 2:25.5 |
| 11 | 19:49.51 | 89213 | 3:01.2 |
| 12 | 22:50.75 | 102806 | 1:37.2 |
| 13 | 24:27.93 | 110095 | 3:16.1 |
| 14 | 27:44.07 | 124805 | 3:00.8 |
| 15 | 30:44.84 | 138363 | 2:32.2 |
| 16 | 33:17.07 | 149780 | 2:24.3 |
| 17 | 35:41.32 | 160599 | 1:32.0 |
| 18 | 37:13.28 | 167496 | 2:58.7 |
| 19 | 40:11.96 | 180897 | 2:07.1 |
| 20 | 42:19.11 | 190433 | 2:28.7 |
| 21 | 44:47.83 | 201587 | 2:34.6 |
| 22 | 47:22.45 | 213184 | 2:55.0 |
| 23 | 50:17.43 | 226307 | 2:21.5 |
| 24 | 52:38.89 | 236917 | 2:34.2 |
| 25 | 55:13.05 | 248479 | 1:43.3 |
| 26 | 56:56.32 | 256224 | 2:34.8 |
| 27 | 59:31.13 | 267835 | 1:25.7 (to the end of the BIN, 274,261 sectors) |

**FS2_Music.CUE: 26 tracks** (track 1 is data; track 2 has the 2-second pregap)

| Track | Start (MM:SS.hh) | LBA | Length |
|---|---|---|---|
| 02 | 01:47.79 | 8084 | 2:54.6 |
| 03 | 04:42.35 | 21176 | 3:22.7 |
| 04 | 08:05.09 | 36382 | 1:29.9 |
| 05 | 09:35.01 | 43126 | 0:48.2 |
| 06 | 10:23.19 | 46739 | 1:44.5 |
| 07 | 12:07.73 | 54580 | 1:35.6 |
| 08 | 13:43.32 | 61749 | 2:13.7 |
| 09 | 15:57.03 | 71777 | 1:11.2 |
| 10 | 17:08.21 | 77116 | 1:55.3 |
| 11 | 19:03.49 | 85762 | 2:11.6 |
| 12 | 21:15.11 | 95633 | 2:06.9 |
| 13 | 23:22.04 | 105153 | 2:55.6 |
| 14 | 26:17.67 | 118325 | 2:15.9 |
| 15 | 28:33.61 | 128521 | 2:01.9 |
| 16 | 30:35.48 | 137661 | 1:55.7 |
| 17 | 32:31.13 | 146335 | 1:05.8 |
| 18 | 33:36.92 | 151269 | 3:26.5 |
| 19 | 37:03.40 | 166755 | 2:22.5 |
| 20 | 39:25.88 | 177441 | 2:21.8 |
| 21 | 41:47.68 | 188076 | 2:19.0 |
| 22 | 44:06.71 | 198503 | 2:46.1 |
| 23 | 46:52.80 | 210960 | 1:59.1 |
| 24 | 48:51.85 | 219889 | 2:12.6 |
| 25 | 51:04.45 | 229834 | 3:14.1 |
| 26 | 54:18.55 | 244391 | 3:11.9 (to the end of the BIN, 258,781 sectors) |

- Track 1: data, 00:00:00 to 01:47.8 (LBA 0 to 8083).
- Tracks 2..26: audio, track 2 with a 2-second pregap.
- Track 26 runs to the end of the BIN (258,781 sectors), about 3:11.9 long.

**Mapping to MIDI (likely, not verified):** the audio track count matches the BGM count exactly. FS has 26 audio tracks and 26 plain BGM files, so track N would be `BGM(N-2)`: track 2 = `BGM00`, track 27 = `BGM25`. FS2 has 25 audio tracks and 25 plain BGM files, with the same pattern: track 26 = `BGM24`. This is a count match only. Checking it needs listening to the BIN, which was not done. `BGM99_GS` has no matching audio track in either game, so it is probably not on the disc (guess).

---

## 8. Open questions

Status as of 2026-12-03: 4 resolved, 3 open.

1. RESOLVED: the MAP header fields 0x20..0x3C are answered in `docs/formats/map.md` (Open questions, item 1).
2. RESOLVED: the APD `+0x04` declared size is never read, and pattern-header words h0/h1 are ignored while h2 is the vertical lift (`docs/formats/apd.md` Open questions, items 2 and 4; `docs/engine/engine-exe.md` M1 answers, Q4).
3. RESOLVED: the expression letter selects the portrait file `BMP\FACE%02d<letter>.BMP` (letter minus 'a' is the expression index; `docs/engine/script-semantics.md` section 1.2, `face_ensure` in `src/ui.c`). OPEN（不影響遊戲）: what each expression letter shows, and the meaning of the `V_ccc_xx` scene codes (the port loads pictures by the name the script gives). Needed to close: a per-letter comparison of the original's portrait display against `BMP\FACE%02d<letter>.BMP`, and a trace of which `V_ccc_xx` codes each scene uses.
4. RESOLVED: the engine always requests `MIDI\BGMnn_GS.MID` (BGM path in `src/audio.c`; `docs/engine/script-semantics.md` op 0x0E). OPEN（不影響遊戲）: which files were meant for GS, given the mixed SysEx result (the port always asks for the `_GS` name, so the SysEx difference does not change what is requested). Needed to close: a trace of the original's playback of `BGMnn` and `BGMnn_GS`, with the SysEx differences listed.
5. RESOLVED: `BACK.LZH` (FS2 only, `MIDI\BACK.LZH`) is an unused backup of the same music under an older numbering: its 50 members (`BGM00..24` and `_GS`, dated 1997-02) are all byte-identical to some loose `MIDI\BGMnn[_GS].MID` file, but 14 of the 25 `BGM` numbers (03 06 08 10 11 12 13 14 16 18 19 20 21 22) sit under a different number than the loose files (for example archive `BGM08` = loose `BGM03`). FS2.EXE never references `BACK.LZH` or a `.LZH` name (the only music paths are `midi\bgm%02d.mid` and `midi\bgm%02d_gs.mid`), so the original never reads it. No port change.
6. IMPLEMENTED（未對原版確認）: the port plays track `bgm_no+2` from a CD image (the engine's rule in `docs/engine/script-semantics.md` op 0x0E; `src/audio.h`). Whether track N = `BGM(N-2)` holds on disc is only a count match.
7. OPEN（不影響遊戲）: Voice-line prefixes against stage numbers and the subfolder meanings in FS2 (the port plays the WAVE name the script gives; `docs/engine/script-semantics.md` section 1.7). Needed to close: a trace of the voice WAVE names the original plays per stage and per FS2 subfolder, compared with the folder names.
