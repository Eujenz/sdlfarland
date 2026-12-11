# V28: the original-side measurements that V27 left open (2026-12-03)

The "old recording chains under out/" were not gone: `tools/origtrace` (`serve.py`, `v18poll.py`, `v13port.py`, `v19table.py`) still works. Two traps cost time and are recorded here:

- the injected save must be named `SAVE30.DAT` (`serve.py --save` copies it under the host file's own name: `l1_SAVE30.DAT` was ignored and the guest loaded the owner-image slot, a 3-member party);
- about every second hidden Win95 boot stops at `While initializing device IOS: Windows protection error`: `tools/origtrace/v28boot.py` boots until the layout really is in the guest.

New tools (all under `tools/origtrace/`, nothing original is committed; evidence under `out/`, git-ignored):

- `v28rec.py`: `v18poll.py` / `v19poll.py` plus **DOSBox's own AVI capture** (Ctrl+Alt+F5). The hidden DOSBox records a ZMBV video at 70.01 fps with the **mixer output as 44.1 kHz stereo audio**, so frames and sounds of the original are available after all. Ctrl+Alt+F5 also reaches the guest, where F5 with a unit selected opens the cast question: the capture is toggled only while nothing is selected.
- `v28avi.py` (stream frames / audio / activity / contact sheets), `v28wav.py` (finds a game WAVE in the AVI audio by normalised cross-correlation: start time, correlation, play gain), `v28fcmp.py` (frame-by-frame comparison against `FARLAND_ATKSHOTS` port frames, searches the time offset), `v28shop.py` (FS2 shop captures, see 4).

A recording slows the emulator a little (windows 2 - 5 % longer), so every window below is from poll-only runs.

## 1. Effect length

Original = `v18poll.py` 250 Hz (spell wave buffer set -> released), port = `v13port.py --turbo 0`, `v19table.py` (port window now STAGE 2 -> STAGE 4).

| step | original (s) | n | port before | port now | verdict |
|---|---|---|---|---|---|
| FS1 c19 MERMAID | 9.34 9.35 9.36 9.37 9.37 9.39 9.40 9.47 | 8 | 9.02 (-0.37) | 9.43 (+0.04) | FIXED |
| FS1 c31 | 1.92 x 6, 1.93 x 2 | 8 | 1.63 (-0.29) | 1.93 (+0.01) | FIXED |
| FS1 c38 | 3.91 x 4, 3.92 x 3, 3.93 x 2 | 9 | 3.65 (-0.27) | 3.87 (-0.06) | FIXED |
| FS1 c47 | 10.33 10.35 | 2 | 10.17 (-0.18) | 10.33 (-0.01) | FIXED |
| FS2 c26 T_DRAGON | 8.99 9.19 9.45 (V24) | 3 | 9.02 (-0.44 against the single V24 run) | 9.18 | MATCHES-WITHIN-VARIANCE (the FS2 original itself varies 0.46 s) |
| FS2 c19 | 8.17 8.17 8.51 | 3 | 7.97 | 8.12 | within |
| FS2 c53 MARE | 2.78 2.79 2.80 2.82 | 4 | 2.88 | 2.90 | within |
| FS2 c78 MISSILE | 5.71 5.71 5.81 (V24: 5.70 .. 6.91) | 3 + 5 | 6.18 | 6.18 | within the 1.2 s spread |
| FS2 c83 STARDUST | 8.37 8.37 | 2 | 8.38 | 8.42 | within |

FS1 windows are very stable (spread 0.01 - 0.13 s), so the old "-0.2 .. -0.3" was real, not noise. Where it came from (c31, audio + video of one recording, times in capture seconds):

| event | time |
|---|---|
| cast question closes (first changed frame) | 25.70 |
| first frame of the cast pose | 25.83 (**0.13 s of standing still**: the caster's CHAR_xxE sheet and the wave are loaded; c38: 44.67 -> 44.82, 0.16 s) |
| `MAGIC19` starts (correlation 0.97, gain 1.00) | 26.275 = pose + 0.44 (port: clock at +0.40) |
| `MAGIC19` ends | 27.49 |
| gate released (poll: buffer -> 0) | about 27.63 (**0.13 s after the wave stopped**; c38: `MAGIC23` ends 48.36, release 48.53) |

So the original adds about 0.14 s before the pose and 0.13 s after the wave: the sound buffer's status lags the mixer. Port (`src/battle.c`):

- `WAVE_TAIL_MS` 130: the wave gate counts from the moment the wave stopped (only if it was audible; turbo runs have no gate);
- `CAST_LOAD_PAUSE_MS` 140 at the start of stage 2 for spells that show a cast pose (not items, not FS2 14 / 31 / 54 / 63 which have no pose);
- both skipped for FS2 53 / 77 / 78 / 83, whose V24 sequences were fitted to window recordings and already contain this latency (adding it overshot by 0.3 - 0.7 s);
- the c19 cap `act.t + 9000` is 9250 for FS1 19 (the natural end of the port's MERMAID sequence is 10.45 s, the original ends at 9.34 - 9.47 including the 0.14 s pause).

Side effect on windows measured before (not re-recorded): items / s40 / s71 - s76 / c39 had d between -0.05 and -0.2 and move by +0.13 to about 0; FS1 35, 4, 89 had d about 0 and move by +0.13 (inside the original's own spread).

## 2. FS2 shop

**Blocked (not compared).** The shop scene was injected the way FS1's was (`v28shop.py`: port-written `--fs2 --event 0 --label store|weapon` save, EVENT00.DAT whose `restart` is re-pointed to the label, on the Win95 image before boot). FS2 loads the slot, then returns to the title's load dialog at once (a screenshot series shows the dialog with an empty list, then, after one Enter, the Windows desktop). The hub save has none of the state the hub needs (town block, stage -1), and driving the hub to a shop needs the mouse, which does not reach the guest. Not solved in this pass.

What could be done without a capture: the dialog templates of both exes (`tools/re/dlgdump.py`, ids 150 / 151 / 152) were read.

- 150 FS2: 207 x 213 DU (FS1 205), buttons 買 (148,169) / 隨身一覽 (148,184) / 離開 (148,199), each 56 x 13; already in the port (V22 measured the window on the original).
- 151 (quantity): same size and controls in both games, label `所持金額` (36 DU) in FS2.
- 152 (who buys), **FS2 differs from FS1**: group box 88 x 80 (FS1 76), buttons at y 83 (FS1 80), 41 x 14; the port drew FS1 geometry for both. Changed for FS2 (`src/ui.c`: group 158 px, buttons 6 px lower). Unverified against a capture.

## 3. FS2 loot pickup

Not measured live (same reason: no FS2 hub / chest reachable by keys). Read from the exe instead: FS2 `0x41fff1` is the same code as FS1 `0x418cf1` (message function `0x44690e` = `0x43e614`, the modal wait), and it shows three port errors that FS1's V26 fix had left in FS2 / in both:

| point | exe | port before |
|---|---|---|
| distance | loot taken only at distance 0; distance 1 is the hidden-object reveal (state 9 in FS2) | FS2 took it at distance 1 |
| item | message `獲得%s`, then AddItem(acting unit): equipment (class 0..2) into the unit's own four pack words, anything else into the shared inventory (<= 9999, needs a free slot); on failure the chest stays and `但是已經無法再持有了` (FS2) / `可是已經不能再拿下去了` (FS1) is shown | **the item was never added** (lost in both games); message `得到了` + name |
| modal wait | every one of these messages waits for a key / click | FS2 timed 1.5 s; the hidden-object message also timed |
| hidden object | `發現了什麼！` (FS1) / `發現什麼了！` (FS2) | FS1's text for both |
| script | FS2 then runs label `get<item id>` of the episode (only EVENT99 has `get122 / get126 / get164`) | not run |

All fixed in `src/battle.c` (`pickup_add_item`, `banner_end` with a queued second message, `get%03d` through `game_hook`) and `tools/gen_ui_strings.py`. Autobattle runs keep taking FS2 loot at distance 1 (the harness never walks onto a chest; its economy is unchanged). The 13 regress digests that differ from master (counts of turns, won +-1) come from the item loot now reaching the packs / inventory in both games.

## 4. Effects 77 / 78 / 53 / 83, frame by frame

`v28fcmp.py`: every port frame (100 ms of game time from the effect start) against the AVI frame at the best offset; share of pixels differing by more than 8 per channel after the 6-bit DAC.

| effect | before | after | what was wrong |
|---|---|---|---|
| FS2 83 STARDUST | 59 % | 17 % | the original turns the **map completely black while the unit sprites keep their colours** (and the stars are white points); the port faded the whole surface to 85 % (map visible, units dimmed). Now the map palette entries 0x20..0x90 go to 0 (`palfx`), restored with the wave |
| FS2 53 MARE | 47 % | 19 % | the field darkens to about 70 % (mean brightness 106 -> 76 in 1.2 s) while MARE rises and returns at the end; the port did not dim. Now `pal_fade(72)` at the `loud` pattern |
| FS2 78 MISSILE | 12 % | 12 % | nothing found: the remaining share is water / idle animation (same 2 - 3 % floor as the quiet frames) |
| FS2 77 CHICK | | | **not compared** (needs the targeted step list; no recording was made in this pass; length matched in V24) |

## 5. Sounds (from the AVI audio)

| item | original | port |
|---|---|---|
| FS1 spell 9 PHOENIX | `MAGIC09` starts at 9.264 s (correlation 0.70, gain 0.96); the frame before the flash is at 153 (mean, scene 78), the next one 250, fading back to 82 in 0.55 s: the lift `(v + 192) / 2` (about 135 for this scene) is one 14 ms frame and is not isolated at 70 fps, but the order lift -> white flash -> fade and the wave at the same instant agree with V27 | unchanged |
| FS2 spell 53 `loud` | `LOUD` once at 7.417 s of the capture (correlation 0.63, gain 0.97), 0.34 s before the MARE brightness drop begins | as V27 (once per cast) |
| EXP `meter` tick | `METER` heard at gain 0.41 / 0.42 (FS1 / FS2) = -7.7 dB, i.e. the -8 dB of V27 (repeated restarts: only the last one is audible whole) | unchanged |

## 6. Gates

- `bash tools/check_all.sh`: PASS.
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, not-ok 0.
- `py -3.13 tools/uiflow/run_all.py`: 478 cells passed, 0 failed.

Reproduce (FS1; FS2 `--game 2`, `l2`, `inj2`):

```bash
FARLAND_STOP_AT_BATTLE=1 FARLAND_SAVE_DIR=out/v28/sv1 build3/farland.exe <FS1 data> --event 15 --autoplay --autobattle --turbo --nodraw
python tools/origtrace/v15scen.py 1 out/v28/sv1/SAVE30.DAT out/v28/l1      # then copy l1_SAVE30.DAT to out/v28/inj1/SAVE30.DAT
python tools/origtrace/v28boot.py 288 1 out/v28/inj1/SAVE30.DAT
python tools/origtrace/v18poll.py --game 1 --inst 288 --steps out/v28/l1_steps.json --layout out/v28/l1_SAVE30.DAT --out out/v28/o1a --only 7,14,19,21,22   # poll only
python tools/origtrace/v28rec.py  --game 1 --inst 288 ... --only 14                                                                                   # with AVI
FARLAND_FXTRACE=1 python tools/origtrace/v13port.py --steps ... --olog out/v28/o1a.log --park out/v28/o1a_park.json --layout ... --data <scratch data dir> --exe <abs build3/farland.exe> --out out/v28/p1 --only 7,14,19,21 --game 1 --trace --turbo 0
python tools/origtrace/v19table.py out/v28/l1_steps.json out/v28/o1a out/v28/p1.log 7,14,19,21
```
