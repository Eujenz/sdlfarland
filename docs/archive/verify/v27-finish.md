# V27: finishing pass (2026-12-03)

Code and RE of the audio leftovers, the EXP-meter sound regression, the mouse-mapping test, and the status of the V20-V26 small items.
No original frame, trace or save is committed. Port: `build3/farland.exe`.

## 1. Closed in this pass

| item | result | evidence |
|---|---|---|
| FS1 spell 64 plays `magic03` | FIXED | `0x41d2a4` plays `magic03` through `PlayWave` in the post-effect switch; MAGIC07 is loaded and never started. `fx_ff_spell` now includes it (real-time run: `audio: play sfx WAVE/MAGIC03.WAV` at the effect clock, no MAGIC07). |
| FS1 spell 77 BOWL loop | FIXED (loops until the process ends, as the original) | `0x409df0` / `0x409e86` / `0x420fd2`: nothing stops or releases a looping buffer (`docs/engine/audio.md` section 4). Port: `audio_play_wave(BOWL, loop)`, never stopped; FS2 has no `bowl`. |
| FS1 `magic09` | FIXED | `0x41ff5b` belongs to spell 9 PHOENIX (byte table `0x421304`, case 4 of `0x41fc94`), entry 0. Entry 0: palette `(v + 192) / 2` in 4 ms + `magic09`; entries 1..29 restart the spell wave; the last entry flashes and fades back in 16 ms. Real-time run: `MAGIC09.WAV` then MAGIC01 restarts. |
| FS2 `loud` | FIXED | `0x427b70` is stage 0 of the end gate of spell 53 MARE (table `0x428ea3`, index spell - 12): once per cast when the MARE sprite shows pattern 4. Code path only (the FS2 first battle is too long in real time to reach a cast headless within the time limit). |
| cheat-code sounds | NOT APPLICABLE | the port has no cheat codes (`docs/engine/audio.md` section 3). |
| real mouse window -> game mapping | FIXED (test added) | `video_map_event_with` / `video_layout_rect` split out of `src/video.c`; `tests/video_map_test.c` (30 checks: 1:1, 2x, bars left / right / top / bottom, border clamp, high-DPI ratio 2 with and without bars, stretch, relative motion, button up, windowID 0 and another window untouched, other event types ignored); in `tools/check_all.sh`. |
| V7 acted-unit title grey | CLOSED (earlier) | `v22-mouse-ui.md` section 3: the three popups (moved, moved + acted, fresh) were captured from the original and match the port pixel for pixel; the ROADMAP row was stale. |
| a11 unit 8 state-9 records | CLOSED (earlier) | `v21-fs2-story.md` F2: op 1D turns `hp == 0` / `state == 1` records (state-9 stubs with max hp 0 included) into hp 1 / state 0; fixed in `refill_units`. |
| EXP sound gone (owner report) | FIXED | `docs/engine/audio.md` section 7: `meter` restarted by handle every 20 ms tick at -8 dB, `levelup` by handle at the threshold tick; `tools/se_probe.py` counts METER restarts in both games. |
| `PlayWave` argument is a volume | FIXED | `0x409fd8` = `SetVolume` (vtable `+0x3c`; `0x40a000` calls `GetVolume`, `+0x18`). Map-19 thunder, `fall`, SYS 4 `magic04` are quieter, not lower in pitch; FS1 19 volume steps (patterns 1 / 12 / 24 -> -12 dB, 6 / 17 / 43 -> 0 dB, each restarts the wave). |

## 2. Not closed here (no new original measurement was run)

The original-side items need a fresh DOSBox recording chain (injected layouts, step lists, 250 Hz pollers); the old chains under `out/` are gone and were not rebuilt in this pass.

- **FS1 c19 (MERMAID)**: with `act.t + 9000 ms` as a hard cap the port's window is 9.02 s (original 9.35 / 9.53 / 10.06). Removing the cap shows the natural end is **10.45 s with a 1.4 s pose and 11.75 s with a 2.7 s pose** (clock + 9.05 s), i.e. the cap, not the sequence, was setting the window. The windows depend on the caster's pose, which the three original recordings do not separate, so neither value can be called a match. The cap stays (it keeps c19 closest to the original); the new 6 / 17 / 43 wave restarts do not change the end. Open.
- **FS2 c26 -0.44 s, FS1 c31 / c38 / c47 -0.22 .. -0.30 s**: unchanged; the V24 analysis stands (stage lengths traced, the missing 0.25 - 0.3 s has no handler).
- **FS2 shop row and quantity dialog, FS2 loot pickup**: no capture comparison made in this pass.
- **Effects 77 / 78 / 53 / 83 frame-by-frame**: lengths match (V24), no frame comparison made.

## 3. Gates

- `bash tools/check_all.sh`: PASS (build, rules_test, ai_test, detect_test, video_map_test, wave_test, wave_scan, se_probe, regress smoke).
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, not-ok 0 (audio and a draw-only palette layer changed; no game state, so no digest changes).
- `py -3.13 tools/uiflow/run_all.py`: 478 check cells passed, 0 failed.
