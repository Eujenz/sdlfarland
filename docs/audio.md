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
| EXP meter: level threshold | preload `0x40385b` (`0x402f51`), `LevelUp` `0x437bc8` | `levelup` | ok (`battle.c`) | unchanged |
| EXP meter preload | `0x40383e` | `meter` | n/a (loaded only) | unchanged |
| click on an empty tile (no unit dialog) | `0x417a07` (`0x41622e`) | `meter` | ok | unchanged |
| pick up loot (distance 0) | `0x418d84` (`0x418cf1`) | `find` | **missing** | ok (`battle.c` pickups) |
| hidden object found (distance 1) | `0x418e56` | `find` | **missing** | ok |
| save a game | `0x417b13` | `find` | ok (`ui.c`) | unchanged |
| cheat code "welcome to farlandsaga" and cheat-flag keys | `0x41612c`, `0x417d11`, `0x417d52`, `0x417e60` | `levelup` | not implemented (no cheat codes in the port) | unchanged |
| spell wave (MAGIC.DAT `+0x2e`) | `0x41b8e7` (`0x41b6c0`, load) played at the effect clock start | `magicNN` (own buffer `[0x45de54]`) | ok (`audio_play_spell`, gate `audio_spell_playing`) | unchanged |
| spell 62 SHOUT | `0x41d262` (action 62) | `gather` (instead of its own wave, no wave gate) | **missing** (played MAGIC20) | ok (`fx_ff_spell`) |
| spell 63 | `0x41d283` | `magic03` (no wave gate) | ok | unchanged |
| spell 64 | `0x41d2a4` | `magic03`, after the stars are set up | plays its own MAGIC07 | open (see 4) |
| spells 22-25 (cast pose B) | `0x41d660` (`0x41d5b3`) | `magic07` | ok (`cast_b_sound`) | unchanged |
| spell 65 (cast pose B) | `0x41d6a4` | `swing` | ok | unchanged (the only SWING) |
| spells 83-88 effect start | `0x41d770` | `battle15` | ok | unchanged |
| spell 37 VULTURE | `0x41db66` | `whistle` | **missing** | ok |
| spell 38 OSTRICH | `0x41dbd6` (arg2 = 1) | `horse` | **missing** | ok |
| spell 61 | `0x41df65` | `fault` | ok | unchanged |
| spell 77 BOWLING | `0x41dfc3` (loop) | `bowl` | plays once | open (see 4) |
| spell 60 | `0x41e137` | `battle08` | ok | unchanged |
| spell 19 at pattern 35 | `0x41eab9` | `magic07` | ok | unchanged |
| spells 29 / 58 end | `0x41ee3b`, `0x420c73` | `magic13` | ok | unchanged |
| spell 62 crash stage | `0x41f240` | `battle13` | ok | unchanged |
| a stage of 30 / 35 | `0x41ff5b` | `magic09` | not found in the port | open (see 4) |
| bowling "stop" | `0x420fd2` (`PlayWave(NULL)`) | (no-op in the exe) | n/a | n/a |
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
| spell runner `0x42529e` | `0x425397` magic07, `0x4253ef` swing (no SWING.WAV in FS2: silent), `0x4256fc` angry, `0x425b47` battle08, `0x4280dc` magic13 | as FS1 / `T_DRAGON` | ok (earlier traces, `docs/battle-fx.md` 7.x) | unchanged |
| a stage of the spell runner | `0x427b70` | `loud` | missing, spell not identified | open (see 4) |
| spell 78 MISSILE | `0x428406`, `0x428469`, `0x4284ca` | `missile` | ok | unchanged |
| cheat / debug keys | `0x41d2d6`, `0x41ebca`..`0x41f0a6`, `0x4135b8`..`0x4145ec` | `levelup`, `meter`, `find`, `myturn` | not implemented | unchanged |
| scene | `0x456213` | `magic20` | ok (`scenes.c`) | unchanged |
| plain attack, hit, fall, footstep, hit mark | APD `(n)` events | `BATTLEnn` | **none** | ok |

## 4. Open / not verified

* Spell 64 (FS1): the exe plays `magic03` in the setup switch; the port keeps the spell's own MAGIC07 and its wave gate (changing it would
  change how long the star effect runs; not measured).
* Spell 77 BOWLING: `PlayWave("bowl", 0, loop=1)` loops and the only "stop" (`0x420fd2`) is a no-op, so the original keeps the loop until the
  buffer is replaced; the port plays it once. `magic09` (`0x41ff5b`) belongs to a stage of spell 30 or 35; not mapped.
* FS2 `loud` (`0x427b70`, a stage of the spell runner) is not in the port; the spell was not identified.
* The sprite manager fires an event when the sprite's global entry index reaches it; the port fires it when the entry becomes current. The
  two agree except that the exe counts entries across the sprite's whole anim list (our anims are played one at a time).
* Timing of the sounds against the original was not measured with a capture (the original driver can run the exe invisibly; only the call
  sites and the compiler were read).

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
