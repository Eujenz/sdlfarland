# Game-state traces: original vs port (tools/origtrace, `farland --trace`)

Goal: compare the ORIGINAL game with the port by *state* (units, positions, facing, animation, dialogue, BGM, battle phase)
instead of screenshots. Both sides write the same JSONL schema; `tools/origtrace/diff.py` aligns them by scene, not by time.

## 1. Pipeline

```
original: tools/origtrace/run_orig.py  -> instance (fresh c.img copy, own conf, hidden desktop) -> boot Win95 (~60 s)
          -> launch game, load slot / new game -> GuestMem (page table found by content) -> Reader.sample() @30 Hz
          -> Sampler (JSONL, only on change) ; Driver presses Enter / keys through PostMessage
port:     farland <dir> --event N --play --autoplay --turbo --trace out.jsonl   (src/trace.c)
compare:  python tools/origtrace/diff.py orig.jsonl port.jsonl [--pat] [--all]
```

Files: `hd.py` (hidden desktop + key driver), `guestmem.py` (guest RAM + VA translation, write for speed-ups),
`inst.py` (instance manager), `origstate.py` (the reader = addresses below), `sampler.py`, `run_orig.py`, `diff.py`,
`dosbox_base.conf`.  Python 3.12, stdlib + ctypes only.

### Instance rules (hard-won)
* One **fresh** copy of `Win95 on DOSBox\DOSBox\c.img` per instance under `out/origtrace/instN/` (a killed instance leaves
  Win95 "not properly shut down" and ScanDisk prompts); it is deleted when the instance stops. Max 4 instances.
* Desktop name `ot_iN` (CreateDesktop); `Desktop.attach` refuses desktops not starting with `ot_`. Keys are PostMessage'd
  WM_KEYDOWN/UP; the real keyboard and mouse are never touched. Mouse input does not reach the guest (system-ui.md 11).
* Saves are injected before boot: the conf autoexec does `mount e <dir>`, `copy e:\SAVExx.DAT c:\tgl\fs\save\` (FS2:
  `c:\tgl\fs2\save`), `mount -u e`, then `boot -l c`. The save list row n+1 == file `SAVEnn.DAT` (slot 30 = row 31).
* Guest memory: the DOSBox process has one committed region >= 64 MB = guest physical RAM (base + 0x20). FS.EXE .text pages
  are found by content (6-8 pages), the 4 KB page whose PTE (index `(va>>12)&0x3ff`) points at them is the page table of
  0x400000..0x7fffff, the page whose PDE[1] points at that table is the page directory (translates heap buffers). `locate()`
  takes ~1 s and must be redone after every game launch. A torn read during a map/mode switch shows mode 0 / event 0;
  `Reader.sample()` retries and the Sampler skips the poll.

## 2. Schema (one JSON object per line; keys absent when not applicable)

| key | meaning | original source (FS1 VA) | port source |
|---|---|---|---|
| `t` | ms since the sampler / run loop start (original: host wall clock; port: virtual or real game clock) | host | `now - t0` |
| `game` | 1 / 2 | | `g->game` |
| `mode` | `script`, `battle`, `scene` (credits / op 0x34), `ui` (modal screen), `other` | u16 0x45de6c: 4 script, 1/2/3 battle, 8 scene | `g->scene`, `g->ui_screen`, `g->mode` |
| `mode_raw` | raw mode word (original only) | 0x45de6c | - |
| `ev` | current EVENT number | u16 0x45cf8c | `event_no` |
| `turn` | battle turn counter **as stored in the exe: 0 during the first player phase** | u16 0x45cf90 | `battle.turn - 1` |
| `ui` | battle UI state: 0 idle, 1 move/attack, 2 facing, 3 spell/item target, 5 resolving, 6 busy, 7 enemy phase | u16 0x45cfdc | `battle.state` mapped (`ui_state`) |
| `phase` | `player` / `act` / `enemy` / `busy` | from `ui` | from `battle.state` |
| `active` | enemy phase: acting slot (original: raw iterator pointer-like value, port: slot) | i32 0x453df0 | `battle.enemy_slot` |
| `pc` | script offset in the EVENT file of the **next op to run** (a click wait has already stepped past its op) | u32 0x4542e8 - u32 0x4542ec | `insts[g->pc].offset` |
| `op` | opcode at `pc` (`FF op`) | byte at pc+1 | `insts[g->pc].op` |
| `label` | label with the greatest offset <= pc | label table at the buffer base (`name\0 u32`, ends at 0xFF) | script labels |
| `say` | text of the dialogue page waiting for its click (lines joined by `\n`, raw Big5 bytes as latin-1 code points) | the SAY ops (`FF 06 text\0`) that end right before `FF 18 n` (HOURGLASS = the click wait) at pc | `last_say` while `WAIT_CLICK` after SAY+HOURGLASS |
| `face`, `box` | id of the last FACE op, `top`/`bottom` | i32 0x453e74, i32 0x454298 | `cur_face`, `cur_top` |
| `vars` | script variables a..z | 26 x i16 0x46d240 | `vars` |
| `bgm`, `gold` | BGM number, gold | i16 0x44d4f0, i32 0x44eb94 | `bgm`, `gold` |
| `cam` | camera scroll px | i32 0x45ccb0, 0x45ccb4 | `field.scroll_x/y` |
| `map` | map number | i32 0x45cfb8 | `field.map_no` |
| `fade`, `palser` | (port only) brightness 0..256 and palette serial | - | `g->brightness`, `palfx_serial()` |
| `units[]` | see below | unit table | `field.stage.units` |

Unit record: `slot id race lv x y f st md hp mhp mp mmp exp moved acted vis` and, when the unit has a sprite,
`sx sy anim pat flip apd[nanims,npatterns]` (+ `aname` on the port side).

* `x y` tile; `f` facing 0 +y, 1 +x, 2 -x, 3 -y, 4 none; `st` state (battle.md 2.4); `md` team/AI mode (0 player team, 7 object).
* `vis`: original = sprite instance flags byte `+0x56` has bits 0 (valid) and 1 (visible); port = has an APD and not hidden.
* `sx sy`: sprite feet position on screen (incl. walk offset): sprite instance words `+0x2e/+0x30` / `field_unit_screen`.
* `anim`: **local** anim index inside the unit's APD (original: instance word `+0x4e` minus the APD row's anim base; port:
  `ApdPlayer.anim`), `pat` current pattern (instance word `+0x4c`, port `apd_player_pattern`), `flip` = play flag 0x10 (byte `+0x57`).
  `apd` = [anim count, pattern count] of the sprite file, so "different sprite variant" (a / v / f letter) is detectable.
* Matching in diff: units are matched by (`id`, k-th occurrence ordered by slot), never by slot number (script sprites
  and the port's slot assignment differ). Race-68 script sprites carry no stats in the original (junk), stats are not compared.

## 3. Original memory map (FS1, FS.EXE image base 0x400000)

Sources: engine-exe.md, battle.md, script-semantics.md, plus what was verified live while building the tool (marked V).

| VA | what |
|---|---|
| 0x45de6c u16 | game mode (1 field/battle UI, 2 battle, 3 battle anim, 4 script, 8 credits) |
| 0x45cf8c / 0x45cf90 u16 | current EVENT / turn counter (V: 0 in the first player phase, +1 after each enemy phase) |
| 0x4542e8 u32 / 0x4542ec u32 | script pointer / event buffer base (V; pointer outside 0x400000-0x7fffff, needs the page directory) |
| 0x453e74 / 0x454298 / 0x4542a4 i32 | last FACE id / top-box flag / SAY line counter |
| 0x46d240 i16[26] | script variables |
| 0x44d4f0 i16, 0x44eb94 i32 | BGM, gold |
| 0x45ccb0, 0x45ccb4 i32 | camera scroll (V: from the code of 0x415395 SetScroll; world size 0x46d1c8/0x46d1cc) |
| 0x45cfb8 i32 | map number (V) |
| 0x45cfdc u16 | battle UI state |
| 0x453df0 i32 | enemy-phase iterator |
| 0x463840 + 0x7c*i (50) | unit table: +0 id, +2 race, +4 level, +6 facing, +8/+0xc tile x/y, +0x10 state, +0x12 mode, +0x24 maxHP, +0x26 HP, +0x28 maxMP, +0x2a MP, +0x2c EXP, +0x5c moved, +0x60 acted, **+0x6c apd id (1-based row + 1)**, +0x70 body sprite handle, +0x74 shadow handle, +0x78 overlay handle (V) |
| [0x45ee14] + 0x60*(handle-1) | sprite instances (V): +0x2e/+0x30 i16 screen x/y, +0x4c u16 current pattern, +0x4e u16 **global** anim index, +0x50 first step, +0x52 current entry, +0x56 byte flags (bit0 valid, bit1 visible), +0x57 byte play flags (0x10 hflip, 0x02 loop), +0x10/+0x14 start tick / countdown |
| [0x45ee10] + 0xe*row | loaded-APD rows (V): u16 frame_base, nframes, pattern_base, npatterns, anim_base, nanims, valid. Row 0 = SYSTEM.APD, then one row per loaded sprite; unit `+0x6c - 1` selects the row. local anim = `+0x4e - anim_base` |
| 0x45ee04/08/0c | entry (10 B: delay, pattern, ...) / step (0x14 B) / anim (10 B) record arrays of all loaded APDs |

Dialogue wait (V): SAY text, then `FF 18 00` (HOURGLASS 0 = wait for click), then the next op; while waiting the pointer is
already **after** the HOURGLASS and no static flag changes when the click arrives (a before/after diff of 0x44e000-0x482000
found only the wave-name digits and palette cycling) - so the reader recognises the wait by the pattern before `pc`.

FS2: the reader is written against FS1 addresses; FS2 equivalents (fs2.md): pc 0x466304, event buffer 0x466308, episode
0x46f184, battle phase 0x46f1d8, turn counter 0x45e6d4, BGM 0x45e6d8, EQ flag 0x466300, town flags 0x45fd40.., night 0x45fd90.
`Reader(mem, 2)` still has to be given an `A2` table (not done: no FS2 proof run in this task).

## 4. Extension points (V1-V11 backlog)

* **Palette**: the DirectDraw palette copies live around 0x450e50 / 0x451250 / 0x451654 (V: 16 entries of 0x01RRGGBB-style
  dwords there change every ~60 ms = the SYSTEM.APD highlight cycle, 3 copies 0x400 apart = 256-entry arrays; base of an
  array = entry address - 4*0x5a). `Reader` has no palette key yet; add `pal = crc32(256*4 bytes)` plus `pal_ranges`
  (start, hex) on change in `Reader._sample`, and the port equivalent from `palfx_rgb` (the port already emits `fade` and
  `palser`). FS2 master palette 0x462e28.
* **HP/MP/EXP/level** are already per unit (`hp mhp mp mmp exp lv`); damage / level-up checks diff them per scene.
* **BGM changes with times**: `bgm` changes produce records with `t`; diff reports bgm per scene, a timeline view can be
  built from consecutive records.
* **Timing**: `t` is virtual ms in the port under `--turbo`; add `evt` (ms since the event started) in a post-processing
  step by taking the first record of each `ev`.
* **FS2 town mode**: original `0x47020c == 9` (town map mode), hotspot enable words `0x45fd40 + 4n`; port `fs2_town_active`.
  Add `town` = {enabled mask, all-names toggle, night} to both sides.
* Not readable: Win32 popup menus / dialogs (host-side windows inside the guest), floating damage numbers, DirectSound
  state, the mouse cursor.
