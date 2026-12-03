# Map palette model (FS1 and FS2)

The original draws into ONE 8-bit screen with one 256-entry hardware palette (the "master" palette: FS1 0x450ed0, FS2 0x462e28).
Every image is loaded as a DIB and **relocated** into a slice of that palette; nothing is stored per image. The port keeps one
palette per image, so it has to reproduce which colours the shared palette holds for each map image.

## Relocation (FS1 0x43dd17, FS2 0x445ee2) and the palette write (FS1 0x408264, FS2 0x40886e)

- `relocate(bmp, dst, src, cnt)`: copies the image's own palette entries `[src, src+cnt)` to `[dst, dst+cnt)` and adds `dst - src` to every pixel index in `[src, src+cnt)`. Map images: `(0x20, 0xa, 0x70)`, so image indices 0x0a..0x79 become 0x20..0x8f. Pixel indices below 0x0a and from 0x7a up are NOT changed.
- `apply(bmp, start, cnt)`: writes the (relocated) entries `[start, start+cnt)` of the image's palette into the master palette (entries 0x0a..0xf5 only; 0..9 and 0xf6.. are fixed system colours). Map sheets call `apply(bmp, 0x20, 0x70)`.
- Who applies: only some loaders do. Other images are relocated and drawn with whatever the master palette holds.

| image | relocated to | writes the master palette? | where |
|---|---|---|---|
| map sheet k (file order, name at 0x40 + 16 k) | 0x20..0x8f | **yes, each one in turn: the last sheet wins** | FS1 0x4190bc..0x4190ee, FS2 0x420410..0x420442 |
| map background picture (header +0x10) | 0x20..0x8f | **only when the map has no sheets** (nSheets == 0) | FS1 0x419208, FS2 0x420581 |
| weather images (snow, rain, clouds, stars, storm strips, torch sheet ...) | 0x20..0x8f | no | FS1 0x41ab14 loader, FS2 equivalents |
| objects (sprite id 1000..3999) | 0x20.. | no (they show the map palette) | FS1 0x41175a |
| characters / faces (id < 1000) | 0x90..0xcf | no here (set elsewhere) | FS1 0x411740 |
| generic units (id >= 4000) | 0xd0..0xef | yes (`apply(.., 0xd0, 0x20)`) | FS1 0x411713 |

Consequences for the map images:

1. **All sheets and the background picture of a map are displayed with the palette of the last sheet in the file's sheet list**, for the indices 0x0a..0x8f. Pixel index `i` in `[0x0a, 0x7a)` shows the last sheet's colour `i`; an unrelocated index `i` in `[0x7a, 0x90)` reads hardware entry `i`, which holds the last sheet's colour `i - 0x16`. Indices < 0x0a and >= 0x90 show the entry of that number (system colours / other ranges), which the port keeps from the image's own palette.
2. When all sheets of a map carry the same palette (nearly all of them: the artists exported them from one palette) nothing changes. The maps where an image's own palette differs from the last sheet's (so the port was wrong before): FS1 map 30 (sheet `St30C` window glass: index 17 is (32,16,56), not (2,2,2); the last sheet is `St30A`), FS1 map 47 (the background picture `St47E` is drawn with the sheets' palette: a light sky, not the deep blue of its own palette), FS1 maps 16 / 64 (`St16G`, 1376 pixels), FS1 maps 31 / 32 (the background picture, which is also the torch sheet, takes the palette of `St31A` / `St32A`). In FS2 the sheets and backgrounds agree except for one level per channel in the dark filler colour of the background of map 55 ((1,1,1) in its own palette, (2,2,2) in the sheet's; 34 % of that stage's pixels, invisible in practice); the storm strips `St35B` have exactly the palette of `St35A`.
3. The palette animations of the maps (FS1 colour shimmer, waterfall rotation, weather flashes, `map_pal_cycle` / `map_pal_copy`) rewrite master entries, so they act on every image at once; with the shared palette in place the port's per-image copies stay identical and this is consistent.

## Port implementation

- `src/map.c`: `map_load` reads all sheet BMPs and the background BMP first, takes the palette of the last sheet (the background's when there are no sheets) as the shared palette, and rewrites the palette entries `0x0a..0x8f` of every sheet and of the background with it (`map_shared_palette_fix`) before converting to ARGB and before `palsurf_init` (so the FS1 / FS2 grading machine, `palfx.c`, sees the shared colours).
- `src/weather.c`: every weather image (`wimg_load`) goes through the same fix at load time (the originals never write their palette), and the torch sheet of the twin torches (FS1 maps 30..32) is a copy of the already fixed background.
- Things that deliberately keep their own palette: the characters / units / SYSTEM sheets (`apd.c`), the PICTURE op, UI (they live in the 0x90.. / 0xd0.. / 0x10.. ranges), and the storm lightning sheet `St35C`, whose palette is loaded explicitly by the flash (`0x408df0` with its own entries).
- Objects (script-spawned sprites, id 1000..3999): `apd_use_map_palette` (`src/apd.c`, called from `unit_regrade` in `src/field.c` before every draw and shadow colour lookup) rewrites entries 0x0a..0x8f of every sheet of the sprite with the map's shared palette (`map_shared_palette_apply`); the sheet's own palette is kept and restored when a map without shared palette is loaded; the rewrite is redone whenever a new map is loaded (generation counter), and the FS2 grading machine (`PALSPEC_MAP`) then acts on the shared colours. Generic units (id >= 4000, `PALSPEC_UNITD`), characters / faces (< 1000 and every battle unit, `PALSPEC_CHAR`) keep their own palettes. `FARLAND_OBJPAL_TRACE=1` prints, per object sprite and map, how many palette entries and sheet pixels change (`OBJPAL map N name ...`).

## Objects: confirmation in the executables

Both exes select the relocation by the sprite id (FS1 script op 0x13 / 0x14 body 0x411a3c; FS2 sprite loader at 0x411af2..0x411b54 passes a callback chosen by the id: >= 4000 -> 0x4171cc, >= 1000 -> 0x417213, else 0x4171f9):

| callback (FS1 / FS2) | relocate | `apply` (writes the master palette) |
|---|---|---|
| id >= 4000: FS1 0x411713 / FS2 0x4171cc | (0xd0, 0xa, 0x20) | yes: `apply(bmp, 0xd0, 0x20)` (FS1 0x408264 / FS2 0x40886e) |
| id 1000..3999 (objects): FS1 0x41175a / FS2 0x417213 | (0x20, 0xa, 0x70) | **no** |
| id < 1000 (characters): FS1 0x411740 / FS2 0x4171f9 | (0x90, 0xa, 0x40) | no |

so an object shows whatever the master palette holds in 0x20..0x8f, i.e. the map's shared palette (last sheet; see above), not its own colours. (A SPAWN_SPRITE of a `char_NN` sheet with an id >= 1000, as FS1 event 1 does, is an object too: the id decides, not the file name.)

## Which objects change (all FS1 / FS2 scripts)

Every `SPAWN_SPRITE` with id 1000..3999 in every event script (18 distinct map / sprite pairs; `tools/parse_event.py --text`, map = the preceding `LOAD_MAP`), checked by comparing each sheet's own palette with the shared palette of the map it is placed on, weighted by the sheet's pixels per palette index, and cross-checked with `FARLAND_OBJPAL_TRACE` over the 68 drawn full regression runs:

| object (game, map) | palette entries that differ | sheet pixels that change colour |
|---|---|---|
| FS1 map 1 `char_02f` id 1001 (the dust puff of the monster appearing, event 1) | 130 | **408 of 5313 (the whole animation): light grey / white puff becomes the dark grey ring** |
| FS1 map 3 `st03d`, map 51 `st51c` | 21 .. 22 (indices 0x7a..0x8f only) | 0 |
| FS2 `terrace` 17, `snack` 20, `closet` 28, `window1` 28 / `window2` 72, `curtain` 21, `steam` 18, `truck` 47, `trap` 42, `vipor` 40, `circle` 34, `lhouse` 67 | 22 (indices 0x7a..0x8f only) | 0 |
| FS2 `rooffall` 46 | 5 | 0 |
| FS2 `npc_27` (map 37), FS1 `nine` (map 99) | own palette equals the shared palette on that map (static comparison) | 0 |

So the whole effect on the objects of both games is one sprite (the FS1 event 1 puff). The 21..22 entries that differ for the others are the unrelocated entries 0x7a..0x8f (the shared palette holds the sprite's colour `i - 0x16` there), which no pixel of those sheets uses.

## Live verification of the objects

The injected script `CLEAR_SCENE; LOAD_MAP n; SPAWN_SPRITE obj; ANIM *name; SCROLL_UNIT; FADE_IN` (`bgstage.py --spawn`, several staggered copies for looping anims) is played by the original in DOSBox on a hidden desktop and by the port (`tools/origtrace/objport.py`: same event bytes in a private data copy, a frame every 50 ms of virtual time, best frame, port colours through the 6-bit DAC mapping `(v * 63 / 255) * 4`; fraction of pixels in the box differing by more than 4 per channel):

| scene | before (own palette) | after (shared palette) |
|---|---|---|
| FS1 map 1, 5 staggered `char_02f` puffs (box around them) | 1.50 % (white rings in the port, dark in the original) | 0.17 % |
| FS1 map 3, `st03d` open (whole frame) | 0.00 % | 0.00 % (identical to the old build, 0 pixels) |
| FS2 map 17, `terrace` open (whole frame) | 0.02 % | 0.02 % (identical to the old build, 0 pixels) |

The old and the new build render identical frames for the two controls; the 43 / 278 pixels that differ between the builds are exactly the puff pixels.

## Live verification (original in DOSBox on a hidden desktop, `tools/origtrace/bgstage.py` + the stage viewer)

Port frames are compared at camera 0,0 without units against the Ctrl+F5 captures of a script `LOAD_MAP n` (best of 30 frames; port colours passed through the capture quantization below; fraction of pixels differing by more than 4 per channel):

| game / map | what | before | after |
|---|---|---|---|
| FS1 30 | window glass of sheet C (747 px) | 0.24 % | 0 % |
| FS1 31 | torch / background picture | 2.2 % | 0 % |
| FS1 32 | torch / background picture | 2.2 % | 0.06 % |
| FS1 47 | background picture drawn with the sheets' palette | 100 % (deep blue sky) | 0 % (mean delta 2.3 of 255) |
| FS1 16 (cloud rotation at frame 138) | `St16G` (1376 px) | 0.93 % | 0.74 % (cloud edge) |
| FS1 81 (6 sheets, identical palettes) | unchanged | 0 % | 0 % |
| FS2 55 / 57 / 26 / 6 / 35 / 36 | unchanged (identical palettes) | the same before and after; the residual 1 to 26 % are the party sprites of the script scene, animation phases, lightning | same |

A battle scene with units (stage viewer, FS1 map 47 with its unit set): the pixels that change are exactly the background / sky; no unit or system sprite pixel changes.

## Capture colour quantization (why the port looked "3 % brighter")

Every colour channel of the original's captures is a multiple of 4: the DOSBox emulated 6-bit DAC. The measured mapping from the exact 8-bit palette value `v` to the captured value is `(v * 63 / 255) * 4` (integer division), e.g. 32 -> 28, 40 -> 36, 56 -> 52, 97 -> 92. That removes about 1.5 / 255 per channel on average (about 3 % at the dim colours of the storm clouds) and is identical for FS1 and FS2 and every stage (FS1 map 81 has no storm and shows the same mapping). With the mapping applied to the port frame the FS1 maps match to within one quantum (no pixel differs by more than 4 on maps 30 / 31 / 47 / 81), and the FS2 stage 35 sky bands match the original's mean brightness to within 0 .. 1.5 % (ratio port / original per 30-row band: 0.985, 0.998, 1.014, 1.000, 0.967, 0.996; the plain port was up to 5 % brighter). So the old "lower strips ~3 % brighter in the port" is a capture artefact, not a rendering or palette fault. Compare against captures only after applying this mapping to the port frame.
