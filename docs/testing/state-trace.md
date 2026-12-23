# Game-state traces: original vs port (tools/origtrace, `farland --trace`)

Goal: compare the ORIGINAL game with the port by *state* (units, positions, facing, animation, dialogue, BGM, battle phase)
instead of screenshots. Both sides write the same JSONL schema; `tools/origtrace/diff.py` aligns them by scene, not by time.

## 1. Pipeline

```bash
original: tools/origtrace/run_orig.py  -> instance (fresh c.img copy, own conf, hidden desktop) -> boot Win95 (~60 s)
          -> launch game, load slot / new game -> GuestMem (page table found by content) -> Reader.sample() @30 Hz
          -> Sampler (JSONL, only on change) ; Driver presses Enter / keys through PostMessage
port:     farland <dir> --event N --play --autoplay --turbo --trace out.jsonl   (src/trace.c)
compare:  python tools/origtrace/diff.py orig.jsonl port.jsonl [--pat] [--all]
```

Files: `hd.py` (hidden desktop + key driver), `guestmem.py` (guest RAM + VA translation, write for speed-ups),
`inst.py` (instance manager), `origstate.py` (the reader = addresses below, `A1` / `A2` tables), `apdnames.py` (APD anim
names), `sampler.py`, `run_orig.py` (driver), `serve.py` (boot an instance and leave it running for probes), `diff.py`,
`a2_match.py` (derive FS2 addresses from FS1 ones), `dosbox_base.conf`.  Python 3.12, stdlib + ctypes only.

FS2: `run_orig.py --game 2 --new --settle 2 --until battle --out o.jsonl` (desktop icon 4, new game, first battle);
`--game 2 --save SAVE30.DAT --slot 30` injects a save into `c:\tgl\fs2\save` (the same autoexec copy as FS1).  Options:
`--fast-text` holds Ctrl while a script runs (section 5), `--skip-waits` zeroes the script WAIT deadline (FS2 also the
SYS 28 stamp `0x465e90`), `--adv MS` (dialogue dwell before the Enter press).

### Instance rules (hard-won)

- One **fresh** copy of `Win95 on DOSBox\DOSBox\c.img` per instance under `out/origtrace/instN/` (a killed instance leaves
  Win95 "not properly shut down" and ScanDisk prompts); it is deleted when the instance stops. Max 4 instances.
- Desktop name `ot_iN` (CreateDesktop); `Desktop.attach` refuses desktops not starting with `ot_`. Keys are PostMessage'd
  WM_KEYDOWN/UP; the real keyboard and mouse are never touched. Mouse input does not reach the guest (system-ui.md 11).
- Saves are injected before boot: the conf autoexec does `mount e <dir>`, `copy e:\SAVExx.DAT c:\tgl\fs\save\` (FS2:
  `c:\tgl\fs2\save`), `mount -u e`, then `boot -l c`. The save list row n+1 == file `SAVEnn.DAT` (slot 30 = row 31).
- Guest memory: the DOSBox process has one committed region >= 64 MB = guest physical RAM (base + `0x20`). FS.EXE .text pages
  are found by content (6-8 pages), the 4 KB page whose PTE (index `(va>>12)&0x3ff`) points at them is the page table of
  `0x400000..0x7fffff`, the page whose PDE[1] points at that table is the page directory (translates heap buffers). `locate()`
  takes ~1 s and must be redone after every game launch. A torn read during a map/mode switch shows mode 0 / event 0;
  `Reader.sample()` retries and the Sampler skips the poll.

### Faster comparison runs

- Port side: add `--nodraw` (identical trace, no rendering); `v1run.py` / `multi.py` do.
- Original side: `tools/origtrace/multi.py --events 30,31,32` boots Win95 ONCE (~92 s), injects every event's save as slot 1..30
  and reloads the next one with F1 + the load dialog after each segment.  Measured 2026-12-02: one `v1run.py 31` = 144 s end to end;
  `multi.py` 3 segments = 217 s (92 s boot + 3 x ~42 s), i.e. ~42 s per extra segment instead of ~144 s (3.4x).  The segment itself is
  paced by the original's real-time game loop, so that is the floor.  Battle-start arcs only (`until turn+1`).

## 2. Schema (one JSON object per line; keys absent when not applicable)

| key | meaning | original source (FS1 VA) | port source |
|---|---|---|---|
| `t` | ms since the sampler / run loop start (original: host wall clock; port: virtual or real game clock) | host | `now - t0` |
| `game` | 1 / 2 | | `g->game` |
| `mode` | `script`, `battle`, `scene` (credits / op `0x34`), `ui` (modal screen), `other` | u16 `0x45de6c`: 4 script, 1/2/3 battle, 8 scene | `g->scene`, `g->ui_screen`, `g->mode` |
| `mode_raw` | raw mode word (original only) | `0x45de6c` | - |
| `ev` | current EVENT number | u16 `0x45cf8c` | `event_no` |
| `turn` | battle turn counter **as stored in the exe: 0 during the first player phase** | u16 `0x45cf90` | `battle.turn - 1` |
| `ui` | battle UI state: 0 idle, 1 move/attack, 2 facing, 3 spell/item target, 5 resolving, 6 busy, 7 enemy phase | u16 `0x45cfdc` | `battle.state` mapped (`ui_state`) |
| `phase` | `player` / `act` / `enemy` / `busy` | from `ui` | from `battle.state` |
| `active` | enemy phase: acting slot (original: raw iterator pointer-like value, port: slot) | i32 `0x453df0` | `battle.enemy_slot` |
| `pc` | script offset in the EVENT file of the **next op to run** (a click wait has already stepped past its op) | u32 `0x4542e8` - u32 `0x4542ec` | `insts[g->pc].offset` |
| `op` | opcode at `pc` (`FF op`) | byte at pc+1 | `insts[g->pc].op` |
| `label` | label with the greatest offset <= pc | label table at the buffer base (`name\0 u32`, ends at `0xFF`) | script labels |
| `say` | text of the dialogue page waiting for its click (lines joined by `\n`, raw Big5 bytes as latin-1 code points) | the SAY ops (`FF 06 text\0`) that end right before `FF 18 n` (HOURGLASS = the click wait) at pc | `last_say` while `WAIT_CLICK` after SAY+HOURGLASS |
| `face`, `box` | id of the last FACE op, `top`/`bottom` | i32 `0x453e74`, i32 `0x454298` | `cur_face`, `cur_top` |
| `vars` | script variables a..z | 26 x i16 `0x46d240` | `vars` |
| `bgm`, `gold` | BGM number, gold | i16 `0x44d4f0`, i32 `0x44eb94` | `bgm`, `gold` |
| `cam` | camera scroll px | i32 `0x45ccb0`, `0x45ccb4` | `field.scroll_x/y` |
| `map` | map number | i32 `0x45cfb8` | `field.map_no` |
| `fade`, `palser` | (port only) brightness 0..256 and palette serial | - | `g->brightness`, `palfx_serial()` |
| `ep` | (original FS2 only) episode number = Flag[0] | u16 `0x46f184` | - |
| `evt` | ms since the current `ev` started (sampler / port clock); NOT part of the change detection | host clock since `ev` changed | `now - event start` |
| `pal`, `palr`, `palg` | FS2 palette: `pal` hash of the 256 live colours, `palr` = index runs `[lo,hi]` that changed since the previous sample, `palg` = grade in percent per class `[ui 0x10-0x1f, map 0x20-0x8f, chars 0x90-0xcf, units 0xd0-0xef]` (100 = master colour, 0 = black). `pal` hashes of the two sides are not comparable, `palg` is | fader arrays (section 3, `Reader.palette`): live = from + (to - from) * level >> 7; `palg` = sum(live) / sum(master) per class | `palfx_rgb(i, grey 128)` per entry (`emit_palette`) |
| `town` | FS2 town map: `m` 1 while the map is up, `en` bitmask of enabled locations (SYS 4), `all` names toggle, `night`, `dark`, `lamp`, `hov` hovered location (-1) | `0x45fd40` x16, `0x45fcec`, `0x45fd90`, `0x45fd98`, `0x45fd94`, `0x460020` | `fs2_trace_town` |
| `sel`, `act` | battle: `sel` = id of the selected unit (0 none); `act` = `{u: actor id, a: action word, tg: [target ids]}` while an action runs. Action word: 0 weapon, n spell id, 1000+n item. The original has it for party actors only (enemy AI keeps the choice in locals) | `[0x45cca8]` pointer, `[0x4509a4]` actor pointer, `[0x45c7d8]`, result list `0x450120` x `[0x450990]` | `battle.sel`, `battle.act` |
| `units[]` | see below | unit table | `field.stage.units` |

Unit record: `slot id race lv x y f st md hp mhp mp mmp exp moved acted vis` and, when the unit has a sprite,
`sx sy anim pat flip apd[nanims,npatterns]` (+ `aname` on the port side).

- `x y` tile; `f` facing 0 +y, 1 +x, 2 -x, 3 -y, 4 none; `st` state (battle.md 2.4); `md` team/AI mode (0 player team, 7 object).
- `vis`: original = sprite instance flags byte `+0x56` has bits 0 (valid) and 1 (visible); port = has an APD and not hidden.
- `sx sy`: sprite feet position on screen (incl. walk offset): sprite instance words `+0x2e/+0x30` / `field_unit_screen`.
- `anim`: **local** anim index inside the unit's APD (original: instance word `+0x4e` minus the APD row's anim base; port:
  `ApdPlayer.anim`), `pat` current pattern (instance word `+0x4c`, port `apd_player_pattern`), `flip` = play flag `0x10` (byte `+0x57`).
  `apd` = [anim count, pattern count] of the sprite file, so "different sprite variant" (a / v / f letter) is detectable.
- `aname` (anim name) is filled on BOTH sides: the original resolves `(nframes, npatterns, nanims)` of the unit's APD row to a
  file in `gamedata/*/SPRITE` (`apdnames.py`, same parser as `apd.c`); `a|b` = candidate files disagree.  Units without a
  loaded-APD row (script sprites: FS2 original race 7 with exp -100 and `md` 1, port race 68) have no `anim` fields in the
  original.
- Matching in diff: units are matched by (`id`, k-th occurrence ordered by slot), never by slot number (script sprites
  and the port's slot assignment differ). Race-68 script sprites carry no stats in the original (junk), stats are not compared.

## 3. Original memory map (FS1, FS.EXE image base `0x400000`)

Sources: engine-exe.md, battle.md, script-semantics.md, plus what was verified live while building the tool (marked V).

| VA | what |
|---|---|
| `0x45de6c` u16 | game mode (1 field/battle UI, 2 battle, 3 battle anim, 4 script, 8 credits) |
| `0x45cf8c` / `0x45cf90` u16 | current EVENT / turn counter (V: 0 in the first player phase, +1 after each enemy phase) |
| `0x4542e8` u32 / `0x4542ec` u32 | script pointer / event buffer base (V; pointer outside `0x400000-0x7fffff`, needs the page directory) |
| `0x453e74` / `0x454298` / `0x4542a4` i32 | last FACE id / top-box flag / SAY line counter |
| `0x46d240` i16[26] | script variables |
| `0x44d4f0` i16, `0x44eb94` i32 | BGM, gold |
| `0x45ccb0`, `0x45ccb4` i32 | camera scroll (V: from the code of `0x415395` SetScroll; world size `0x46d1c8`/`0x46d1cc`) |
| `0x45cfb8` i32 | map number (V) |
| `0x45cfdc` u16 | battle UI state |
| `0x453df0` i32 | enemy-phase iterator |
| `0x463840` + `0x7c`*i (50) | unit table: +0 id, +2 race, +4 level, +6 facing, +8/`+0xc` tile x/y, `+0x10` state, `+0x12` mode, `+0x24` maxHP, `+0x26` HP, `+0x28` maxMP, `+0x2a` MP, `+0x2c` EXP, `+0x5c` moved, `+0x60` acted, **`+0x6c` apd id (1-based row + 1)**, `+0x70` body sprite handle, `+0x74` shadow handle, `+0x78` overlay handle (V) |
| [`0x45ee14`] + `0x60`*(handle-1) | sprite instances (V): `+0x2e`/`+0x30` i16 screen x/y, `+0x4c` u16 current pattern, `+0x4e` u16 **global** anim index, `+0x50` first step, `+0x52` current entry, `+0x56` byte flags (bit0 valid, bit1 visible), `+0x57` byte play flags (`0x10` hflip, `0x02` loop), `+0x10`/`+0x14` start tick / countdown |
| [`0x45ee10`] + `0xe`*row | loaded-APD rows (V): u16 frame_base, nframes, pattern_base, npatterns, anim_base, nanims, valid. Row 0 = SYSTEM.APD, then one row per loaded sprite; unit `+0x6c - 1` selects the row. local anim = `+0x4e - anim_base` |
| `0x45ee04`/08/0c | entry (10 B: delay, pattern, ...) / step (`0x14` B) / anim (10 B) record arrays of all loaded APDs |

Dialogue wait (V): SAY text, then `FF 18 00` (HOURGLASS 0 = wait for click), then the next op; while waiting the pointer is
already **after** the HOURGLASS and no static flag changes when the click arrives (a before/after diff of `0x44e000-0x482000`
found only the wave-name digits and palette cycling) - so the reader recognises the wait by the pattern before `pc`.

### FS2 table `A2` (origstate.py; derived with `a2_match.py`, checked live in the proof run)

| FS2 VA | what (FS1 equivalent) |
|---|---|
| `0x47020c` u16 | mode: 1 field/battle UI, 4 script, 8 scene (opening / credits), **9 town map** (`0x45de6c`) |
| `0x46f184` u16 | EPISODE number (= Flag[0]). There is **no current-event word**: RunEvent `0x410460` only loads `event%02d.dat`. `Reader.event_no()` recognises the file by the first 200 bytes of the event buffer (label table) against `gamedata/FS2/DATA/event*.dat` and keeps the last value while the buffer is freed (town, battle) |
| `0x466304` / `0x466308` | script pointer / event buffer base (`0x4542e8` / `0x4542ec`) |
| `0x481140` i16 x100 | Flag[]; `vars` = Flag[0..25] (`0x46d240`) |
| `0x45e6d4` i16 | battle turn (-1 in the hub; clamped to 0) (`0x45cf90`) |
| `0x46f1d8` i32 | battle phase (`0x45cfdc`) |
| `0x45e6d8`, `0x46018c` | BGM, gold |
| `0x46f0e0` / `0x46f0e4`, `0x46f188` | camera scroll, map number |
| `0x465e8c`, `0x465ea8`, `0x4662c0`, `0x465e44`, `0x465e3c`, `0x465d98` | last FACE, top-box flag, SAY line counter, WAIT deadline, hourglass, enemy-phase iterator |
| `0x477360` x50 `x0x7c`, [`0x4711bc`] `x0x60`, [`0x4711b8`] `x0xe` | unit table, sprite instances, loaded-APD rows (same field offsets as FS1, verified) |
| `0x46f0d8` | selected unit pointer (`0x45cca8`) |
| `0x4628fc`, `0x46ecc8`, `0x462078` `x0x1c`, `0x4628e8` | actor pointer, player action word, result list, result count (`0x4509a4`, `0x45c7d8`, `0x450120`, `0x450990`) |
| `0x462a28` / `0x462e28` / `0x46322c` | fader palettes: from / master / target, 256 x 4 bytes (FS1: `0x450ad0` / `0x450ed0` / `0x4512d4`) |
| `0x45e33c` u16, `0x463228` u16, `0x46374c` | fade level 0..128, fade speed, fade start tick (FS1 `0x44d300`, `0x4512d0`, `0x4517f4`) |
| `0x45fd40` x16 i32, `0x45fcec`, `0x45fd90` / `0x45fd94` / `0x45fd98`, `0x460020`, `0x45fda0` x15 `x0x28` | town: location enables, all-names toggle, night / lamp / dark, hovered location, hotspot rows (label pointer at `+0x20`) |

**Palette** (V on FS2, FS1 by code): `0x408bc1` (fader pump) computes the colours of entries `0xa..0xf5` from `from`, `target` and the
level word each frame and hands them to IDirectDrawPalette::SetEntries; when the level reaches 128 it copies `target` over
`from`.  So the live palette is `from + (target - from) * level >> 7` (truncating), and `from` alone when idle; `master`
holds the ungraded colours of everything loaded (the FS1 leads `0x450e50` / `0x451250` / `0x451654` are entries inside these arrays:
`0x450ad0` + 4 * `0xe0` and so on).  `Reader.palette()` implements exactly this.

**Town driving (FS2)**: the town map needs the mouse (not available).  The driver picks a location by the port's own
`--autoplay` rule (enabled, label defined by the episode's event file else event 0, unvisited-in-this-story-state first, then
least clicked, then lowest index) and runs it through the exe's own interpreter: a 17-byte script `FF 3C ev "label"`
(RunEvent(ev, label) - what the click handler `0x43d7fa` calls) is written to the objective buffer `0x4810c0` (saved and restored),
the script pointer and mode word 4 are set, and mode word `0x4662ac` := 1 afterwards (the click handler leaves 1 there).  The
town images are not freed (leak only).  Modal boxes (op `0x33` day title, `0x3b` episode title, `0x3e` objective, SYS 8 confirm)
and ANIM waits (op 8) are answered with Enter.

## 4. Cross-checks that the diff makes (diff.py)

Per aligned story page / battle snapshot / town visit: units (tile, facing, state, hp, mp, level, exp, visibility, sprite
file, anim by name, flip, screen position), face, BGM, vars, gold, camera, map, palette grade per class (tolerance
`PAL_TOL` 15 points), town state.  Further sections: **TIMING** (`timing:` lines: page-to-page time inside one event file,
evt of the page's first sample, `--tol-ms`, default 1500; both sides press / click after their own dwell, so deltas below
that are the drivers), **BGM CHANGES** (changes aligned by (event, bgm), time deltas; values that last < 150 ms are ignored

- the original reads 0 for one poll while a track restarts), **PALETTE EXCURSIONS** (starts of fade / grade / flash
excursions per event, class-aggregated, `--pal-detail` lists them), **BATTLE ACTIONS** (selected-unit changes and actor /
action / targets per turn), **ENEMY PHASE ACTIONS**.

## 5. Findings and limits

- **Ctrl fast-text**: the script step polls `GetAsyncKeyState(VK_CONTROL)` (FS1 `0x40c5af`, FS2 `0x41093e`) and, while a click
  wait (hourglass) runs and the window is active, sends itself `WM_LBUTTONDOWN`.  A key that is HELD via PostMessage
  (`hd.Desktop.hold('CTRL')`) does reach the guest's keyboard state (verified live: with Ctrl held the pc advanced through
  several pages per second, without it nothing moved); the earlier "does not set GetAsyncKeyState" came from tapping the key
  for ~80 ms.  `run_orig.py --fast-text` holds Ctrl while mode is 4.  It changes `evt` timing, not the state sequence.
- Enemy AI actions: the chosen spell / item is a local of the AI step (`0x40a7xx`), so `act.a` exists for party actors only;
  enemies show actor, targets and the actor's animation name (cast poses).
- Palette: the port has no shared 256-entry palette (one palette per image, graded through `palfx`), so `pal` hashes and
  `palr` runs are not comparable across the sides; the class grade `palg` is (grey-128 grade vs live / master).  FS1 port has
  no palette model at all (`palg` absent, only `fade`).  The original grades the classes with separate calls and loads their
  master colours at different times, so class grades can disagree while a scene loads; the diff aggregates excursions.
- Mouse-only states are not reachable (battle selection, popup menus, town hover); the town pick is injected, see section 3.
- Win32 popup menus / dialogs, floating damage numbers, DirectSound state and the cursor are not readable.
- `label` = '' / bgm 0 for one poll appear while an event file is swapped (a torn read between free and load).

## 6. FS2 proof run (2026-12-01)

Commands (port data = a scratch copy of `gamedata/FS2`; the original runs in its own DOSBox copy):

```bash
python tools/origtrace/run_orig.py --inst 7 --game 2 --new --settle 2 --until battle --out o.jsonl
SDL_VIDEODRIVER=offscreen farland <copy of FS2> --fs2 --event 0 --play --autoplay --turbo --trace p.jsonl --max-ms 900000
python tools/origtrace/diff.py o.jsonl p.jsonl [--pal-detail] [--tol-ms 1500]
```

- **New game to the first battle** (event 0 `begin` -> hub -> inn / guild twice -> `welcome` -> `outfield`): both sides
  produce **127 story pages, all aligned**, and the same five hub visits (inn, guild, inn, guild, outfield; the original's
  were injected by the rule above, the port's by `--autoplay`).  Differences found (all listed by diff.py):
  - **Opening timing**: the original's opening scene lasts ~170 s before `begin`, the port's 120 s virtual (the first BGM change
    after it: orig 175 s, port 126 s).  Later pages take 2-4 s longer in the original (both drivers add their own dwell); one
    page differs by 24 s (cafe scene, the page at `gohome` pc 6368) and the first page after each fade by ~1 s.  BGM change times
    inside an event file agree within 5 s except that long opening and one change 19 s apart (`ev1 bgm -> 1`, orig 245 s, port 226 s).
  - **Unit 2 (Karen) at the first pages of event 0**: in the original her sprite is hidden (`vis 0`, pattern `0xffff`, no anim)
    from SET_VARIANT 2 "c" until `ANIM 2 "f.event05"`; the port shows her with `B.SET` all the time.  Fixed in 3c0f164: the
    exe's SET_VARIANT (`0x40cf31`) frees the sprite and creates a new instance without an animation (traced again: match).
  - Unit 10 (cafe NPC) faces 0 in the original and 3 in the port for the pages `pc 3684..5259` of event 1 (cause: a PATH started right after a finished one-shot `ANIM ... 0` counted the finished anim as a completed first step, the unit jumped a tile without turning; fixed in 3c0f164); unit 14 is visible in the
    original and hidden in the port at `pc 6368..6493` (cause: FS2 PICTURE_END shows every unit sprite again; fixed in 3c0f164); unit 1 / 15 flagged hidden for one page at event 0 `pc 1857` (probably a
    sample during a SYS 15 transition).  Unit 2's APD after a CLEAR_SCENE is the default `V` variant in the original (CLEAR_SCENE frees every cached
    race row and reloads with the script letter); the port kept the old `C`. Fixed in 396dd66 (re-traced: `F.SET` `[26,48]` on both sides after the `CLEAR_SCENE`).
  - One page is split differently (`我不是叔叔．．．` vs the port's page that also contains the previous SAY line): the
    original reader only joins SAY lines that touch each other, the port's `last_say` joins all lines since the last click.
  - FS2 original script sprites are race 7 / exp -100, the port's race 68; the diff treats both as script sprites and lists
    "script sprite missing in port" for the effect unit 100 (F.SMOKE, F.SWORD): created by FS2's op `0x21` (`RELOAD_SPRITE 100` on an unknown id creates a race-7 / mode-1 record, `0x411390`) with the last SET_VARIANT row = Karen's CHAR_01C. Fixed in the FS2 commit after cac83ec (unit 100 at (11,21) then (14,21), `F.SMOKE` / `F.SWORD`, traced equal).
  - Palette: the port's grade is applied to all classes at once; the original fades UI / map / characters with separate
    calls (the excursion list shows e.g. dims of 3-5 s in the original where the port has 1-2 s at the same spots).
- **First battle start** (hub save injected into the original, same save loaded by the port with `--load 29`, both pick
  `outfield`): story pages, battle snapshot (player phase, turn 0, 8 units: tile, facing, hp, mp, level, exp, sprite file, anim
  name, camera, map, BGM 6, palette grade, town state) are **identical**; the only difference is the port's initial fade-in
  from black that the late-attached sampler did not see.  The original's `Flag[25]` reads 2026 (the local year, not a script
  flag), so the FS2 diff compares Flag[0..24].
- **Limit seen**: in the new-game run the original *exited to the Win95 desktop* right after `LOAD_MAP 49` of the first battle
  (the same battle loaded fine from the hub save with a single injected pick).  The injected town pick does not run the click
  handler's cleanup (`0x43cf45`(0): 5 town surfaces at `0x471660`, `0x43feb6`: free unit sprites), so after several picks the
  surfaces are still allocated (suspected video-memory exhaustion, vmemsize 8; not proven).  For battle sweeps load a hub or
  battle save instead of playing through many picks.  Local DOSBox: `SYS 8` confirm boxes have **No** as default button; the
  driver answers Alt+Y.

## 7. V1 verification drivers (2026-12-01)

`docs/archive/verify/v1-fs2.md` has the FS2 events 0-17 run: hub saves and battle-start saves written by the port (`FS2_TEST_SAVE_EACH`), the original
loading them, `run_orig.py --until seg:M | chg | win:0` (end turn through F10 + Alt+Y, `RunEvent(ev, "complete")` injection for the
post-battle story, blind answers for the Win32 boxes the reader cannot see: SYS 8 confirm, shop item list, the reward EXP split box), port hooks
`FS2_TEST_ENDTURN`, `FS2_TEST_WIN`, `FS2_TEST_STOP_*`, `diff.py --turn-norm`, `v1sum_fs2.py` / `v1table.py` / `v1events.py` for the report tables.

Branch runs (V36, `docs/archive/verify/v36-branches-and-environment.md`), the same switch on both sides:
- `FS2_TEST_ANSWER_NO` / `ORIG_ANSWER_NO` = `ev:pc,ev:pc` (`pc` = the `SYS 8` offset as `parse_event.py` prints it) or `all`: those
  confirm boxes get **No**, each the first time only (a "no" that loops back to the same box is then answered yes).
- `FS2_TEST_PICKS` / `ORIG_HUB_PICKS` = `label,label,...`: the town locations clicked first, in this order (a label not enabled at that
  moment is skipped), then the usual rule; e.g. `weapon,weapon` for the second visit branches (`weapon2`, `*_search2`).
- `FARLAND_VCLOCK_HZ` = display rate of the `--vclock` run (default 60): the frame-rate independence check.

## 11. Driving the original's spell / item commands without the mouse (V3, 2026-12-01)

The popup menu (right-click on a unit, `0x4186b0`) cannot be reached by keys: F8 only selects / ends the turn, the mouse does not reach the
guest. What the popup does is `PostMessage(hwnd, WM_COMMAND, id, 0)` with id = 5000 + spell id (magic submenu) or 6000 + item id; the
window proc `0x41622e` (FS2 `0x41d`..) handles it in the default branch of the WM_COMMAND switch (FS1 `0x4182ee`, FS2 `0x41f4xx`): `id / 1000 == 5` ->
`[0x45c7d8]` := id - 5000, UI state `[0x45cfdc]` := 3 (target mode; spell shapes 3 / 4 on the caster cast at once: the "cast here?"
popup follows, answered with `C`), `== 6` -> UI state 4 (item target). The selected unit is `[0x45cca8]` (set by ENTER on the unit's tile).

**What works: a code hook through guest memory** (`v3lib.py Orig.hook_install / post_cmd`, used by `v3drive.py`):

- the WM_KEYDOWN switch of the window proc uses a byte table + jump table; keys the game ignores (VK `0x0e..0x24` except ESC, e.g. END `0x23`)
  go to case 6 = `jmp 0x41675f` (return 0). The jump-table entry of case 6 (FS1 `0x4185ee`, FS2 `0x41f84b`) is overwritten with a stub placed in
  the zero padding after `.text` (FS1 `0x44ae00`, FS2 `0x45b800`; variable at `+0x100`): `mov eax,[var]; push 0; push eax; push 0x111; push [ebp+8]; call [PostMessageA import]; jmp 0x41675f`
  (FS1 import `0x44b274`, FS2 `0x45c290`). `post_cmd(id)` writes the id and presses a real `END`.
- Sequence per step: tile cursor words := actor tile, ENTER (UI 1, unit selected), RNG poke, `post_cmd`, wait for UI 3 / 4 (or the cast popup),
  cursor := target tile + ENTER, `C`. Everything else is the original's own code. The stub runs data-only writes into code padding that was never
  executed, so DOSBox's dynamic core has no stale translation.
- Limits: UI 3 cannot be left with ESC (a failed step leaves the guest in target mode: restart the instance); the cast question and the EXP /
  level-up sequence run 6 s or more after the last hit, so idle must be stable for 6.5 s before the unit table is read (shorter waits read EXP
  +0 for the long area spells and make the next step's ENTER arrive during UI 5).
- Test restore between steps (both sides): HP / MP full, state 0, buffs 0, flags 0, EXP, and now also level and the base stats
  (`v3lib.Orig.restore`, `seq_update` in battle.c): otherwise an earlier step's level-up changes the next damage.
