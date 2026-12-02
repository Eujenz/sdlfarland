# V21: FS2 story, all episodes (0-17), original vs port by state trace

Date 2026-12-03, base master 93cfa47 + this branch. Method and tools: `docs/state-trace.md`, `docs/verify/v1-fs1-01-25.md`
(categories), `docs/verify/v1-fs2.md` (FS2 hub / battle segments, earlier partial pass: enemy-phase camera, ending, a11 open item).
"orig" = original FS.EXE under DOSBox on a hidden desktop, "port" = `farland`. Every episode of FS2 (EVENT00..EVENT17; EVENT98 / 99
are the title / sign-board helpers) was compared scene by scene: who appears, tiles, facing, animation, sprite file, BGM, dialogue
order, event flow (town picks, enabled locations), branches and battle set-up (first player phase, one enemy phase).

## 1. How the episodes were reached

* **Saves**: one port chain run (`FS2_TEST_SAVE_EACH=1 FS2_TEST_SAVE_DIR=<copy of gamedata/FS2> farland <copy> --fs2 --event 0 --play
  --autoplay --autobattle --turbo --nodraw`) writes a save at the first hub visit of every (episode, Flag[2]) (`V1_nn`, 48) and at every
  battle start (`VB_nn`, 31). The original loads a copy injected as `SAVE05.DAT` (slot 5), the port `--load 5` (same file).
* **Segments** (`tools/origtrace/v21seg.py`, new, one command per segment: port run + original run + `diff.py --turn-norm`):
  `hub:V1_nn:M` = from a hub save, both sides pick the town locations by the same rule (original: the injected `FF 3C ev "label"` script,
  port: `--autoplay`), play the story, first battle: first player phase, `F10` once, enemy phase, stop at the second player phase or at the
  hub of episode M. `batt:VB_nn` = from a battle-start save: first phase, end turn once, forced victory (`RunEvent(ev, "complete")` on
  both sides), post-battle story. Episode 0 = new game (`run_orig.py --new`) vs `--event 0 --play --autoplay`.
* 62 original runs on 4 DOSBox instances (160-167): 28 hub segments, 31 battle segments, the new game, 4 re-runs with the fixed
  build's saves (`b30n..b33n`: EVENT17 flag2 0..3) and 4 re-runs of hub segments that stalled in a shop (`a03 a07 a12 a15`).
* The first pass compared the port at master 93cfa47; after the fixes of section 4 every port trace was regenerated with the fixed build
  against the same original traces (the diffs below are those). The original's traces and the saves are not kept (game text).

Tool changes (this commit): `v21seg.py`; `run_orig.py` modal-box answer sequence for the shop (`A+R WAIT700 A+Y`, was `A+R` then a later
`A+Y`, the leave-shop confirm often missed its window; with `ORIG_STALL=500` the four stalled hub segments ran through the shops).

## 2. Per-episode table

Pages = dialogue pages the original showed (summed over the segments of the episode; hub and battle segments of the same event overlap a
little), aligned = pages the diff matched (same text at the same position; of those, most carry only gold / hp / mp / exp noise or one of
the known classes of section 5; "real" differences are the ones of section 3). Battles = battle snapshots compared (first player phase,
player turn 1, end of the enemy phase). Enemy phases identical = same movers, same destinations, same units hit (the damage numbers and
hit / miss are RNG: the original rolls per load, the port is deterministic).

| ep | segments | orig pages | aligned | battle snaps | enemy phase same | result |
|---|---|---|---|---|---|---|
| 0 | e0 | 127 | 126 | 2 | 1 / 1 | clean (1 page merge T1) |
| 1 | a01 b01 a02 | 142 | 138 | 3 | 2 / 2 | clean (4 pages = stop asymmetry, T1) |
| 2 | a03 a03b b02 | 207 | 205 | 4 | 2 / 2 | clean; gold = the port's autoplay buys in the shop |
| 3 | a04 a04b b03 b04 | 151 | 150 | 5 | 2 / 3 | **F1** (`dragged` path); b04 scripted duel: one hit vs miss (RNG) |
| 4 | a05 a05b b05 | 174 | 169 | 3 | 2 / 2 | clean (`backdoor` unit 20 one tile mid-walk, timing) |
| 5 | a06 a06b b06 b07 b08 | 115 | 103 | 8 | 4 / 5 | **F2** (object records hp 1); 1 hit vs miss |
| 6 | a07 a07b b09 | 153 | 113 | 4 | 1 / 2 | clean; hub picks diverged after the shop (vars d), hits differ |
| 7 | a08 a08b b10 b11 | 70 | 70 | 4 | 2 / 4 | clean; 2 hit vs miss; roof_fall effect sprites 1000-1005 not in the unit table (C7) |
| 8 | b12 a09 | 83 | 81 | 3 | 1 / 1 | clean (`F.STAND#` is a duplicate of `F.STAND`, same patterns) |
| 9 | a10 a10b b13 | 97 | 97 | 3 | 2 / 2 | clean (hub picks diverged: unit 1 position of a later scene) |
| 10 | a11 a11b b14 | 57 | 55 | 3 | 2 / 2 | clean |
| 11 | a12 a12b b15 | 130 | 119 | 4 | 2 / 2 | **F2** closes the open "a11 state-9 records"; enemy phase of the hub path identical (8 actions) |
| 12 | a13 a13b b16 b17 | 156 | 96 | 6 | 2 / 3 | clean (60 pages = stop asymmetry), 1 hit vs miss |
| 13 | a14 a14b b18 b19 b20 | 60 | 60 | 12 | 4 / 5 | clean (party letter `..A` / `..V` after the injected pick, see 5) |
| 14 | b21 | 30 | 30 | 4 | 1 / 1 | clean |
| 15 | a15 a15b b22-b28 | 227 | 163 | 7 | 9 / 9 | clean (60 pages = stop asymmetry) |
| 16 | b29 | 3 | 3 | 3 | 0 / 1 | **open O1**: the boss summons 3 units in its enemy phase |
| 17 | a17 b30n b31n b32n b33n | 150 | 136 | 11 | 3 / 5 | **F3** (the boss was invisible, the enemy phase hung); b30n: 1 hit vs miss |
| total | 62 runs | 2,132 | 1,914 | 90 | 42 / 52 | |

Of the 10 enemy phases that are not "identical", 8 differ only by one extra / missing 1-point hit (a06b, a07, a08, a08b, a13, a14b, b04,
b30n: the original hits, the port's roll misses; `imax(1, ...)` minimum damage is in `rules.c`), a17 started from diverged hub picks
(other party gear, vars d), b29 is O1.

BGM: the sequences of track numbers match in every segment (the sampler adds a reader `0` and a few `-1` at segment edges); the times
are not comparable (`--adv 300 --skip-waits`).

## 3. Differences found (real) and what was done

### F1. `PATH u "dragged" ...` teleported the unit (EVENT3 `goodnight`, 4 pages) - fixed, `src/field.c`
The original plays `B.DRAGGED1` / `B.DRAGGED2` alternately per tile (0.8 s per tile) while unit 1 / 4 are dragged along the corridor.
The APD has no plain `DRAGGED`, so `unit_play("DRAGGED")` found nothing and the port moved the unit tile by tile with its idle `F.SET`.
Now an action name without an own anim falls back to `<name>1` / `<name>2` by step parity (like `WALK1` / `WALK2`). Re-run a04b:
36 / 36 pages without a difference, port timing per tile 0.8 s = original. The other PATH action names of FS2 scripts (`fly`, `walk2`, `roll`, `move`, `fwalk`, `frun`, `fmove`, `bwalk`, `brun`, `bmove`, `back`) showed no unit
difference in the segments that reach them.

### F2. Battle-start refill revives `hp == 0` records, also state-9 ones - fixed, `src/game.c` (closes "a11 unit-8 state-9 records")
Disassembly of op `1D` (FS2 0x41200e..0x41212b): loop 1 `hp := maxhp, mp := maxmp / 2`; loop 2 `hp == 0 || state == 1 -> hp := 1, state := 0`
(0x4120bb..0x4120e2), **then** `state != 9 -> state := 0`. The port skipped the first rule. A state-9 stub with max hp 0 (the EVENT5 / 11
/ 13 / 15 / 17 treasure-object records: race 8 / 9, mode 7) therefore ends the refill as state 0 / hp 1 in the original, 9 / 0 in the
port: a11 (`state 0 hp 1` vs `9 / 0`), a06b / b06 (md-7 records `hp 1 != 0`), b27 / b30 (stubs). Same refill runs at `AUTOSAVE; END`
battle entries. Now implemented for FS2 (a state-9 record with hp > 0 keeps its state, as before). Side effect that follows from the
same code: a unit in state 1 (dead) starts the next battle with hp 1 (the old port gave full hp). Verified with saves written by the
fixed build (`b30n`: stub visibility differences gone, `b31n`, `b32n`, `b33n` clean), a06b `hp 1` lines gone. docs/battle.md (op 1D) corrected.

### F3. FS2 has a genuine race 68 (CHAR_68A, the EVENT17 boss, unit id 11, mode 4); the port treated every race 68 as the invisible script-sprite placeholder - fixed, `src/stage.h` / `field.c` / `game.c`
`field_spawn` records a script sprite as race 68 / mode 1 (the exe uses race 7 for it, docs/script-semantics.md). FS2's EVENT17 stage
records include `id 11, race 68, lv 33, hp 257, mode 4` (flag2 = 1 battle). The original loads its row (apd 12 anims / 14 patterns =
`CHAR_68A`, `F.STAND`) and the boss acts (12 enemy actions, `move 11 27,27 -> 33,28`). The port left it invisible with no sprite: in the
chained run the boss never drew (`vis 0`), and from `VB_31` the enemy phase never ended (the unit with no APD waited forever for its walk:
b31 port run stopped at the 6,000,000 ms limit in the enemy phase). `UNIT_IS_PLACEHOLDER(u)` = `race == 68 && mode == 1` now decides.
Re-run b31 / b31n: 12 / 12 pages, enemy phase identical (12 actions). The chained run now reaches the later EVENT17 battles
(flag2 2 and 3, saves `VB_32` / `VB_33` compared: clean); the last stage (a lone Alu vs 10 stationary enemies, `VB_34`..) is a 60-turn
`--autobattle` stalemate with the base build and with this one (harness limit, not a rule).

### Fixed (tools only)
Shop-leave key sequence in `run_orig.py` (above). `a03 a07 a12 a15` stalled in the original's weapon / store dialog with the 150 s limit;
re-run with the new sequence and `ORIG_STALL=500`, all four ran through (shops left, picks as in the port up to the first diverging shop purchase).

## 4. Open items (not fixed) and why

* **O1 EVENT16 boss summon (b29, ev16 `begin` battle, boss unit 25 race 72 "高等天使").** In the original's first enemy phase (t = 36.6 s) three
  new id-8 race-66 records (hp 174-177, state 0) appear at (18,27), (19,26), (28,19) (slots 20-22) and take part in the phase; the three state-9
  records of the stage (slots 16-18) stay at (0,0). The port creates nothing (11 actions vs 10, the three units missing in the snapshots).
  The spell list has `82 天使的召喚` (V15: spell 82 itself has no effect on the targets), so the creation is a separate path of the enemy
  action of mode-3 bosses; finding it needs an FS2 FS.EXE reverse of the enemy action code. Gameplay effect: the port's boss fight has 3 fewer
  enemies from turn 1.
* **O2 FIELD_UI / battle-save reload shows state-9 object records** (`F.HIDE`, visible flag 1) where the port keeps them hidden. The HIDE
  frames of race 8 (treasure icons) are blank (patterns 10-13), so nothing differs on screen; recorded only.
* **O3 `F.HIDE` / `B.HIDE` letter** of such records (`visible 1 != 0 anim F.HIDE != B.HIDE`, ev11 / 13 / 15 / 17 pages): the port starts the
  hide anim with the other facing prefix; the two anims have identical patterns. No visible effect.
* Not covered: mouse-only states (shop lists, EXP split dialog contents, town hover, popup menus: modal Win32 boxes are answered blind), the
  credits (done in V10 / `v17-credits-voice.md`), exact timing (the hub segments run with `--adv 300 --skip-waits`).

## 5. Known classes that look like differences (no action)

* **T1 page merge** (e0 / a01 / a09 / a11b / b12 / b24 ...): the port's trace joins SAY lines separated by a `FACE_*` op into one page.
* **Stop asymmetry**: the port stops 0.5 s into the next hub, the original 2 s after the script mode ends: `only in orig / only in port`
  pages of b09 (37), b17 (60), b22 (60), b11 (55), b28 (50) ... Same text on both sides where both ran.
* **Hub pick divergence after a shop** (a07 / a10 / a12 / a15, ev0 `inn` / ev6 `uninhabited`: vars d / e, unit tiles of a later scene): the
  port's autoplay buys items in the shop, the original leaves it with `走出商店`; gold and party gear differ from there on (a03 gold 400 vs 100).
* **Party letter `..A` vs `..V`** at the start of `begin` / `outfield` after a hub segment (a11b, a12b, a13b, a14, a17): driver artefact of the
  injected town pick, which skips the click handler's free-all (`v1-fs2.md` section 8).
* **C7 script sprites missing** (ev3 `next` 13, ev5 `begin` 13 / 19 / 100, ev7 `happen` 10 / 13, `roof_fall` 1000-1005, ev10 `client` 10, ev12 `inform`
  13, ev13 `guild` 10 / 13, ev15 `comp_b1` 100): the port draws effect / NPC sprites outside the unit table.
* **RNG**: enemy hp / mp / exp / level and every damage number or hit-vs-miss; port `hp 0` on `complete` pages (forced victory).
* **Palette grade** `units d0-ef 119-196 %` in the original's player phase = the highlight palette cycle (`v1-fs2.md` C12), cam differences in
  `enemy-end` snapshots = sampling mid-pan, `px` differences of 7-8 px = float animation phase.

## 6. Gates and reproduction

`bash tools/check_all.sh` PASS (rules_test, ai_test, smoke); `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, 0 not-ok, lost 0
(the fs2_01..17 chains all `ok`); `py -3.13 tools/uiflow/run_all.py` (needs PIL and numpy): 466 checks, 0 failed, 0 flow errors. All farland runs
`SDL_VIDEODRIVER=offscreen` with a timeout.

```
# saves (2 min): FS2_TEST_SAVE_EACH=1 FS2_TEST_SAVE_DIR=<work>/fs2c farland <work>/fs2c --fs2 --event 0 --play --autoplay --autobattle --turbo --nodraw
#   then move SAVE/V1_*.DAT SAVE/VB_*.DAT to <work>/saves
python tools/origtrace/v21seg.py a07 hub:V1_21:7 --inst 160 --work <work>     # hub segment
python tools/origtrace/v21seg.py b31 batt:VB_31 --inst 161 --work <work>      # battle segment (+ post-battle story)
ORIG_STALL=500 python tools/origtrace/v21seg.py a03 hub:V1_05:3 --inst 162 --work <work> --no-port --origdir outre --outdir outre   # long shop stalls
```
