# V24 - closing the effect-window gaps of V19 (2026-12-03)

Open items of `docs/archive/verify/v19-effect-windows.md` section 4.

The original was re-recorded (hidden-desktop DOSBox instances 190 / 191, `tools/origtrace/v18poll.py` / `v19poll.py`, guest words polled at ~250 Hz with `V19WORDS`). The exe handlers were read in the FS2 / FS1 disassembly (`tools/re/dumpasm.py`, `FS_EXE` = FS2), and the port changed in `src/battle.c` (+ two fields in `src/battle.h`).

Evidence logs stay under `out/v24/` (git-ignored).

## 1. Result (effect window in seconds, original / port, d = port - original)

| gap | step | before (V19) | after | cause |
|---|---|---|---|---|
| 1 | FS2 s77 CHICK | 2.98 / 1.16 = -1.82 | 2.98 / 3.15 = **+0.17** | own walker (see 2.1) |
| 1 | FS2 c78 MISSILE | 6.50 / 5.22 = -1.29 (5.70 .. 6.91 in 5 recordings) | 6.50 / 6.18 = **-0.32** (inside the original's own spread) | own sequence (2.2) |
| 2 | FS2 c53 MARE | 2.87 / 1.75 = -1.12 | 2.87 / 2.88 = **+0.02** | stages 0 / -2 / -3 (2.3) |
| 3 | FS2 s40-f | 5.07 / 4.38 = -0.70 | 5.07 / 4.90 = **-0.17** | start delay 1000 ms (2.4) |
| 3 | FS2 s71-l | 4.04 / 3.62 = -0.42 | 4.04 / 3.93 = **-0.11** | wave restarts per entry (2.5) |
| 3 | FS2 s76-l | 4.11 / 3.62 = -0.49 | 4.11 / 3.92 = **-0.20** | same |
| 3 | FS2 c39 | -0.55 (V19 recording 7.37) | 7.07 / 6.95 = **-0.12** | the original varies run to run (7.07 .. 7.37), no change needed |
| 3 | FS2 c26 | 9.45 / 9.02 = -0.44 | unchanged, **-0.44** | open (2.6) |
| 4 | FS1 c19 / c31 / c38 / c47 | -0.33 / -0.24 / -0.22 / -0.18 | -1.05 (10.06 s recording; 9.35 .. 10.06 in 3 recordings) / -0.30 / -0.22 / -0.25 | not changed (2.7) |
| 5 | FS1 c89 THUNDER1 | 6.09 / 4.10 = -1.99 | 6.09 / 6.12 = **+0.03** | wave restarts at target tiles (2.8) |
| 5 | FS2 c83 STARDUST | 8.40 / 4.82 = -3.58 | 8.40 / 8.38 = **-0.01** | starfield sequence (2.9) |
| 6 | FS1 c61 | +4.0 | **no real difference**: 6.90 / 6.95 = +0.05 | harness artefact (2.10) |

Other steps checked for regressions (original re-recorded): FS2 s72 -0.11, s73 -0.06, s75 -0.09 (unchanged), s74 0.61 / 2.13 (still the 0.6 s entry-dump floor of the poller, not comparable, as in V19).

Systematic: every window of the original is taken from the wave buffer being set, which happens 0.0 - 0.2 s before the port's STAGE 3. So d of -0.1 is the normal offset (median of the V19 sweep -0.09).

## 2. What the exe does

### 2.1 FS2 spell 77 (CHICK), 60 is its sibling

Spells 60 and 77 are the line walkers of both games (`[0x46f700] == 0x3c / 0x4d` in the stage code `0x425c9b..0x425e99`, same code as FS1). FS2 differs for 77:

- the generic setup (`0x4240f4`) puts a `CRACK` entry on the **caster's tile** (F./B.CRACK, hflip by facing, 1.95 s);
- the end gate (`0x428167`) holds stage 0 until that anim has finished;
- only then (stage 1) the chick path is built (`range - 1` steps, stops at attr1 and where the ground rises) and walked from the caster's tile (RUN1 / RUN2, 400 ms per tile, HITMARK on a target's tile).

Original 2.98 s = 0.8 pose + 1.95 CRACK + walk.

Port: `sq_has_seq` knows FS2 77, and `sq_walk_start` has an FS2 variant (start on the caster, CRACK stage -1).

V37 correction (display list, docs/archive/verify/v37-batch-display-list.md): the walk starts one tile ahead of the caster (0x4240f4 steps [0x46f710] once), the whole CRACK runs, and a blocked path means no walk at all.

FS2 60 was not changed (not measured).

### 2.2 FS2 c78 (MISSILE)

Setup `0x4242df`: 6 `UP_MISSILE2` entries at fixed screen offsets from the caster (table per facing at `ebp-0x12c`), plus one `DOWN_MISSILE2` per target.

End gate `0x428311`:

- stage 0 waits for the caster's pose anim (A then B, **not looping**: traced stage 0 = 1.34 s), while the UP pairs are shown at the pose's pattern 4 / 7 / 11 (+16);
- stage 1 waits for the UP anims (0.52 s);
- stage 2 starts the DOWN missiles at 300 ms x k. Each lands on its anim's pattern 0 (target reacts, `0x40dfc3(wave, 0)` restarts the spell wave);
- the effect ends with the wave (MAGIC01 2.8 s): original stage 2 lasts 4.6 - 5.1 s.

Port: `sq` kind 1078 (pose B held non-looping for 78, UP anims after the pose, DOWN at 300 ms x k, wave restart at each landing).

The pattern-driven UP pairs and the exact restart rule are not reproduced. The original's window varied 5.70 / 6.49 / 6.50 / 6.87 / 6.91 over five recordings of the same layout, hence the residual -0.3.

### 2.3 FS2 c53 (MARE)

End gate `0x4278c9` stage word 0 -> -2 -> -3 (traced 0 for 1.82 s, -2 for 0.02 s, -3 for 0.8 s):

- stage 0 plays the MARE sprite alone (`loud` sound at its pattern 4);
- at its end (-2) the target F.EFFECT sprites are shown (delay 1 ms), the targets react and the wave restarts;
- stage -3 waits for them.

Port: F.EFFECT entries start when MARE has ended. MARE (23 steps of 50 ms = 1.15 s) is played at 1150 / 1480 of real speed (`fx.kmil`, new). The original needs 1.48 s after the A pose (the full-screen palette work slows the sprite, the same effect as FS1 29's angel, V18b).

### 2.4 FS2 s40 (HEALING, friend)

The post-setup switch (`0x424e1c`, table `0x425190`) sends 40 through the `cat` case (`0x424f04`) and falls into `0x424f2e`: every entry gets delay **1000 ms** (traced `ents = [.., 1000], [.., 1000]`). V19 had only FS1 40.

Entries then run their 2.5 s anim from the first activation (traced pattern word `0x470108`: 2.24 s .. 4.75 s). `fx_delay_all`.

### 2.5 FS2 s71 .. s76 (breaths)

Class 10 of the activation switch (`0x42722d`, byte table `0x428e22`: 71 .. 76 -> `0x4276fd`) restarts the spell wave at **every** entry activation. With MAGIC01 (71 / 76, 2.8 s) the window is "last activation + 2.8 s". `fx_act_kind` returns 0 for FS2 71 .. 76.

### 2.6 FS2 c26 (T_DRAGON), c39, c9, c19

- c26: traced stage 0 (the dragon) 3.97 s, then the bolt stage to the end: original 5.15 s, port 4.9 s. The port's bolt delays do not matter (`FARLAND_FXSEED` = 1..5: 9.00 - 9.02). The missing 0.25 s is not explained (the original draws the bolt delays from its own RNG). **Open, -0.4.**
- c39 / c9 / c19: the original itself varies by 0.3 - 1.2 s between recordings (c39 7.07 / 7.37, c9 7.55 / 8.74, c19 8.10 / 8.38 / FS1 9.35 / 9.53 / 10.06). A fixed difference below that is noise; nothing changed.

### 2.7 FS1 c31 / c38 / c47

- c31: stage 0 lasts 1.90 s (pose B.CAST2A 0.4 s + wave MAGIC19 1.22 s = 1.62 s in the port). No handler found for the missing 0.3 s (FS1 31 is a generic spell; the gate `0x420f97` only waits for the wave and the entries).
- c38 / c47 show the same 0.22 - 0.25 s.

After the systematic start offset (-0.1), this is within 0.2 s. **Open, -0.3 / -0.22 / -0.25.**

### 2.8 FS1 c89 (THUNDER1, monster)

Spell 89 is outside every table of `0x41fc94`. Traced: the effect ends 3.24 s (MAGIC04) after the **last activation of an entry on a target's tile** (the 3rd target tile starts 2.45 s after the clock, window 6.09 s). I.e. each such activation reacts the unit and restarts the wave. `fx_act_kind` 3 (FS1 89): react + restart.

### 2.9 FS2 c83 (STARDUST, monster)

Setup `0x4249be`: 80 `STAR` sprites with a random (x +-960, y +-720, z = rand(300)).

End gate `0x428685`:

- stage 0 fades the field (blocking);
- stage 1 runs 5000 ms: every 20 ms z -= 20; a star closer than z = 100 reappears at a random position with z += 300. Screen position = centre + (x, y) * 100 / (z + 50); anim `STARn`, n = 4 - min((z - 100) / 50, 4); off-screen = z 0;
- stage 2 hides the stars, restarts the wave (MAGIC20 1.73 s), targets react, palette back.

Port: `sq` kind 1083, fade 0.65 s (fits the total: pose 0.8 + fade + 5.0 + wave 1.73 = 8.4 s).

Port frames show the dark field with the small STAR dots (offscreen capture `FARLAND_ATKSHOTS`). The DOSBox DAC comparison of the star frames was not done.

### 2.10 FS1 c61 (猛打): not a real difference

c61-a and c61-dead ended at 2.8 s in the first recording, but the same steps run **alone** take 6.87 s (c61-b: 6.90 / 6.91 in every recording; port 6.7 - 6.95).

The cut runner (`0x420cf5`) only works in frames where the sprite tick `0x43460e` reports a change. What the harness left running from the previous steps decides that. A harness artefact: **nothing changed**.

## 3. Other bugs / notes

- `FXT POSE <sprite> <anim>` trace line at the cast pose start (names the CAST anim that gives the pose time).
- `FARLAND_FXSEED=<n>` varies the presentation random stream (default 12345, unchanged) to measure the spread of random sequences.
- The poller steps must be recorded in one contiguous list (`--only 32,33,34,35,36`) to get PLAN lines for the port replay. A later `v13port.py` run with another orig log hangs without PLAN lines (use the matching `--olog`).
- `tools/uiflow/run_all.py` needs a Python with Pillow. With the MSYS2 `python` first in PATH, 24 flows error out with `No module named 'PIL'` (use the Windows Python and keep the MSYS2 dir only in PATH for farland.exe).

## 4. Still open

- FS2 c26 -0.44 (bolt stage 0.25 s).
- FS1 c31 / c38 / c47 -0.22 .. -0.30.
- FS1 c19 -0.5 .. -1.05 (original varies 9.35 .. 10.06).
- FS2 c78 -0.3 (original spread 1.2 s).
- FS2 s74 (below the measurement floor).
- FS2 60.

Not done: frame comparison of the new sequences (77, 78, 53, 83) against DOSBox captures; the pattern-driven UP missile pairs of 78.

## 5. Gates

- `cmake -S . -B build3 -G Ninja; ninja -C build3` clean.
- `bash tools/check_all.sh` PASS.
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, **0 not-ok**, lost 0, stalemates 0, won 581 (same as V19).
- `python tools/uiflow/run_all.py`: **466 check cells passed, 0 failed**.

Reproduce (FS2 shown; FS1: `--game 1`, event 15, `v15scen.py 1`):

```bash
FARLAND_STOP_AT_BATTLE=1 FARLAND_SAVE_DIR=out/v24/sv2 build3/farland.exe <FS2 data> --fs2 --event 14 --autoplay --autobattle --turbo --nodraw
python tools/origtrace/v15scen.py 2 out/v24/sv2/SAVE30.DAT out/v24/l2 ; python tools/origtrace/v13scen.py out/v24/sv2/SAVE30.DAT out/v24/t2
python tools/origtrace/serve.py --inst 190 --game 2 --save out/v24/sv2/SAVE30.DAT --slot 30
V19WORDS=46f6f8,46f700 python tools/origtrace/v18poll.py --game 2 --inst 190 --steps out/v24/l2_steps.json --layout out/v24/l2_SAVE30.DAT --out out/v24/o2 --only 24,32,37
FARLAND_FXTRACE=1 python tools/origtrace/v13port.py ... --turbo 0 --trace ; python tools/origtrace/v19table.py ...
```

Stage words used: FS2 `0x46f6f8` (stage), `0x46f700` (spell), `0x470108` (last pattern), `0x46f218` (entry count). FS1 `0x45d440`, `0x45d448`, `0x45d028`.
