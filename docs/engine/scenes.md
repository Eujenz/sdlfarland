# Story picture sequences (script op `0x34` STAFF_ROLL n)

Reverse-engineered from FS1 `FS.EXE`; implemented in `src/scenes.c` (`scenes.h`); the manual demo was removed (use `--shots` and the ui-flow suite).
Confidence: **[H]** read from code, **[M]** inferred. All times in ms. Corrections to `docs/engine/system-ui.md` 7.1 are in section 6.

## 1. Engine model [H]

Op `0x34` calls `0x445fd7(n)` -> (group g, sub s) from the word table at `0x44f6d8`, then the mode loop runs the group handler
every frame. The handler is a state machine over `0x4635f4` (state) and a per-sub elapsed timer `0x463604`
(`0x44390a(ms)` returns "ms > elapsed", i.e. *not yet*). A second, scene-wide timer (`0x442863`, tested by `0x4428a2`/`0x443505(i)`
against the table at `0x44f5d8`: g0 120000; g1 9000/19000; g5 70000/90000/150000) is never reset by a sub change.

Group dispatch (jump table `0x44336c`): g0 `0x44338c`, g1 `0x443787`, g2 `0x444211`, g3 `0x444745`, g4 `0x444c9c`, **g5 `0x44508b`, g6 `0x444f7a`**,
g7 `0x445e03`. Only g5 chains its subs (sub0 -> sub1 -> sub2); every other group runs the single sub named by n.

The frame (compositor `0x441cfb`): clear the `640x480` back buffer to colour 0, then blit the 4 layers in the order set by `0x43f81e`
(back to front) through the clip rect set by `0x442935` (the `440x290` "window" at (100,55) or (100,95), or the full screen). Everything is
8-bit; layers are `640x480x8` surfaces cleared with their colour key (`0x43f777`, `0xf9` = 249 on every overlay layer, none = 0) and
blitted at the layer offset (`0x43f897`) skipping key pixels. The hardware palette is a DirectDraw palette, entries 10..245 are managed
(0..9 and 246..255 are the Windows static colours, so 249 = red = the key).

- **Pictures** (`0x443658` = load all GRPLIST records with (g,s) into slots `id`, reset elapsed). Records of the (g,s) with
  `ps/pb/pc` nonzero are remapped by `0x43dd17`: pixels and palette entries [pb, pb+pc) move to ps (V_OP0_01 10..121 -> 16..127,
  V_OP0_02 -> 128..239, V_011_*, V_032_*, V_050_BG 10..217 -> 32..239). Other pictures use their own indices (hardware index = picture index).
- **Palette**: staged table P (`0x43f516/0x43f54d` copy a picture's entries, `0x43f3fa/0x43f44c` set a colour and apply at once,
  `0x4408b2` sets text entries 244 = colour, 245 = (5,6,6)). `0x43f616(c, mode)` = `0x43f583(10,236,c,mode)`: fade the range from the
  current table A to target B (mode 1 = P, 2 = black, 4 = white): `level = min(128, (now - start) / c)`, linear per colour component, so a fade
  of speed `c` lasts `128 * c` ms (c 16 = 2048 ms, 10 = 1280, 6 = 768, 20 = 2560); c = 0 applies at once. Non-blocking;
  `0x43f6a6()` = "fade in progress".
- **Layer motion** (`0x43fb36(layer, pic, x0, y0, dx, dy, dur, flags)`, per frame `0x441f0a` + redraw `0x442035`): record is inactive until
  started (`0x43fc78`, or flag 2). Position = `(x0 + trunc(dx*t), y0 + trunc(dy*t))`, `t = (now-start)/dur`, final value exactly x0+dx. For a picture
  (flags without `0x10`) the layer is redrawn with `0x43f6b0(layer, 0, 0, pic, x, y, pic.w, pic.h)`: the picture is scrolled so that pixel (x,y) is at the layer origin
  (source rect clipped to the picture, destination not moved, no wrap used by any scene). flags `0x40`: y becomes the layer's *screen* y offset
  (source y = 0); pic = -1: the layer surface itself moves on screen, with dx,dy negated.
- **Flip-book sprites** (`0x43febc(i, layer, x, y, 0, 0, w, h, delay, loops, list)`, 8 slots): frames = pictures from a -1 terminated id list,
  each shown `delay` ms, drawn as a w x h source rect at (x,y) on the layer (the layer is cleared with its key first). `loops` 0 = forever, n = n passes then the
  slot is freed, the last frame stays on the layer. Started with `0x43fd1c(i,1)`; `0x43fdec(i)` = still running. The first tick shows frame 0 and starts timing.
- **Text** (`0x44145a/0x441ba1`): `src/credits.c`, drawn on a dedicated layer (g0 3, g5 sub0 2, g7 1) above the pictures; its colour is palette 244/245, so text
  fades with the palette.
- **Music**: `0x4428b6(n,n)` plays MIDI/BGM n (g0: BGM 0, g5 sub0: BGM 22), no loop; `0x44292b()` = "BGM still playing" and the g0 / g5 sub2 handlers wait for it.
  The other sequences never touch the music (the script starts it). No WAVE is played by any group.
- **Particles** (g1 sub0, g5 sub1): `SPRITE/V_16_FF.APD` anims `ACTION{B,P,}{1..5}` (flower petals / lights, sprite sheet Vis14.bmp), drawn on top, clipped to the window.

## 2. Per-n timelines

Layer numbers L0..L3; "spr" = flip-book; (x,y) in screen pixels. Fade-in is `0x43f616(c,1)` from black.

### n=0 (g0, 0,0): opening crawl, ends 120000 (+BGM) [H]

FS1 only. FS2's STAFF_ROLL 0 is its own picture opening (section 8); FS2.EXE never reads DATA/OPENING.TXT (a leftover copy of FS1's).

t=0: BGM 0; pictures V_OP0_01 (id 0, `640x520`) blitted top `640x480` to L0, V_OP0_02 (id 1, `640x429`) staged but hidden; palette all black; text colours at once;
OPENING.TXT crawl on L3 (44 bytes/line, 24 px, pitch 32, x 64, 120000 ms, 14 px/s).
When the scroll reaches the `/M` mark (46667 ms, the "17 years ago" paragraph): fade 16..127 to V_OP0_01's palette (c=16). When that fade is done (~48.7 s):
V_OP0_02 blitted to L1 at (0,51), fade 128..239 (c=16). At total > 118000: fade all to black (c=16). Ends when total > 120000 and the BGM has ended.
Static: L0 never scrolls (the 520 px picture is shown from its top 480 rows).

### n=1 (g1, 0,0): girl in a flower field, 9000 [H]

Clip (100,55)-(540,345); order L0,L1,L3,L2. t=0: black; V_010_BG (id 0, `440x290`) on L0 at (100,55); spr0 on L3 at (100,175) `440x170`, ids 1..16 (V_010_0A..0P), 100 ms, loop forever;
spr1 on L1 at (290,55) `240x290`, ids 21..36 (V_010_1A..1P), 80 ms, forever; fade in c=16. Next frame: 30 petal particles (spawn rect (-320,50)-(50,300), 5 types, speed 1.2).
t=6000: fade to black c=6 (768 ms). Ends at total 9000 (and fade finished).

### n=2 (g1, 1,0 -> sub 1): profile close-up, ~4300 [H]

Clip (100,55)-(540,345); order L0,L1. Palette: entries 10..15 and 32..245 = (2,2,2) at once, staged V_011_BG palette 32..239 (remapped).
V_011_BG (id 40) on L0 at (100,55). spr0 on L1 at (100,55) `440x290`, ids 41..52 (V_011_0A..0L) 100 ms x 2 passes; fade in c=16. When spr0 ends: spr1, ids 41..58 (0A..0R) 100 ms once.
Ends when spr1 is done (12*2*100 + 18*100 ms).

### n=3 (g2, sub 1): hot spring, ~4700 [H]

Full screen; order L0,L1,L3. V_021_BG (id 10, `640x480`) on L0; V_021_1A (id 21, `200x480`) on L3 at (220,0). spr1 on L1 at (0,217) `640x263` ids 11,12 (V_021_0A/0B steam) 300 ms forever;
fade in c=16. t=3000: spr0 on L3 at (220,0), ids 21..28 (V_021_1A..1H) 200 ms once. Ends when spr0 is done (3000 + 1600).

### n=4 (g2, sub 2): hot spring pan, ~8800 [H]

V_022_BG (id 30, `1150x480`) on L0 with source x = 510 (right end); V_022_0A (id 31, `450x480`) on L1 at (190,0). Fade in c=16.
t=3000: spr0 on L1 at (190,0) ids 31..35 (V_022_0A..0E) 150 ms once (750 ms). Then (t~3800): L0 scroll `0x43fb36(0, 30, 510,0, -510,0, 5000)` (x 510 -> 0), L1 and L3 move right by 510 (pic -1, 5000 ms).
Ends when the L0 motion is done (~8800).

### n=5 (g3, sub 0): tall picture scroll, 5000 [H]

Only L1. V_030_BG (id 0, `640x849`): L1 shows rows 0..479, scroll `(0,0)->(0,209)` over 5000 ms, fade in c=16. Ends when the scroll ends.

### n=6 (g3, sub 1): crying close-up, ~3400 [H]

Clip (100,95)-(540,385); order L0,L1,L3. spr0 on L0 at (100,95) `440x290` ids 1..6 (V_031_0A..0F) 150 ms once; fade in c=10. When spr0 ends (~900): V_031_BG (id 10) on L0, spr1 on L1 at (228,191) 175x63
ids 11,12 (V_031_1A/1B) 100 ms forever, spr2 on L3 at (244,214) 159x172 ids 21..32 (V_031_2A..2L) 200 ms once. Ends when spr2 is done (~3300).

### n=7 (g3, sub 2): water drop, ~1300 [H]

Order L0. Palette staged from V_032_0A (32..239) and applied at once. spr0 on L0 at (218,104) 204x272 ids 41..52 (V_032_0A..0L) 100 ms once (1200 ms). End: L0 and the screen are filled with palette index `0x4d` (dark grey, the frames' background colour).

### n=8 (g4, 0,0): boy close-up, ~6900 [H]

Clip (100,95)-(540,385); order L0,L1. L0 at screen offset (100,95) shows V_040_BG (id 0, `640x290`) scrolled x 0 -> 200 over 10000 ms (only ~6800 ms are seen).
spr0 on L1 at (100,95) `440x290` ids 1..12 (V_040_0A..0L) 100 ms x 5 passes (6000 ms), fade in c=10; then spr1 ids 13..20 (0M..0T) 100 ms once. Ends when spr1 is done.

### n=9 (g5 chain): ending, ends at total 150000 [H]

BGM 22 at t=0 (the handler later waits for it). Three subs, each with its own elapsed timer t:

- **sub0** (until total 70000): order L0,L1,L3,L2 (L2 = ENDING.TXT crawl, 24 px, 50 bytes, pitch 28, x 24, 67000 ms, starts at t=1000). L0 = V_ED0_B1 (id 1, `640x958`) scrolled y 478 -> 198 over 25000;
  L1 = V_ED0_B2 (id 2, 904x289), source x 50, screen y 191 -> 391 over 25000 (flags `0x40`); spr0 on L3 at (130,0) `340x460` ids 11..18 (V_ED0_0A..0H) 150 ms forever, layer offset (160,0->200) over 25000 (pic -1).
  t=1000 text starts, text colours at once; t=3000 fade of entries 10..243 to V_ED0_B1's palette, c=20 (2.56 s); t=69000 fade to black c=16; total 70000: black, next sub.
- **sub1** (until total 90000): clip (100,95)-(540,385); order L0,L1,L2. L0 offset (100,95): V_ED1_BG (id 20) x 0->200 over 30000; spr0 on L1 at (100,95) ids 21..32 (V_ED1_0A..0L) 100 ms forever, fade in c=16.
  t=14000: 6 particles (rect (-320,42)-(120,350), 2 types, speed 0.8, bounds (0,0)-(500,400)); t>=15000 and spr0 at its first frame: stop respawn, spr1 ids 33..40 (0M..0T) 100 ms once, fade to black c=10. Ends at total >= 90000 when the fade is done.
- **sub2** (until total 150000): full screen; order L0,L1. V_ED2_BG (id 51, `640x927`) scrolls y 0->250 (22998 ms), fade in c=16; t=22000 fade out; then V_ED3_BG (id 52) static (fade in; out at t=34500);
  V_ED4_BG (id 53, `800x480`) scrolls x 0->160 over 7000 (in; out at 41000); V_ED6_BG (id 55) static (out at 46000); then the TGLLOGO (id 56, 97x32) at (185,190) with the Big5 texts
  at (305,200) 18 px and (140,250) 28 px (fade in c=16). When the BGM is over: fade to black c=16. Each picture change = fade out, wait for the fade, black at once, new picture, fade in.

### n=10 (g6, 0,0): framed family portrait, 8000 [H]

Order L0. V_050_BG (id 0, `640x728`, remapped to 32..239) scrolled y 248 -> 48 over 8000 ms, fade in c=16 (no ENDING.TXT here, see 6). Ends when the scroll ends.

### n=11 (g7, 0,0): staff list, 122000 [H]

Black screen; STAFFLST.TXT on L1: 24 px, 50 bytes/line, pitch 28, x 128, 120000 ms, scroll distance = normal distance - 360 (so the last lines stay), text entries 244/245 fade in c=10 (1280 ms).
When the scroll ends wait 2000 ms, then the sequence ends.

## 3. Formerly unknown / approximated (all resolved or bounded)

- **Frame clock** [H, resolved]: the main loop (`0x421d55`..) has no Sleep and no frame limiter (the only gate is the Pause key, `0x45de74`); every iteration calls the mode handler (mode 8 = `0x442fbb` ->
  group handler -> `0x441df2` draw -> `0x441cfb` -> present `0x40934e`). In full-screen mode (the normal case: the windowed mode is only offered on a 256-colour desktop) the present is
  `IDirectDraw::Flip(DDFLIP_WAIT)` (`call [ecx+0x2c]` with flags 1), so **one frame = one vertical retrace (60 Hz at `640x480x8` -> 16.67 ms)**. Sprites and motions are time based
  (`0x4433d2`: `timeGetTime() - start`, delays 80..300 ms), so their frame clock is irrelevant beyond the 16.7 ms quantisation (the port's 10 ms simulation step is within that).
  **Particles are not time based**: `0x443b3d` moves every particle once per main-loop frame, so the particle step is 16.67 ms (the port used 33 ms before: they now move twice as fast, as on a 60 Hz original). Port: `FX_FRAME_NUM/DEN` = 50/3 ms.
  (In windowed mode `Blt` does not wait, the original would run unthrottled; not modelled.)
- Particle movement: decoded (`dx = (int)(((rand(100) / 100 + 0.5) * 10.0) * (6 - type) * speed)`, the `rand(100)/100` is the integer quotient = 0, so `5.0 * (6 - type) * speed` px per frame; `dy = dx/4 - rand(dx/4)`, respawn at a random
  spawn-rect point when outside the bounds, initial delay rand(200) in steps of 30). Their palette entries: the sheet `V_16_FF` is loaded by `0x4401b5(layer, "v_16_ff", 0xe0, 0x10)`, whose callback `0x4402a7` relocates the image palette entries `0xa..0x19` to `0xe0..0xef` (`0x43dd17`) and sets
  those display entries (`0x408264`). They are part of the managed range 10..245 and fade / grade with everything else. **Port (resolved)**: `fx_spawn` puts the sheet colours into the staged / displayed palette entries `0xe0..0xef` of the scene
  palette model and the particles are drawn with the sheet palette temporarily replaced by the displayed colours of those entries, so cross-fades that stage another palette over `0xe0..0xef` affect them as in the original. [H]
- **Music length** [bounded]: g0 / g5 call `0x44292b` = `0x42c955` = the flag word `0x45e2d8` ("a BGM is playing", set when the device opened the file, cleared by the MCI notify / stream end callback). The original therefore waits for the **real end
  of the MIDI file on the user's MIDI device** (MusicDevice 0 / 1; the CD back end ends with the track). The play time of a Standard MIDI File is fixed by its tempo map, only the device latency varies, so the port's `audio_bgm_playing()` (own playback of
  the same SMF) matches to within a fraction of a second; `scene_set_assumed_bgm_length` is only for headless runs with no device. Cannot be determined more exactly without the Windows MIDI device (latency, a CD image has the Red Book track length).
- **Static Windows colours 0..9 / 246..255** [H, resolved]: `0x4099ef..0x409a4c` saves `GetSystemPaletteEntries(hdc, 0, 256, 0x450ed0)` and marks entries 10..245 as game-owned (byte +3 = 1); the DirectDraw palette is created from that
  table (flags `0x44`) so 0..9 and 246..255 are the 20 static colours of the running Windows (default scheme: 000000, 800000, 008000, 808000, 000080, 800080, 008080, C0C0C0, C0DCC0, A6CAF0 / FFFBF0, A0A0A4, 808080, FF0000, 00FF00, FFFF00, 0000FF, FF00FF, 00FFFF, FFFFFF);
  the port's `sysp` table is exactly the default scheme (so the colour key 249 = FF0000). The only machine dependence is a user-modified system palette.

## 4. API

```c
Scene *scene_open(int n);                                          // n = 0..11, starts the BGM of n = 0 / 9
int    scene_draw(Scene *s, SDL_Surface *dst_argb, Uint32 elapsed_ms); // 1 when finished
void   scene_skip_to_end(Scene *s);
void   scene_free(Scene *s);
void   scene_set_assumed_bgm_length(Scene *s, Uint32 ms);          // headless tests
```

`scene_draw` simulates from the last time to `elapsed_ms` (10 ms steps) so it can be called with arbitrary times; going backwards restarts the replay.

## 5. Hooking op `0x34` into `src/game.c`

Add `WAIT_SCENE` to the wait enum and to `Game`: `Scene *scene; Uint32 scene_t0;`. In `run()`:

```c
case OP_STAFF_ROLL:
    g->scene = scene_open(a[0]);
    if (g->scene) { g->scene_t0 = now; g->wait = WAIT_SCENE; }
    break;
```

In `game_update()` (waits switch): `case WAIT_SCENE: if (scene_draw(g->scene, NULL, now - g->scene_t0)) { scene_free(g->scene); g->scene = NULL; g->wait = WAIT_NONE; } break;`
and (optional skip) `if (g->fast) scene_skip_to_end(g->scene);` before. In `game_draw()` start with
`if (g->scene) { scene_draw(g->scene, dst, now - g->scene_t0); return; }` (it already clears dst; the scene paints the whole frame, ignore the UI/field layers).
Use `video_present(256)` as usual (the scene does its own fades in the palette).

## 6. Corrections to system-ui.md 7.1

- g5 is `0x44508b` (ending, n=9, three chained subs) and g6 is `0x444f7a` (n=10, V_050_BG only); the jump table order is g5 -> `0x44332b`, g6 -> `0x443319`.
- ENDING.TXT is the crawl of n=9 sub0 (not n=10); the picture `v_16_ff` is an APD particle sheet used by n=1 / n=9 sub1, not a final picture; the final image is TGLLOGO + the Big5 distributor lines.
- n=1 and n=2 are g1 sub 0 / sub 1; n=0 is the only sequence with a scrolling-text-controlled background change (one `/M` mark).

## 7. FS2 STAFF_ROLL 23..31 / 33 (`FS2.EXE` groups 3..11 / 13)

FS2 has its own scene system (`0x44f83x` engine init, `0x44fc20` group dispatcher, pictures listed in `DATA/VSLLST.DAT`, 30-byte records like GRPLIST;
group 0 = the opening `VOP*`, groups 1..13 = `V01A`..). `STAFF_ROLL n` -> word table `0x4612e8` (n 0..17 = group 0 sub n, 21..33 = group n - 20).
Used by the scripts: 0 (opening), 23 EVENT13, 24 EVENT15, 26 EVENT10, 27 EVENT07, 29 EVENT02, 30 / 31 EVENT15, 32 EVENT17 (ending, section 6 of
docs/archive/verify/v6-v11.md), 33 EVENT16; 21 (EVENT98 only), 22, 25, 28 are never called and not implemented. Same layer engine as FS1 with other addresses:
`0x4482cb(layer, x, y, pic, sx, sy, w, h)` layer rect + picture window, `0x448b60` layer motion (pic -1 or flag `0x10`: the layer moves, its (x0, y0) is *added* to the
rect; flag `0x20`: x is the layer's screen origin and the picture is not scrolled; plain: the picture scrolls), `0x44981c` / `0x4498d4` sprite from a picture list /
a sheet (row-major tiles), `0x4485e7(layer, x, y)` layer origin, `0x447b13(v, 1|2|4)` fade in / out / to white (`128 * v` ms), `0x44e317(ms)` = "scene engine
time <= ms" (the timer is reset by the engine init at every STAFF_ROLL, **not** by the BGM: the scene timers are scene-relative), palette cycling `0x447fed`.
Implemented in `scenes.c` (`f2g_run`, `f2g_g13`) as closed-form functions of the elapsed time; waves ROCKET1 / ROCKET2 (n 23), BURST (26), MAGIC20 (33).

| n | group | script | content and timeline (ms) | port length | original |
|---|---|---|---|---|---|
| 23 | 3 | EV13 end | fade 8; V03A night sky; at 1024 rocket sheet V03B (5x2 tiles `80x176` at (288,160), 200 ms) + ROCKET1; at 3024 V03C00..04 full screen 200 ms + ROCKET2; 1.5 s hold; fade 16 | 7.6 s | 8.00 / 8.06 s |
| 24 | 4 | EV15 | V04A + V04B (448x464, key 249) drifting from (416,16) by (-640,+128) per 15 s; fade 8 in, at 10 s fade 8 out | 11.0 s | 11.27 s |
| 26 | 6 | EV10 | fade 3; V01A, small figure V06C (3 frames, 150 ms) at (144,224); at 2 s burst sheet V01B (7x2 tiles 144x176 at (336,48), 100 ms) + BURST, then V06D, V06E; ends at scene time 6 s | 6.0 s | 5.90 / 5.97 s |
| 27 | 7 | EV07 | V07B00..06 full screen, 150 ms, no fade; ends at 3 s | 3.0 s | 2.94 s |
| 29 | 9 | EV02 | V09A + V09B00..02 (`640x185` at (0,27)) cycling 1,2,3,2 every 200 ms, fade 8 in, ends at 8 s with fade 8 out | 9.0 s | 8.96 / 8.94 s |
| 30 | 10 | EV15 | three layers sliding right over 4 s (flag `0x20`: V10A -128 -> -96, V10B couple -192 -> -144 at y 72, V10C girl 80 -> 224); fade 8 in | 4.0 s | 4.30 s |
| 31 | 11 | EV15 | V10A / V11B (y 72) / V11C00..02 (y 88, 150 ms from 3 s) / V11D00..10 (50 ... 100 ms from 2 s); 1 s after the last sprite fade 16 | 6.5 s | 6.51 s after the picture load (the 7.27 s of the first measurement = 0.65 s guest load + 6.51 s + sampling slop, v14) |
| 33 | 13 | EV16 | six sub-scenes ending at 10 / 23 / 29 / 45 / 53 / 60 s (256 ms fade between): stars, V05 collage (parallax 15 s), V08 eye, V02 glow (palette cycling 2 x 4 s) + the boy (V02C / V02D frames from 40 s), V05 again, V08 again; MAGIC20 + fade 16 to white and to black | 64.1 s | 65.3 s (screenshots slow the guest) |

Verification (original on a hidden desktop: `tools/origtrace/mkscene2.py` writes an injection dir whose EVENT13 `restart` label runs `FADE_OUT 16; WAIT_FX; STAFF_ROLL n` for the
requested scenes; `run_orig.py --game 2 --inject-dir D --after-keys "F10 WAIT700 A+Y"`, `ORIG_SHOT_EVERY` for Ctrl+F5 frames; **screenshots every <= 3 s slow the guest**
and stall it at 1 s, so timing runs use none): per-scene lengths above are the mode-8 intervals of the sampler (+-0.1 s; the original runs at ~7 frames per second here, each
state change of a handler costs one frame, hence +0.2..0.4 s on the longer chains; the +0.77 s of n 31 turned out to be the guest's picture-load pause (0.65 s, the scene timer `0x477134` starts after it), see `docs/archive/verify/v14-staffroll-seethrough.md`). Frames: every captured frame of n 23 / 26 / 29 is
pixel identical to the port frame at the matching time (mean |diff| <= 0.01 of 255, `160x120` downscale); n 24 differs by the 100 ms grid only (V04B positions
(374,24) (272,44) (174,64) (82,82) (-10,100) at the shots, the model's line); n 30 / 31 after the layer fixes 0.14 / 0.17 (layer origins measured by correlation: `0x4485e7(3, 0, 0x48)` and
`(1, 0, 0x58)` put V10B / V11B at y 72 and V11C at y 88); n 33: V05 / V08 / V02D frames within 0.0-5 (collage), the glow (palette-cycled V02B then V02A, count / 2 entries per 4 s cycle over a ring that includes the entries below `first`)
and the stars (the exe's effect table `0x4613b8`: three field types of 80 STAR.BMP sprites, exact update / projection / kill rules; only the random positions are the port's own)
were measured and rewritten in v14 (glow 0.0002 pixel mismatch, star layers per sub-scene, `docs/archive/verify/v14-staffroll-seethrough.md`).
V17 (`docs/archive/verify/v17-credits-voice.md`): every FS2 scene 23..33 and FS1 scene 1..10 re-measured with the scene-engine timers, all within 10 ms except FS1 n8 (+157 ms, flip-book frame drift); the n32 crawl clock starts at 33050 ms.
`tools/origtrace/mkscene2.py`, `tests/scenes_demo.c -s<ms>` (build target `scenesdump`: `ninja -C build scenesdump`) are the tools; run with `/c/msys64/ucrt64/bin` **first** in `PATH`
(an earlier `SDL2.dll` on the Windows PATH truncates every file name SDL opens to half its length: no fonts, wrong shot names).

## 8. FS2 opening: STAFF_ROLL 0 (`FS2.EXE` group 0, `0x44fdb9`)

Played by EVENT00 `begin`. 18 sub-scenes (`[0x477118]`, handlers `0x44ffe7` .. `0x452a72`) on the `VOP*` pictures; the sub-0 init starts CD
track 2 once and the timer `0x44e317` (`0x44e4cc(0, 0)` / `0x44e2d8(0)`). Sub k runs while that timer is <= table `0x460da8`
(9000, 24000, 32000, 45000, 53000, 57000, 62000, 66000, 71000, 76000, 85000, 93000, 97000, 103000, 108000, 128000, 139000 ms), then a
blocking fade `0x447b13(v, mode)` (128 * v ms: 2048, 256, 2048, 256 to white, none (mode 3), 256, 1024, 256, 1024, 256, 512, 1024, 256 to
white, 512, 256, 512, 512) and the next sub's init, so sub k + 1 starts at end + fade. Sub 17 runs on its own timer (`0x477134`) and ends at
25712 ms with a 512 ms fade: total 165224 ms. Any key or click ends it at once (window proc `0x4563a0` sets `0x477114` = 2).
Content: title VOP01; the girl at the rail (bobbing layers, cosine table `0x46060c`); the cabin; the town at night cross-fading into the
logo (VOP04A -> VOP04B palette fade); the seagull over the town (VOP05A scroll + VOP05B sprite chain); APD objects (`SPRITE/VOPxx.APD`,
anims `OP_EVENTn`) in subs 5, 7, 9, 12, 14; the character cards (black panel slides + 9-step 4x4 dissolve `0x448876`, masks `0x46091e`);
the harbour pan; the heroine from the boots up (sub 17). Implemented in `scenes.c` (`f2o_*`).

Verification (`run_orig.py --game 2 --new`, `origstate.py` samples `0x477118` / `0x47711c` and the guest times `0x47712c - 0x476034`):
the original's sub starts in its own clock are 11049, 24257, 34050, 45513, 53451, 57311, 63096, 66312, 72097, 76531, 85565, 94098,
97312, 103611, 108356, 128734, 139528 ms against the port's 11048, 24256, 34048, 45256, 53000, 57256, 63024, 66256, 72024, 76256, 85512,
94024, 97256, 103512, 108256, 128512, 139512 (the excess, 16 .. 451 ms, is the picture loading of each init, after which the sub timer
starts); sub 17 ran 25709 ms. The 174.4 s of V10 was host time (the guest clock runs ~4 % slow under the capture). Ctrl+F5 frames every
4 / 5 s of two original runs match port frames of the same scene (mean |diff| <= 1 of 255 on still frames; the rest differ by the phase
of a moving sprite or a fade).

Also replayed: the picture loading of each init (`0x45007f` before `0x4502c0` restarts the sub timer) with the measured excess above
(`f2o_load`), the screen staying faded meanwhile; the APD H / V mirror letters (`0x435c28`, FS1 `0x42e28a`: the two characters in
front of P / M / @ / a number, three xor-ed slots, `HM` negates the move; `apd.c`; FS1 data has none, FS2 also CHAR_00V B.PAUSE);
the object layer 9 (`0x44be78(slot, set, x, y, z = 4)` = pattern origin, `0x44c0b8` flags 1 once / 3 loop, draw list `0x43be77`:
creation order, exchange sort by z then by y + move offset).
