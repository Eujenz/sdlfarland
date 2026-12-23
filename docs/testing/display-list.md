# Display-list comparison (FS1 EVENT 04 / 06 / 07 / 12 / 25 / 28, FS2 new game)

Compares WHAT was drawn and played, not pixels. Both sides emit one text record per primitive; the original is recorded once into
`tests/golden/*.dl.gz` (340 KB for 11 goldens), the port emits the same log in-process and `tools/dlcap/dlcmp.py` prints only the first divergence.
`check_all.sh` step `dl_check` runs the fast subset (3 FS1 scenes, one process each, in parallel): about 1.8 s cold, 0.4 s when the port exe is unchanged (port logs are cached in `out/dl_cache` by exe hash + scene definition, `--no-cache` to force); `python tools/dlcap/dl_check.py --all [--timing]` runs all 13 (about 9 s cold: FS2 and ev25 are the long ones).

## Record format (`src/dlog.c`, `farland --dl FILE`)

`S nf.np.na file pat x y flip level` sprite pattern blit (APD identified by its frame / pattern / anim counts, the only thing the original's loaded-APD row
knows; `file` is a name hint), `T x y size hexbytes` text run (in a golden the bytes are a token `h<16 hex of sha1>`, `%` appended for a format string: the original's script never enters the repository; `dlconv` hashes on conversion, `dlcmp.py --redact IN OUT` hashes an older log, the comparer hashes the port side, and `lint_repo` golden-text rejects a golden with raw bytes), `P id letter top` portrait, `C start count level` palette fade, `B n` BGM (-1 stop),
`E kind path` wave, `W x y wcells hcells` ornate frame box, `U x` unit info panel, `M map sx sy` map and scroll, `F n ms` end of frame.
Hooks are `if (g_dl_on) dl_xxx()` in `apd.c` (pattern blit) and `field.c` (ground shadow), `text.c`, `game.c` (portrait, FADE_OUT, empty WAVE, title card),
`bui.c` (frame box, unit panel), `palfx.c`, `audio.c` (`play_trace`, BGM), `field.c` (map), `main.c` (frame). Off = one predictable branch each; with `--dl` on a
64 s scene (4000 frames) the run takes the same wall time as without (3.3 s, drawn offscreen; `--nodraw --trace` is 0.15 s but draws nothing).
The port logs the exe's own arguments where the two differ: `dl_text_bias` adds back the font compensation of `say_draw` / hint / message (y - 3 at 16 px),
`dl_text_as` records the stage title card as the exe calls it (`Stage %d` / `「%s」` at (0, 0) of a work surface, FS2 day card likewise).

## Original side: a patched COPY of FS.EXE (option b)

`tools/dlcap/dlpatch.py` appends a section `.dlog` (stubs + 16384 x 128 byte ring, head counter at the section start) and redirects the entry of the draw / play
primitives (table `HOOKS1` for FS1, `HOOKS2` for FS2, found with `fs2find.py` by masked code bytes): present `0x40934e` (frame + map + scroll + mode),
sprite instance draw `0x434c9c` (global pattern, flags, x, y, level), APD row draw `0x435930`, text `0x43d654` (surface, x, y, rect, text), face loader `0x43879b`,
palette `0x4087e6`, PlayBGM `0x41606e`, PlayWave `0x409df0`, frame box `0x41598a`, unit panel `0x436d31`. Each stub appends a record and runs the stolen
prologue. `tools/origtrace/inst.py` copies the patched exe over `c:\tgl\fs\FS.EXE` of the per-instance disk copy (the pristine image and `gamedata` are never
written). `dlread.py` polls the ring from the host (400 Hz, `lost 0` in every recording); `dlmulti.py` drives the dialogue by the ring itself (Enter 0.8 s after
the last text / portrait / voice record, Esc Alt+R Alt+Y out of a shop, F10 for the optional enemy phase) and chains scenes with F1 + load on one boot;
`dlnew.py` records a new game; `dlconv.py` writes the text format. Why not (a) polling the sprite table: no text, no frame boundary, no sounds, a 4 Hz reader;
(c) debugger breakpoints: slow, no ring.

Recording cost (measured, 16 core host). Cold boot: 92 s per batch. From a snapshot (`--snap`, `dlsnap.py`: origfarm's DOSBox save state + the c.img of that moment, the
patched FS.EXE and the injected saves inside the image): restore 1.8 - 2.4 s, the snapshot of a scene set is built once (95 s, one per inject set; 103 s for the battle one).
Scenes then run in real time (44 - 121 s each, set by the game's own pace). FS1 events 12, 7, 28, 4, 25, each with one enemy phase: cold 475 s (92 + 383), from the snapshot
380 s (1 + 379), against 5 x 146 s = 730 s when recorded one by one. One scene alone: 146 s cold, about 50 s from the snapshot (event 12: 44 s + 2.4 s). Snapshots are
about 810 MB each under `out/origfarm/snaps/dl<game>-<purpose>-<hash of the inject set>`; building one deletes the older snapshot of the same game and purpose
(`dlsnap.prune`), so at most one `scenes` and one `battle` snapshot per game stay (`dlsnap.total_size()`: out/origfarm/snaps is 6.0 GB with the five older origfarm ones included). FS2 new game (opening 160 s + story + town map) 357 s (boot 96 + 261), not snapshotted (an FS2 state
with a playing CD track cannot be restored, docs/testing/origfarm.md).
Ring losses: the earlier "lost" counts (1144, 7438, 6680 records) were not records dropped while polling: the poller was started after the first load and an 8 s settle, so the
ring (16384 records, oldest overwritten) had already wrapped over what the game drew in between, and that overwritten part was counted as lost (the first scene's start could be
clipped). Now the poller starts before the first load and the ring / row reads never sleep (a heap page that is not mapped for a moment used to cost 6 x 20 ms of retries inside
`GuestMem.read`): EVENT25 with an enemy phase, 157474 records, `lost 0`, max backlog 353 of 16384 records, longest poll gap 141 ms (the ring holds 0.7 s of the busiest rate seen,
23000 records per second).

Commands: `python tools/dlcap/dlmulti.py --game 1 --events 12,7,28,4,25 --turn 12,7,28,4,25 --snap --out out/dl/t` writes `<out>_<N>.dl`; gzip it into
`tests/golden/<id>.dl.gz` and list the scene in `tests/golden/dl_scenes.json`; `python tools/dlcap/dlnew.py --game 2 --secs 260 --out out/dl/n` for the FS2 new game.

## Battle step (player spell, effect sprites)

`tools/dlcap/dlbattle.py --step N --out out/dl/b` records one injected spell cast of FS1's targeted-spell layout (`tools/origfarm/mkt1.py` steps, the origfarm `CastRun`
machinery: WM_COMMAND cast, dummies placed by guest memory writes, the three RNG words written before the cast) on a snapshot with the patched exe and the ring; `--port`
replays the same plan in the port (`FARLAND_TEST_SEQ`, `--turbo`, drawn). The layout save and the plan line of step 4 (spell 5 FLASH, caster 3, target (35,38)) are in `tests/golden/fs1_bat_s4.*`; scene `fs1_bat_s4` (`--all` only, 2.5 s).
Compared: the spell wave (`E MAGIC08`), the result box with its format string (`獲得%3d 點的經驗值`, logged as the exe logs it) and the order in which the effect APD's patterns first
appear (`effect_order_sigs`). The RNG words are aligned, so hit / damage / exp are the same on both sides (the port's SEQ lines: dummy hp 300 -> 236).
Turbo is deliberately a shortened logic (clock.c: "its own (shortened) game logic"; POST_ACTION_MS, no wave-length gate, no wave restart schedule, many `!farland_turbo` sites in `battle.c`),
so it plays no spell wave; the display list records the first start of the spell's wave at the effect clock (`dl_se` in the clock block of `battle.c`) so the event stream is the same
as the original's first wave start (spells whose wave restarts, e.g. FS1 89 with six starts, log one start in turbo; real time / `--vclock` logs all).
Not covered: weapon attacks and enemy counters (the step kinds of origfarm are spells and items); floating damage numbers are sprites of the system sheet and are part of the
sprite stream only, not compared by value.

## Comparison (`dlcmp.py`, specs `tests/golden/<id>.spec.json`)

1. Event stream (text, portrait, wave, BGM, frame box, fade) strictly in order. 2. At every dialogue page the multiset of on-screen sprites (signature, x, y,
flip; animation pattern ignored). 3. Timing: motion segments (a sprite followed frame to frame; one motion = movement without a 500 ms stop) are paired by
signature and displacement, and their durations must agree within 25 % or 250 ms (`timing_gate`). The original's frame rate is about 29-34 fps against the
port's 62.5, so frame counts are not compared, milliseconds are. Page durations (click to click) are set by the driver (0.8 s dwell on both sides), not by the game.
Every tolerance is a spec key, each one a known original-vs-port difference:
`text_cont_x_tol` 24 (a run that continues a line: the port's font advances differ from 中黑體), `text_skip_y` [1,3) (the shop list EVENT06 opens; the port's autoplay
skips shops), `pal_keep` (ev06 only: the original restores face palette ranges at every portrait load), `ignore_kinds C` (palette calls: the port models FS1 fades as a
brightness, so only counts of full fades are comparable), `ignore_kinds U` and `ignore_boxes [16,4]`, `text_skip_rects`, `ignore_hint_bar` (unit panel and hint bar depend on
the tile under the pointer / the driver's keys), `ignore_se_prefixes WAVE/BATTLE` (see blockers), `sprite_clip` [0,16,640,480] (the original skips off-screen units before its
blit), Big5 blank cells (Shift-JIS leftovers) compared as `A1 40`, `stop_after_event MYTURN` for the `*_begin` scenes (events after the first battle start depend on the driver),
`sprite_tol` 4 for the FS2 scene (a unit mid-walk at a page start).

## Findings

Port bugs found and fixed: FS1 units of race 66 / 71 / 72 (the EVENT25 space objects) were mirrored by the script-mode animation path (`unit_play`, script effect
anims); the original never mirrors them (docs/engine/battle-fx.md rule, `battle.c` already had it).
Port-side oddities that follow the original's draw order only in the log: the FS1 battle start plays `myturn` after the title card (reordered in `battle.c`, no
gameplay change), PlayWave(NULL) is logged for an empty script wave.
EVENT25 enemy phase (was reported as an AI difference): not an AI or turn-flow bug. The original's bosses (ids 26 / 27, spells 83 / 86 on the whole party) act exactly
like the port's (state trace of the original: two `act` states in the enemy phase); the golden had missed their sounds because the spell effects load their
own DirectSound buffers (`LoadWave` 0x40a14b, hooked as tag 12 and logged as a wave play for `WAVE/MAGICnn`). The one real difference was a doubled `myturn`
at an `AUTOSAVE; END` battle entry (the script's own WAVE plus the phase init): the exe plays it only from op 0x1D and after an enemy phase; fixed in `battle.c`.
The port's turn banner is redrawn every frame, the original draws it once: `dl_msg_new` logs it once.
EVENT25 pods (races 71 / 72, STAND = `M0,-4 | M0,4`): the unit reload 0x435ee0 gives a unit whose two turn-done flags are set (LoadStageUnits sets them) and whose mode
is neither 0 nor 7 the anim STAND without the run / loop bits and with 0x80 (start stopped): it stands frozen. The port always played STAND looping, so the pods bobbed in
script mode. Fixed in `field.c` `unit_idle` (the sprite exemption is gone). In the battle phase the turn-done flags are cleared and the pods bob on BOTH sides
(checked 2026-12-10 in world coordinates, screen y + scroll: the original 8 px, about 1.2 s a cycle; the port 8 px, about 1.05 s), so this is no port bug; an
earlier note said the original only drifted, read from screen y grouped by screen x. The timing of sigs 2.2.8 / 2.2.10 stays exempt in the EVENT25 specs because
the motion segmenter cannot pair an endless oscillation (the original's 30 fps steps and stalls split it differently: 6 bogus segments when not exempt).
FS1 damage number digits (scene `fs1_bat_s4`, was marked `known`): the sprites with patterns 72.. / 104.. are not a spell effect layer but the two digits of the damage
number (NUMBER.APD `B_POP_n`). The exe (0x402d4e..0x402ed8) creates the digits from the units digit up and gives only the units digit its run bit (0x433cb2); every higher digit
is created stopped (flags 0x80) and joins when the one below has played its first three entries (3 x S30 = 90 ms; display list of the original: 72 73 74 75 104 76 105 ...).
The port started all digits on the first frame and drew the tens first. Fixed in `battle.c` (`pop_start_digits`, 90 ms per digit place, drawn units digit first); the check is
strict now. The origfarm effect windows (compare.py on jobs_v28v29, 17 steps of both games) are unchanged: all within, the pops do not gate an effect's end.
Original-side oddities only: the original's motion occasionally stalls 300-600 ms mid-walk (host hiccup), two walk segments of EVENT28 split; the original's FS2
opening scene starts the BGM through CD track 0 before the first record (the port logs `B 0`, skipped by `start_at_event`).

## Not visible to this method / blockers

Map tiles and terrain (only map number and scroll), pixel colours and palette contents, text colour / style / effect, mixed audio (only which file starts),
animation phase (pattern), page durations. Native Win32 UI of the original (popup menus, shop, save list, message boxes, the end-turn confirm) has no exe
primitive: the port's Win95-style text is not logged either (`ui` faces). Weather has no single matching exe primitive (inline blits and palette cycling) and
is not hooked. FS1 `(n)` APD sound events (`0x425764`, footsteps, hits, falls): hooking that function or its call site makes the patched exe fail to start
(three variants tried, cause not found), so the port's `E battle` records are ignored (`ignore_se_prefixes`); FS2 hooks it fine (`HOOKS2` tag 11).
Battle actions of the player (attack, spell, damage numbers, effect sprites) are not covered: they need the origfarm / v13drive machinery (injected WM_COMMAND,
unit pokes, RNG alignment, a `FARLAND_TEST_SEQ` plan on the port) plus this ring in the same instance; about a session of work. The enemy phase of the four
stories without enemy attacks (no damage numbers) is covered. FS2 coverage is one scene (new game: opening, story, town map): port-written saves of the FS2 episodes load
straight into the hub / battle without the story (`restart`), so more FS2 scenes need real play to reach them.

Dev tools: `evdiff.py` (two event streams side by side), `syncdiff.py` (one sync point), `exedis.py` / `fs2find.py` (disassemble, find the FS2 twin of an FS1 function).
