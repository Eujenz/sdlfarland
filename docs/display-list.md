# Display-list comparison (pilot: FS1 EVENT06 `begin`)

Compares WHAT was drawn and played, not pixels. Both sides emit one text record per primitive; the original is recorded once into
`tests/golden/fs1_event06_begin.dl.gz` (12 KB), the port emits the same log in-process and `tools/dlcap/dlcmp.py` prints only the first divergence.
`check_all.sh` step `dl_check` runs it.

## Record format (`src/dlog.c`, `farland --dl FILE`)

`S nf.np.na file pat x y flip level` sprite pattern blit (APD identified by its frame / pattern / anim counts, the only thing the original's loaded-APD
row knows; `file` is a name hint), `T x y size hexbytes` text run, `P id letter top` portrait, `C start count level` palette fade, `B n` BGM (-1 stop),
`E kind path` wave, `M map sx sy` map and scroll, `F n ms` end of frame. Hooks are `if (g_dl_on) dl_xxx()` in `apd.c` (pattern blit, shadow), `text.c`,
`game.c` (portrait, FADE_OUT), `palfx.c`, `audio.c` (`play_trace`, BGM), `field.c`, `main.c` (frame). Off = one branch each.

## Original side: a patched COPY of FS.EXE (option b)

`tools/dlcap/dlpatch.py` appends a section `.dlog` (stubs + 8192 x 128 byte ring, head counter at VA `0x472000`) and redirects the entry of: present
`0x40934e` (frame + map `0x45cfb8` + scroll `0x45ccb0/4`), sprite instance draw `0x434c9c` (global pattern, flags, x, y, level), APD row draw `0x435930`,
text `0x43d654` (surface, x, y, rect, text), face loader `0x43879b`, palette `0x4087e6`, PlayBGM `0x41606e`, PlayWave `0x409df0`. Each stub appends a record
and runs the stolen prologue. `tools/origtrace/inst.py` copies it over `c:\tgl\fs\FS.EXE` of the per-instance disk copy (the pristine image and
`gamedata` are never written). `dlread.py` polls the ring from the host (400 Hz, nothing lost); `dlrun.py` drives the dialogue by the ring itself
(Enter 0.8 s after the last text / portrait / voice record, Esc Alt+R Alt+Y out of the shop of op 0x31) and `dlconv.py` writes the text format.
Why not (a) polling the sprite table: no text, no frame boundary, no sounds, 4 Hz readers lose frames; (c) debugger breakpoints: slow, no ring.
Build cost: one session. Recording: `python tools/dlcap/dlrun.py --inst 3 --out out/dl/o`, 146 s wall (boot 100 s, scene 46 s).

## Comparison (`dlcmp.py`, spec `tests/golden/fs1_event06_begin.spec.json`)

1. Event stream (text, portrait, wave, BGM, fade) strictly in order. 2. At every dialogue page the multiset of on-screen sprites (signature, x, y, flip;
animation pattern ignored). 3. Timing is only reported. Tolerances in the spec, each one is a known original-vs-port difference:
`text_cont_x_tol` 24 (run that continues a line: the port's font advances differ from the original's 中黑體), `text_skip_y_below` 8 (the shop list of op 0x31,
the port's autoplay skips the shop), `pal_keep` [10,236] (the original restores the face palette ranges at every portrait load, the port's FS1 palette
model has no call for it), `sprite_clip` the screen (the original skips off-screen units before its blit, the port clips inside the blit), Big5 blank cells
(Shift-JIS leftovers) compared as `A1 40`.

## Not visible to this method

Map tiles and terrain (only map number and scroll), pixel colours and palette contents, text colour / style / effect, mixed audio (only which file starts),
anything after the recorded scene, sprite animation phase (pattern), timing. Port features that draw without `apd_draw_pattern_lvl` / `text_draw`
(e.g. weather, bar and UI primitives of `bui.c`) are not logged yet.
