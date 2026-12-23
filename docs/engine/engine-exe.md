# Farland Saga (TGL, 2001) - engine structure recovered from FS.EXE

Static analysis of `gamedata\FS\FS.EXE` (game 1, "FS1") with notes on `gamedata\FS2\FS.EXE` ("FS2").
Behaviour is described, not copied. All addresses are virtual addresses in the 32-bit PE
(image base `0x400000`). "inferred" marks a guess made from call patterns rather than a fully read function.

Tools (all in `port\tools\re\`, run with `.venv-re\Scripts\python`; set env `FS_EXE` to analyse FS2):
`common.py` (PE loader/capstone helper), `overview.py`, `strings.py` (strings + code xrefs), `dumpasm.py` (linear
disassembly with string/import annotation), `rng.py` (compact view of an address range), `callers.py`, `pathkinds.py`,
`summ.py` (summarise jump-table handlers), `ophandlers.py`, `rsrc.py` (resources), `evscan.py`, `evdis.py`
(event-script disassembler/validator; parses all 51 FS1 `EVENT*.DAT` cleanly to the last byte).

## 0. Executive summary

- Plain C/C++ (MSVC 6, static CRT) Win32 app, single `WinMain` (`0x421fb1`) with a classic PeekMessage loop.
  No fixed frame cap: each loop iteration calls `timeGetTime()` and hands the tick to the handler of the current
  **game mode** (word at `0x45de6c`, values 1..8, table `0x421eb5`).
- `640x480`, 8-bit palettised DirectDraw (full-screen flip chain, or windowed when the desktop is 256 colours).
- The "event script" is **not text**. `EVENTnn.DAT` is a byte-code: a label table, then `0xFF <opcode> <args>` records.
  54 opcodes (`0x00-0x35`) dispatched through a jump table at `0x40e6dc`; opcode 0 is itself a sub-dispatcher with 55
  sub-commands. There are no keyword strings in the exe: `"walk"`, `"door"`, `"open"`, `"close"` are *arguments*
  (animation names / sound names) stored inside the data files.
- Data records: RACE `0x56` bytes, ITEM `0x38`, MAGIC `0x36` (FS2: `0x40`), STAGE unit placement `0x1c`, runtime unit `0x7c`,
  save file = `0x194` header + 50 units (`0x1838`).
- MIDI is played by one of three back ends (MCI sequencer / own midiStream player / MCI CD-DA). SFX are a single
  DirectSound secondary buffer.
- Text is GDI `TextOutA` with a Big5 (charset `0x88`) bold face "中黑體" drawn onto a DirectDraw surface DC.

## 1. Imports, strings, resources

### 1.1 Imports (FS1)

| DLL | Used for |
|---|---|
| DDRAW | `DirectDrawCreate` only (everything else through COM vtables) |
| DSOUND | ordinal 1 = `DirectSoundCreate` (wrapper at `0x44603a`) |
| WINMM | `timeGetTime`; `midiStream*`, `midiOutShortMsg/Reset/PrepareHeader`, `midiOutGetDevCapsA`; `mciSendCommandA`, `mciGetErrorStringA`; `aux{Get,Set}Volume`; `mmio*` (WAV chunk parsing) |
| LZ32 | `LZOpenFileA/LZRead/LZSeek/LZClose` - the generic file loader (`0x408148` -> returns LocalAlloc'd buffer + size). Works on both SZDD-compressed and plain files, so decompressed data is fine. |
| GDI32 | `CreateFontA, TextOutA, GetTextExtentPoint32A, SetTextColor, SetBkMode, SelectObject, DeleteObject, GetDeviceCaps, GetSystemPaletteEntries, SetSystemPaletteUse` |
| USER32 | window, dialogs (`DialogBoxParamA`, `CreateDialogParamA`), menus, timers, `GetAsyncKeyState`, `wsprintfA/wvsprintfA`, cursor |
| KERNEL32 | file I/O (`CreateFileA/WriteFile` for saves), `LocalAlloc/Free`, `GetLocalTime`, `GetModuleFileNameA` |
| ADVAPI32 | `RegCreateKeyEx/RegSetValueEx/RegQueryValueEx/RegOpenKeyEx` - settings in `HKCU\Software\TGL\FarlandSaga` (strings `0x44f088`..; reader `0x43d1d8`/`0x43d2c1` getInt, `0x43d2e8` getBlob, writer `0x43d3xx`) |
| COMCTL32 | ordinal 16 (`InitCommonControls`-style) |

FS2 adds `IsRectEmpty, GetFullPathNameA, GetOutlineTextMetricsA`, drops `GetCursor, GetKeyboardState, IsDBCSLeadByte`.

### 1.2 Path construction

All file names go through one varargs formatter, **MakePath(kind, ...)** at `0x43dc46` (FS2 `0x445e11`):
`wvsprintfA(kind-table[kind], args)` then prefixes the exe directory (`0x43dc7e`). Table at `0x44f0cc` (FS2 `0x460718`):

| kind | format | used for |
|---|---|---|
| 0 | `bmp\system%02d.bmp` | UI graphics |
| 1 | `map\%s` | map tile-set bitmaps (name from FM2 header) |
| 2 | `bmp\char%02d.bmp` | |
| 3 / 4 | `bmp\efect0%02d.bmp` / `bmp\efect1%02d.bmp` | effects |
| 5 | `bmp\face%02d%c.bmp` | portraits (id, expression letter) - loader `0x43879b` |
| 6 | `bmp\visual%02d.bmp` | |
| 7 | `bmp\%s.bmp` | full-screen pictures, title (`"title"`) |
| 8 | `map\stage%02d.map` | FM2 maps - loader `0x414a8e` |
| 9 | `sprite\%s.apd` | 3DPA/2DPA sprites |
| `0xA` | `sprite\` | |
| `0xB` | `sprite\char_%02d%c.apd` | race sprite (race id, facing/variant letter) |
| `0xC` | `data\%s` | race/item/magic tables, GRPLIST etc. |
| `0xD` | `data\stage%03d.dat` | unit placement - loader `0x437f3d` |
| `0xE` | `%s` | |
| `0xF` | `wave\%s.wav` | SFX |
| `0x10` | `midi\bgm%02d.mid` | |
| `0x11` | `midi\bgm%02d_gs.mid` | (the GS variant is what BGM playback `0x41606e` asks for) |
| `0x12` | `data\event%02d.dat` | script - opener `0x40c0f0` |
| `0x13` | `save\save%02d.dat` | saves |

Other fixed names: `race.dat item.dat magic.dat itemcom.dat magiccom.dat racecom.dat` (loader `0x436780..0x436949`),
`GRPLIST.DAT` (`0x4430b9`, opening/visual sequencer), `OPENING.TXT` (`0x443611`), `ENDING.TXT` (`0x44531f`),
`STAFFLST.TXT` (`0x445f89`). FS2 adds `STAFF.LST`, `VSLLST.DAT`, formats `St%2d%c.bmp`, `Town%02d`, `WIN%02d`,
`ASSIST%02d`, `get%03d`, `levelup%02d`, `Episode:%s`.

Registry keys (HKCU\Software\TGL\FarlandSaga; FS2: `FarlandSaga2`), section `Main`: `MusicDevice`, `FullScreenMode`,
`SilenceEffect` (spelled `SielnceEffect` in one place), `EmulationMode`, `WindowRect`; options-dialog values
`ExchangeButton, DisableZoom, DisablePaletteAnime, DisableEffectAnime, DisableBattleEnemy, DisableBattleFriend`,
`SatelliteView`, `UnitDialog`, `Field`; `ForcedStage` (restart-at-stage record; see opcode `0x24`).

### 1.3 Resources (rsrc `0x46e000`)

Menu 103 (622 B), accelerator 106, icon group 104 (1 icon), 6 cursors (ids 1-6, grouped 102/105/132/141/148/149),
version info. Dialogs: 107 (unit info, proc `0x43addb`), 109, 117, 118, 119, 121, 124, 126, 143 (save/load slot list,
proc `0x43bbd9`, `DialogBoxParam` id `0x8f`), 144/145 (unit detail, proc `0x43c7cf`, ids `0x90`/`0x91` chosen by unit id),
147, **150** (party selection, proc `0x40e862`, used by script opcode `0x31`; list box ids `0x439`/`0x43a`), 151-154,
156 (options: music device radios `0x442`/`0x443`, flags `0x3f2-0x3f6`). Window class `FSMAIN`, title `Farland Saga`.
A second tiny window class `MUSIC` (proc selected per device) is the MIDI/CD message sink.

## 2. Display

- `WinMain` `0x421fb1`: creates the window (style `0x80ca0000` = caption+sysmenu+minimize; ex-style `0x40000` app window),
  reads registry, calls **DDraw init `0x4222b2`** (-> core `0x40974a`). `DirectDrawCreate(lpGUID, ...)` through wrapper
  `0x44601c`; `EmulationMode != 0` passes DDCREATE_EMULATIONONLY (2), otherwise NULL.
- **Mode `640x480x8bpp`** always (constants `0x280`/`0x1e0`, bpp 8).
  - Full-screen: `SetCooperativeLevel(hwnd, 0x51 = EXCLUSIVE|FULLSCREEN|ALLOWREBOOT)`, `SetDisplayMode(640,480,8)`,
    primary surface with caps `0x218` (primary+flip+complex) and 1 back buffer, `GetAttachedSurface`.
  - Windowed (only when the desktop is already 256-colour; otherwise a message box in Big5 says the game is forced
    to full-screen and `FullScreenMode` is set to 1): `SetCooperativeLevel(NORMAL=8)`, plain primary surface +
    clipper (`0x4098fa`..), window rect remembered in the registry (`WindowRect`).
  - Drawing goes to off-screen `640x480` system surfaces (`0x409492(w,h,0x40)`): `[0x4516e8]` back buffer,
    `[0x45de7c]` and `[0x45de80]` work/UI surfaces; blits via `0x40922a` (colour-key aware), `0x408ab6` (BMP -> surface),
    present/flip `0x40934e`.
- **Palette**: 256 entries. In windowed mode `SetSystemPaletteUse(SYSPAL_NOSTATIC)`-style handling is used:
  `GetSystemPaletteEntries` is saved at `0x450ed0` (4 bytes/entry, byte +3 = "owned by game" flag) and indices
  10..245 (236 entries) are game-owned; 0-9 / 246-255 keep system colours. Palette fades (script opcodes 2/3, wait opcode
  9) go through `0x4087e6` (range start 10, count `0xec` = 236). The options `DisablePaletteAnime` etc. gate animated palettes.
- **Timing**: no Sleep/vsync wait; the loop spins `PeekMessage -> mode handler(timeGetTime())`. Handlers do their own
  time gating (script `wait` stores `now + n ms` in `0x453e70`; camera pans use start tick `0x45429c` + duration `0x4542d4`).
  Game modes (word `0x45de6c`; table `0x421eb5`): 1 = `0x41b484` (field/map UI), 2 = `0x4239d1` (battle),
  3 = `0x41d5b3` (battle animation), **4 = `0x40c3b1` (script interpreter step)**, 8 = `0x442fbb` (credits/staff roll),
  5-7 idle.

## 3. Audio

### 3.1 BGM (one setting, `MusicDevice`, three back ends; selector `0x42c520` `SetupMusic(hwnd, device)`)

| device | window proc | method |
|---|---|---|
| 0 | `0x42af90` | MCI (`mciSendCommand` wrapper `0x42b35e`): opens device type string `"sequencer"` (ptr `0x44e3bc`) on the .mid path, plays the file; volume via `auxSetVolume` |
| 1 | `0x42b415` | **own SMF player on `midiStreamOpen`** (callback `0x42bb6a`, event "BufferReturnEvent"), track parser (`Trk %d %d.%d.%d` debug) incl. channel-volume fix-up via `midiOutShortMsg` (`0xB0` CC7) |
| 2 | `0x42be06` | MCI `"cdaudio"` (ptr `0x44e3c0`), time format TMSF (MCI_SET `0x80d` value 10); builds a per-track length table at `0x45e1d8` by MCI_STATUS |

Messages to the `MUSIC` window: WM_USER+0 (`0x400`) play, +1 (`0x401`) stop, +2 (`0x402`) pause/fade. `PlayBGM(n)` = **`0x41606e`**:
`n<0` stops; otherwise calls `0x42c68e` with **CD track = n + 2** (track 1 is the data track), MIDI file
`midi\bgm%02d_gs.mid` (kind `0x11`) and a loop flag (`MusicDevice==2 && n != 0x15`). Fade/volume helper `0x42c74c`(a,b)
(timer-driven, 50 ms steps, writes CC7 to 16 channels or `auxSetVolume`). `SilenceEffect` (registry) disables SFX.
The `.mid` pair (`bgmNN.mid` plain/GM and `bgmNN_gs.mid` Roland GS) both exist on disk.

### 3.2 SFX (DirectSound)

Init `0x40a239`: `DirectSoundCreate`, cooperative level 1 (NORMAL), primary buffer (flags 1) started looping.
**Single** global secondary buffer `[0x451848]` at a time: `PlayWave(path, ?, loopFlag)` = `0x409df0`, which loads the
.WAV through `mmio` (`0x409b80`, RIFF fmt+data) and creates a buffer with flags `0xE0` (freq|pan|volume) in `0x40a028`,
`Play(0,0,loop)`; a 1-second timer (id `0x270f`, proc `0x409e86`) polls status and releases the buffer when finished.
Script opcode `0x10` and many engine strings (`levelup, myturn, meter, magic04, sale1/2, swing, whistle...`) call it with
`MakePath(0xF, name)`; a leading `*` in a script name (opcode `0x10`) sets the loop flag. There is no voice mixing.

## 4. Loaders

- **Generic file read `0x408148`(path, &size)** -> LocalAlloc(zeroed) buffer (LZ API; transparent for uncompressed).
- **RACE.DAT** `0x4367b4`: record **`0x56` (86)**; count = size/`0x56` stored at `0x463828` (FS1 file = 73 records, FS2 74).
  Global ptr `0x462ddc`. Fields used by the engine (offsets in record): `+0x00`.. name (displayed `%-14s`, 8-char copy at
  `+0x4e` is the short name copied into unit `+0x38`), `+0x16` base HP, `+0x18` HP growth, `+0x1a` base MP, `+0x1c` MP growth,
  `+0x1e`/`+0x20` STR base/growth, `+0x22`/`+0x24` DEF, `+0x26`/`+0x28` WIS, `+0x2a`/`+0x2c` MGR (magic resist), `+0x2e`/`+0x30` AGR
  (agility), `+0x32`.. three words of per-element resistance/affinity, `+0x36` AGR-like secondary. (Growth step in `0x4376de`:
  `stat += growth + rand(3)-1` capped at 999; messages `hp_up! mp_up! str_up! def_up! wis_up! mgr_up! agr_up!`).
- **ITEM.DAT** record **`0x38` (56)** (FS1 200 records, FS2 180), ptr `0x462de0`, count `0x463820`. Used fields: `+0x1a` ATK
  bonus, `+0x1c` DEF bonus, `+0x1e` / `+0x22` hit-modifier pair (magic/agility), `+0x24` three words of element values,
  `+0x28` secondary (AGR) bonus, `+0x32` weapon class word (0..3, selects attack-range pattern table in `0x40131d`,
  entries `0x1c` bytes), name first.
- **MAGIC.DAT** record **`0x36` (54)** in FS1 (90 records); **`0x40` (64) in FS2** (loader does `size>>6`, 84 records).
  ptr `0x462de4`, count `0x463824`.
- **ITEMCOM/MAGICCOM/RACECOM.DAT**: kept as raw buffers (`0x462dec`/`0x462df0`/`0x462df4`), Big5 description text, indexed by id.
- **STAGEnnn.DAT** (`0x437f3d` `LoadStageUnits(n)`; log string `Load UNIT stage%03d.`): array of **`0x1c` (28)-byte records**
  (FS1 `STAGE001` = 13 records). Each record is memcpy'd into the first `0x1c` bytes of a zeroed `0x7c` runtime unit, then
  completed by `0x437c0d`. Record layout (= runtime unit offsets): +0 u16 unit id (>=10 are enemies/NPCs with a name copy;
  1..9 player slots), +2 u16 race index, +4 u16 level, +6 u16 side/team (1,2,3...; code 4 = special), +8 i32 x,
  `+0xc` i32 y, `+0x10` u16 state/AI flag (0 normal; 1 = HP forced 0 / "dead" start), `+0x12` u16 flag (0 = copy stats from race,
  7 = skip), `+0x14`/`+0x16`/`+0x18`/`+0x1a` u16 four equipment slots (ITEM indices: weapon, armour, 2 accessories). FS2 uses the
  same `0x1c` size.
- **Runtime unit (`0x7c` = 124 bytes), table `0x463840..0x465078` = 50 slots** (empty when first u16 == 0; iterator `0x4374eb`
  mode 2 = by id): +0 id, +2 race, +4 level, +6 side, +8/`+0xc` x/y, `+0x10` state, `+0x24` maxHP, `+0x26` HP, `+0x28` maxMP,
  `+0x2a` MP, `+0x2c` exp (initial `(level-1)*100`), `+0x2e` STR, `+0x30` DEF, `+0x32` WIS, `+0x34` MGR, `+0x36` AGR, `+0x38` name[8],
  `+0x4c..+0x54` equipment/temporary bonuses (STR/DEF/WIS/MGR/AGR), `+0x5c`/`+0x60`/`+0x64`/`+0x68` redraw/turn flags,
  `+0x6c` sprite id, `+0x70`/`+0x74`/`+0x78` three sprite handles (body, shadow, effect).
- **EVENTnn.DAT** opener `0x40c0f0` `EventOpen(n, label)`: file -> buffer `0x4542ec`; header = repeated
  `label\0` + **u32 offset (from file start)**; table is terminated by a `0xFF` byte that is *also the first byte of the
  first script block*. Lookup is `lstrcmpi`, case-insensitive. PC = base + offset (global `0x4542e8`). Labels seen in FS1
  files: `begin`, `complete`, `restart` (save-game resume), `battleNN`, `battleNNa`, `beatNN`, `afterNN`, `stageNN`,
  `gameover`, `start`, `init`, `signboard`. Callers: `0x4031`.. (stage flow: `GAMEOVER`, `COMPLETE`), `0x403bd2` (`BEAT%02d`
  / `AFTER%02d`), `0x403f05` (`battle%02d`), `0x40e632`/`0x40e655` (`begin`), `0x417e35` (`complete`), `0x421d25` (title -> `begin`),
  `0x43c618`/`0x43c74b` (new game `begin`, load `Restart`).
- **FM2 maps** `0x414a8e` `LoadMap(n)` (kind 8 = `map\stage%02d.map`, `n<0` unload): header `"FM2\0"`, +4 i32 width, +8 i32
  height, `+0xc` i32 tile-set count `T`, `+0x10`.. misc, **tile-set file names at `+0x40`, 16 bytes each** (`St01A.bmp`...;
  loaded via kind 1 + `0x407fb0`), then a 4-byte-per-row-or-column offset table (observed at `0x40`+16*T) and the cell
  data. The map is iso-diamond: runtime cache is `(w+h-1)^2` words (`0x45cfa8`) plus a second buffer `0x45cfac`; cell fetch
  `0x414edb`(x,y); tile attribute array element 16 bytes (`data+0xc<<4` at `+0x40` -> `0x45ccdc`).
- **APD sprites**: loader `0x431564` `LoadAPD(name, cb)`; magic dword is `'0DPA'..'3DPA'` (`0x41504430`+k, k = 0..3 selects the
  variant; FS1 data uses `3DPA`) read by `0x4317c7` (16-byte header read via `0x42cc03`), then `0x431864`/`0x4318a7` (header
  tables), `0x431d57`/`0x431ee6`/`0x4322e7` (frames, animation script, palette). Header (corrected against all 618 data files, see
  `formats/apd.md`): +4 u32 size (stale), +8 u16 bitmap-name count, `+0xa` u16 frame count, `+0xc` u16 pattern count,
  `+0xe` u16 anim count, `+0x10` bitmap names. (Earlier note "version / cell w/h 24x24" was wrong: ARROW has 24 frames
  and 24 patterns.) Handle table `0x45ee10` with **`0xE`-byte** entries.
  Animation control: `0x433a13` (play named action, flags 1 = loop?, 2 = '*' prefix, `0x10`), `0x433c31` (set speed/visible),
  `0x433dba` (place at x,y), `0x4333f2` (instantiate), `0x4335eb` (free), `0x433a96` (offset).
- **SAVE** (`0x43c409` `SaveGame(slot)` / `0x43c600` `LoadGame(slot)`; slot<0 opens dialog 143): file `save\saveNN.dat`
  = **`0x194`-byte header + `0x1838` bytes (50 units)** = 6604 bytes. Header: +0 u32 = `0x194`, +4 u16 current EVENT number
  (`0x45cf8c`), +6 u16 stage/sub-state (`0x45cf90`), +8 26 x i16 script variables a-z (`0x46d240`), `+0x3a` SYSTEMTIME (16),
  `+0x4a` i16 current BGM (`0x44d4f0`), `+0x4c` i32 gold (`0x44eb94`, max 999999), `+0x50` `0x144`-byte blob = party/inventory
  state at `0x462c98`. After load the engine runs label `Restart` of EVENT[n]. Slot 30 (`0x1e`) is the auto-save
  (script opcode `0x35`). The shipped SAVE00..SAVE08 are 0 bytes.
- **GRPLIST.DAT** (`0x4430b9`): sequence list for `OPENING.TXT`/credits; entries start with a picture name (`V_OP0_01`) plus
  timing words - record layout not decoded.

## 5. Event-script interpreter

**Step function `0x40c3b1`** (game mode 4; arg = current tick). Loop: honour wait deadline `0x453e70` / hourglass flag
`0x453e68`; read byte at PC; if it is **not `0xFF` the step ends** (script returns to the previous mode); else read the next
byte as `opcode` (signed char). `opcode > 0x35` or `-1` falls to the **END handler**; otherwise `jmp [0x40e6dc + op*4]`.
After each handler the loop continues (`0x40e69f`) unless the handler `jmp 0x40e6a4` ("yield": redraw `0x411780` /
`0x41b32a` and return 1 for this frame). Waiting opcodes yield by **rewinding PC by 2** so they re-run next frame.

Argument primitives (`0x40e7db` `ReadInt(&pc)`): one byte = signed int8; **`0x80` followed by int32 LE**. `0x40e835`
`ReadUnit` = ReadInt then `FindUnit(mode 2, id)` (`0x4374eb`); returns NULL for unknown ids and the handler silently skips.
`S` = NUL-terminated string. Script variables: 26 x i16 `a`..`z` at `0x46d240` (cleared with a `0x32`-byte memset).
Branch flags: EQ at `0x4542e4`, LT at `0x453df8` (set by compare). One return slot for `call`: `0x453e8c`.

Example (EVENT01 `begin`): `ff2d ff03 08 ff09 ff23 ff0a 33 ff0b 33 ff0e 01 ff13 "st51c\0" 80e8030000 16 13 ...`
= clear vars, fade(8), wait-fade, clear scene, load map `0x33`, load stage-units `0x33`, BGM 1, spawn sprite st51c id 1000 at (22,19) ...

| op | handler | args | behaviour |
|---|---|---|---|
| `0x00` | 40c6f3 | I n, then per-sub args | **SYS(n)**: sub-dispatcher `0x40fb30` (see 5.1). Non-zero return = yield |
| `0x01` | 40c717 | I ms | wait `ms` (deadline = tick + ms; ms is `0x80`+int32 for >127) |
| `0x02` | 40c734 | I v | palette/screen level for main layer (`0x4087e6`(0,`0xa`,`0xec`,v,v!=0)) (inferred: fade) |
| `0x03` | 40c772 | I v | same for second palette set at `0x46d680` |
| `0x04` | 40c7b3 | I face [H, script-semantics 1.2] | portrait + dialogue box on the **top** (flag `0x454298`=1). face=0 hides; else L = expression letter + NUL (`face%02d%c.bmp`, `0x43879b`); ids >= 30 are unit portraits via `0x4374eb` |
| `0x05` | 40c94f | I face [H, script-semantics 1.2] | same, box at the **bottom** |
| `0x06` | 40cb04 | S text | **say**: draws Big5 text in the box, waits for click/key (`0x4542a4` = line counter; name line from table `0x44e65c` or unit). Inline codes see section 6 |
| `0x07` | 40ce83 | U L | set unit's graphic variant letter (`0x436722`), reload sprite (falls into `0x21` body) |
| `0x08` | 40cfc2 | U S I | play named animation `S` on unit (flags: 1, `+0x10` if I!=0, +2 if name starts with `*`); `close/open/walk/stand...` live in the APD |
| `0x09` | 40d0b9 | - | wait while screen effect busy (`0x40859e`) |
| `0x0A` | 40d0db | I n | load map n (`0x414a8e`) and redraw (`0x418f05`) |
| `0x0B` | 40d116 | I n | load STAGEnnn unit file (`0x437f3d`), free sprite slots `0x453e14`[20] |
| `0x0C` | 40d1a4 | I x I y | scroll camera to tile (`0x4154c8` tile->pixel, `0x415395` set scroll) |
| `0x0D` | 40d217 | U | scroll camera to unit |
| `0x0E` | 40d28b | I bgm | play BGM (`0x41606e`) (+ `0x42c74c`(0,1)) |
| `0x0F` | 40d2be | I a I b | BGM fade (`0x42c74c`(a,b): linear, interval a/50 ms, 32 steps (device 0) / 20 steps (device 1) / none (device 2); see script-semantics 6.5); b stored `0x453e6c`, used by `0x1B` |
| `0x10` | 40d2fe | S | play WAV `wave\S.wav`; `*` prefix = loop (`0x409df0`) |
| `0x11` | 40d397 | U | wait until unit idle (animation + move finished); else rewind |
| `0x12` | 40d43a | I dx I dy I x I y I dur | timed camera pan (offset, target tile, duration ms) |
| `0x13` | 40d4f5 | S spr I id I x I y | spawn unit/sprite from `sprite\S.apd` with unit id, tile x,y (shares body with `0x14`) |
| `0x14` | 40d530 | I id I x I y | spawn / place with already-loaded graphics; id>=4000 -> callback `0x411713`, >=1000 -> `0x41175a`, else `0x411740` (NPC / enemy / friend behaviour classes) |
| `0x15` | 40d735 | U | remove unit (free sprites) |
| `0x16` | 40d76a | I I | unit-table op `0x436a43` (inferred: add/remove inventory/party entry) |
| `0x17` | 40d7b0 | I I | `0x436b89` (inferred: matching counterpart) |
| `0x18` | 40d7f1 | I ms | timed hourglass: input blocked until tick+ms (SetTimer `0x190` 600 ms), wait cursor |
| `0x19` | 40d85f | U S S | set unit action `S` and **movement path string** of `n/e/s/w` (e.g. `walk\0nnnsssnnnsss\0`); lower-cased with CharLowerBuffA; path planner `0x41284c`/`0x4130c6` |
| `0x1A` | 40da0c | U | no-op |
| `0x1B` | 40da32 | - | wait while a fade runs (`0x42c913`), then if last 0F target == 0: stop BGM and reset volume |
| `0x1C` | 40da73 | U I x I y | teleport unit to tile (x,y) (`0x4384bf` redraw) |
| `0x1D` | 40daca | - | **player-phase start** ("myturn"): scroll to first unit, play wave `myturn`, stage title card `0x40f9fa` (0x40db07) over the map, map / unit / effect palette `0x20..0xf0` at 60 % (`0x43de63`), modal wait `0x43e614`(0, NULL) (no message frame; a key / click ends it, then the card is removed and the palette restored; `0x41abaa` is only the UI composite; FS2's op has no wait), per-unit reset (HP:=maxHP, MP:=maxMP/2 unless state `0xA`) |
| `0x1E` | 40dc4d | - | reset all units/sprites, clear variables a-z, set flag `0x4542f4` |
| `0x1F` | 40dcbe | U I side | set unit side (+6) unless 4, refresh |
| `0x20` | 40ddbf | S label | **goto** label in this file (header table) |
| `0x21` | 40cef5 | U | reload unit sprite using last sprite id (`0x4542f8`) |
| `0x22` | 40de6c | - | wait for camera pan to finish |
| `0x23` | 40de89 | - | clear scene: free sprites (`0x438177`), redraw all units (`0x436777`) |
| `0x24` / `0xFF` | 40e52c | - | **END**: free script buffer, restore mode, if `ForcedStage` registry flag set start that stage else open next event `begin` (`0x45cf8c`+1); `0x403f3a`(-1) starts the battle |
| `0x25` | 40df49 | U U | move/copy position+side between two units (`0x43738d`, `0x4366a8`) |
| `0x26` | 40dff1 | U I I | sprite offset (`0x433a96`) |
| `0x27` | 40dd2a | I S | **if-EQ goto**: jump to label if (EQ flag != 0) == (I != 0) (else skips the string) |
| `0x28` | 40dd2a | I S | same with LT flag |
| `0x29` | 40e05d | S var (L var \| I) | `var = value` (var name `a`..`z`; value is a variable letter or int) |
| `0x2A` | 40e11f | S var I | `var += I` |
| `0x2B` | 40e196 | S var I | `var -= I` |
| `0x2C` | 40e20d | S var I | compare: EQ = (var==I), LT = (var<I) |
| `0x2D` | 40e2a9 | - | clear all variables |
| `0x2E` | 40dd97 | S label | **call** label (return slot `0x453e8c`, one level) |
| `0x2F` | 40de53 | - | **return** |
| `0x30` | 40e2bf | - | clear scene + restore field UI (`0x43828e`(1)), mode 4 |
| `0x31` | 40e303 | I... (0-terminated) | open party-selection dialog (res 150, proc `0x40e862`): ids to offer; ints until value <= 0 |
| `0x32` | 40e327 | S pic I | show full-screen `bmp\S.bmp` (centred), I = transition; sets picture mode `0x4542d0` |
| `0x33` | 40e484 | - | leave picture mode, restore screen |
| `0x34` | 40e4cf | I n | staff-roll / ending sequence (`0x445fd7`), game mode 8 |
| `0x35` | 40db7a | - | **auto-save**: the per-unit refill of `0x1D` (HP max, MP max/2, state 0, flags 0), then SaveGame(30) (`0x43c409`(`0x1e`)); an END after it re-enters the field battle (V1 D6) |

All 51 FS1 event files decode to end-of-file with exactly this grammar (`evdis.py`): 226 END markers, opcode usage
counts e.g. say(6)=2685, anim(4/5)=2658, wave(`0x10`)=1710, wait(1)=960. Unknown/uncertain: precise effect of `0x02`/`0x03`/`0x16`/`0x17`/`0x25`.

### 5.1 SYS sub-commands (op `0x00`; `0x40fb30`, jump table `0x41157f`, n = 1..55; U/I args follow n)

Handlers (address: args): 1:40fb6b - ; 2:40fba2 U (free sprite handle `0x74`); 3:40fbe4 U I (set `+0x60`/`+0x5c` flag, redraw);
4:40fc2f - (play `magic04`); 5:40fc65 U I (set speed of unit's 3 sprites `0x433c31`); 6:40fce9 - (free unit sprites);
7:40fd3f - ; 8:40fda3 - ; 9:40fdba I (`0x408455` + `0x4087e6` palette effect); 10:40febe -; 11:40fedc - (redraw `0x4089c9`/`0x40934e`);
12:40fef9 -; 13:40ff08 U (plays `sale1`/`sale2`, reads GetLocalTime); 14:40fffb -; 15:410035 U; 16:41013d U; 17:4101cc U;
18:41024a U (`cast1a`); 19:4102d7 U (`cast1b`); 20:410398 -; 21:4103e5 - (`event`); 22:410466 -; 23:4104f2 -;
24:41050f U; 25:4105c1 - (`magic04`, timeGetTime); 26:410620 I I; 27:410658 -; 28:41066f I; 29:410736 -; 30:4107a9 -;
31:4107f3 U; 32:410869 U; 33:4108c7 U (`sweat`); 34:4109d4 I; 35:410bc8 -; 36:410d1e -; 37:410e11 -; 38:410ec9 -;
39:410ee3 I; 40:410f09 I; 41:410f20 I; 42:410f49 I; 43:410fac -; 44:410fff - (timeGetTime); 45:41100f I (timer);
46:41105b I; 47:41107c - (posts a message, stops BGM, `0x43c409`); 48:411114 I; 49:41113f I; 50:411204 -; 51:411227 S;
52:411259 I; 53:411385 -; 54:41143d I; 55:4114fe - (`CompleteFlag`/`main` registry write: clear-flag record, posts
WM message). Most are scripted visual effects (palette flashes, shakes, spell casts, weather); the return value is
"still running". Argument shapes (U = unit id int, I = int, S = string) were taken from the ReadInt/ReadUnit calls and
are validated by the full-file parse; semantic names are not assigned.

### 5.2 FS2 differences

Same architecture; PC global `0x466304`, ReadInt `0x4131cb`, step function ~`0x410960`, **64 opcodes** (table `0x4130a4`, `0x00-0x3f`;
`0x00-0x35` map 1:1 to FS1 handlers; FS1's variable ops `0x29-0x2C` reappear with debug traces `Flag[%d] = %d`, `Flag[%d](../%d) ? %d`
and new 16-bit flag ops `0x37-0x3A` (`Flag[%d] = %04x`), `0x3B` `Episode:%s` (`0x416ff9`), `0x3C-0x3F` new), **57 SYS sub-commands**
(table `0x414d66`; `0x414bf8` is the `CompleteFlag`/`main` one). MakePath is `0x445e11` (same `0x460718` table), stage loader `0x43fd3d`..
(still `0x1c`-byte records), race `0x56` (74 recs), item `0x38` (180 recs), **magic `0x40` (84 recs)**. Registry app key `FarlandSaga2`.
`event%02d` has `event00..17,98,99` lowercase files. New font options `FONTCOL, DECOCOL, LINESPACE, SPACESIZE, NOITALIC,
NOPITCH, NOCENTER` and `EnablePermiation`, outline metrics API (see 6).

## 6. Text rendering

- Font creation inside **`0x43d654` `DrawText(surface, x, y, rect*, fmt, ...)`** (FS1; second copy at `0x440d2c` for another
  surface). `wvsprintfA` formats the text; `CreateFontA(height = [0x44efc4] (default 0x10 px), 0,0,0, weight 700 (bold),
  italic = (style == 3), underline 0, strike 0, charset 0x88 (CHINESEBIG5_CHARSET), outprec 0, clipprec 0, quality 0,
  pitch&family 2, face "中黑體" (Big5 `a4a4 b6c2 c5e9`, string 0x44f0c4))`.
  Text is measured (`GetTextExtentPoint32A`, +3 px padding), rendered white (`SetTextColor 0xffffff`, `SetBkMode`
  TRANSPARENT) with `TextOutA` into a temporary surface using colour key `0xFE` (via surface `GetDC`/`ReleaseDC`, vtbl `+0x44`/`+0x68`),
  then blitted with 3 styles chosen by style var `[0x463358]`: 1 = drop shadow, 2 = outline, 3 = italic/shadow
  (cases at `0x43d8xx`..).
- **Control codes** (inside script text for opcode `0x06`): `[Cnn]` colour, `[Snn]` size, written exactly `[` + letter +
  decimal digits + `]` (parser at `0x40cc9f`..). `Snn` -> font height nn (0 -> 16); `Cnn` -> palette colour index nn
  (0 -> 30). Setter is `0x43d623`(size, colour, style) where -1 keeps the previous value. Other letters are ignored.
  Text runs end at NUL or the next `[`. Lines are wrapped/advanced by the extent of each run (+4 px spacing; box rect
  `0x118`, y step `0x14` per line, text ptr `0x4542e8`).
- Double-byte handling is by Windows (`CharNextA` in the text loop, `IsDBCSLeadByte` import); all strings are Big5 (code page 950).
- FS2 reads text-layout config from named options (`FONTCOL`, `DECOCOL`, `LINESPACE`, `SPACESIZE`, `NOITALIC`, `NOPITCH`,
  `NOCENTER`) and calls `GetOutlineTextMetricsA`/`GetFullPathNameA` - a richer text layer than FS1 (not analysed further).

## 7. Battle core (located, not fully decoded)

- Stage flow **`0x402f51`** (huge): `GAMEOVER` / `COMPLETE` labels, result meter ("meter", "levelup"), `BEAT%02d` / `AFTER%02d`
  event labels (`0x403b9a`), stage start `battle%02d` label (`0x403ee9` in `0x403e21`), experience/level-up dialogs.
- Per-unit state machine: **`0x4242e2`** (animation names `STAND, SET, COMPLETE, A/DAMAGE, S/DAMAGE, HIDE, DOWN_DAMAGE, MIDDLE_DAMAGE,
  UP_DAMAGE, DEFENSE, DASH_ATTACK1(A/B/C), ATTACK%d, ARROW%d, MISSILE, JUMP1/2, RUN1/2, DOWN1/2`), turn states printed at
  `0x424e94..0x424f2c`: `UNUSE, USED, WAIT, RUN, END`. Spell/effect scripts `0x419xxx-0x420xxx`. Unit-stat dialogs at `0x438a30`.
- **Attack resolution = function `0x40448a`** (about 12 KB, args: attacker, defender, result*, mode). Physical damage:
  `atk = STR(+0x2e) + bonus(+0x4c) + sum ITEM.atk(+0x1a) over slots +0x14,+0x18,+0x1a;
  def = DEF(+0x30) + bonus(+0x4e) + sum ITEM.def(+0x1c) over slots +0x16,+0x18,+0x1a; damage = max(1, atk - def)`
  (debug format `%s(str:%d)->%s(def:%d)`), then a per-element loop (3 elements: `race+0x32`.., unit `+0x56`.., item `+0x24`..;
  same-sign checks of attacker vs defender affinity, takes the largest difference) adds elemental bonus/penalty.
  Magic uses WIS (`+0x32`/`+0x50`) vs MGR (`+0x34`/`+0x52`) (`%s(wis:%d)->%s(mgr:%d)`) at `0x4073xx`.
  **Hit/crit/special roll = `0x4074f4`(attacker, defender, base%, label)**: probability = base%, x3 if defender in
  state 1/3/4/5/8 (down/asleep...), x2 if same side, +50% if attackers on opposing non-adjacent sides; scaled by
  `AGR_att/AGR_def` where AGR = unit AGR(`+0x36`)+bonus(`+0x54`)+sum ITEM(`+0x22`); clamp >=1; a separate `0x40780b` does the
  same with WIS/MGR (`+0x32`,`+0x50` / ITEM `+0x1e`) for magic. Labels: `clitical` (crit, `0x4066a8`), plus `Hit!`, `%s->%s, %s`
  result strings at `0x4077f6`/`0x407ce1`. Random helper `0x43d0c8`(n) (rand % n + 1).
- Turn order / AI: not located yet. Candidate: the mode-2 handler `0x4239d1` -> `0x4245af`/`0x423a23`/`0x434xxx` and the
  `ENEMY`/`FRIEND` side tests in `0x40131d` (range/target pattern builder); `DisableBattleEnemy/Friend` options skip animation.
- Level-up: `0x4376de`(unit, rand) applies race growth; exp threshold = 100 per level (`unit+0x2c = (level-1)*100`).

## 8. Cross-check with data-format docs

At the time of writing `port\docs\formats\` was empty, so no teammate document was compared. Facts below were verified
against the data files and should be used as checks when those documents appear:

- RACE.DAT 6278 B = 73 x 86; ITEM.DAT 11200 B = 200 x 56; MAGIC.DAT 4860 B = 90 x 54 (FS1). FS2: 6364 = 74 x 86,
  10080 = 180 x 56, 5376 = 84 x 64 (**magic record is 64 B in FS2**).
- STAGE001.DAT 364 B = 13 x 28; FS2 STAGE001 56 B = 2 x 28. Sample record 0: id 1, race 0, level 1, side 2, x 31, y 20.
- EVENT files: label table then `0xFF`-prefixed byte-code (see 5); label offsets are absolute file offsets.
- MAP: starts `FM2\0`, w=`0x14`, h=`0x16`, tile-set count 2, names at `+0x40`/`+0x50`.
- APD: `3DPA`, +4 = `0x36a0` (file size for ARROW.APD = 13984), cell 24x24.
- SAVE: `0x194` + `0x1838` bytes; shipped save slots are empty files.

## 9. Unknown / next steps

- Exact meaning of SYS sub-commands, opcodes `0x16`/`0x17`/`0x25`, the `0x1C`-byte attack-pattern table (`0x40131d`), full ITEM/RACE
  field names (the data-format team should own these), GRPLIST.DAT layout, FM2 cell-data and APD frame/animation tables
  (loader chain `0x431564..0x4322e7` identified), the options-dialog procs, and turn order / enemy AI (not found).
- The `0x4074f4` probability expression and the elemental loop in `0x40448a` should be re-derived line by line before being
  reimplemented; this document gives the structure only.

## M1 answers

Static analysis of FS1 (`gamedata\FS\FS.EXE`). Confidence: **H** = code read and checked against data/render, **M** = code read, not independently checked, **L** = inferred.
Verification aid: `tools/m1_debug_units.py MAP STAGE` (writes `out/m1_units_map01.png`, `out/m1_units_map16.png`). Over all 135 (map,stage) pairs found in EVENT scripts
(except map 88, whose pairing is a script-scan artefact) every one of ~1830 unit tiles is a valid map cell (H).

### Q1. Map geometry, unit tile -> screen, camera

**CORRECTION to `formats/map.md`:** the diamond "anti-diagonal lattice (i,j)" layout with anchor `(16(i-j), 8(i+j))` is wrong. The engine geometry is below (H: stage-1 units land on
the road/bridge area facing each other; cliffs, terraces and trees line up; see the PNGs).

- Tile coordinates `(x,y)` (STAGE words 4..7, script x/y) are the engine's cache coordinates `(a,b)`, `0 <= a,b < W+H-1` (cache = `(W+H-1)^2` words, `0x45cfa8`).
  A tile holds a cell iff `|x-y| <= W-1  &&  W-1 <= x+y <= W+2H-3` (validity `0x414edb`; lookup `0x414221` -> offset table at `map+0x40`+16T -> `map_base + off`).
- **File order of cells** (`0x414edb`, loop `0x414c7d`): `for a in 0..W+H-2: for b in max(W-1-a, a-(W-1)) .. min(a+W-1, W+2H-3-a): next cell = tile (a,b)`.
  Checked: gives N = WH+(W-1)(H-1) on all 140 maps.
- **Tile -> world pixel** (`0x4154c8`): `wx = 32*(x-y) + OX`, `wy = 16*(x+y) + OY - 8*height(x,y)`; `height` = the cell's i16 at record +0 (0 if no cell).
  `OX = -32*(L-T)`, `OY = -16*(L+T)`, `(L,T,R,B)` = the four i32 at `map+0x30`,`+0x34`,`+0x38`,`+0x3C` (`0x419287`). Cell `(L,T)` (map01: (0,19), the first cell in the file) is world (0,0).
  **Height is applied** (-8 px per unit, to terrain parts and to sprites alike; terraces/cliffs only line up with it - H). Screen = world - scroll (`0x415528`).
  Parts: `x = wx + ox`, `y = wy + oy` (wy already has -8h). Ground diamond 64x32 centred on the anchor; (x+1,y) = (+32,+16) on screen, (x,y+1) = (-32,+16).
- **World size**: `Wpx = max(640, 32*((R-B)-(L-T)))`, `Hpx = max(480, 16*((R+B)-(L+T)))` (map01 1216x608; map16 1536x1856). Window is `640x480`.
- **Camera clamp** (`0x415395`): `scrollX = min(max(cx-320, 0), Wpx-640)`, `scrollY = min(max(cy-240, 0), Hpx-480)`, `(cx,cy)` = world centre wanted. Script op `0x0C`/`0x0D` centre on a tile via `0x4154c8`. Small maps are not centred. (H)
- The R/B rows are the visible limit, not a unit limit; cells beyond (bottom rows) are rim art, clipped (back-buffer chunks only cover `Wpx x Hpx`). Map16 has large empty top area inside the rect (void rows), expected.
- **Header `+0x10` (16 bytes) is not editor junk: it is the file name (kind 1, `map\<name>`) of an optional background picture** (98 of 140 maps). Header ints:
  `+0x20` = parallax divisor X, `+0x24` = divisor Y (0 = no scroll term), `+0x28/+0x2C` = bg anchor in tile units (x32, x16). Drawn first at
  `bgx = 32*h28 + 320 - (scrollX+320)/h20`, `bgy = 16*h2C + 240 - (scrollY+240)/h24` (`0x4195a2`); the map chunk surfaces use colour key 0 on top. (M)
- Cell record: byte+2 (`attr0`) != 0 => move cost 99 (water/rough); byte+3 (`attr1`) != 0 => "no entry": terrain treated as 0, and the cursor cannot select the cell (`0x415582` needs both == 0).
  byte+4 `terrain` (0..7) indexes table `0x44eb98` = `[0,10,15,20,40,15,20,10]` (defence/avoid-like, L) and RACE.DAT words at `+0x3E + 2*terrain` (per-terrain move cost, M; `0x4372f0`).
- Redraw order / depth sort (`0x4357ef`, `0x4157db`): sprites sorted by key `x+y` ascending (ties: priority word `+0x48`: shadow 2 < chest body 3 < body 4 < status overlay 5).
  For `t = a+b` ascending: draw parts with `flag==0` of all cells on diagonal t, then sprites with key t, then parts with `flag==1`.
  **Part `flag` = layer: 0 = behind units on the same diagonal, 1 = in front of them** (tree/cliff fronts). **Colour key of map sheets = palette index of the sheet's top-left pixel** (`0x418fd6` -> `0x40946a`;
  agrees with the old majority rule on 219/223 sheets incl. all FS1; the 4 FS2 mismatches unchecked). (H)

### Q2. Unit -> sprite file

- Path = `sprite\char_%02d%c.apd` (`0x435ee0`): number = **the unit's race index itself (STAGE word 1)**, not a RACE.DAT field. Letter (`0x4366a8`): `'a'` normally; `'v'` while game mode == 4 (event script running) for units with id != 10, id < 30 and race not in {66,71,72};
  script op `0x07` reloads with any letter. Disk names are upper case (`CHAR_00A.APD`): use case-insensitive lookup. Battle/field view = `a`. All 64 races used by FS1 STAGE files have `CHAR_nnA.APD`. (H)
- No sprite if race == 68 (`0x44`) or race > RACE count, or if state (word 8) == 10 and mode (word 9) != 7 (178 of 212 state-10 records = invisible placeholders). (H)
- Chest = race 69 -> `char_69a.apd` (`F.STAND` sparkle loop, `F.HIDE`). Stage-1 chest is state 0, mode 7 => STAND; state 10 + mode 7 => `HIDE`. Id 1000 is not special in the loader: an ordinary record (stage 1: race 51); ids >= 1000 only pick behaviour callbacks for script-spawned sprites (op `0x13`/`0x14`, name given in script, `sprite\<name>.apd`).
- Extra sprites per unit: shadow (`+0x74`) from `sprite\system.apd`, anim `SMALL/MIDDLE/LARGE/HUGE` + `.M` by RACE.DAT word `+0x38` (1,2,3,>=4; 0 = none; 62 of 73 races = 3); status overlays (`+0x78`) `DEAD/POISON/MUTE/SLEEP/CHARM` also from system.apd. (M)

### Q3. Facing and idle anim

- **STAGE word 3 is not a team: it is the facing code** (unit +6; `0x437477`, `0x412e9c`, `0x43738d`). `0` = +y (screen down-left): `F.` no flip; `1` = +x (down-right): `F.` + hflip;
  `2` = -x (up-left): `B.` + hflip; `3` = -y (up-right): `B.` no flip; `4` = no facing (behaves like `B.`, no flip). Visually verified: stage-1 party (2) faces the enemies (0/1). (H)
- Anim = prefix + state name. State (word 8): 0/6/7 -> `STAND`; 1,2,3,8,9 -> `DOWN_DAMAGE`; 4 -> `S/DAMAGE`; 5 -> `A/DAMAGE`; 10 -> `HIDE` (mode 7 only). STAND flags = run|loop (3) | `0x10` if flipped.
  Literal rule for a unit whose turn is done (`+0x5c` and `+0x60` both 1, which LoadStageUnits sets): mode 0 -> `COMPLETE` (static `P0`), else `STAND`; in script mode 4 named units show `SET`.
  Op `0x1D` ("myturn") clears the flags => `STAND`. **For M1 use `F./B.` + `STAND`.** (M-H)
- hflip = mirror about the anchor: dest x = `X - (ox+w)` (frame ox,w). Draw pos = tile-diamond centre incl. -8h; frame rect at `(X+ox, Y+oy-h2)`; feet land on the diamond (H).

### Q4. APD script

- **`Sn` = milliseconds** (`timeGetTime`; `0x4346e0`: advance when `now >= lastChange + entryDelay`). Default 200 if no `S`; `S` is sticky until the next `S`. (H)
- Compiler `0x42dd21`: tokens `Sn`, `Pa`, `Pa-b` (inclusive, up or down), `,`, `Mx,y`, `Nn`, `@name` (include another anim), modifiers `A(n)/B(n)/C/D`, `H/V` (blend/flip params in data; not needed for STAND).
  Every pattern index = an *entry* (pattern, delay = current S). `Mx,y` closes a *step* = entries since the previous `M`; an `M` with no new `P` repeats the previous step's entries; `Nn` pads a step to n entries by cycling.
- Runtime: within a step the sprite offset moves linearly, `off = committed + elapsed_in_step * (dx,dy)/(sum of entry delays)`; at step end `committed += (dx,dy)` (**M accumulates**, dx negated when hflipped).
  End of anim: loop flag => restart, offset reset to 0 (unless keep flag `0x40`); else stop on last pattern. (M-H)
- **Loops iff play-flag bit 2.** Flags: 1 run, 2 loop, `0x10` hflip, `0x20` vflip, `0x40` keep offset, `0x80` start stopped. Units pass 3 for STAND (script `*name` also loops). A 1-entry, `M0,0` anim is static.
- Typical STAND: `S200 / P16-18,17` = patterns 16,17,18,17 at 200 ms, looping. First pattern gets its full delay from the first tick.
- **Pattern header** (`0x431f66`): words 0 (h0) and 1 (h1) are read but ignored; **word 2 (h2) = vertical lift, draw y = pos.y - h2**; word 3 = count. File header +4 (declared size) is never read. Frame colour key = frame byte 1 (`0xFF` for 0DPA/1DPA). (H)
- Global `0x44e48c` != 0 freezes sprite animation (pause toggle, L).

### Q5. Misc

- Colour key: derived, top-left pixel. Part `flag`: layer. Depth: `x+y` (+priority). All see Q1. FS2 not checked.
