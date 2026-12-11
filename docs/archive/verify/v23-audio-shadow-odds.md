# V23: WAVE loop, shadow / see-through parity at an odd camera, hit / miss / critical odds (2026-12-03)

Original = Win95 in DOSBox on a hidden desktop (`tools/origtrace`, private instances 180 - 183, guest RAM polled / poked from the host, no real mouse). Port = `build3/farland.exe`.

New tools (all in `tools/origtrace/`):

- `mkwave2.py` + `v23wave.py` (item 1);
- `v23seecam.py` + `v23seeport.py` + `v23seecmp.py` (item 2);
- `v23hit.py` (item 3, roll function called in a loop inside the guest);
- `v23odds.py` + `v23oddsum.py` (item 3, per-attack sampling; too slow, see 3.4).

Test code: `tests/wave_loop_test.c`, new checks in `tests/rules_test.c`.

## 1. `WAVE "*name"` loop (FS2 slot table)

### 1.1 What the exe does (FS2 `0x40e010`, script handler `0x4117f6`)

`WAVE` -> `0x40e010(name | NULL, 0, loop)`. `*` in front of the name sets the loop flag; an empty name passes a NULL name. The slot index is chosen in `0x40e037`:

```text
if ((flags & 1) || name == NULL)  slot = 0                    ; a loop and the NULL call always use slot 0, no search
else  slot = first index in 0..15 with table[slot] == 0       ; (table 0x4637a8, 16 buffer pointers); all 16 full -> slot 0
if (table[slot])  { stop-if-idle 0x40e1c1; timer-proc(time 0) = KillTimer + Release the buffer; table[slot] = 0 }   ; what sat there is silenced and freed at once
if (name == NULL) return;
table[slot] = CreateBuffer(name); Play(buffer, flags /* DSBPLAY_LOOPING when `*` */); SetTimer(0x2328 + slot, 1000 ms, 0x40e158)
timer 0x40e158 (every 1 s): GetStatus; still playing -> keep; else KillTimer + Release + table[slot] = 0
```

So a **loop always goes to slot 0 and replaces whatever sits there** (a running one-shot or an earlier loop). `WAVE ""` stops (releases) slot 0. A looping buffer is never "not playing", so it stays in the table until the NULL call. A one-shot frees its slot at the first 1 s tick after the sample has ended.

### 1.2 Live check

`mkwave2.py` script injected into the FS2 guest; `v23wave.py` polls the table and the script pointer `0x466304` at ~250 Hz.

| step (script) | table seen in the guest (host seconds) | meaning |
|---|---|---|
| A `*blow` (24.8 s sample), +3 s `*rumbling`, +3 s `""` | slot 0 set at 13.93; at 16.857 slot 0 empty for 10 ms and set again (**one** slot, never slot 1); empty at 19.854 | loop over loop: the second loop **replaces** slot 0; `""` stops it |
| B `run` (1.5 s sample), +0.3 s `*church`, +3 s `""` | slot 0 at 22.860; 23.155 empty, 23.203 set again (still slot 0, `run` was still playing); empty at 26.15 | a loop evicts a playing one-shot from slot 0 |
| C `*blow`, +0.5 s `run`, +4 s `""` | slot 0 at 29.22; `run` goes to **slot 1** at 29.657 and is freed at 31.758 (2.10 s after start, sample 1.50 s: the 2 s timer tick); slot 0 empty at 33.65 | one-shot beside a loop: next free slot; 1 s release tick |
| D `*rumbling` (3.62 s sample), +9 s `""` | slot 0 set at 35.66, **still set 9.0 s later** (2.5 x the sample), empty at 44.65 | the loop outlives its sound until the NULL call |
| E `run`, then `wave` (9.94 s sample) | `run` freed 2.09 s after start; `wave` freed 10.45 s after start | one-shot slots are freed 0.09 - 0.5 s after the sample (tick + the guest's play latency) |

Timing is guest time as seen by the poller. The host was loaded (other instances), but the guest clock stays consistent within +-10 ms for the script ops (3000 ms waits read 3.000 s).

### 1.3 Port (`src/game.c OP_WAVE`, `src/audio.c`)

Before: the port took the first free slot for a loop too. So:

- (A) `*blow` ... `*rumbling` without a stop between left two loops running, and the following `WAVE ""` stopped only the first one. The second looped for ever. Scripts that do this: FS2 event12 `*church` ... `*blow` ... `""`, event16 `*blow` ... `""` `*blow` `*rumbling` `""`.
- (B) a loop started while a one-shot sat in slot 0 landed in slot 1.

**Fixed**: a loop (`flags & 1`) always uses slot 0 and stops what is there first. With `FARLAND_TRACE=1` OP_WAVE now prints the slot it used. Same script on the port (real time, `SDL_AUDIODRIVER=dummy`):

```text
15074 WAVE slot 0 (loop) blow    18074 slot 0 (loop) rumbling     21074 "" (stop)        24074 slot 0 run     24374 slot 0 (loop) church
30374 slot 0 (loop) blow         30874 slot 1 run                 36874 slot 0 (loop) rumbling (D: loops on)   47874 slot 0 run     51874 slot 0 wave
```

This equals the original's A, B, C, D, E pattern.

`tests/wave_loop_test.c` (offline mixer, no device; 12 checks):

- a looping WAV is alive and audible at 4.5 s / 9 s / 20 s with a 3.62 s sample, periodic with the sample length (relative difference of one period to the next < 5 %, no click at the wrap);
- silent and not alive the moment it is stopped;
- a one-shot is alive at 1.2 s and over at 1.7 s (RUN.WAV 1.50 s).

Audio output itself was not recorded from DOSBox. The guest's emulated sound card output is not needed: the buffer table is the exe's own state.

Still different (known, rare): the exe releases a finished one-shot at the next 1 s tick, while the port frees the slot when the sound ends. This is only visible if a one-shot is started in the 0 - 1 s after another has ended, and a `WAVE ""` follows without a loop in slot 0.

## 2. Shadow checkerboard and see-through dither at an odd camera

The unit ground shadow at an odd camera was already measured in V16 (the `<SIZE>.M` frame carries its own checkerboard, anchored to the sprite). Still open were the **see-through dither of the map parts over a unit** (`map.c`, exe `0x41b705`: hole where `camera x + camera y + x + y` is odd) and a pixel comparison at an odd scroll.

Method:

- FS2 kit save 07 (temple, a winged unit behind a pillar; copied from the read-only kit into the guest as slot 7).
- Camera words `0x46f0e0 / e4` poked to base + (0,0) (1,0) (0,1) (1,1) (3,2), with the sprites' screen words `+0x2e / +0x30` shifted along (as `v16cam.py`).
- Option `EnablePermiation` (guest word `0x46f198`, read at `0x41c86b`) poked 0 and 1, Ctrl+F5 capture each.
- Port: the same save with `--see` / without, `cam x y` control command, screenshot, 6-bit DAC mapping `(v * 63 / 255) * 4` applied to every port frame (`v23seeport.py`).
- Compared in an 80 x 110 window around the wing / pillar crossing that follows the scroll (`v23seecmp.py`): the pixels the option changes in each frame, their position parity, and the option-on frames against each other.

| camera (x, y), x + y | original: pixels the option changes (parity of cam x + cam y + x + y) | port | option-on frames, original vs port |
|---|---|---|---|
| 352,336 (even) | contaminated by the unit's idle pose (the original frames were taken 1.2 s apart) | 93, all odd | - |
| **353,336 (odd)** | **92, all odd** | 97, all odd (79 common, the rest = idle pose) | - |
| **352,337 (odd)** | 96 (+ idle-pose noise) all odd | 96, all odd, 96 common | **0 differing pixels** in the window |
| 353,337 (even) | 853 (idle pose) | 96, all odd | off-frames identical (0 differing) |
| **355,338 (odd)** | **96, all odd** | 97, all odd (87 common) | - |

Everything the option changes is at odd `(cam x + cam y + x + y)` in both, at even and at odd scrolls.

- At 352,337 the option-on frame of the original and the port is identical in the whole window (0 of 8800 pixels beyond tolerance 24).
- At 353,337 the option-off frames are.

The remaining differences are the winged unit's animation phase (the two sides cannot be frozen on the same frame).

The shadow ellipse under the unit (window 100..150 x 396..418): changed-pixel masks equal at the clean cameras (3 / 3), parity as above. **No port change needed.**

## 3. V5: hit, miss and critical odds

### 3.1 The formulas in `FS.EXE` (read from the disassembly, FS1 and FS2)

| | FS1 | FS2 |
|---|---|---|
| HitRoll(att, def, base, label) | `0x4074f4` | `0x407c47` |
| MagicHit | `0x40780b` | `0x407f23` |
| the weapon-path calls | crit `0x4066b6` base 3 (att, tgt) when `att+0x64 == 0`; dodge `0x40673a` base 3 (tgt, att) when `att+0x64 == 0` and the target is not in {1 4 5 3 8}; weapon status `0x4067e7` base 0x14 | `0x406db2` / `0x406e48` (the gate also excludes 9) / `0x406ef5`, same bases |

The odds rule:

- `p = max(base, 1)`.
- Defender state in {1 3 4 5 8} (FS2: + 9): `p *= 3`. Otherwise, attacker facing == defender facing: `p *= 2`; otherwise facing != defender ^ 3: `p += p / 2` (front: unchanged).
- `chance = p * A / D` with `idiv` (truncating). Below 1 -> 1. **No upper clamp** (> 100 always succeeds).
- Success = `rand(100) < chance` (`rand` = the Wichmann-Hill words, `(x + y + z) % 100`, `0x43d0c8`).
- A / D = AGR words (+0x36 base, +0x54 buff, + ITEM +0x22 of the 4 equipment slots) for HitRoll. For MagicHit: A = WIS (+0x32 / +0x50 / ITEM +0x1e) + AGR, D = MGR (+0x34 / +0x52 / ITEM +0x20) + AGR.

`src/rules.c hit_chance()` / `hit_roll()` / `unit_disabled()` / `resolve_weapon()` agree line for line (the FS2 state 9 gate and the swapped dodge arguments included). The status bases of the spells (30 / 40 / 50 / 20 with the sign table) were already in v3-v5 section 4 (D3).

### 3.2 Measured in the original: the roll function called 20000 times per configuration (`v23hit.py`)

Per-attack sampling through the UI is far too slow here (3.4). The host therefore put a ~100-byte stub into the zero padding after `.text`. The stub uses the same wndproc key hook as `v3lib.py`. The code is written once, the parameters are data words, and the result word lives in the writable `.bss` tail, because a store into the code page crashes the game. A one-shot flag stops the typematic repeats a busy host delivers.

The stub calls the exe's own `0x4074f4` / `0x40780b` (FS1) and `0x407c47` / `0x407f23` (FS2) **in a loop, 20000 times**, with the pointers of two live battle units (a party unit as attacker, an enemy as defender), and counts the successes. The host pokes the defender's facing and state and the units' WIS / MGR / AGR words (equipment sums subtracted, so A and D are exact) before every run. The expected chance comes from the words the stub actually saw.

81 configurations per game:

- front / behind / side x base 3 / 20 x six A / D ratios (the 1 % floor and the over-100 % case included);
- every state 1 - 9 (weapon, A / D = 2 and 1);
- base 0 / 1 / -4 / 3 / 50 / 100;
- MagicHit front / behind / side x base 30 / 20 x A / D = 50 / 30, 90 / 30, 30 / 90;
- and a frozen target.

A run is accepted when the count is within 4.5 sigma of `20000 * chance` (exact when the chance is >= 100 %).

**Result: 81 / 81 configurations match in FS1 and 81 / 81 in FS2** (3.2 million rolls). Largest deviation 3.1 sigma (FS1) and 2.7 sigma (FS2).

Highlights (observed / expected):

- front base 3 A / D = 2: 6.10 / 6 %; behind 12.20 / 12 %; side 8.16 / 8 % (= 4 x 2, `p + p / 2` with integer p);
- behind base 20 A / D = 2: 80.33 / 80 %; behind base 20 A / D = 3: 100.00 / 100 % (the factor is not capped at 100);
- disabled targets x3 (states 1 3 4 5 8, A / D = 2: 17.93, 18.21, 18.00, 18.58, 18.27 / 18 %);
- poison 2, silence 6, charm 7: no factor (5.8 - 6.2 / 6 %);
- **state 9: x3 in FS2 (18.45 / 18 %), plain in FS1 (5.92 / 6 %)**;
- base 0 / -4 -> 1 % (0.94 / 0.95 %);
- floor (A = 1, D = 90) 1 % (0.87 in FS2);
- MagicHit front A / D = 50 / 30 base 30: 49.94 / 50 %, side 75.48 / 75 %, behind 100 %.

Two measurement artefacts were handled by repeating the run:

- a busy host duplicated or lost the key (1 run in FS1, 5 in FS2: counts off by whole factors, e.g. 1208 of 20000 for a 40 % case);
- in FS2, the game itself changed the defender's state word between my poke and the stub (5 -> 4, 2 -> 9). The expectation is taken from the state the stub saw.

The table above reports the accepted runs.

Not measured live: the full weapon path as a sequence (crit draw, then dodge draw, then the weapon-status draw). Its order and bases come from the call sites in 3.1; the port-side statistics in 3.3 test the sequence.

### 3.3 Port: checks added to `tests/rules_test.c` (3632 checks, 0 failed)

- A table of 19 `hit_chance()` cases (facing x state x base x magic, state 9 per game, the 1 % floor, no clamp at 100), and 6 more for integer truncation, the floor and the buff word in A and D.
- Weapon odds over 40000 attacks per configuration through `resolve_action_dash` (behind A / D = 4, front 8, side 3, frozen target, defender-heavy): P(crit and hit) = pc (1 - pd), P(dodge) = pd, within 1.2 %:
  - 24.0 / 23.8 %, 24.0 / 23.8, 11.9 / 11.9, 27.3 / 27.0 (no dodge on a frozen target), dodge 9.0 / 9.0 %.
- No rule change was needed: `hit_chance`, the weapon sequence and `unit_disabled()` were already as in the exe.

### 3.4 What did not work (kept for the next person)

`v23odds.py` + `v23oddsum.py` sample whole weapon attacks through the UI: restore, poke facing / state / AGR, random RNG, ENTER, classify by the target's HP change (0 / plain / critical). It works (behind A / D = 4: damage 47 plain, 77 critical). But with about ten other DOSBox instances on the machine a trial took 60 - 100 s. 520 planned trials were not affordable, and the run was stopped after 9.

The direct roll loop of 3.2 replaced it and is stronger (exact odds, 1.6 million rolls per game, 40 s for 81 configurations).

### 3.5 `estimate_damage()` (test harness only)

Used only by the `--autobattle` party planner (`battle.c auto_best_spell`, `auto_att_value`, the enemy-threat model behind `auto_party`). It returned 0 for every status spell except the freeze group. But the exe's status cases all fall into the common damage tail `0x4062a1` (v3-v5 D2): they hurt like any spell, except 23 / 24 (hit -> state, miss -> "miss", no damage).

`estimate_damage()` now counts the plain damage of every status spell (= what `estimate_damage_threat()` already did) and keeps 0 for 23 / 24 and the non-damage spells. No rule changes. The autobattle plans differ: `regress --full` 68 runs: 0 not-ok, lost 0 before and after; **46 of 68 digests change** (harness choices, mostly small shifts of battle lengths). Battles won over the table 581 -> 586 (fs1_29 +3, fs2_08 +2, fs2_09 / fs2_13 +1 each; fs1_27 / fs1_28 -1 each).

## Gates

- `cmake -S . -B build3 -G Ninja; ninja -C build3` clean.
- `bash tools/check_all.sh`: PASS (rules_test 3632 checks, ai_test, regress smoke).
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, 0 not-ok, lost 0 (46 digests differ from a build without the `estimate_damage` change, see 3.5).
- `python tools/uiflow/run_all.py`: 466 passed, 0 failed.
- `tests/wave_loop_test.c`: 12 / 12 (not part of check_all; build line in its header).

No game data, original screenshots, recordings, saves or traces were added. Instances 180 - 183 and their scratch copies / junctions were removed.
