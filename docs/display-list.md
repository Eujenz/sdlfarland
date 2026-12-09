# Display-list comparison (FS1 EVENT 04 / 06 / 07 / 12 / 25 / 28, FS2 new game)

Compares WHAT was drawn and played, not pixels. Both sides emit one text record per primitive; the original is recorded once into
`tests/golden/*.dl.gz` (340 KB for 11 goldens), the port emits the same log in-process and `tools/dlcap/dlcmp.py` prints only the first divergence.
`check_all.sh` step `dl_check` runs the fast subset (7 scenes, all in parallel, about 7 s); `python tools/dlcap/dl_check.py --all [--timing]` runs all 12.

## Record format (`src/dlog.c`, `farland --dl FILE`)

`S nf.np.na file pat x y flip level` sprite pattern blit (APD identified by its frame / pattern / anim counts, the only thing the original's loaded-APD row
knows; `file` is a name hint), `T x y size hexbytes` text run, `P id letter top` portrait, `C start count level` palette fade, `B n` BGM (-1 stop),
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

Recording cost (measured, 16 core host): one boot 92 s, then the scene itself in real time. FS1 events 12, 7, 28, 4, 25 each with one enemy phase on one boot:
475 s (boot 92 + 44 + 60 + 76 + 81 + 122 s) against about 5 x 150 s = 750 s one by one. FS2 new game (opening 160 s + story + town map) 357 s (boot 96 + 261).
Commands: `python tools/dlcap/dlmulti.py --game 1 --events 12,7,28,4,25 --turn 12,7,28,4,25 --out out/dl/t` then `dlconv.py`-style conversion is done by the script
(`<out>_<N>.dl`), gzip it into `tests/golden/<id>.dl.gz` and add the scene to `tests/golden/dl_scenes.json`; `python tools/dlcap/dlnew.py --game 2 --secs 260 --out out/dl/n`.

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
anims); the original never mirrors them (docs/battle-fx.md rule, `battle.c` already had it).
Port-side oddities that follow the original's draw order only in the log: the FS1 battle start plays `myturn` after the title card (reordered in `battle.c`, no
gameplay change), PlayWave(NULL) is logged for an empty script wave.
Reported, not changed: EVENT25 pods (races 71 / 72) bob continuously in the port (y 102-106 / 162-170) and stand still in the original (`sprite_ignore_sigs`,
timing exempt); EVENT25 enemy phase: the port's units cast MAGIC01 / MAGIC09 and the turn banner repeats, the original's enemies stayed silent (scene `fs1_ev25_turn`
is marked `known`, AI difference, owner decides).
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
