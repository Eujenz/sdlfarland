# Farland Saga 2 (時空道標) runtime: SYS table, FS2 ops, town hub

Recovered from `gamedata\FS2\FS.EXE` (all addresses are FS2). Implementation: `src/fs2.c`. Tags: **[H]** read from code
or data, **[M]** inferred from code shape, **[L]** guess. Companion docs: `docs/formats/event.md`, `docs/engine/system-ui.md` 6.

## 1. Interpreter frame [H]

- Step function `0x410960` reads `FF op`; a byte other than `0xFF` ends the step (script halts, `0x47020c := [0x4662ac]`).
  Op jump table `0x4130a4` (64 entries, ops > `0x3F` go to END `0x412ef2`). PC = `0x466304`, ReadInt = `0x4131cb` (int8 or
  `0x80` + int32), ReadUnit = `0x413225` (ReadInt; id `0x18` = global pointer `0x4810a4`, else FindUnit; unknown -> NULL, the
  handler skips). Script buffer = `0x466308` (`LocalFree`d by ops 36 / 3C and END).
- EQ flag = `0x466300`, LT flag = `0x465da0` (same as FS1).
- **Variables are `Flag[0..99]`, int16 at `0x481140`** (`VAR_*` `0x29-0x2C` print `Flag[%d] = %d`; `0x2D` clears 200 bytes).
  Index is a plain number (max used in data: 10). **Flag[0] is the episode number**: every event `begin` does
  `VAR_ADD 0 1` (event00: `VAR_SET 0 1`) then `SYS 6 0` (see below). The port keeps them in `Game.vars[26]`.
- RunEvent(ev, label) = `0x410460`: loads `event%02d.dat` (MakePath kind `0x12`), finds the label (case-insensitive, header
  walk), sets PC, saves the old mode word to `0x4662ac`, mode := 4. Returns 0 if the label or file is missing.
  It does **not** change the current episode number `0x46f184`. Op `0x24` / `FF` END: restore mode; (with registry
  `ForcedStage` / the "next event" flag `0x466310` it runs `begin` of episode+1); op `0x24` additionally calls `0x404334`(-1).
- Episode number `0x46f184` is changed by: `SYS 6 n` (`:= Flag[n]`), `SYS 20` (`:= 0`), loading a save (`0x444783`).

## 2. SYS (op 0) sub-commands

Dispatcher `0x41325f`, jump table **`0x414d66`, 57 entries (n = 1..57)**; n > 57 is ignored without reading arguments.
Shapes: `I` int, `U` unit id (int), `S` NUL string. Reading the real grammar parses **all 20 event files to the last
byte except event98** with 0 boundary mismatches (`tools/re` style check; 1535 SYS commands: counts in the last column).
`src/fs2.c: fs2_sys_shape()` holds the table.

**Op `0x21` RELOAD_SPRITE `U` in FS2 (`0x411390`)** differs from FS1: when the unit id is unknown it *creates* a script record (race 7, mode word 1, exp -100) and gives it the last loaded row (`0x466314` = the row of the last SET_VARIANT / op 13), then makes a fresh instance without animation (FS1 skips the op).

- EVENT00 uses it for the smoke / sword effect unit 100 (`SET_VARIANT 2 "c"; 21 100; TELEPORT 100 11 21; ... ANIM 100 "f.smoke"`: the `F.SMOKE` / `F.SWORD` anims live in Karen's `CHAR_01C`).
- Port: `OP_RELOAD_SPRITE` spawns a script sprite with `Game.last_sprite` (the FS2 commit after cac83ec).

| n | args | handler | behaviour | uses |
|---|---|---|---|---|
| 1 | - | 41329b | free every record of slots >= 10 whose mode word (`+0x12`) is 1: script sprites and the stage's mode-1 guests / NPCs (the first battle's guest, unit 11 race 62, is gone at the next hub; port fixed in the V1 FS2 pass); precedes `CLEAR_SCENE` | 71 |
| 2 | U I | 4132d7 | create a "LARGE.M" shadow sprite at +0x74 if there is none; I=0 frees +0x74 (a character's own ground shadow too) | 60 |
| 3 | U I | 41339c | acted `+0x60` := moved `+0x5c` := I, redraw; the unit is found in the table with or without a map (unused in the data; traced in the original (script injected from the town / a battle save, 2026-12-09); the port the same) | 0 |
| 4 | I I | 4133e7 | **town location enable: `[0x45fd40 + 4*a] := b`** | 197 |
| 5 | U | 413416 | solo scene: free sprites of the other party slots 0..9, refresh U | 102 |
| 6 | I | 4134f8 | **episode number `0x46f184` := Flag[I]** | 18 |
| 7 | I | 413518 | **`0x44602e`(`0x20`, `0xb0`, 60, speed I, flag I)**: shared-palette entries `0x20..0xd0` (map, objects, party characters, faces) to 60 % of the master | 41 |
| 8 | S | 41354b | **confirm box** (text, `+` prefix = narrow dialog 163, else 126, both 是/否); **EQ := answer != No** | 8 |
| 9 | I I | 413597 | **reward**: gold += a, wave `find`, message "獲得%dGold的報酬" (`0x45e52c`), then the **EXP split dialog 162** (`分配經驗值`, proc `0x414e4a`, see below) shares the pool b between the party records; afterwards every record with exp >= level * 100 levels up one level at a time, each level with its wave `levelup` and its own message "%s等級提升到%d" (`0x45e548`, 0x44690e(4, ..): it closes by itself after 4 s). A spell whose learn level equals the new level gets its own box right after that level's, with the same wave: "%s學會了%s" (`0x43f421` -> `0x460320`). The rows come from the unit table, map or not (event03 `morning` runs SYS 9 in the town with no map). Traced in the original: event03 morning, 卡羚 Lv3, 學會了溶解, 卡羚 Lv4, 艾魯 Lv3, 艾魯 Lv4, 4 s each; the port shows the same sequence. Fixed in the V1 FS2 fix pass (was: b to every unit) | 11 |
| 10 | I | 4136bd | **time of day** `0x43cec0`(I): 0 keep, 2 night (`0x45fd90`), 3 dark (`0x45fd98`), else day; resets the map animation clock | 32 |
| 11 | U | 4136d8 | sweat-drop effect sprite on the unit | 45 |
| 12 | - | 4137e6 | free every record of slots 10..49 with id 8, `0x18` or > `0x1e` unless it has hp and state 1 (`complete`, the boss `beat` hooks): the story enemies leave the field. Port: `fs2_sys` case 12 (was a no-op) | 43 |
| 13 | U I | 413854 | **dissolve out**: sprite and its shadow sprite (`+0x70` / `+0x74`) `0x43bc6b`(level target 8, step I ms, up); level 0..8 = 4x4 dither masks `0x45fac0` | 15 |
| 14 | U I | 4138d8 | **dissolve in**: level := 8 (`0x43bc13`) then `0x43bc6b`(target 0, step I ms, down) | 7 |
| 15 | U I | 41395c | **show/hide the unit's sprites** (I=0 hide); a state-9 unit is revived when shown | 123 |
| 16 | U | 413a17 | party slots 0..9 turn to face unit U | 67 |
| 17 | U | 413ac9 | knocked out: id := 8, hp 0, state 1, redraw (the `complete` SYS 12 then clears it) | 13 |
| 18 | I | 413b0f | per-unit state loop (I = flag) | 30 |
| 19 | - | 413bd3 | chapter clear (**event99 only, never run**): message "遊戲結束。謝謝您購買本遊戲" (`0x45e560`, click only), then `CompleteFlag` registry, `PostMessage(WM_DESTROY)` = the game exits, screen black (traced in the original (script injected from the town / a battle save, 2026-12-09); the port the same) | 3 |
| 20 | - | 413c25 | `0x408df0`(NULL, `0x10`, `0x10`) + (NULL, `0x90`, `0x40`) both speed 0: UI and face palettes back to the master; **`0x46f184` := 0**; ends a game over and the ending (event17 `comp_sornvice`): the per-frame tick `0x422926` opens LoadGame(-1) whenever the episode is 0 (cancel quits), so the following END goes to the title's load dialog. Port: SYS 20 sets `game_over`, so the next END goes to the title (V36: after the ending the port went back to the episode 17 town and the last battle could be fought again) | 4 |
| 21 | - | 413c5b | back buffer filled with colour 0 + flip (**event98 only, never run**): black until the next redraw (traced in the original (script injected from the town / a battle save, 2026-12-09); the port the same) | 1 |
| 22 | I | 413c78 | **`0x408df0`(white palette `0x481220`, `0xa`, `0xec`, speed I)**: every managed entry fades to white (`0x481620` = the black palette FADE_OUT uses) | 29 |
| 23 | I | 413caa | earthquake: `[0x46f1a4] := I`; every frame (0x4222b1) scrolls the map by x rand(I+1)-I/2, y rand(2I+1)-I inside the map and back after the frame; 0 stops | 10 |
| 24 | I | 413cc1 | screen filled with entry `0x10` (SetRect `640x480` + `0x408fd3`, flip), then `0x408df0`(NULL, `0x10`, `0x10`, speed I): only the UI palette comes back | 41 |
| 25 | I | 413d1f | `0x20..0xd0` R x1.2 (clamped), G / B x0.8 from the master, `0x10..0x20` and `0xd0..0xf0` rewritten from the master (one `0x408df0` call over `0x10..0xf0`, speed I) | 1 |
| 26 | U S | 413e23 | play named animation S on unit (`0x418f82`/`0x419377`); the effect engine takes the unit's facing (+6) from `0x419222`: facing 1 / 2 draw the anim mirrored (Karen in EVENT00 has facing 1: `F.EVENT04`, flip 1) the anim runs on an effect copy of the unit (`0x418721` / `0x418fdf` / `0x4183b7`): the unit record's own sx / sy stay (traced (352,240) for the whole anim), but the copy moves by the anim's M steps, so the kicked boy flies back about two tiles (owner, original); the copy's ground shadow goes with it along the 2:1 ground line of the M steps' dx (measured on the original: no shadow left at the kick spot, the landed shadow 10 px below the body's own offset); port: `APD_HFLIP` by facing, M steps applied (the earlier `APD_STILL` read the trace as "no movement"). Only use: EVENT00 | 1 |
| 27 | - | 413e8c | `timeGetTime` stamp `0x465e90` | 2 |
| 28 | I | 413e9c | wait until stamp + I s (the instruction re-runs until then) | 10 |
| 29 | I I | 413ee8 | **`0x44602e`(`0xd0`, `0x20`, pct b, speed a)**: generic-unit palette `0xd0..0xf0` (`SYS 29 0 100` reset, `29 16 60` dim) | 4 |
| 30 | I | 413f28 | screen filled with entry 0 + flip, `0x408df0`(NULL, `0x90`, `0x40`, speed I): only the `0x90..0xd0` palette (faces) comes back | 1 |
| 31 | U | 413f6f | unit effect (`0x43a283`) | 1 |
| 32 | - | 413fc6 | **EQ := battle phase `0x46f1d8` == 7** (enemy phase; the `battleNN` hooks run inside it) | 2 |
| 33 | U I | 413fd5 | unit effect (`0x43bbab`) | 4 |
| 34 | I | 414022 | **night lamp overlay enable `[0x45fd94] := I`** (Town14) | 3 |
| 35 | - | 41403d | long scripted effect (`0x43f208` loops) | 1 |
| 36 | U | 414194 | unit refresh | 3 |
| 37 | U I | 4141c9 | **give item I to unit U** (`0x43e6a1`(u, item, 1)); EQ := success; wave `find`, "%s獲得%s" (`0x45e59c`) else "無法再持有%s" (the original passes the unit name by mistake; the port shows the item name) | 2 |
| 38 | I | 41427e | **`0x44602e`(`0x20`, `0x70`, 0, speed I)**: the map palette `0x20..0x90` fades to black (characters / UI stay) | 1 |
| 39 | - | | unit/effect helper (one of those listed at 41-43) | |
| 40 | - | 4142f6 | every record of the whole unit table (map or not): HP := max, MP := max / 2, state := 0 unless 9, charge (+0x64) := 0. Traced in the original: event11 `outfield`@8953 run from the town (before LOAD_MAP) turns HP 5 / poisoned / charged into full HP, MP 27 -> 13 and 12 -> 6, state 0, charge 0; the port the same | 2 |
| 41-43 | -,-,U | | unit/effect helpers (`0x43b72c`, `0x43fe4b`, `0x43e311`) | |
| 44 | I | 4145c5 | gold += I, wave `myturn`, message "獲得%dGold" (`0x45e5c0`) | 1 |
| 45 | I | 414615 | `0x20..0xd0` dusk: B x0.6, G x0.8, R + B'/2 (clamped), rest from the master, `0x408df0` over `0x10..0xf0` at speed I | 4 |
| 46,47,48 | U | | unit effects (`0x413225` only) | 4, 1, 3 |
| 49 | I | 414864 | `0x20..0xd0` night: R/G x0.6, B x0.9, rest from the master, `0x408df0` over `0x10..0xf0` at speed I (from black this is the scene fade-in) | 11 |
| 50 | - | 414934 | generic units `0xd0..0xf0` night grade (R/G x0.6, B x0.9), speed 0 | 9 |
| 51 | **I** | 4149ea | **SaveGame(slot I)** (`0x444417`; event11 `SYS 51 30` = autosave slot 30) | 1 |
| 52 | I | 414a05 | **`Flag[I] := time of day`** (`0x43cec0`(0): 1 day, 2 night, 3 dark) | 1 |
| 53, 54 | - | 414a2b, 414b1c | **magic flash**: `0x20..0x90` half way to white ((c + 255) / 2), `0x10..0x20` / `0x90..0xd0` (and for 53 also `0xd0..0xf0`) to 40 %, all speed 0 (the next FADE_IN eases back) | 4, 7 |
| 55 | - | 414bf8 | registry `main/CompleteFlag := 1` (unlocks the BGM chooser, see below) | 1 |
| 56, 57 | - | 414c11, 414cbc | unit-sprite effects (`0x43b7ad`) | 7, 7 |

Notes:

- The exact table differs from FS1's (FS1 4 = `-`, FS2 4 = `I I`; FS1 15 = solo scene, FS2 5; FS1 5 = speed, FS2 13/14).
- **`SYS 0x63` (99) is only in `event98.dat`**, an unreferenced leftover (FS1-style commands, `STAFF_ROLL`, `town00`
  text pages). The engine ignores n > 57 without arguments, then reads a `non-0xFF` byte and halts: dead data, never run.
- **script.c decode check** (`farland <FS2> --fs2 --decode-all 2`): instruction counts of all 20 files equal the exact
  grammar (514, 1394, 2225, ... = byte-for-byte same boundaries; only the 2 known `garbage` nodes). One real decode
  error: **sub `0x33` (51) is `I`, script.c treats it as a string** (its `boundary()` clamps, so no desync; the integer is
  lost, one use in event17). `SYS 26` is `U S` as script.c assumes. Fix: replace the FS2 branch by
  `fs2_sys_shape(sub)` (exact), keep the heuristic only for n > 57.

## 3. FS2-only opcodes [H]

| op | handler | args | behaviour |
|---|---|---|---|
| `0x36` | 412aa4 | - | **town-map mode**: free script buffer, mode word `0x47020c` := 9, repaint town (`0x43cf45`(1)); script resumes only via a location click |
| `0x37` / `0x38` / `0x39` / `0x3A` | 412b1d / 412b8d / 412bff / 412c6f | I idx, I bit | `Flag[idx]` set bit / clear bit / toggle bit / **test bit -> EQ**; 38 / 39 traced in the original (script injected from the town / a battle save, 2026-12-09); the port the same; (data uses 37 and 3A only, idx 3 and 4, bits 0..6) |
| `0x3B` | 412ced | S title, I show | copy title to `0x481100` (`Episode:%s` debug print); I != 0 -> `0x416ff9` draws "第%d天%s " (day `0x46f184`, "(Judgement Day)" for 17; 48 px at (64,120)) and "「%s」 " (60 px, centred), italic with the style-1 outline |
| `0x3C` | 412dd2 | I ev, S label | free script buffer, **RunEvent(ev, label)** (episode number unchanged) |
| `0x3D` | 412d5e | S | speaker name -> `0x465e48`; SAY draws it when the portrait id is **14** (ids 1..29 use the table `0x45fb0c`, >= 30 the unit name) |
| `0x3E` | 412d91 | S | objective text -> `0x4810c0`, shown by `0x44690e`(0, text): centred framed message, closes on click (arg 0) |
| `0x3F` | 412e2a | U | like WAIT_UNIT: while the unit's sprite is busy rewind PC by 2 (yield), then refresh it |

Name table `0x45fb0c` = FS2 speaker names (face id index), read at runtime by `fs2_speaker_name()`.

## 4. Town hub [H]

Flow in `event00`: `town:` = `SYS 1; SYS 52 1; VAR_CMP 1 2/3` choose `day:` / `night:` / `dark:`, each = `CLEAR_SCENE;
PICTURE "Town00"/"Town10"/"Town20" 8; WAIT_FX; PICTURE_END; OP36`. The picture is only the transition; the town mode
loads its own images.

**PICTURE_END (op `0x33`, `0x4129fd`)** calls `0x43ff90(1)`: the body and shadow sprite of **every** unit (`+0x70`, `+0x74`) are shown again, so a unit hidden by `SYS 15 U 0` reappears at the next PICTURE_END (EVENT01 `gohome`: unit 14 hidden by `SYS 15 14 0` at pc 5491 is visible after the `vis00a` picture; the later `SYS 15 2 0` hides unit 2 again).

- `STAFF_ROLL` (`0x34`) is the `0x43ff90(0)` counterpart (hide all).
- PICTURE (`0x32`) does not touch the sprites.
- Fixed in 3c0f164 (V1 item 5).

- Phase `p` = day 0, night 10 (`SYS 10 2`), dark 20 (`SYS 10 3`). Images `Town<p+0..3>` (+`Town14` when night and
  `SYS 34` set): `+0` `640x480` background; `+1` water, 5 frames (2 cols x 3 rows of 112x64) at (528,0); `+2` ship, 5
  frames (2x3 of 288x160) at (352,320); `+3` `640x480` **name balloons** (white = colour key); night `Town14` lamps, 6
  frames (3x2 of 128x128) at (496,160). Colour key of overlays = pixel (0,8) (`0x409714`).
- Animation clock (`0x43d9ef`): every >= 50 ms `a = (a+1)%15`, `b = (b+1)%30` (b skips 2 and 4). Water/ship frame =
  `a/3`; lamp frame = `b < 11 ? 5 - |b-5| : 0`.
- **15 hotspots**, table `0x45fda0`, stride `0x28`: `RECT hit` (left, top, right, bottom), `RECT balloon` (the same
  rectangle in `Town+3`: copied to the same screen position), `char* label` (event label), `char* name` (Big5).
  Index = `SYS 4` n (table in `docs/engine/system-ui.md` 6.2, all names confirmed). Only the first 8 ints matter.

| n | label | hit rect (l,t,r,b) | balloon rect |
|---|---|---|---|
| 0 | outfield | 572,0,639,70 | 532,40,606,74 |
| 1 | inn | 434,186,480,212 | 468,168,514,204 |
| 2 | guild | 284,208,310,238 | 296,178,354,214 |
| 3 | weapon | 148,240,170,260 | 156,218,218,254 |
| 4 | store | 284,434,308,462 | 298,410,358,444 |
| 5 | church | 402,90,420,112 | 410,66,456,102 |
| 6 | cemetery | 446,0,534,68 | 488,0,532,34 |
| 7 | harbor | 512,350,578,378 | 542,328,582,362 |
| 8 | cafe | 22,322,122,366 | 66,304,212,340 |
| 9 | macdogal | 120,26,232,96 | 168,24,262,58 |
| 10 | smith | 16,252,34,270 | 26,226,86,260 |
| 11 | depot | 398,288,440,324 | 420,280,466,314 |
| 12 | lighthouse | 558,288,578,310 | 570,262,616,296 |
| 13 | farm | 364,138,452,192 | 406,130,448,164 |
| 14 | backdoor | 228,190,260,222 | 248,166,294,202 |

- Mouse move (`0x43d512`): scan hotspots in order; the first with `PtInRect` and enabled (`[0x45fd40+4n]`) gets cursor `0xa1`
  (hand) and its balloon; other enabled spots show a balloon only when the "all names" toggle `0x45fcec` is on.
- Left click (`0x43d600`): hovered spot -> `WM_COMMAND n`; empty ground -> toggle "all names" (`0x9c63`). Right click:
  popup menu `0x67` (location list). Menu items: roster, options, `find` (quick save, `0x9c5d`), whole map.
- `WM_COMMAND n < 16` (`0x43d7fa`): clear hover, free the images, mode word := 1, then
  **`RunEvent(episode, label)`; if it fails `RunEvent(0, label)`** where episode = `0x46f184` (= Flag[0]).
  Event 0 defines the generic hub labels (`inn weapon store church guild ...`, `town`, `show_weapon`, `weapon_buy`,
  `store_buy`); episode events override `inn`/`guild`/`outfield` etc.
- Story gating is all in the scripts: `SYS 4 n 1` enables a location, `Flag[2]` is the phase inside an episode
  (event01: guild welcome -> work -> `SYS 4 0 1` outfield -> battle -> `complete` -> night -> inn `goodnight` ->
  `SYS 8` yes -> `FS2_3C 2 "begin"`).

## 5. Port implementation (`src/fs2.c`)

- `fs2_town_active()` is true for the town map **and** the small modal screens (confirm, message, episode title), so
  `main.c` / `game.c` already route input, update and draw to the hooks; the script is paused with
  `g->wait = WAIT_UI`.
- Implemented SYS: every sub 1..55 (see the table and section 2b); 56 / 57 are internal (below). Ops 36, 37, 3A, 3B,
  3C, 3D, 3E, 3F implemented.
  Op `0x31` (shop) is handled by `game.c`.
- Episode number for the hub = `g->vars[0]`.
- **Save / load (FS2 layout, `src/save.c`)**: SaveGame `0x444417` / LoadGame `0x4445e2` write header `0x1d4` = `+0` size,
  `+4` episode (`0x46f184`), `+6` Episode title string (`0x481100`, `0x20`), `+0x26` i16 stage `0x45e6d4` (battle stage in
  progress, **-1 in the town hub**), `+0x28` Flag[] as i16 (`0x481140`; the exe copies 100 entries = `0xc8` bytes both ways, but the field holds 25 before the SYSTEMTIME, so after a load Flag[25..] hold the time, BGM, gold and stock bytes (traced: Flag[25] = the save year 2026). The data reads Flag[0..10] only, so the port keeps 25 and leaves the rest 0), `+0x5a` SYSTEMTIME, `+0x6a` BGM,
  `+0x6c` gold, `+0x70` inventory (`0x4752c0`, `0x144`), `+0x1b4` string (`0x4810c0`); then 50 x `0x7c` units (`0x477360`) and the
  **town block** `0x45fce8` (size dword `0xb4`; `+4` all-names toggle `0x45fcec`, `+0x58` the 16 SYS 4 enable dwords
  `0x45fd40`, `+0xa8` night `0x45fd90`, `+0xac` lamp `0x45fd94`, `+0xb0` dark `0x45fd98`). Load runs `RunEvent(stage < 0 ? 0 :
  episode, "restart")` (`0x444809..0x444826`): EVENT00 `restart` = FADE_OUT, goto `town` -> op 36 hub. The port keeps the
  battle turn in the first two bytes of the (unused) inventory tail `+0x1b0`, since the original header has no turn;
  files with the old `0x194` header (FS1 layout, older port builds) still load as battle saves.
- **Right-click popup** (`0x43d8bb`): menu resource `0x67` sub-menu 6 (the town name popup) = `移動(&M)` > list of the
  enabled locations (id = location index, text = name `0x45fdc4`), `顯示可去的場所` (`0x9c63`, all-names toggle), `人物一覽
  F2` (`0x9c4a`, roster), `全畫面顯示 F4` (`0x9c43`), `系統` > `讀取 F1` (`0x9c5c`: LoadGame(-1)), `儲存 F5` (`0x9c5d`: town block
  size := `0xb4`, SaveGame(-1), then wave `find` + "已儲存"), `環境設定 F11` (`0x9c4c`, dialog `0x6d`), `結束遊戲`
  (`0x9c44`). Choosing a location posts WM_COMMAND n like a left click. Drawn by the shared Win95 popup of bui.c (same widget as the battle menu: 18 px rows, bevel, keyboard); uiflow `TOWN-menu-*` compares it with the exe resource.
- **Test-only autoplay** (`--autoplay`): the town picks a location itself after 0.9 s: among enabled locations whose
  label is defined by the episode's event file (else by event 0), least clicked first, lowest index on ties (outfield
  is index 0 so the story battle runs first once enabled). SYS 8 answers yes, messages auto-close after 1.2 s, episode
  title after 1.5 s. Battles need `--autobattle`.
- Test aids (env): `FS2_TEST_SAVE=N` saves slot N once in the hub (`FS2_TEST_CLICKS=k` waits for k location visits,
  `FS2_TEST_QUIT=1` exits afterwards); `FS2_TEST_MENU=1|2` opens the right-click popup with the move / system submenu and
  prints the party units and town state; `FS2_SHOW_NAMES=1` shows all name balloons from the start (screenshots).
- Tested (build_fs2, `--event 0 --autoplay --autobattle`, 570 s): opening, hub, inn/guild scenes, job accepted,
  outfield battle won (8 turns), `complete` scene reached. Events 1-3 started directly reach the hub within 75 s.
  (Started directly, Flag[0] is 0, so the hub falls back to event 0's labels.)
- **Menu actions checked headless** (`FS2_TEST_SEQ`, see below; `--event 1 --autoplay --autobattle`, hub reached in
  well under a minute): popup items via real mouse events (names toggle, roster, full screen, load, save, options,
  quit) and the hotkeys F1 / F2 / F4 / F5 / F11. Save from F5 and from the popup writes SAVE%02d.DAT (6848 bytes =
  `0x1d4` + 50 x `0x7c` + `0xb4`), load restores the hub state (all-names toggle round-trips 1 -> 0 -> load -> 1), roster
  and options open and close, quit exits with code 0.
- **`0x9c43` "全畫面顯示 F4" is the full-screen / window toggle, not a map toggle** (FS.EXE `0x42a404`: in modes 1 and 9
  it calls `0x429fed`(!fullscreen, size flag); `0x9c4b` toggles the 2x window size). The port already does this in
  `main.c` (F4 -> `video_set_fullscreen`), so nothing was missing.
- **Slot-list line format (dialog proc `0x443b9f`), corrected**: per row the left text at x=8 and the date at x=`0x160`
  (`%2d/%2d %2d:%02d` = month, day, hour, minute from SYSTEMTIME `+0x5c`/`+0x60`/`+0x62`/`+0x64`). Left text: empty
  `"%2d:" + 20 spaces + 未登錄`; battle (header `+0x26` >= 0) `%2d: 第%2d天   Turn%-3d %s` (slot, episode +4, turn+1
  capped 999, title +6); town (`+0x26` < 0) `%2d: 第%2d天日奧德蘭克達   %s` (slot, episode, title). Header `+0x26` is the
  **battle turn counter `0x45e6d4`** (0 at battle start `0x4121fb`, +1 each player turn `0x422ad7` which also autosaves to
  slot 31; battle start autosaves slot 30), -1 in the hub; it is not a stage number (the port wrote event_no before).
  `save_slot_info` now builds these lines; FS2 lines contain a TAB between left text and date, split by `ui.c`.
  Slots: load list 32, save list 30.
- **Title**: the FS2 title is the same shape as FS1: `TITLE.BMP` (`0x429962`) then LoadGame(-1) with the slot dialog
  (cancel quits, "new game" = -2: zero the town block, gold 200, `RunEvent(0, "begin")`). The port's title already
  does this; the missing piece was the town block reset on new game (`fs2_new_game`). The `ForcedStage` /
  `ForcedStage` registry value is a debug path, not ported; `CompleteFlag` + Shift (episode chooser) is, see SYS 55.
- **Speaker names** (op 3D, `fs2_speaker_name`, `game.c say_op`) are implemented (face 14 = name from op 3D, 1..29 = table
  `0x45fb0c`, >= 30 = unit name).
- Test aid `FS2_TEST_SEQ=tok,tok,...` (one token per 700 ms, starts when the hub is up, suppresses the autoplay
  location pick): `F1 F2 F4 F5 F11 ESC RET UP DOWN` key presses, `rc` right click, `mi:<load|save|roster|full|names|opt|quit|gotoN>`
  click that popup item (opens the popup / submenu), `lc:X:Y` left click (press and release), `shot:PATH` save the frame as BMP,
  `dump` print hub state, `w` wait 3 s. Once started the sequence runs on through scenes and shops (`RET` closes messages).
- **Visual SYS effects** (`src/palfx.c`, `fs2.c`, `field.c`, `map.c`, `apd.c`, `game.c`). FS2 is range-exact now. The original
  draws into one 8-bit screen with one 256-entry hardware palette; every image relocates its palette into a range
  (`0x445ee2`: indices [`0xa`, `0xa`+n) move to base+) and every fade / grade is a per-entry palette operation:
  `0x408df0(pal, start, count, speed, flag)` (from := previous target, target := pal or the master `0x462e28`, speed 0 =
  immediate and ends any running fade, else level `L = min(128, elapsed / speed)` (one step per `speed` ms, a fade is
  `128 * speed` ms) and `entry = from + (target - from) * L / 128` truncating; at L = 128 target is copied to from)
  and `0x44602e(start, count, pct, speed, flag)` (master entries x pct / 100). The port keeps the original's integer
  arithmetic in `palfx.c` (per-entry from / target ops, one global fade clock, the same quirks: a speed-0 call ends
  running fades) and grades **each image through the index it would have had in the shared palette** (`PalSpec`):
  - ranges (from the loaders `0x445ee2` / `0x40886e`): **`0x20..0x90` map sheets** (`St*.bmp`, `MAP/*`), objects (sprite ids
    1000..3999, `0x417213`), Town images; **`0x90..0xd0` party / battle characters** (CHAR sprites, ids < 1000, `0x4171f9`),
    dialogue **faces**; **`0xd0..0xf0` generic units** (ids >= 4000, `0x4171cc`); **`0x10..0x20` UI** (window frames, text:
    colours 16 / 26 / 30); SYSTEM.BMP spans `0x90` / `0x10` / `0xd0`; the PICTURE op (`0x41292a`) relocates the picture to
    `0x20..0xf0`. Indices outside the relocated range keep their number (0..9 and >= `0xf6` are the fixed system colours and
    never fade; map-sheet pixels with such indices stay lit, as in the original).
  - implementation: Map sheets, APD sheets, the PICTURE image and the two dialogue faces keep their 8-bit source; the
    palette of the source is recomputed per entry (`palsurf_apply`) and the ARGB copy re-baked only when it changed.
    Units are graded per class at draw time, the UI layer (`0x10..0x20`) through a LUT; faces are separate layers (not
    baked into the UI surface). FS1 never uses any of this (`palfx_on` is set only for FS2).
  - FADE_IN / FADE_OUT / PICTURE are the same machine (`0x40a53f`: master / black over `0xa..0xf5` at speed v), so a fade
    from a graded state ends at the master (grades drop on FADE_IN) and SYS 49 / 25 / 45 called on a black screen are the
    scene's fade-in. FACE_TOP / FACE_BOTTOM restore `0xd0..0xe0` / `0xe0..0xf0` (and `0x90..0xd0` while a picture is shown) at
    speed 0 (`0x410cd7..0x410d02`), which also finishes a running fade, like the original.
  - (The palette helper the task notes call `0x43de63` is the middle of a function; the scaling helper is `0x44602e`, the fader `0x408df0` / pump `0x408bc1`.)
  - 22 = **fade to white** (the white palette `0x481220` is not a saved palette); 24 / 30 / 21 = flat fill with the palette
    entry's current colour (`g->blank`, entry `0x10` = grey 16, entry 0 = black) which the next LOAD_MAP / FADE_IN / PICTURE
    replaces; the dialogue UI only fades in with `0x10..0x20` (24) or the faces with `0x90..0xd0` (30) because nothing else
    is restored. 53 / 54 are the flash above; 49 grades the map (`0x20..0xd0`) at speed I and rewrites `0x10..0x20` /
    `0xd0..0xf0` from the master in the same call, 50 then grades the generic units at once.
  - 13 / 14 dissolve: sprite level 0..8 (`Unit.fx_*`), one level per I ms (I = 0: one per frame), the 8 dither masks
    are the 4x4 words at `0x45fac0` (bit set = pixel not drawn, mask index col + 4 row from the frame's top-left, `0x40b618` /
    `0x40c92a`); level 8 draws nothing (also the shadow).
  - 2 = SYSTEM.APD `LARGE.M` ground shadow on non-`is_char` sprites; 11 = `F.SWEAT`/`B.SWEAT` (by facing) played once;
    26 = play the named anim once.
  - Second pass (all from the handler asm; sprite struct `0x60` at [`0x4711bc`], unit struct `0x7c` at `0x477360`):
    **17** hp := 0, state := 1, redraw (DOWN pose); **43** same + mp := 0; **36** state := 8, redraw; **18** = SYS 15 on
    every unit (hide/show all, state 9 revived); **20** = UI palette to black + episode := 0 (port: grades reset);
    **31** sprite base y -= `0x20` (hit mark lifted one tile, `Unit.dy`); **33** sprite sort key `+0x48` := I ? 5 : 1
    (priority: sorted before the y order; `Unit.zprio`, drawn behind / in front of every unit); **35** EQ := unit 1 or
    unit 2 has state not in {1,3,4,5,8,9} (EVENT02 `beat02` -> `gameover`); **39** shadow sprite (`+0x74`) of every unit
    hidden (`no_shadow`, EVENT10 sauna); **40** every unit hp := max, mp := max/2, state 0 unless 9; **41** generic
    unit (id `0x18`) copies race/state/stats of the acting party unit (`g->battle.act.u`), **42** generic unit race := 64
    (EVENT11 mimic boss); **46** EQ := acting unit == U (else generic unit hp 1 / state 0); **47** EQ := U not state 1 and
    not mode 7; **48** hp := max, state 0.
    **56/57 are internal**: they clear (bits 0 and 7) / set bit 0 of sprite flags `+0x57` for every live unit, and that bit
    only gates the sprite state machine `0x43c144` (state/anim changes are refused while clear, so the level-up scene
    animation is not overridden by idle). No visible effect; the port's script ANIM already wins, so nothing is done.
    19 / 21 are in event98 only (never reached); 27 / 28 = the timed wait; 32 = enemy-phase test; 51 = save; 55 = CompleteFlag.
    **CompleteFlag** (`0x43d968` / `0x41fe6b` / `0x4298d1`): the registry value shows a "select BGM" item in the right-click popup
    and lets Shift at start open an episode chooser. Port: the flag is the file `SAVE/COMPLETE.FLG`; both dialogs are
    `ui.c` list screens (`ui_list_open`, same look / keys / mouse as the slot list):
    - **select BGM** (item command `0x6b`, dialog `0xa0`, proc `0x41d03c`): list box `0x44d` of the 25 names `0x45e8a8`; the
      initial selection is the current BGM (`0x45e6d8` = `g->bgm`, nothing selected when -1); each selection change plays
      that track at once and stores it as the current BGM (`0x41d206`, so it is what the next save writes at `+0x6a`); OK
      keeps it, Cancel / Esc restores the BGM that was playing when the dialog opened.
    - **episode chooser** (`0x4298e7`: `GetAsyncKeyState(VK_SHIFT)` once at start, after the `0x9c` colour-depth dialog, only when
      CompleteFlag is set; dialog `0x7c`, proc `0x4291e2`): list box `0x41b` of the 17 titles `0x45f1ac` (`NN:title`), item 0
      selected; OK / double click returns NN (first two characters), Cancel returns 0, closing the window quits. NN > 0
      sets `0x46f184` (the same variable as the `ForcedStage` registry value) and the title / load dialog is skipped:
      `0x429a37` runs `RunEvent(NN, "fraud")` = label `fraud` of EVENT<NN> (FADE_OUT, load map / units of that episode,
      Flag[0] := NN-1, town location 1 enabled, `GOTO begin`, whose `Flag[0] += 1` gives NN). Cancel continues to the
      normal title. Initial gold is 200 (static data `0x46018c`). Port: `game_start_episode` (= `game_new` with
      `fraud`), Shift sampled at launch in `main.c` (test aid `FS2_TEST_SHIFT=1`, `FS2_TEST_EP=N` picks entry N after
      1.5 s; `FS2_TEST_SEQ` token `mi:bgm` clicks the popup item).
  - Entering the town and starting a battle reset the palette state (the Town / battle images carry their own palette).
  - Seen running (autoplay with `--ffwd N` = fast-forward while pc < N, `FS2_TRACE_SYS=1` prints each SYS with its ms,
    `FS2_TRACE_PAL=1` each palette call, `FS2_SHOT_FROM=ms` skips earlier `--shots` frames): 49 / 50 (EVENT13 complete: the
    lighthouse scene fades in graded), 53 (EVENT16 begin: the map washes to half white, units and UI at 40 %, then
    FADE_IN 4 eases back), 22 (EVENT15 begin: white-out), 25 (EVENT07 roof_fall: warm fade-in from black), 7 (EVENT01
    gohome), 45 (EVENT12 church_day), 38 (EVENT10 details), 14 (EVENT17 begin: dithered fade-in). Screenshots: `out/fx_shots2/`.
    The battle overlays are now the original's: the tile highlights and the cursor are SYSTEM.APD stipple patterns whose
    colours are palette entries `0x5a..0x69` (dest `0xd0..0xdf`) rotated by the engine, and the facing phase dims the map range
    to 80 % (docs/engine/battle.md "Battle overlays and battle palette"). The palette state is still reset to the master at battle
    start (the map load calls `0x408df0` with speed 0, `0x4299f0` / `0x4280fd`). Nothing is approximate any more except: the
    sprites of ids >= 4000 / the faces share the character range assumption from the loaders listed above, and the map
    weather is ported (docs/engine/battle.md "Map weather"): the FS2 storm sky + lightning flash of maps 35 36 37 78; FS1 has snow / rain.

## 7. V1 FS2 fix pass: reward EXP split, scroll, state-9 records

- **SYS 9 EXP split dialog** (resource 162 `分配經驗值`, DLGTEMPLATEEX 246 x 195 DLU, caller `0x413597`, proc `0x414e4a`): the rows are the leading
  used unit records of the table (at most 7, up to the first record with id 0), each with a bar (`Bar1..7`, exp + allocation against
  scale = max(exp + pool)), a label `%5d(+%d)` and the pool line `經驗值    %d`; buttons `均衡分配(B)` (`0x455`), `公平分配(E)` (`0x454`), `決定`
  (IDOK) and bars that can be dragged (WM_MOUSEMOVE with the left button: the row takes / gives one point at a time from / to the others).
  **The dialog presses 均衡分配 itself right after it opens (`0x4150b1`), so Enter alone takes the balanced split.** 均衡: sort the rows by ascending EXP,
  then for k = 1.. raise the lowest k rows by min(rest / k, exp[k] - exp[k-1]) (leftover < k goes +1 to the lowest), and when everybody is level
  share the rest evenly (remainder +1 from the lowest). 公平: pool / n each, remainder +1 from the first row. 決定 adds the allocations; then
  every record with exp >= level * 100 gains levels (message per record). Port: `fs2.c` `M_EXP` (mouse + keys B / E / Enter, drawn with the port's
  window style, no portraits); **autoplay / turbo take the default = the balanced split**, which is also what a player who just presses 決定 gets. `--autobattle` (the soak harness, which cannot play tactically) keeps the earlier behaviour on purpose: every record gets the whole pool, so the 60-minute chains
  keep a party that can win (with the balanced split the event 11 chain stalemates in the event 12 boss fight: weaker party, boss heals, required killer unit 11 never arrives).
- **LOAD_MAP** (`0x41b97b`) stores 0 in both scroll words (`0x41bbee`): scenes that do not say SCROLL_TILE / SCROLL_UNIT / CAM_PAN show the map
  from 0,0. The port used to keep the previous scene's scroll (V1 FS2 C2: events 3, 4, 5, 9, 17).
- **State 9** records (an away party member, a reinforcement not revealed yet) get no sprite row loaded in the exe (the traces show `sprite none`,
  `vis 0`); the port keeps them hidden (`unit_absent`, field.c) until SYS 15 / 18 / 46 / 48 revive them (V1 FS2 C6).
- Hub saves carry the previous battle's turn counter; the next battle starts at 0 (`game_load`, V1 FS2 C3).
