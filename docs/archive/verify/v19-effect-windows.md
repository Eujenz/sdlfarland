# V19 - the spell / item EFFECT window against the original, FS1 + FS2 sweep (2026-12-02)

Open item of V18b section 5: the effect window (the original's spell wave buffer set -> released, i.e. the spell function of FS.EXE `0x41b6c0` / FS2 `0x422c..` from setup to its end gate) was 2-3 s too short for FS2 19 / 39, FS1 4 (three targets), FS1 35, and 0.2-0.3 s short for every FS2 item.

Cause found per spell in both exes, port fixed. Then **every spell id the V13 / V15 layouts can cast and every battle item was measured in the original and the port** (hidden-desktop DOSBox instances 150 - 152, guest RAM polled at ~250 Hz; port `FARLAND_FXTRACE=1` real-time run).

Evidence (logs, polls) stays under `out/v19/` (git-ignored).

## Result

Of the 86 steps whose original window is above the 0.7 s measurement floor, **74 are within 0.2 s and 80 within 0.4 s** of the port (base commit: 39 and 55). What is left is in section 4.

The four cases of the open item (effect window, s):

- FS2 19: original 8.10 / port 5.78 -> **7.97**
- FS2 39: 7.37 / 4.75 -> **6.82**
- FS1 4 (three targets): 6.95 / 4.77 -> **6.92**
- FS1 35: 7.54 / 6.92 -> **7.45**
- FS2 items: 2.96 - 3.00 / 2.68 - 2.70 -> **2.88 - 2.92**

## 1. Method

- Layouts: the port-written battle saves (`FARLAND_STOP_AT_BATTLE=1`: FS1 event 15, FS2 event 14) -> `v15scen.py` (self-centred shapes 3 / 4 / 5 `cN-a` + every battle item `iN-hurt`, FS1 and FS2) and `v13scen.py` (FS2 targeted spells `sN-e / -f / -l`).
  - One step per spell id / item (the first variant). Steps run in order on a served instance.
- Original: `tools/origtrace/v18poll.py` (FS2 targeted: `v19poll.py`) polls the wave buffer word (FS1 `0x45de54`, FS2 `0x47010c`), the battle mode word and the result state at 250 Hz.
  - New: the **effect entry array** (count `0x45d028` / `0x46f218`, 0x18-byte entries: tile x, tile y, start delay) is dumped 0.6 s after the buffer is set.
  - `V19WORDS=<hex,hex..>` logs any guest words with every change (stage word, effect clock, last pattern).
  - The window = first record with the buffer non-zero -> first later record with it zero. It starts 0.0 - 0.2 s before the port's STAGE 3 (APD load), so **|d| < 0.2 s is the measurement floor** (run to run +-0.05 - 0.1 s).
- Port: `FARLAND_FXTRACE=1 v13port.py --turbo 0 --trace` (real time). Window = STAGE 3 -> STAGE 4.
  - New trace lines: `CLOCK` (effect clock start), `FXTILE x,y unit delay` (every generic effect entry), `FXSTART / FXEND` (per entry, ms after the clock), `FXBUSY`, `GATE` (wave gate).
  - `tools/origtrace/v19table.py` prints the table (orig / port / d), matching port actions to steps through the SEQ lines.

## 2. What the exe does (and the port now does)

1. **The generic effect (FS1 `0x41cda6`, FS2 `0x424aba`) covers the whole area, not the targets.**
   - For every tile within the radius around the cast tile (shape 0: 0; shape 1: level tier `0x41b660`; shape 3: MAGIC +0x20; shapes 2 / 4 / 5: no sprite) whose map cell has attr0 == attr1 == 0, F.EFFECT + B.EFFECT are created.
   - Exception: an empty tile when the spell targets friends (`+0x30 == 1`), and a unit that is not one of the targets.
   - The start delay is `200 + 150 * ripple rank` (30: 300 steps; FS1 65: `100 + 200 * distance`). So empty far tiles stretch the effect: FS2 4 has 13 entries up to 3800 ms (traced in the original, identical to the port's list), FS1 4 has 21.
   - **Post-setup delay overrides** (FS1 `0x41d19e`, FS2 `0x424e1c`): 5 / 51 -> 1 ms; FS1 32 / 40 / 45 and FS2 10 / 32 / 45 -> 1000 ms; 67..69 -> 100 ms.
2. **The wave is not started at the clock; each spell has a rule.**
   - Entry activation (FS1 `0x41fc94` / FS2 `0x42722d`):
     - `1 4 5 51` restart it at every activation.
     - `2 10 13 45 68` (+ the unit on the tile reacts) and FS1 `3 11 30 34 50 52 53 55 78 79 81` / FS2 `3 11 30 34 35 50 52 53 55 79 81` replay it when it is not playing.
   - Per frame (FS1 `0x41e58d` / FS2 `0x425f9c`):
     - `3 10 21 22 23 32 33 40 44 65 67` start it when an entry shows **pattern 1** (edge: the pattern becomes 1 and the previous one was not). AID's `"P1-12,11-1,0"` shows it twice, so the wave runs again 1.2 s later (original 5.13 s).
     - `41 / 69` once only.
     - `20` / FS1 `82` at pattern 5.
   - With the wave gate (the effect ends after the wave), the window is "last start + wave length": FS2 4 = 3.8 s + MAGIC01 2.8 s + pose; FS2 item 67 = 0.2 s + MAGIC02 2.67 s (2.93 s, was 2.70).
   - FS2 `14 / 54 / 63` (and FS1 63) never start their own wave (a plain "magic03" is fired, no gate): the effect ends at once.
3. **APD scripts (a port parser bug, the biggest single error).**
   - The exe compiler (`0x42dd21`) is a character machine: a command letter (`S P M N @`) selects what the following numbers mean, across spaces and line breaks.
   - FS2 scripts glue commands (`P1-6M0,0`, `S50P48,48`, `P11-13,12,N8`) and wrap long pattern lists onto lines without a `P` (EFLITA, VIS14, HASTE `S50 P32-62 / ,0`, CHAR_xxB).
   - The port read `P1-6M0,0` as the patterns 1..6, 0, 0, and `P14,15,0M0,-40` as 14, 15, 0, 0, **1..40**. FS2 EXPLODE's F.EFFECT lasted 4.0 s instead of 0.8 s.
   - `apd.c` now cuts a token at the next command letter and continues a pattern list over line breaks (50 occurrences in 16 FS2 APDs, 1 in FS1).
4. **FS2 is not FS1.**
   - The port applied FS1's per-spell sequences (`sq_has_seq`) to FS2 numbers. FS2 9 EFLITA, 29 BANISH, 35, 37, 38, 47, 58, 60, 61, 62, 64, 77 are generic or have their own handler.
   - Now FS2 scripts only 12 (same BLIZZARD), 19, 26.
   - The cast pose family (`0x422d04`: CAST2 for 14 37 38 54 60 63 64; CAST3 for 31; FS1 3 for 22-25 51) is per game.
   - **FS2 has no CAST1 fallback** (CHAR_00E / 02E only have CAST1: no pose). FS2 31 = its wave only 1.67 s; 14 / 54 / 63 0.05 s.
   - An FS2 spell without effect entries and without an end-gate handler finishes in its first frame, unless it is in the table `0x428e73` (`12 19 26 28 31 38 47 53 58 64 77 78 82 83` keep the effect alive).
5. **New / corrected sequences.**
   - FS2 19 MDRAGON: COMEHERE 500 ms + 1.65 s, snow 4.0 s, **two palette fades = 1.0 s** until the wave is released; 8.10 s.
   - FS2 26 T_DRAGON: dragon 2.6 s + 0.5, 19 bolts `rand(2000) + 30 ms`, every bolt's pattern 1 restarts MAGIC04; 9.40 s.
   - FS2 29 BANISH: 20 F.EFFECT on random tiles within the range max of the caster, 200 ms apart.
   - FS2 39 METEO: 20 meteors, S_METEO 1/3 else L_METEO, `rand(3000) + 10 ms`; the wave restarts at pattern 10.
   - FS2 53 MARE: MARE on the cast tile + F.EFFECT per target (partial).
   - FS1 / FS2 55 / 81: EFFECTA on the cast tile at 1 ms, EFFECTB on the caster's tile at 1600 ms.
   - FS1 19 MERMAID: the end is "ACTION and the stars have finished" (the old fixed 4.2 s was wrong). ACTION is 7 s, and `0x432c70` returns the pattern NUMBER: wave restarts at patterns 1 / 12 / 24, stars at 35; then a 1.5 s fade tail.
   - FS1 29 / 35: +0.5 s fade tail.
   - FS1 47: the scatter stage lasts 1.9 s (traced, was 4.0).
   - FS1 38 / 9 lost their 4 s minimum (not in the exe).

## 3. Sweep: effect window, original vs port (seconds; d = port - orig)

FS1, self-centred spells (event 15 layout; `cN` = spell id N):

| step | orig s | port s | d |
|---|---|---|---|
| c4-a | 6.95 | 6.92 | -0.03 |
| c9-a | 6.66 | 6.72 | +0.06 |
| c12-a | 7.66 | 7.72 | +0.05 |
| c19-a | 9.35 | 9.02 | -0.33 |
| c28-a | 4.05 | 4.03 | -0.01 |
| c29-a | 6.65 | 6.72 | +0.06 |
| c31-a | 1.88 | 1.63 | -0.24 |
| c35-a | 7.54 | 7.45 | -0.09 |
| c38-a | 3.87 | 3.65 | -0.22 |
| c47-a | 10.33 | 10.15 | -0.18 |
| c58-a | 5.27 | 5.32 | +0.04 |
| c61-a | 2.70 | 6.73 | +4.03 |
| c63-a | 1.56 | 1.60 | +0.04 |
| c64-a | none | none |  |
| c65-a | 4.32 | 4.25 | -0.07 |
| c66-a | none | 0.02 |  |
| c89-a | 5.95 | 4.12 | -1.83 |

FS1 items: all 19 steps within -0.10 .. 0.00 (3.04 - 3.10 s for the 3.0 s HEALING family, 2.2 s for 7 / 8 / 9, 2.8 s for 6). Item 2 (spell 70, no anim) has no effect in both.

FS2, self-centred spells (event 14 layout):

| step | orig s | port s | d |
|---|---|---|---|
| c4-a | 7.30 | 7.22 | -0.09 |
| c9-a | 7.55 | 7.76 | +0.21 |
| c12-a | 5.86 | 5.78 | -0.08 |
| c14-a | 0.06 | 0.02 | -0.04 |
| c19-a | 8.10 | 7.97 | -0.14 |
| c26-a | 9.40 | 9.02 | -0.39 |
| c28-a | 2.37 | 2.32 | -0.06 |
| c29-a | 5.08 | 5.02 | -0.07 |
| c31-a | 1.67 | 1.63 | -0.04 |
| c39-a | 7.37 | 6.82 | -0.55 |
| c53-a | 2.82 | 1.71 | -1.11 |
| c54-a | 0.05 | 0.01 | -0.04 |
| c63-a | 0.04 | 0.02 | -0.03 |
| c78-a | 5.70 | 5.34 | -0.36 |
| c82-a | 1.87 | 1.85 | -0.01 |
| c83-a | 8.37 | 4.83 | -3.53 |

FS2 items: 1 3 4 5 6 155 156 161 162 163 -0.05 .. -0.10 (2.88 - 2.92 s against 2.96 - 3.00; **were -0.28**). 7 / 8 / 9: 1.32 against 1.35 - 1.37. 157 - 160 / 164 / 2: no effect in both.

FS2, targeted spells (`-e` enemy, `-f` friend, `-l` line; V13 layout):

| step | orig s | port s | d |
|---|---|---|---|
| s1-e | 4.77 | 4.62 | -0.15 |
| s5-e | 2.62 | 2.52 | -0.10 |
| s20-e | 4.77 | 4.57 | -0.20 |
| s30-e | 2.05 | 1.95 | -0.10 |
| s23-e | 2.02 | 1.90 | -0.12 |
| s24-e | none | 2.80 |  |
| s34-e | 1.86 | 1.80 | -0.06 |
| s50-e | 1.99 | 1.90 | -0.09 |
| s51-e | 2.42 | 2.32 | -0.11 |
| s52-e | 3.07 | 2.87 | -0.20 |
| s11-e | 3.78 | 3.68 | -0.10 |
| s79-e | 1.92 | 1.83 | -0.09 |
| s80-e | 1.72 | 1.68 | -0.04 |
| s81-e | 3.81 | 3.78 | -0.03 |
| s55-e | 4.37 | 4.30 | -0.07 |
| s40-f | 5.02 | 4.37 | -0.65 |
| s10-f | 4.51 | 4.38 | -0.13 |
| s13-f | 4.15 | 3.98 | -0.16 |
| s45-f | 3.37 | 3.23 | -0.14 |
| s2-f | 3.14 | 3.02 | -0.12 |
| s3-f | 2.46 | 2.37 | -0.09 |
| s21-f | 2.86 | 2.80 | -0.06 |
| s22-f | 5.13 | 4.97 | -0.16 |
| s25-f | 2.67 | 2.87 | +0.19 |
| s32-f | 5.01 | 4.88 | -0.12 |
| s33-f | 2.11 | 2.05 | -0.06 |
| s35-f | 3.58 | 3.48 | -0.10 |
| s44-f | 2.24 | 2.15 | -0.09 |

| step | orig s | port s | d |
|---|---|---|---|
| s71-l | 4.15 | 3.62 | -0.53 |
| s72-l | 2.41 | 2.31 | -0.09 |
| s73-l | 2.28 | 2.21 | -0.06 |
| s74-l | 0.60 | 1.83 | +1.23 |
| s75-l | 2.09 | 2.02 | -0.08 |
| s76-l | 4.11 | 3.62 | -0.49 |
| s77-l | 2.82 | 1.11 | -1.71 |

## 4. Remaining gaps (> 0.2 s) and what they are

**Update V24 (`docs/archive/verify/v24-effect-gaps.md`):** FS2 s77 / c53 / c83 / s40 / s71 / s76 and FS1 c89 are closed (c78 within the original's own spread). FS1 c61 was a harness artefact (not a real difference). Still open there: FS2 c26, FS1 c19 / c31 / c38 / c47.

| step | d | note |
|---|---|---|
| FS1 c61 (猛打) | +4.0 | the original ends in 2.7 s: the screen-cut runner only goes on while `0x43460e` (a sprite redraw test) is true; in the DOSBox run it ends after the pose. The port runs the whole 4 s cut. Environment dependent, not changed. |
| FS1 c89 (THUNDER1 monster spell) | -1.8 | 19 entries equal to the original (350 .. 3350 ms), but the original lasts 2.2 s longer than anim + wave: unknown handler (89 is outside every table). Monster only. |
| FS2 c83 STARDUST | -3.5 | 80 STAR sprites with their own physics (setup `0x4249be`, E `0x428685`); not scripted, the generic path draws the first anim only. Monster only. |
| FS2 c53 MARE | -1.1 | multi-stage handler (stage word -3 .. 2, `0x4278c9`); only the sprites are placed. |
| FS2 s77 CHICK / c78 MISSILE | -1.7 / -0.4 | own sequences (77 is a line walker like FS1 60 / 77, 78: 9 missiles). Not scripted. |
| FS2 s74 | +1.2 | the original window is below the 0.6 s floor of that run (the entry dump sleeps 0.6 s in the poller), not comparable. |
| FS2 s40-f | -0.65, s71 / s76 breaths -0.5 | the pose of the actor (CHAR_02E CAST1A 1.1 s) and the beam end are 0.5 s longer in the original; not traced. |
| FS2 c39 | -0.55 | random meteor times; the landing restart is at pattern 10 (the third step of L_METEO), the remaining 0.5 s is not explained. |
| FS1 c19 -0.33, c31 -0.24, c38 -0.22, c47 -0.18; FS2 c26 -0.39, c9 +0.21 | | fade tails / pose lengths of the special handlers, within the load noise of the poller or just above it. |

## 5. Other bugs noticed

- `FARLAND_FXTRACE` printed misaligned windows when a step produced no action: `v19table.py` now matches by SEQ line.
- The poller records after a step get `step 0`. Every analysis of the older V18 poll files must carry the last non-zero step forward (a missing window in `v18post.py` runs came from this).
- `sq_dim_spell` (the 80 % dim at the effect start) is FS1's list. FS2 `0x4254eb` has the same list without 81 / 62 (no visible effect, not changed).
- The generic effect used `ripple_index` without a bound. A radius above 3 would hit the table end (the original loops forever there; no MAGIC record has radius > 3 on shape 1 / 3 with sprites).
- `docs/engine/battle-fx.md` section 7.3 said every spell draws sprites on the targets only. That is wrong; see its new 7.5.

## 6. Gates

- `cmake -S . -B build3 -G Ninja; ninja -C build3` clean.
- `bash tools/check_all.sh` PASS (rules_test, ai_test, regress smoke).
- `python tools/regress.py --full --exe build3/farland.exe`: **68 runs, 0 not-ok, lost 0, stalemates 0**, won 589 -> 581 against the base commit built separately.
  - 24 of 68 digests changed, 16 with the same won / turn sequence. The effect now lasts as long as the original's in the battles' virtual-time limit: spells with large areas, FS2 anims no longer cut short or stretched. So a fixed 60-minute FS2 run ends one battle earlier in fs2_06..13 and FS1 27 / 29.
- `python tools/uiflow/run_all.py`: **466 check cells passed, 0 failed**.

## 7. Files

- Port `src/battle.c` (`fx_*` area / delay / wave rules, `fx_activate`, FS2 sequences 19 / 26 / 29 / 39 / 53 / 55 / 81, `cast_kind`, FXT trace lines).
- `src/apd.c` (`parse_plist`, token cutting).
- `src/battle.h` (`sq.tail_*`).
- `tools/origtrace/v18poll.py` (entry dump, `V19WORDS`), `v19poll.py` (targeted FS2 steps), `v19table.py` (window table).

## Reproduce

FS2; FS1 with `--game 1`, event 15.

```bash
FARLAND_STOP_AT_BATTLE=1 FARLAND_SAVE_DIR=out/v19/sv2 build3/farland.exe <FS2 data> --fs2 --event 14 --autoplay --autobattle --turbo --nodraw
python tools/origtrace/v15scen.py 2 out/v19/sv2/SAVE30.DAT out/v19/l2 ; python tools/origtrace/v13scen.py out/v19/sv2/SAVE30.DAT out/v19/t2
python tools/origtrace/serve.py --inst 151 --game 2 --save out/v19/inj2/SAVE30.DAT --slot 30
python tools/origtrace/v18poll.py --game 2 --inst 151 --steps out/v19/l2_steps.json --layout out/v19/l2_SAVE30.DAT --out out/v19/o2 --only 1,3,5,...
FARLAND_FXTRACE=1 python tools/origtrace/v13port.py --steps out/v19/l2_steps.json --olog out/v19/o2.log --park out/v19/o2_park.json --layout out/v19/l2_SAVE30.DAT --data <scratch data dir with its own SAVE> --exe build3/farland.exe --out out/v19/p2 --only 1,3,5,... --game 2 --trace --turbo 0
python tools/origtrace/v19table.py out/v19/l2_steps.json out/v19/o2 out/v19/p2.log 1,3,5,...
```
