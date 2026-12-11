# V17: staff rolls (V10) and sound / music waits (V11) against the original (2026-12-02)

This record compares the staff-roll timings and the sound / music waits of the port against the original.

## Method

- Original: Win95 in DOSBox on a hidden desktop (`tools/origtrace`, private instances 100 / 101, guest RAM polled at 250-300 Hz).
- Port: `build3/farland.exe` (`--turbo` for the scripted runs, real time for the spell runs), `scenesdump` (10 ms grid).
- Tools added:
  - `v14scene.py --game 1 --chain`: FS1 words `0x4635f0 / f4 / 0x463604 / 0x463608 / 0x4635e8`, any number of scenes back to back.
  - `mkscene1.py`: FS1 twin of `mkscene2.py`.
  - `v17scenes.py` / `v17fs1scenes.py`: the tables below.
  - `mkaudio1.py` + `v17audio.py`: script / BGM / voice probe.
  - `v17spell.py` (v13drive with a 250 Hz poller of the spell wave buffer) + `v17spellcmp.py`.
- Method note (as in v14 A1):
  - The exe's scene timers start **after** the picture load (FS1 `0x443658` stores `timeGetTime` into `0x463608`; FS2 n31 / n30 / n24 / n23 restart their clock after the load), or they are absolute from the engine init (FS1 n1 total 9000; FS2 n26 / n27 / n29 / n33).
  - The guest's emulated disk adds 0.1 - 0.7 s of load that no timer sees.
- Every number below is therefore scene-engine time, not wall clock.

## V10 - FS2 (all scenes, one chained run of the original, handler state words polled at 300 Hz)

| STAFF_ROLL | original (ms) | port (ms) | note |
|---|---|---|---|
| 23 | 7958 engine, 389 of it load -> **7569** after load | 7580 | states 1 / 2 / 3 / 4 / 5 at load + 0 / 1022 / 3024 / 4024 / 5524 = the model's rocket 1024, V03C 3024, +1000, +1500 hold |
| 24 | 11154 engine, 130 load -> **11024** | 11030 | |
| 26 | **5999** (absolute, load inside) | 6000 | |
| 27 | **3001** | 3000 | |
| 29 | **9025** | 9030 | fade-out after the 8 s mark |
| 30 | 4206 engine, 196 load -> **4010** | 4000 | |
| 31 | 6508 (v14) | 6498 | |
| 32 ending | **200001** | 200000 | handler states (ms): 2 @ 2000, 3 @ 10002, 4 @ 14001, 5 @ 20004, 6 @ 24001, 7 @ 31001, 11 @ **33054**, 12..18 @ 38053 / 58049 / ... / 158049 (every 20 s), 100 @ 175061, 101 @ 180001, end 200001 |
| 33 | 64121 host (60013 engine, stale counter) | 64100 | |

Before the pass, n32's crawl and its pan table started at 33000 ms. The original's state 11 is first seen at 33054, and the pans follow at +5 s .. +125 s of that clock (38053 ... 158049), so they were 50 ms early.

**Fixed** (`scenes.c f2end_draw`: crawl clock = `el - 33050`; the 180 s / 200 s marks stay absolute). Everything else is within 10 ms (the port's 10 ms scene step).

The original's wall clock for the whole ending is 201.8 s (1.94 s load of the VED pictures before the engine clock exists + 200.0 s), which is where the earlier 200.6 s came from.

### n32 frames (2026-12-07)

18 Ctrl+F5 captures of the original (`v14scene.py --shots`, scene-engine times 6 .. 195 s) against `scenesdump 32 -t<ms>` at the same times:
VED00A / B / C (6 - 28 s) and VED01H / I (178 - 195 s) mean |diff| 0.00 - 0.03 (195 s: 1.9 from the font of the last lines).
The STAFF.LST crawl was too dense: the original advances **size + LINESPACE + 3** per text line (33 px for 24 px, 25 for 16 px) and
`/SPACE/` is **SPACESIZE + LINESPACE** (18 px); blank lines add nothing. The port used size + LINESPACE and SPACESIZE, so at 85 s its text
was about 100 px off. **Fixed** in `credits.c layout_rich`, plus the dialogue's glyph offset (size * 3 / 16 up): every heading and name row
now starts within 1 px of the original's. The scroll speed (24 px/s = (text height + 480) / 145 s) follows from the layout and matched.
The panned pictures VED01A..G are at the same place (0 px at 45 - 125 s, 1 px at 145 - 172 s, one frame of capture latency). What remains
is the glyph shapes (MingLiU in the original, the system font here).

## V10 - FS1 (all scenes of EVENT26 / EVENT50, chained injection, 300 Hz poll of the sub-scene timer)

| STAFF_ROLL | original after load (ms) | port (ms) | load (original) |
|---|---|---|---|
| 1 | 9018 total (absolute 9000 from the init) | 9010 | 0.369 s inside |
| 2 | 4242 | 4230 | 0.434 s |
| 3 | 4615 | 4610 | 0.213 s |
| 4 | 8770 | 8770 | 0.256 s |
| 5 | 5003 | 5010 | 0.103 s |
| 6 | 3363 | 3330 | 0.234 s |
| 7 | 1208 | 1220 | 0.188 s |
| 8 | 6987 | 6830 | 0.415 s |
| 10 | 8003 | 8010 | 0.128 s |
| 9 (ending, 3 chained subs) | 150.014 s host | 150.010 | sub bases at +70 s / +90 s |
| 11 (EVENT50 list, v6-v11 third pass) | 122.1 s | 122.01 | |

n8 is the only difference (+157 ms). Its first flip-book runs 5 x 12 frames of 100 ms, and the original's handler state 1 -> 2 comes at 6148 instead of 6000. The sprite engine adds the frame period to every 100 ms step (about 2.5 ms per step at the guest's 3 ms frames), a frame-rate dependent drift.

**Modelled in V18b** (`scenes.c`, `SPR_STEP_DRIFT10`, n8 only): scenesdump 6990 against the original's 6987. Every other scene is unchanged, 0 - 12 ms as in the table.

Applying the 2.5 ms to every flip-book made n2 +100, n3 +15, n4 +20, n7 +32 ms. Those scenes have no such drift in the original (n2 4242 vs 4230 without). The drift is therefore a property of n8's heavy frames (a scroll motion + two 440x290 flip-books redrawn per pass), not a constant of the engine.

EVENT26 itself (`begin`, original with the dialogue driver, 30 Hz sampler): scene intervals 4.79 / 3.69 / 1.48 s against 5.0 / 3.4 / 1.2 s from the poll above. The sampler's mode-change stamps are +-0.3 s, so use the poll numbers. n9 started 191.3 s into the script and was still running at the end of the sampling (150.4 s observed; port 150.0 s).

Nothing to fix in the FS1 scene timeline.

## V11 - what waits for a sound at all (disassembly of both exes, then the original)

- **No script op waits for a voice or a sound.** `WAVE` (`0x409df0` / FS2 `0x40dfxx`) creates a DirectSound buffer, plays it and returns. The only reader of its status is the 1 s release timer.
  - Polled in the original with `mkaudio1.py` (12 stage01 voices of 0.66 - 4.45 s, then ending 26-001 (32 s) and 26-002 (19 s)): the op after every `WAVE` ran **293 - 304 ms** later (it is `WAIT 300`; 14 WAVE ops, all with the voice buffer still alive). The 26-002 buffer replaced the 26-001 pointer while 26-001 was still playing (no stop).
  - The port: 288 / 336 ms alternating in the turbo frame grid (mean 304).
  - Ends match (no wait in either).
- The only status reads (FS1 `0x41fe4a`, `0x420fb0`; FS2 `0x4273e3`, `0x42787d`, `0x428ad1`, `0x428b21`) belong to **the spell effect's own buffer** (`0x45de54` / FS2 `0x47010c`). The effect ends only when the animations are done **and** that buffer has stopped (`0x420f97 .. 0x420fbd`, `0x428b11`). EDGE (`0x41fe3b`) and STONE replay it.
- `0x44e47b` (FS2 scene sound query) has no caller.
- BGM waits: STAFF_ROLL n0 / n9 wait for the BGM end (done in V10: CD track lengths). `BGM_STOP` yields while the fade counter `0x45e2e0` (FS1) is non-zero.

### BGM fade (`BGM_FADE a b` + `BGM_STOP` + next `BGM`), original vs port

Probe script (`mkaudio1.py`):

```text
BGM 3; WAIT 4000; BGM_FADE 2000 0; BGM_STOP; BGM 5; WAIT 3000; BGM_FADE 1000 0; BGM_STOP; BGM 7; WAIT 2000; BGM_FADE 0 1500; WAIT 3000
```

The original's `MusicDevice` word (`0x45e280`) reads **2 = cdaudio**, where `0x42c74c` returns at once.

| step | original (host s) | port before | port now (`--cd`) |
|---|---|---|---|
| `BGM_FADE 2000 0` -> next BGM op | 15.0044 -> 15.032 = **28 ms** (one frame) | 1248 ms | 0 (same frame) |
| `BGM_FADE 1000 0` -> next BGM op | 18.0035 -> 18.0344 = **31 ms** | 624 ms | 0 |
| `BGM_FADE 0 1500` (fade in) + `WAIT 3000` | no wait, fade counter stays 0 | no wait | no wait |

Port bug: `OP_BGM_FADE` always ran its 32-step timer, and `BGM_STOP` waited for it even with a CD image. The docs said the CD path ignores the fade; only the volume was ignored.

**Fixed**: `audio_cd_device()` (CD image loaded = the exe's MusicDevice 2) makes `BGM_FADE` store its target and return (`game.c`). Without a CD image the MIDI model (0.64 x a, 32 steps, device 0) is unchanged and was not re-measured (the guest cannot be switched to device 0 / 1 without the registry).

### Spell effect windows (the one wave gate), 16 FS2 casts, original

`v17spell.py` drives the original's FS2 battle (the v13 layout / steps) and logs the buffer pointer `0x47010c`: non-zero from the effect setup until the end gate releases it.

Windows (s) with the MAGIC.DAT sound number's WAV length in brackets:

- spell 1 BURST 4.85 (2.80)
- spell 5 FLASH 2.74 (0.40)
- spell 20 THUNDER1 4.88 (3.24)
- spell 30 EDGE 2.11 (0.32)
- spell 34 POISON 1.88 (0.35)
- spell 52 CHARM 3.15 (1.85)
- spell 11 FREEZE 3.80 (2.67)
- spell 80 STONE 1.81 (0.33)
- spell 81 DRAIN 3.80 (1.11)
- spell 40 HEALING 5.03 (2.67)
- spell 2 HEAT 3.13 (1.85)
- spell 21 HASTE 2.87 (0.84)
- spell 25 CHEER 2.65 (1.85)
- spell 33 PROTECT 2.10 (0.22)
- spell 35 LEVITATE 3.58 (2.67)
- spell 41 RESSUREC 2.63 (1.11)

The window equals the caster's CAST pose span (A + B) to 10 ms in all 16 (`v17spellcmp.py`). In all 16 the animation outlasts the wave by 0.8 s or more (smallest margin: CHEER 2.65 vs 1.85), so the wave never extends the effect and the port's missing gate cannot have changed any of these.

It would matter for the longest waves, MAGIC12 / MAGIC24 (4.96 / 4.91 s: spells 12 BLIZZARD, 19 MDRAGON (FS2) and 58 BLOSSM). These are self-centred and not in the v13 step list, so they were **not** measured.

The port's whole cast (real time) is 7.6 - 10.3 s against 8.0 - 11.4 s for the original (mean -0.3 s on the short spells: A pose 0.1 s shorter, `POST_ACTION_MS` 2030). This is outcome dependent (the port replays the RNG with k = 0, so kills / level-ups differ) and not attributable to the wave. No change made.

**Applied (V18b)**: `magic_snd()` plays the spell wave on its own channel (`audio_play_spell`). The effect's end gate adds `&& !audio_spell_playing()`, and `audio_stop_spell()` runs when the effect ends (`battle.c`; FS.EXE `0x420f97..0x420fbd`).

Measured on the longest waves (wave MAGIC12 4.96 s / MAGIC24 4.91 s), self-centred casts of the V15 layouts, original (`v18poll.py`: effect buffer pointer polled at 250 Hz) vs port (real time, `v18post.py`):

| cast | wave | original effect window | port effect | d |
|---|---|---|---|---|
| FS2 12 BLIZZARD (two casts) | 4.96 | 5.85 / 5.83 | 5.78 / 5.77 | -0.06 |
| FS1 12 BLIZZARD | 4.96 | 7.70 | 7.67 | -0.04 |
| FS1 58 BLOSSM (MAGIC24) | 4.91 | 5.34 | 5.33 | -0.01 |
| FS2 19 | 4.96 | 8.18 | 5.78 | **-2.40** (the effect, not the wave: see below) |

In all of these the animation outlasts the wave, so the gate never binds. (It is there for a wave longer than its animation; none of the 16 + 4 measured casts has one.)

The window of FS2 19 (the original's cast pose lasts 8.2 s, CAST1A 1.1 s + CAST1B 7.1 s) is 2.4 s longer than the port's. The port plays one effect sequence per MAGIC id, and FS2's 19 is a different effect from FS1's 19 (MERMAID). It is not wave related (open, see v18 doc 5).

## Other differences found

1. **Voice overlap (REVERTED by owner decision, deliberate deviation)**: a new voice interrupts the playing one again. The original lets both play; the owner judges that poor.
   - Former text: **Voice overlap (fixed)**: `audio_play_voice` replaced the playing voice; the exe never stops the old buffer (script-semantics 1.7). The old voice now moves to a free SFX channel and plays on.
2. **`scenesdump` did not link** (`apd.c` needs three `map_shared_palette_*` symbols): stubs in `tests/scenes_stub.c`. Its length search now steps 10 ms (was 100).
3. Script `WAVE "*name"` (loop flag). 13 FS2 event files use it (00 02 04 05 07 08 09 11 12 14 15 16 17); FS1 has none. **Implemented (V18b)** from the disassembly of FS2 `0x40e010` (the script handler is `0x4117f6`):
   - `*` -> loop flag 1; an empty name -> a NULL name pointer.
   - The exe keeps a table of **16 buffers** (`0x4637a8`). A call takes the first free slot (all 16 full: slot 0 is stopped, released and reused), plays the buffer (Play flags = loop) and arms a 1 s timer (id `0x2328 + slot`) that releases the buffer once it is no longer playing.
   - A looping buffer is never "no longer playing", so it runs until it is stopped. The only stop is the NULL call: **`WAVE ""` stops and frees slot 0** (file pattern: `*church` ... `WAVE ""`, `*rumbling` ... `WAVE ""`). Nothing else touches the table (no stop on label / scene / battle).
   - The port keeps the same 16-slot table (`game.c OP_WAVE`, `audio_play_wave / audio_wave_alive / audio_wave_stop`): a slot is occupied while its sound is alive, `*name` loops, `WAVE ""` stops slot 0, and a full table steals slot 0.
   - Not measured in the guest: the 1 s release tick of a finished one-shot is ignored, so a slot frees at the end of its sound instead of up to 1 s later.
   - FS1 (`0x409df0`) has one current buffer and no loop ever appears.
4. The port's autoplay waits 1500 / 2500 ms after a click when a voice plays (harness policy, `game.c`). The original driver advances after 800 ms, so dialogue timelines of autoplay runs differ by that, not by the game.
5. The original's `STAFF_ROLL` flip-book steps drift with the frame period (n8, +2.5 ms per 100 ms step at 3 ms frames): modelled for n8 only (see the V10 FS1 table note).

## Gates

- `cmake -S . -B build3 -G Ninja; ninja -C build3` clean.
- `bash tools/check_all.sh` PASS.
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, 0 not-ok, no differences against a build of the previous commit (the fade fix only changes waits, not outcomes).
- `python tools/uiflow/run_all.py`: 466 passed, 0 failed.

### FS1 n11 (EVENT50 staff list) is black in the original: an original bug (2026-12-07)

Eight Ctrl+F5 captures of the original during STAFF_ROLL 11 (injected after `FADE_OUT 32`, as in EVENT50) are all-zero frames for the whole 121 s; only BGM 25 plays.
Not the script fade: with `FADE_IN 0` before the scene the frames stay black. Palette entries 244 / 245 hold the text colours (FD FD FD / 05 06 06) in
the current, base and target palettes all along. Cause: the g7 setup (`0x445ecf`) calls the layer-order routine `0x43f81e` with the single argument 1
and no `-1` terminator; the routine walks the caller's stack for up to four entries and only writes the terminator after them, so the order list
`0x463498` read live is `1, 1, 2, 0, -1`: the stale layer 0 (black page) is composited last, over the text layer. Writing `1, -1` there in the guest
during the scene makes the STAFFLST.TXT crawl appear (3.5k / 8k lit pixels at 8 / 23 s). The port draws the crawl (the designed screen); listed in the
README as a deliberate difference.
