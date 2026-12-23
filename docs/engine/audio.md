# Audio audit: music, sound effects, footsteps (FS1 + FS2)

Status as of 2026-12-03. Traced from `FS.EXE` of both games (read only). Addresses are FS1 / FS2 where they differ. Port code:
`src/audio.c` (mixer, MIDI), `src/apd.c` (sound events of the anim scripts), `src/battle.c`, `src/ui.c`, `src/weather.c`, `src/game.c`.

## 1. What was wrong (owner report: no music, wrong attack sounds, no footsteps)

| symptom | root cause | fix |
|---|---|---|
| No music (MIDI) | `PlayBGM(n)` (FS1 `0x41606e`) opens **`midi\bgmNN_gs.mid`** (path kind `0x11`). That file is only a ~1 s Roland GS **set-up file** (GM reset, GS reset, reverb / chorus; 700-940 bytes, no notes). The song is **`midi\bgmNN.mid`** (30-70 KB, kind `0x10`): the main loop (`0x41b32a`, tick function) starts it as soon as the set-up file has finished playing (`0x42c955` = "is playing" is 0 and the "second stage started" flag `[0x45cfc8]` is 0), with loop flag `bgm != 0x15`. The port played only the `_GS` file, so the MCI back end "succeeded" and played one second of silence. | `src/audio.c`: one timeline = set-up events, then the song; a loop restarts at the song. The SDL_mixer back end (non-Windows) plays the song file too. Turbo (regression) keeps its old virtual BGM length (the set-up file's ~1 s) on purpose: with the real song length event 0 of FS2 ends a different script step at its time limit (digest `fs2_00`), because the scenes wait on "BGM playing". |
| (secondary) MIDI route | MCI `sequencer` plays into the MIDI Mapper. A PC with the new Windows MIDI Services (or no mapper) can leave that route without sound, and MCI calls stalled the main loop for 70-100 ms. | MCI is gone. Own SMF player thread on `midiOutOpen(explicit device)`: `FARLAND_MIDI_DEVICE` (number or name part), else the device named "GS Wavetable", else device 0, else the mapper; the chosen device is logged. Volume / fades are CC7 per channel (what the exe's own SMF player does, `0x42b415`), no `midiOutSetVolume`. |
| Attack sounds wrong | The port played `SWING.WAV` for every attack and `BATTLE01.WAV` for every damage number: guesses. The exe has **no wave call for a plain attack at all**. Attack, hit, fall and footstep sounds are **events inside the APD anim scripts** (section 2): `P(10)24,25` plays `WAVE\BATTLE10.WAV` when pattern 24 is shown. The port skipped every `(n)` as "a modifier that changes nothing". | `apd.c` compiles the events, plays them through `audio_play_battle_se`. `SWING` stays only for spell 65 (`0x41d6a4`), as in the exe. |
| No footsteps | Same mechanism: `RUN1` / `RUN2` of every `CHAR_xxB` carry `(7)` (FS1) or `(01)` (FS2). `run.wav` is never played by the exe (no code references it). | same fix |

## 2. APD sound events (`(n)` in the anim script)

Compiler `0x42dd21` (FS1): the character `(` calls `0x42f453`: text up to `)`, optional `#` (indirect through the word table `0x45deb4`;
**no shipped script uses `#`**, ignored), number `n` -> a sound word + a flag byte that go with the **next number token**; for a range `a-b`
the sound belongs to the last entry `b` (`0x42ea36`). Compiled entries copy the sound with them (`N` padding / repeated steps repeat it).

Runtime: when a sprite is created the anims it can play are scanned (`0x425613`); each sound number is loaded once as `wave\battle%02d.wav`
(`0x425821`, table `[0x45e0dc]`, one DirectSound buffer per number, shared by all sprites) and each sound is recorded as (entry index, buffer)
(`0x4259d9`, max 32 per sprite). The per-frame sprite manager (`0x423a23`) calls `0x423b2c`: every recorded event whose entry index is
`<=` the sprite's current entry index fires **once**, in order: `0x409da3(buffer, 0)` = if the buffer is still playing, stop + rewind
(`0x409f0d`), then `Play(0, 0, 0)`. No volume or pan change. So: the sound starts when the entry becomes current (first entry at the
first tick; every loop of a looping anim fires again), and a number that is still playing restarts instead of overlapping.

Port: `ApdEntry.snd`, `apd_fire` (called from `apd_play` / `apd_update`), `apd_sound_cb` = `audio_play_battle_se(n)`: `WAVE/BATTLEnn.WAV`,
12 mixer channels, a channel playing the same number is restarted. Previews that are not sprites of the game (roster / panel stand poses in
`bui.c`) use `APD_MUTE`. The 24 top-level SFX files are decoded once and copied per play (a footstep per tile must not hit the disk).

Numbers used (count of script occurrences; anim names without the `F.` / `B.` prefix):

| game | anim | numbers (BATTLEnn.WAV) |
|---|---|---|
| FS1 | `RUN` / `RUN1` / `RUN2` | 7 (every race), 17 (RUN1), 9 (RUN2) of three special races |
| FS1 | `ATTACK1`..`ATTACK6`, `DASH_ATTACK*` | 10, 6, 2, 11, 20, 12, 13, 1, 3, 4, 7, 8, 14, 21 |
| FS1 | `DOWN1` (knocked down) | 5 |
| FS1 | `CAST1A` / `CAST1B` / `CAST2A` | 2, 1, 3 |
| FS1 | `HITMARK` | 18 |
| FS2 | `RUN1` / `RUN2` | 1 (8 on two) |
| FS2 | `ATTACK1`..`ATTACK5`, `DASH_ATTACK*` | 3, 4, 5, 6, 7, 2, 8, 9, 21 |
| FS2 | `DOWN1` / `DOWN2` / `TAKE_OFF1` / `TOUCH_DOWN1` | 8, 5 / 8 / 8 / 8 |
| FS2 | `CAST1A` / `CAST1B`, `HITMARK` | 2, 18 |

FS2 has only `BATTLE01..09, 13, 18`: `(21)` (8 scripts) and any other number without a file stay silent in the original too (the
DirectSound load fails, `0x40e43a` returns 0). FS1 has `BATTLE01..18, 20, 21` (no 19, never used).

## 3. Wave call sites of the exe and the port

`wave\%s.wav` = path kind `0xF` (`0x43dc46` FS1, `0x445e11` FS2). The exe uses DirectSound only (no `PlaySound`); there are two entry points:
`PlayWave(name, freq_delta, loop)` (FS1 `0x409df0`, FS2 `0x40e010`: one "current buffer" at `[0x451848]`, released by a 1 s timer when it has
stopped; **`PlayWave` itself never stops a buffer** (a looping one plays until a script WAVE with an empty name stops it); `NULL` as name is a no-op) and `LoadWave(name)` (`0x40a14b` / `0x40e43a`:
create a buffer, no play; used for the spell wave `[0x45de54]` and the APD buffers above).

### 3.1 FS1 (`FS.EXE` of FS1)

| game event | call site (function) | file | port before | port after |
|---|---|---|---|---|
| script op `0x10` WAVE (voice, SFX, `*name` loop) | `0x40d36e` | name from the event | ok (`audio_script_wave`, 16 slots) | unchanged |
| player phase start from op `0x1D` | `0x40db35` (`0x40c3b1`) | `myturn` | ok | unchanged |
| new player phase (state 0) | `0x41b590` (`0x41b484`) | `myturn` | ok (`battle.c`) | unchanged |
| shop dialog: two buttons | `0x40f606`, `0x40f987` (`0x40e862`) | `register` | ok (`ui.c` `sfx_register`) | unchanged |
| equipment panel / consumable panel | `0x43997e` (`0x4393fa`), `0x43ad40` (`0x43a58a`) | `register` | ok | unchanged |
| SYS sub-commands (weather / map effects) | `0x40fc58` (freq -1400), `0x410613` (`0x40fb30`) | `magic04` | ok (`weather.c`) | unchanged |
| map background anim | `0x41a7e5` (`0x419766`); `0x419882` fall, `0x4199a8` magic04 preloads | `magic04`, `fall` | ok (`weather.c`, `game.c`) | unchanged |
| EXP meter: level threshold | preload `0x40385b` (`0x402f51`), played **by handle** at `0x4033b8` when the EXP crosses the next level; `LevelUp` `0x437bc8` | `levelup` | played once when the meter *started* | **fixed**: at the threshold tick (section 7) |
| EXP meter: every 20 ms tick | preload `0x40383e` (volume -800), played **by handle** at `0x40352f` | `meter` | **missing** (was only loaded) | **fixed**: restarted once per tick (section 7) |
| click on an empty tile (no unit dialog) | `0x417a07` (`0x41622e`) | `meter` | ok | unchanged |
| pick up loot (distance 0) | `0x418d84` (`0x418cf1`) | `find` | **missing** | ok (`battle.c` pickups) |
| hidden object found (distance 1) | `0x418e56` | `find` | **missing** | ok |
| save a game | `0x417b13` | `find` | ok (`ui.c`) | unchanged |
| cheat code "welcome to farlandsaga" and cheat-flag keys | `0x41612c`, `0x417d11`, `0x417d52`, `0x417e60` | `levelup` | not implemented | **not applicable**: the port has no cheat codes (no keyboard cheat, no cheat flag), so these call sites have nothing to hook; the owner's cheat list is not part of the remake |
| spell wave (MAGIC.DAT `+0x2e`) | `0x41b8e7` (`0x41b6c0`, load) played at the effect clock start | `magicNN` (own buffer `[0x45de54]`) | ok (`audio_play_spell`, gate `audio_spell_playing`) | unchanged |
| spell 62 SHOUT | `0x41d262` (setup switch), `0x41df98` (clock switch, by handle) | `gather` with the cast pose (+90 ms), then **its own wave MAGIC20** at the effect clock (+1490 ms) | **missing** (played MAGIC20) | **fixed 2026-12-13**: both (the first audit read `gather` as a replacement) |
| spell 63 | `0x41d283` | `magic03` with the cast pose (no wave gate) | ok | **fixed 2026-12-13**: at the setup, was 1.6 s late |
| spell 64 | `0x41d2a4`, own wave by handle | `magic03` at the setup, its own MAGIC07 with the first star (+1810 ms) | plays its own MAGIC07 | **fixed 2026-12-13**: both |
| spells 22-25 (cast pose B) | `0x41d660` (`0x41d5b3`) | `magic07` | ok (`cast_b_sound`) | unchanged |
| spell 65 (cast pose B) | `0x41d6a4` | `swing` | ok | unchanged (the only SWING) |
| spells 83-88 effect start | `0x41d770` | `battle15` | ok | unchanged |
| spell 37 VULTURE | `0x41db66` | `whistle` | **missing** | ok |
| spell 38 OSTRICH | `0x41dbd6` (arg2 = 1) | `horse` | **missing** | ok |
| spell 61 | `0x41df65` | `fault` | ok | unchanged |
| spell 77 BOWLING | `0x41dfc3` (loop) | `bowl` | plays once | **fixed**: a looping buffer that is never stopped (section 4) |
| spell 60 | `0x41e137` | `battle08` | ok | unchanged |
| spell 19 at pattern 35 | `0x41eab9` | `magic07` | ok | unchanged |
| spells 29 / 58 end | `0x41ee3b`, `0x420c73` | `magic13` | ok | unchanged |
| spell 62 crash stage | `0x41f240` | `battle13` | ok | unchanged |
| spell 9 PHOENIX, entry 0 | `0x41ff5b` (activation switch `0x41fc94`, case 4 = `0x41feb2`) | `magic09` | missing | **fixed** (section 4) |
| bowling "stop" | `0x420fd2` (`PlayWave(NULL)`) | (no-op in the exe) | n/a | n/a (kept: nothing stops the loop) |
| **plain attack, hit, knock-down, footstep, hit mark, cast pose** | APD `(n)` events, `0x423b2c` | `BATTLEnn` | **SWING per attack, BATTLE01 per number, no footsteps** | ok (`apd.c`) |

### 3.2 FS2 (`FS.EXE` of FS2)

| game event | call site (function) | file | port before | port after |
|---|---|---|---|---|
| script op WAVE | `0x40e010` handler | name from the event | ok | unchanged |
| EXP meter / level up | `0x403ac2`, `0x403adf` (`0x40313d`), `0x43f907` (LevelUp) | `meter`, `levelup` | ok | unchanged |
| shop, panels | `0x416ba8`, `0x416f7e` (`0x415d48`), `0x4416ff`, `0x442bf3` | `register` | ok | unchanged |
| pick up loot / hidden object | `0x420084`, `0x420189` (`0x41fff1`) | `find` | **missing** | ok |
| new player phase | `0x422ac6` (`0x422926`) | `myturn` | ok | unchanged |
| save | `0x43d786` | `find` | ok | unchanged |
| map 21 | `0x420ccb` (`0x420aea`) | `spectate` (loop) | ok (`weather.c`) | unchanged |
| spell wave | `0x4186c5`, `0x422e2e`, `0x42d733` (`LoadWave`) | `magicNN` | ok | unchanged |
| spells 14 / 54 / 63 / 64 | `0x424f84`, `0x424fa2` (`0x422c10`, switch `0x424e1c`) | `magic03` | ok | unchanged |
| spell 51, caster race 16 | `0x424e6f` | `threat` | **missing** | ok |
| spell 20 | `0x424ebf` | `angry` | **missing** | ok |
| spells 24 / 40, caster race 15 | `0x424eee`, `0x424f1d` | `cat` | **missing** | ok |
| spell 26 T_DRAGON | `0x42534f` (`0x42529e`) | `angry` | ok | unchanged |
| spell runner `0x42529e` | `0x425397` magic07, `0x4253ef` swing (no SWING.WAV in FS2: silent), `0x4256fc` angry, `0x425b47` battle08, `0x4280dc` magic13 | as FS1 / `T_DRAGON` | ok (earlier traces, `docs/engine/battle-fx.md` 7.x) | unchanged |
| spell 53 MARE, stage 0 of the end gate | `0x427b70` (`0x4278c9`, jump table `0x428e73`, byte table `0x428ea3`, index = spell - 12) | `loud` | missing | **fixed**: once per cast when the MARE sprite shows pattern 4 (section 4) |
| spell 78 MISSILE | `0x428406`, `0x428469`, `0x4284ca` | `missile` | ok | unchanged |
| cheat / debug keys | `0x41d2d6`, `0x41ebca`..`0x41f0a6`, `0x4135b8`..`0x4145ec` | `levelup`, `meter`, `find`, `myturn` | not implemented | **not applicable** (no cheat codes in the port) |
| scene | `0x456213` | `magic20` | ok (`scenes.c`) | unchanged |
| plain attack, hit, fall, footstep, hit mark | APD `(n)` events | `BATTLEnn` | **none** | ok |

## 4. Former open items (closed)

* **Spell 64 (FS1)**: `magic03` through `PlayWave` at the setup, then the spell's own MAGIC07 by handle when the first star starts (section 8; the
  first audit missed the second call). `fx_fit_window` ends the effect.
* **Spell 77 BOWLING (FS1)**: `PlayWave("bowl", 0, loop = 1)` (`0x41dfc3`). `PlayWave` (`0x409df0`) stores the new buffer in the one "current" pointer
  `[0x451848]` and sets a 1 s timer (`0x409e86`) that releases the buffer only when it **has stopped**; a looping buffer never stops. The only "stop"
  (`0x420fd2`) is `PlayWave(NULL)`, which returns at once (`0x409e12`). The next `PlayWave` overwrites the pointer without stopping the old buffer.
  Nothing else releases a sound buffer in a battle (`0x40a1bc` is only called for the EXP buffers, the spell buffer `[0x45de54]` at the end of a spell
  - not the bowl buffer -, the weather ambience and the APD buffers) and the DirectSound object is released only when the exe quits (`0x421ea7`).
  So in the original the loop runs **until the process ends**, and every cast adds one more loop. The port plays `BOWL.WAV` with `audio_play_wave(.., loop)`
  and never stops it, the same (FS2 has no `bowl`: nothing played).
* **`magic09` (FS1 `0x41ff5b`) = spell 9 PHOENIX**, not 30 / 35: the byte table `0x421304` (index spell - 1) sends 9 to case 4 of the activation switch.
  The exe's entry 0 is the flying PHOENIX sprite (1 ms delay, `0x41b9c9`), entries 1..50 are the 10 x 5 F.EFFECT sprites (the port's entries 0..49).
  Entry 0 activation: palette range `0x20..0xd0` to `(v + 192) / 2` in 4 ms and `PlayWave("magic09")`; entries 1..29 restart the spell wave
  (`409da3`); the last entry (50) sets `(v' + 192) / 2` again at once and fades back to the normal palette in 16 ms (`0x4087e6`). Port: `phoenix_entry`
  and the new palette layer `pal.to[3]` in `battle.c`.
* **FS2 `loud` (`0x427b70`) = spell 53 MARE**: the same byte table `0x428ea3` (index spell - 12) sends 53 to case 5 = `0x4278c9`; stage 0 holds
  while the MARE sprite (entry 0) runs; when its pattern number is 4 and the flag `[0x470118]` is clear, `loud` is played once and the flag is set; it is cleared
  when the sprite ends. Port: once per cast at pattern 4 of entry 0.
* **Cheat codes**: not applicable (the port has none).
* The sprite manager fires an event when the sprite's global entry index reaches it; the port fires it when the entry becomes current. The
  two agree except that the exe counts entries across the sprite's whole anim list (our anims are played one at a time).
* Timing of the sounds against the original was measured only for the spell-wave gate (V17 / V19 / V24); the call sites and the compiler were read.

## 5. Volumes, voices, formats

* Mixer: 44.1 kHz stereo S16, per channel linear resampling. `master x bgm` for CD audio, `master x voice`, `master x sfx` for waves
  (`sfx=off` in the cfg sets the SFX volume to 0, the exe's `SilenceEffect`). MIDI: `master x bgm x fade` as CC7 (fade = script op `0F`;
  not applied on the CD back end, as in the exe).
* A new voice interrupts the playing one (deliberate deviation, `audio_play_voice`); the script WAVE op gives voice files a path
  (`WAVE\stageNN\x-yyy`) and they use the voice channel; both games' voice files decode.
* `tools/wave_scan.py`: every WAV of both games (FS 1690, FS2 2516 files) is PCM, mono or stereo, 8 or 16 bit, 11025..44100 Hz, so the
  loader refuses nothing ("audio: unsupported WAV" never appears). Formats: FS 22050 Hz 8 bit mono (1665) + 44100 Hz 16 bit stereo (25);
  FS2 22050 Hz 8 bit mono (2379), 44100 Hz 16 bit stereo (71) and a few others.
* Files the exe asks for that do not exist (`whitsle.WAV`, `SWING.WAV` in FS2, the numbered `BATTLE19` ...) are reported once on stderr.

## 6. Tools

* `tools/se_probe.py`: first battle of FS1 event 1 and FS2 event 2 headless with `FARLAND_AUDIO_TRACE=1` (one `audio: play <kind> <file>`
  line per sound); checks footsteps, hit marks, attack sounds, no SWING per attack. Part of `tools/check_all.sh`.
* `tools/wave_scan.py`: WAV format scan (also in `check_all.sh`).
* `tools/audio_loopback.c` (build with `gcc -O2 tools/audio_loopback.c -lole32 -luuid`): reads the default playback device's WASAPI
  loopback, or with a pid the process's own session meter. With `tests/midi_probe.c` (plays one BGM through the real back end and prints its
  pid) it proves that sound reaches the mixer: BGM03 through the new player peaks at about -20 dBFS in the game process's meter, a CD track
  (`--cd` / CUE) at about -14 dBFS; the old path (the `_GS` file) gave nothing.
* `FARLAND_MIDI_DEVICE=<n | name part>` chooses the MIDI output device.

## 7. Buffers played by handle: EXP meter and the volume argument (owner report: the EXP sound is gone)

`PlayWave(name, vol, loop)`: the **second argument is the buffer volume** in 1/100 dB (`0x409fd8` calls `IDirectSoundBuffer::SetVolume`, vtable `+0x3c`);
an older note called it a frequency delta. Consequences, all fixed: the map-19 thunder (`0x419d1e`: `GetVolume + table[0x44d5ec]`), the map-19 `fall`
ambience (`GetVolume - 2000`, `0x4198b1`) and SYS 4 `magic04` (-1400, `0x40fc58`) are **quieter**, not lower-pitched (`audio_play_sfx_att`,
`audio_play_loop`); FS1 spell 19 (MERMAID) sets the wave volume to -1200 at patterns 1 / 12 / 24 and to 0 at 6 / 17 / 43 before restarting it
(`0x41ea3f` / `0x41ea75`; the port restarted only at 1 / 12 / 24 before, which is part of the short fade tail of c19).

**EXP meter** (FS1 `0x402f51` state 7, code `0x403226`; FS2 `0x40313d`, `0x403ac2` / `0x403adf`): when the meter starts the exe loads `meter` and `levelup`
as buffers (`0x40a14b`, FS2 `0x40e43a`) and keeps the handles (`[0x450978]` / `[0x4509b0]`, FS2 `[0x4628d0]` / `[0x462908]`); `meter` gets SetVolume -800. Every 20 ms:

1. step = max(1, pool / 100); pool -= step; if the pool is still >= 0 the unit's EXP grows by step and the dialog is redrawn;
2. if the EXP reached the next level (`>= (level + gained) * 100`): the level-up display and `409da3(levelup, 0)` (`0x4033b8`; FS2 `0x403643`);
3. at the end of the tick `409da3(meter, 0)` (`0x40352f`, FS2 `0x4037b3`): a buffer that is still playing is stopped, rewound and played again.

Nothing loops and nothing is stopped; when the pool is negative the state releases both buffers (`0x403293`). So the sound is a restart of `METER.WAV`
(3.7 KB, about 0.17 s) **every 20 ms for the whole meter**, and `LEVELUP.WAV` once, at the tick where the level is crossed (not at the start).
Before 7a06b10 the port played `BATTLE01.WAV` per damage number (invented) and `levelup` at the start; `meter` was never played.
Port: `exp_sound_update` (`battle.c`, `audio_play_buffer`: key 100 / 101, restarts the same buffer, meter at -8 dB). `tools/se_probe.py` checks METER restarts in both games.

Other buffers the exe loads and plays by handle (all `LoadWave` call sites, `0x40a14b` FS1 / `0x40e43a` FS2): `meter`, `levelup` (above), `fall` and `magic04`
(map weather, already in `weather.c`), the spell wave `[0x45de54]` (`audio_play_spell`) and the APD battle buffers (`audio_play_battle_se`). No other
"loaded only" sound remains.

## 8. Every spell against the original (2026-12-13, player report: 霸王吼 is silent)

Section 3 was made from the `PlayWave` call sites, so it missed the calls that start the spell's own buffer **by handle** (FS1 `0x409da3`, FS2 `0x40dfc3`).
This pass hooked both entry points in the original (the `dlbatch` recorder with one more hook on the by-handle function) and recorded every targeted and
self-centred spell step of both games (372 steps, layouts t1 / l1 / t2 / l2), then compared the start times with the port's (`--vclock`).

| spell | original | port before |
|---|---|---|
| FS1 62 | `gather` +90 ms, MAGIC20 +1490 | `gather` at +1480, no MAGIC20 |
| FS1 61 | MAGIC18 from +1430 (restarted in every loop while the A pose shows pattern 9 / 22, `0x41e274`), `fault` +2750 | MAGIC18 at the very end, cut at once |
| FS1 64 | `magic03` +200, MAGIC07 +1810 | `magic03` at +1680, no MAGIC07 |
| FS1 63; FS2 20 | setup sound at +20 ... 130 (FS2 20: `angry` again at the clock) | at the clock only |
| FS1 58 | closing `magic13` +5350 | cut off by the window cap |
| FS1 22 - 25 | `magic07` also for a caster without CAST3 rows (+30 ... 110) | silent for those |
| FS1 29 | landing (picture and MAGIC18) +2710 | sound +2320, picture +3080 |
| FS1 71 - 76, 83 - 88 | own wave restarts at every entry activation (83 - 88: 0.2 s after `battle15`) | once, at the clock |
| FS1 77 | MAGIC10 when the ball hits | at the start |
| 80 (both games) | MAGIC14 at the landing, pattern 2 | at the clock and 0.4 s before the landing |
| FS1 37, 38; FS2 9, 26, 39, 53 | no own wave at the clock | one extra |
| FS2 78 | `missile` at the caster's pose patterns 4 / 7 / 11 (20 / 23 / 27): three for the robot | once |

Left: differences that follow the picture (`docs/known-differences.md`). The sounds for FS2 casters of race 15 / 16 (24, 40, 51) are from the code only, no recording.

## 9. Whole-game audit against outside references (2026-12-15)

Every music, sound and voice path checked once more, this time against independent references instead of the port's own tools. No difference
a player can hear was found; no `src/` change. The scratch programs are not kept (`tools/` is frozen); the method is enough to repeat it.

| area | reference | method | result |
|---|---|---|---|
| MIDI player (`smf_parse`, `song_load`) | FluidSynth 2.6.3 (MSYS2 `fluidsynth -ni -d -F out.raw -T raw`: event dump + rendered length) | a scratch C file that `#include`s `src/audio.c` dumps the port's timeline (set-up file + song) per BGM; compared with FluidSynth's events of `BGMnn_GS.MID` + `BGMnn.MID` | all 49 BGMs (FS1 1-25, FS2 1-24): the same events (count and multiset), order within 2 ms; set-up and song lengths within -14 .. +29 ms of FluidSynth's (its render adds a fixed 2.0 s tail) |
| WAV decoding (`sample_decode`) | libsndfile (`soundfile`, int16) | same scratch include, frames / rate / FNV hash of the stereo PCM per file | 4206 files (FS 1690, FS2 2516): bit-exact |
| script WAVE / BGM names | the data files | `tools/parse_event.py` over every `EVENT*.DAT` | every name exists except what the original lacks too: FS1 `STAGE09/0-006` (EVENT09), FS2 `whitsle` (EVENT02, typo in the script), `begin` / `cheers` / `film` (FS2 EVENT98, not reachable); all BGM numbers have both MIDI files |
| hard-coded waves | the exes' string tables | wave names present in `FS.EXE` and as `WAVE/*.WAV` | every one is played by the port at the call site of section 3 |
| PlayBGM call sites | `out/fs.asm`, `out/fs2.asm` | FS1 `0x41606e` (4 callers), FS2 `0x41d206` (6 callers) | script BGM, BGM_STOP, music-device switch (replay), load (replay), FS2 BGM list (play on select, Cancel restores the old track): all in the port; loop rule FS1 `n != 21`, FS2 `n` not in {0, 3, 21, 24} for both the song (FS1 `0x41b3c2`, FS2 `0x41982e`) and the CD track (`n + 2`, `0x4160a0` / `0x41d238`) |
| runtime | `regress.py --smoke` with `FARLAND_AUDIO_TRACE=1` | 72 runs, 31773 sounds started | the only load failure is `whitsle` (silent in the original too) |
| display lists | `dl_check.py --all --timing` (original goldens) | 13 scenes, BGM and wave events in order | PASS, no timing segment outside the band |
