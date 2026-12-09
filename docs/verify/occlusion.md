# Unit / map-object draw order: the EVENT06 "floating head" clone

Player report (FS1): in `EVENT06` label `complete` T.T. splits into clones over the lake ("哈哈哈哈哈哈哈哈！看到了沒！分不出來哪個是真的了吧？"); the lowest-left clone, just above a tree, showed only its head.

## Cause (port bug, fixed)

The original sorts a sprite by the tile record of its instance: `x + y` is stored at instance `+0x46` by the position setters (`0x433e3f`, `0x4340b0`) and
the redraw loop `0x4356ef` walks the sorted list diagonal by diagonal (`0x4157db` redraws the map parts of one diagonal). SYS 16 / 17 (`0x415528`) only
put unit 9's *pixel* position into the effect sprite; the tile record stays at the PLACE_UNIT tile. EVENT06 places clones 100 / 101 / 102 / 103 at
(11,24) / (11,24) / (11,26) / (11,28), i.e. diagonals 35 / 35 / 37 / 39 (already measured on the original in `v6-v11.md`: tile records unchanged, sprite pixel (224,160)).
The port copied unit 9's tile into the clones as well, so clones 102 / 103 sorted at diagonal 35 and every tree part of diagonals 36..45 was painted over them.

Fix (`src/game.c`, SYS 16 / 17): keep `u->x / u->y`, only set the pixel override (`px_tx / px_ty` = the unit's own tile).

## Evidence (frames, 2x crops, local `out/occlusion/`)

- `occ_before_2x.png`: port before the fix, head only. `occ_after_2x.png`: port after. `occ_orig_2x.png`: the ORIGINAL (`run_orig.py --inject-dir` EVENT06 `begin` save,
  `--force-win`, `--shots-dir`, page `ev6_pc3170`). `occ_compare_2x.png` = the three side by side. Full frames: `before_full.png`, `after_full.png`, `orig_full.png`.
- The original also hides the lower body of that clone behind the crown of the tree at tile (14,31) (diagonal 45, layer 0: drawn after sprites of diagonals < 45):
  head, flute and shoulders show, the body is behind the tree. That remainder is the original's own look; the port now draws it the same.

## Regression

`tools/depth_probe.py` (also a `check_all.sh` step): runs EVENT06 `complete` headless with a state trace and requires the tile records of clones 100..103 to stay at
the PLACE_UNIT tiles for the whole scene (fails on the old code: 102 / 103 at (11,24)).

## Class sweep (`tools/occlusion_sweep.py`)

The draw order itself (diagonal t: layer-0 parts, sprites of key t, layer-1 parts) is the same in the original and the port, so a unit next to a tree, cliff or
building is covered by it in both. Sweep over every cell of all 140 maps with a 28 x 46 px body box on the tile centre (upper bound: the box is larger than a silhouette):

| kind | tiles | partial (2..60 %) | hidden (>= 60 %) | head only |
|---|---|---|---|---|
| FS walkable | 35776 | 27.1 % | 6.7 % | 1.48 % |
| FS no-entry (water, cliff face, rim; script-only) | 2908 | 15.9 % | 5.4 % | 0.89 % |
| FS2 walkable | 15000 | 13.9 % | 2.3 % | 0.77 % |
| FS2 no-entry | 1386 | 10.6 % | 7.6 % | 1.30 % |

Script ops that separate the sprite pixel from its tile record: SYS 16 / 17 (EVENT06 only, FS1), SPR_OFFSET (EVENT02 bird, EVENT99 title boards, no overlap
with tall objects there); none in FS2. After the fix the port keeps the tile record in all of them, so no further divergence is known.
