# V14: FS2 staff-roll scenes n31 / n33 and the see-through option, measured on the running original

Original (Win95 in DOSBox, hidden desktop) driven with `tools/origtrace` (`inst.py`, `guestmem.py`, `hd.py`, `uicap.py`) plus the new
`tools/origtrace/v14scene.py` (polls the scene handler words at ~300 Hz, optional Ctrl+F5 at scene-engine times, dumps the star and palette-cycler
structures) and `mkscene2.py --pre-wait` (time to attach to the guest before the scene starts). Port frames: `scenesdump` with exact times
(`-t<ms>`, now up to 64, no 100 ms rounding), `farland --load N --see --input` for the maps. Compare: `tools/pixdiff.py`.
Guest speed in these runs: one handler frame = 3 ms (the earlier "7 frames per second" runs were slowed by the other DOSBox instances and by the screenshots).

## A1. Scene n31 (group 11, handler 0x454aae)

State machine (disassembly `0x454ae9`, polled live): state 0 init + load, 1: `el >= 2000` -> V11D starts, 2: `el >= 3000` -> V11C starts,
3: V11C finished -> V11D done -> `timeGetTime` stored (the timer 0x477134 restarts), 5: `el >= 1000` -> fade 16 (2048 ms) -> end.
`el` = `timeGetTime - [0x47712c]`, refreshed once per handler call; `[0x47712c]` is reset **after the picture load**.

Live trace (host clock, scene mode 8 starts at 0):

| event | original | port model |
|---|---|---|
| picture load (state 0 -> 1, timer starts) | 0.651 s | not part of the timeline |
| V11D starts (`el` 2000) | 2.647 s = load + 1.996 | 2000 |
| V11C starts | `el` 3013 (13 ms frame latency) | 3000 |
| timer restart (V11C done) | `el` 3463 | 3450 |
| end (fade done) | 7.159 s = load + **6.508 s** | **6.498 s** |

So the "+0.77 s" of the first measurement is the 0.65 s load pause of the guest (30 BMPs from the emulated disk; the scene engine clock only starts afterwards)
plus 10 ms of frame quantisation plus sampling slop. The scene itself runs 6.508 s in the original, 6.498 s in the port (0.15 %). No padding was added:
the load pause is a property of the emulated disk, not of the scene. In n33 the same load time is *inside* the timeline (the exe's engine clock 0x476034 is reset before the load, all
six sub-scene ends are absolute: 10 / 23 / 29 / 45 / 53 / 60 s), which is why n33 was already exact (64.102 s original, 64.100 s port).

## A2. Scene n33 (group 13, handler 0x455474)

Per sub-scene timeline of the original (host s since the scene start, `tools/origtrace/v14scene.py`): S0 0.96 -> 10.26, S1 10.44 -> 23.26, S2 23.32 -> 29.26,
S3 29.26 -> 45.26 (glow cycles 29.5 / 33.5, boy from 37.5, V02C/D frames from 40.0), S4 45.40 -> 53.27, S5 53.48 -> 64.10: the port's table (`T = 10/23/29/45/53/60 s`) is right.

### Stars (effect table 0x4613b8, one entry per type: init / update / draw)

`0x453992(layer, type, 0xf0, 2)` registers a star layer; n33 uses type 0 on layer 1 (S0, S3), type 2 on layer 2 (S1, S4: **between** the black fill and the
keyed collage layers) and type 1 on layer 3 (S2, S5: between V08A and the keyed V08B). The port drew one made-up field (z += 20, centre 320 / 240, centred sprites,
stars only in S0 / S3). Decoded (80 stars x, y, z; STAR.BMP 8 cells, key 252, drawn by their **top-left** corner):

| type | tick (every >= 20 ms) | respawn | screen position |
|---|---|---|---|
| 0 | z += 50 | z > 400: x -960..959, y -720..719, z -= 300 | (x*100/(z+50) + 300, y*100/(z+50) + 300) |
| 1 | z += 20 | same | (+10, +400) |
| 2 | z -= 50 | z < 100: y -1520..-81, z += 300 | (+320, +800), no lower bound on y |

init x -640..639, y -480..479, z 0..299; the draw loop kills a star outside 0..640 x 0..480 (z := 400, it respawns on the next tick); cell = 7 - min((z-100)/25, 7).
Checked on 1680 / 1920 / 880 star records read from the guest every 0.4 s: tick intervals 20 ms (457 of 458 ticks), z lattice 100..400, **no star
outside the screen window except 1.8 % torn reads**, visible stars per frame type 0 55.0 (port model 56.0), type 1 63.2 (63.7), type 2 26.7 (14.7 .. 22.3 over three seeds: the z lattice is phase locked, large variance),
mean position and z histogram equal within the noise. The exe's random numbers are not reproducible (unknown seed), so positions differ pixel by pixel; the
model is `f2g_stars` / `f2s_*` in `scenes.c` (own xorshift, incremental per-tick simulation, rewinds restart it).

### Glow (palette cycling, 0x447fed / 0x44d1ca / 0x44d378)

Cycler slot dump from the guest: slot 0 `first 32, count 180, period 4000, flags 13`, `pos` 7 -> 89 over 4.2 s; then `first 33, count 150`, `pos` 6 -> 74.
`pos = trunc((count >> 1) * (now - t0) / period)`: **a cycle rotates count / 2 entries** (the port rotated count). Direction: entry i takes the colour of entry i + pos (matched).
Fitting the observed palette (median colour per picture index from the Ctrl+F5 frames) showed the ring also contains the picture indices 10..31, i.e. entries **below** `first`
(the white ramp enters the background from there); modelled as ring [0, count).

| frame (engine s) | before: best-fit error / shift | after |
|---|---|---|
| 32.5 V02B | 68.7 (hard white disc, black rim) | pixel mismatch 0.0002 (stars only) |
| 36.5 V02A | 20.7 | 0.0024 |

### Frame comparison (`pixdiff --tol 24`, score = fraction of pixels off; 21 shots)

S0 stars 0.005 (random positions), S1 collage 0.10 .. 0.14 and S4 0.04 (1 px layer offset, see below), S2 / S5 0.0000 .. 0.0004, S3 glow 0.0002 .. 0.005, boy 0.002, end 0.0002.
`docs/verify/v14-img/n33-orig-before-after.jpg`: original | before | after.

### Still approximate

* star positions (random), and the star tick is frame dependent in the original (>= 20 ms between ticks: 20 ms at 3 ms frames, slower on a slower guest);
* S1 / S4 collage layers sit 1 px off (hero, girls, fairy at every shot): the motion clock of the original starts after the sub-scene's picture load (S1 +0.18 s, S4 +0.14 s, S5 +0.22 s
  in this guest, 150 px / 15 s -> 1 .. 2 px); the port has no such load pause;
* star colour = STAR.BMP's own palette entry 10 (white in the original frames too);
* n31 load pause not modelled (above).

## B. See-through (FS2 option `EnablePermiation`)

Method: the three FS2 kit saves with obstacles over units (`manual_verify/saves/fs2` SAVE02 / 04 / 07, read only) injected into the guest, loaded with F1, option toggled through the
original's own options dialog (F11, Alt+T = "即使被障礙物遮住也看得見", Enter), Ctrl+F5 before / after (`out/b/orig`); port: the same saves with `--load N` with and without `--see`.
Base frames (option off) agree (1 differing pixel in the checked window).

**Finding (SAVE07, temple, winged unit behind a pillar):** original = clean 50 % checkerboard of the wing through the pillar; port = the wing drawn **solid** over the pillar.
Cause: `draw_cell_front_dither` redrew only the front-flag parts. `0x41c6f8` calls `0x41b51a` for both part kinds (mode 1 = flag parts, mode 2 = the others, +4 = dither), so the
layer-0 parts (walls, pillars) of the diagonals in front of a sprite are dithered too.
Fix (`map.c`): per diagonal, dither the layer-0 parts, then the sprites, then the front-flag parts. Result in the window x 98..125, y 364..391 (`docs/verify/v14-img/seethrough-pillar.png`: original off | original on | port before | port after):
the changed-pixel mask of the port is the original's pattern pixel for pixel (same parity, rows 366..383 identical), 66 of the 97 pixels the port changes agree with the original (10 before the fix);
the other 31 are the unit's idle-pose difference between two captures.

Not verified: the dither of front-flag (layer 1) parts and the Shift-held path (`GetAsyncKeyState` is not reachable with posted keys); no kit save has a unit behind such a part. SAVE02 / 04: the see-through changes the port makes there are only the move-range highlight (animated), the original shows none.
**Separate bug seen on the way (fixed, section C):** the original draws every character's ground shadow as a 50 % checkerboard (clearly visible under units in all three saves, with and without the option); the port frames show no shadow
under these units (`shadow_draw` is reached with race size 3 but nothing is visible; not investigated).

## C. Unit ground shadow (the "open bug" of section B)

Symptom: the original draws every character's shadow as a 50 % checkerboard of dark pixels; the port showed almost nothing (a barely visible tint).
`shadow_draw` was reached with the right size class (race word 0x38 -> SMALL / MIDDLE / LARGE / HUGE), position and pattern; the layer order was fine
(shadow before the body of its diagonal, same as the original) and nothing overdraws it.

Root cause: the shadow was drawn by `SDL_SetSurfaceAlphaMod(sheet, 112)` + blend on the colour-keyed 8-bit SYSTEM sheet. SDL (sdl2-compat on SDL3) does not apply
the surface alpha to a palettised, colour-keyed blit the way the code assumed, so the solid index-10 ellipse came out only faintly. (With alpha 255 it is a solid
black ellipse, so the blit itself was right.) The original never blends: it writes the pattern dithered.

Measured on live captures (hidden-desktop DOSBox, `uicap.py`, saves FS2 SAVE02 / 04 / 07 and FS1 SAVE05 of the manual_verify kit, port `--load N`, same camera):

* mask: every other pixel of the 48 x 32 ellipse, `(camera x + camera y + screen x + screen y)` even = drawn (checked as the exact opposite parity first, then fixed; all cameras in the
  kit saves have an even x + y, so the world-anchored form is the same as the see-through dither of `map.c`, but the odd-camera case (mid scroll) is not verified);
* colour: FS1 (16,16,16), FS2 (4,4,4) in the original = the unit's own outline colour, port (17,17,17) / (5,5,5) (the original's 6-bit DAC rounds down to a multiple of 4; the port has this
  offset everywhere, e.g. ground 107 vs 104). SYSTEM.BMP's own index 10 is (17,17,17) in both games, so the original does not use that sheet's palette: the system and character sheets share the hardware
  slots 0x90.. and the last loaded character palette wins. The port takes index 10 of the drawn unit's palette group;
* result, FS2 SAVE07 window x 200..245 y 280..296 around the angel's shadow: 11 of 782 pixels differ by more than 24, the dark-pixel masks differ in 6 (the angel's foot sprite); FS1 SAVE05
  window under the right-hand winged unit: dark masks differ in 4 of 1150. `docs/verify/v14-img/shadow-fs2.png`: original | port before | port after.

Fix (`field.c`, `shadow_draw`): per-pixel write of the keyed pattern with that parity and colour (also drops the SDL blend-mode switching of the shared sheet).
Regression check: `tools/uiflow` flow `shadow` (FS1 + FS2) looks for an alternating dark / light run of at least 8 pixels under a party unit.
Not changed: the FX shadow `fx_shadow_draw` (LARGE.M of script-spawned sprites) still uses the alpha path.

## Gates

Build (MSYS2 UCRT64, Ninja) ok; `rules_test` 3555 / 0; `tools/regress.py --full` 68 / 68 ok, digests and W/L sequences identical to the previous `out/regress/last.json` (only drawing code changed);
`tools/uiflow/run_all.py` 177 pass / 0 fail.

After the shadow fix (C): `rules_test` 3555 / 0; `tools/regress.py --full` 68 / 68, no differences against the previous `last.json` (`--nodraw` runs, drawing only); `tools/uiflow/run_all.py` 179 pass / 0 fail (new flow `shadow`).
