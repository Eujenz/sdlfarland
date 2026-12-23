# V2 - scripted defeats and unwinnable battles, verified against the original (FS2, 2026-12-01)

Question (ROADMAP V2): the port's autobattle loses FS2 event 3's second battle (unit 2 alone) and never finishes event 16's
story battle. Are these story ("scripted") defeats, or harness weaknesses? What does the original do when the party loses?

**Verdicts**

| # | case | original | port before | port after |
|---|---|---|---|---|
| 1a | EV3 battle 2, winnable? | **Yes.** Eru's saved weapon (item 10 長劍) does 1 damage to Sala (64 -> 63), but item 16 冰劍 (ATK 38, price 1800 = the gold the autoplay save still holds) does 50 in one hit; with enemy HP lowered the win path runs `beat04 -> complete -> v.s.sala -> sala2`. Autobattle loses because it never shops (harness weakness, not a story defeat). | same numbers | same (harness unchanged) |
| 1b | EV3 battle 2, Eru falls | **Game over, no story continues**: EVENT00 `gameover` (picture over1/over2), `SYS 20`, `END`, then the title's load dialog. | `GAMEOVER` ran, but its `END` fell into the town hub (`day`, picked `outfield`) and the soak went on playing | the run ends with `GAME OVER (title)` |
| 2 | EV16 story battle | Ends by **victory only**: the boss (unit 25) must be killed by unit 2 (`beat25 -> SYS 46 2 -> beat_by_alu`), then `complete`. The three id-8 units in state 9 at (0,0) do not count. No turn limit, no scripted loss. | fixed earlier (SYS 46 / hook target, `9f12d48`); won after 48 turns | unchanged |
| 3 | scan of all FS1 + FS2 scripts | the only defeat branch that is not the plain `GAMEOVER` is FS2 EVENT02 `beat01/beat02 -> gameover` (verified live): a cut scene, then unit 3 is put into state 8 so the engine's defeat count reaches 0 and the standard game over follows | the port ran no `beat`/`after` hook for party targets (FS1 rule), so unit 3 fought on alone | FS2 hook loop of the exe (0x403d3c..0x403e3b) ported: every target except id 8, `ASSIST<actor>` between party units |

Nothing in either game continues the story after a lost battle.

## 1. Method

- Saves: the port writes them. Test aid `FARLAND_STOP_AT_BATTLE=N` (src/game.c, `OP_PLAYER_PHASE`) quits right after the autosave
  of the N-th battle start; the file `SAVE/SAVE30.DAT` is copied (as `SAVE30.DAT`, the injection needs that exact name) into the
  original with `tools/origtrace/serve.py --save`. Used saves: EV3 battle 2 (`start event 3`, N=2), EV16 (N=1), EV2 battle 2.
  (The first battle of the autoplay run carries the stale turn counter 13 in the save: `s.turn` is written before
  `battle_start` resets it. Cosmetic, both sides show turn 13.)
- Driving the original (hidden-desktop DOSBox, one instance, `out/origtrace/inst9`, deleted afterwards): `tools/origtrace/v2run.py`
  ends every player turn with real key presses (`F10`, `Alt+Y`) and samples the state at 30 Hz (schema `docs/testing/state-trace.md`);
  `tools/origtrace/v2hunt.py` plays one party unit with real `ENTER` presses.
- **The original ignores the arrow keys after the first command of a unit** (its last-tile words are cleared), so `v2hunt.py` /
  `v2dmg.py` WRITE the tile cursor words (FS2 `0x46f200` x, `0x46f204` y, i32; found by memory diff: arrows change them) = the mouse
  pointer position. The key presses (`ENTER` to open the move mode, to walk, to attack) are real. FS2 UI state word `0x46f1d8`.
- Pokes (guest memory writes, all listed here; none touches a party stat except where stated):

| run | poke |
|---|---|
| EV3 loss (`o_ev3b2_clean`) | none |
| EV3 win flow (`o_ev3b2_win`) | enemy side only: slots 10, 11 (units 18, 19) HP := 0, slot 12 (Sala) HP := 1 (unit table `0x477360 + 0x7c * slot + 0x26`) |
| EV3 damage probe (`v2dmg.py`) | `--weapon 16`: Eru (slot 1) weapon word `+0x14` := 16 (raises a party stat, used only to measure damage) |
| EV2 loss (`o_ev2_loss`) | party slots 0, 1 (units 1, 2) HP := 1 (lowers party HP only) |
| EV16 win flow (`o_ev16_win`) | every turn: enemy-side units except the boss and state-9 units HP := 0 and state := 1, boss (unit 25) HP := 1 |

- Port: `farland <copy of FS2> --fs2 --load 30 --autoplay --turbo --trace`, test aids `FARLAND_TEST_PASS=1` (the party never acts,
  every player phase is ended = F10 + yes) and `FARLAND_TEST_HP="slot:hp,..."` (lowers HP at the battle start; same pokes as above).
- Traces (JSONL, not committed, in `out/v2/`): original `o_*.jsonl`, port `p_*.jsonl`; condensed with `tools/origtrace/v2sum.py`
  (the main traces are kept locally as `private/archive/verify/v2-evidence/*.jsonl.gz` (not public); the per-trace summaries `sum_*.txt` were removed, regenerate with `v2sum.py <trace>`). Scan: `tools/scan_defeat_hooks.py` -> `docs/archive/verify/v2-evidence/hooks_scan.txt`.

## 2. Exe addresses (FS2 `FS.EXE`, image base 0x400000)

| address | what |
|---|---|
| 0x403181..0x40320e | defeat count: party slots 0..9, id != 0, state not in {1,3,4,5,8,9}; 0 -> `push "GAMEOVER"` (0x403214), `push 0`, `call 0x410460` = RunEvent(0, "GAMEOVER") = EVENT00 `gameover:` (offset 3737). EVENT99's `gameover:` (hub) is never used. |
| 0x403223..0x403291 | victory count: slots 10..49, id != 0, HP > 0, mode != 1, state != 9 (0x403273), mode != 7; 0 -> `COMPLETE` of episode [0x46f184] |
| 0x403d3c..0x403e3b | per-result hook loop. Target null or id == 8 (0x403d8a): skipped. Actor != target and both `mode 0` (0x403d90..0x403dc4): label `ASSIST%02d` of the ACTOR id (0x403dd2). Else `BEAT%02d` when target state == 1 (0x403df7) else `AFTER%02d` (0x403e03); `[0x4810a4]` := target, `[0x481208]` := actor; `call 0x410460([0x46f184], label)`. **There is no `mode != 0` test** (FS1 0x403b9a has one). |
| 0x413c25 | `SYS 20`: UI / face palettes back to the master, `0x46f184 := 0`; ends the game over |
| 0x41403d / 0x414194 | `SYS 35` (EQ := unit 1 or unit 2 in a state not in {1,3,4,5,8,9}), `SYS 36 U` (state := 8) |

## 3. Case 1: EV3 battle 2 (Eru alone vs Sala 4, units 18 and 19; units 1 and 3 hidden in state 9)

### 3.1 Loss (b)

Original, passive Eru (`o_ev3b2_clean.jsonl`; an earlier run `o_ev3b2_loss.jsonl` started after one manual move of Eru, same outcome):

```text
 t(s)   mode    ev  label     what                                       (o_ev3b2_clean, sampler time)
  0.0   battle  3            player phase, turn counter 13, Eru 66 hp, F10 + Alt+Y at 8.0 s
  9.9   script  3  battle18  pre-attack hook pc 12446 (unit 18 attacks Eru: "你這變態，覺悟吧！")
 15.6   battle  3            Eru 66 -> 20 (unit 18's first hit does 46)
 19.3   battle  3            Eru 20 -> 0, state 1 (units 1 and 3 are state 9: not counted)
 21.3   script  0  gameover  pc 3748: BGM fade, FADE_OUT, LOAD_MAP -1; Flag[10] == 1 here -> `abnormal`
 23.4   script  0  abnormal  pc 3824: picture over2, HOURGLASS (click), picture `title`, SYS 20, END
 ~53    (screen)            title load dialog "選擇進度", list row 31 = the injected save
```

Screenshot of the original after the game over: `private/verify/img/v2-orig-ev3b2-after-gameover-title.png` (the save list; the
second game over of the session showed the same dialog). Pressing Enter on that dialog quits the game; loading row 31 (`Alt+D`)
returns to the battle. So: **game over, then the title**. The story does not continue.

Port before: the same sequence up to `END`, then `OP_END` fell through to the FS2 hub rule (`game_run_event(event, "town")`):
`script 0 day`, town map, autoplay picked `outfield`, the first battle of episode 3 started again (summary rows: `gameover`, `abnormal`, `day`, town, `outfield`, a fresh battle). Port after (`p_ev3b2_b.jsonl.gz`): `event 3 finished: GAME OVER (title)`.

`tools/origtrace/diff.py` original vs port (clean runs): see section 7.

Fix (src/game.c, src/game.h): `Game.game_over` is set when the defeat starts `GAMEOVER`; `OP_END` with it set finishes the run
(`status "GAME OVER (title)"`), so interactive play falls back to the main loop (logo, title, load dialog) and a test run ends.

### 3.2 Is it winnable (a)?

- Unit stats in the injected save (original unit table): Eru lv 7, HP 66, weapon item 10 長劍 (ATK 10, price 150), armour 81 軟鎧甲; Sala HP 64,
  armour item 102 龍道服 (DEF 27, price 3000); unit 18 spells 1, 4; unit 19 spells 40, 45; Eru has no spell. `gold` = 1800.
- Live damage probe (`v2dmg.py`): Eru walks next to Sala and attacks with the saved weapon: **Sala 64 -> 63, Eru EXP 605 -> 606**.
  With the weapon word poked to item 16 (冰劍, ATK 38, **price 1800 = exactly the gold in the save**, equip mask 2 =
  Eru's class): **Sala 64 -> 14** in one hit. So a player who can spend the 1800 gold on such a weapon (what the weapon shop stocks at that point of the story was not checked) can win; the autoplay
  harness skips shopping (`harness_equip_party` only fills EMPTY slots) and Eru keeps the 1-damage sword.
- Win flow in the original (`o_ev3b2_win.jsonl`, enemy HP poked, Eru kills Sala with real key presses): Sala state 1 ->
  `script ev3 beat04` (pc 12536) -> `complete` (pc 9091) -> `v.s.sala` (pc 13146) -> `sala2` with units 1 and 3 revealed (state 0).
  The port with the same pokes (`FARLAND_TEST_HP=10:0,11:0,12:1`, autobattle): `beat04` -> `complete` -> `v.s.sala` -> `sala2`, same
  order. Difference seen only in the unit table: the original turns the dead Sala record into id 8
  (generic) and then an object (id 14), the port keeps id 4 until the scene replaces it; no effect on flow.

Verdict: **winnable, no scripted defeat**; the port's autobattle failure is a harness weakness (no shopping).

## 4. Case 2: EV16 story battle (boss Eruvis, unit 25)

Saved battle start (original, `o_ev16_*`): 7 party units (units 1, 2 at level 2 from the autoplay run, 3..7 at level 12), six live
id-8 race-66 units (level 30, HP 170..184), **three more id-8 units in state 9 at (0,0)** (slots 16..18), boss unit 25 (race 72,
level 32, HP 272) at (20,20).

- End condition = victory test 0x403223 (section 2): no HP > 0 unit with mode not 1 / 7 and state != 9 on the enemy side. The
  state-9 units never count, so they do not block the victory (the stalemate of the first turbo soak came from SYS 46 reviving the
  wrong unit, fixed in `9f12d48`; see `docs/engine/battle.md` "FS2 hook target").
- The boss: `beat25: SYS 46 2` (EQ := the actor is unit 2); only unit 2 may kill it, anyone else gets
  "沒有用的。以人類的力量是打不倒我的。" and the boss is revived with HP 1 / state 0.
- Live proof (`o_ev16_win_final.jsonl`, pokes: others dead, boss HP 1 each turn, unit 2 played with real key presses):
  turn 3, unit 2 attacks the boss (HP 1), boss state 1 -> `script ev16 beat_by_alu` (pc 5210) -> battle ends -> `complete`
  (pc 5314) with the three state-9 units still in the table. The boss heals itself to 244 HP in every enemy phase (poked back).
- No turn limit and no scripted loss exist in EVENT16 (labels: begin, beat25, beat_by_alu, complete, restart, fraud). A lost
  battle is the plain `GAMEOVER` of section 3.1.
- Port: autobattle wins after 48 turns (harness revives fallen party members and lets the required killer act last,
  `docs/engine/battle.md`); the soak below (starts 16, 17) passes the battle. No change needed.

## 5. Case 3: scan of all event scripts

`tools/scan_defeat_hooks.py` lists every `beatNN`, `afterNN`, `battleNN`, `complete` and `gameover` label with the stage record of
unit NN (full list: `docs/archive/verify/v2-evidence/hooks_scan.txt`).

- **FS1 (50 events + 99)**: all hooks are about enemy / boss units (ids 9, 12..17, 25, 99, 90..97 with mode != 0); no hook for a
  party unit, no `lose` / `defeat` label. The only defeat path is EVENT99 `gameover` (BGM 14, picture `gameover`, `SYS 30`, `END`), which
  already ended the port run (no hub in FS1). There is no FS1 branch that continues the story after a loss, so there was nothing to
  spot-check in the original.
- **FS2 EVENT00**: `gameover` (picture over1; over2 when Flag[10] == 1), `SYS 20`, `END`. The only game over of the game.
- **FS2 EVENT02** (warehouse duel, party units 1, 2, 3): `beat01 -> beat02`, `beat02: SYS 35; IF_EQ_GOTO 0 "gameover"`,
  local `gameover:` = `SYS 17 1`, `SYS 17 2` (both down), unit 3 shouts "怎、怎麼會這樣．．．我該做什麼呢？", `SYS 36 3` (state 8), `END`.
  It is **not** a story continuation: it is the cut scene in front of the standard game over, because unit 3 is set to state 8 (in
  the disabled set) so the engine's defeat count becomes 0. Verified live: units 1, 2 HP 1, passive turns; unit 2 fell with no script
  (unit 1 still alive), when unit 1 fell `script ev2 gameover` (pc 22473) ran, unit 3 became state 8, then `script ev0 gameover`
  (EVENT00, pc 3748) and the title. **The port did not run this**: its hook loop skipped party targets (the FS1
  rule), so unit 3 kept fighting alone (seen in this session with the pre-change build, commit `eb9cae2` plus the test aids: units 1, 2 state 1 at 8.4 s virtual, no `script ev2`, battle turns 1..9 go on with unit 3; trace not kept). Fixed: FS2 hook loop (section 2, src/battle.c); port after: `script ev2
  gameover` (pc 22473) -> unit 3 state 8 -> `script ev0 gameover` -> `GAME OVER (title)`.
  `assist03` (EVENT02) is the only `ASSIST` label of both games (flavour line when party unit 3 acts on another party unit);
  now run by the port as well.
- **FS2 other events**: hooks on enemies only: EV3 `beat04/18/19`, EV4 / 6 `beat20`, EV7 `beat21`, EV10 `beat23`, EV11
  `beat24`/`after24`, EV12 `beat11` (revives the ghost), `beat22`, `beat_dumas`, EV14 `beat22`, EV15 `beat27..29`, EV16 `beat25`,
  EV17 `beat11/25/26`. The stage records of ids 11, 23 with mode 0 are story NPC units, not party members. No `lose` label.
- Defeat-count rules: only the exe's two counts (section 2); script-side `SYS 35` (EV02) and `SYS 47` (alive test) are used as
  conditions inside hooks.

## 6. Port changes (all in the same commit set)

| file | change | exe |
|---|---|---|
| src/game.c, game.h | `game_over` flag: END of the defeat script finishes the run (title) instead of falling into the town hub / next event | 0x403214 + 0x413c25 (traced) |
| src/battle.c | FS2 beat/after/assist hook loop (party targets included, `ASSIST<actor>`) | 0x403d3c..0x403e3b |
| src/game.c | test aid `FARLAND_STOP_AT_BATTLE=N` (save at the N-th battle start) | - |
| src/battle.c | test aids `FARLAND_TEST_PASS=1`, `FARLAND_TEST_HP="slot:hp,..."` | - |
| tools/origtrace | `v2run.py`, `v2hunt.py`, `v2dmg.py`, `v2sum.py`, `probe.py` (the one-off `kbd`, `keyprobe`, `curpoke`, `relaunch`, `killhunt` helpers were later removed); `guestmem.locate` tolerates one differing `.text` page (a relaunched game) | - |
| tools | `scan_defeat_hooks.py` (`v2_soak.sh` was later removed; `tools/soak.py` replaces it) | - |

`tests/rules_test.c`: 3555 checks passed (no rules change).

## 7. Diff original vs port (EV3 loss, `tools/origtrace/diff.py`)

`python tools/origtrace/diff.py o_ev3b2_clean.jsonl p_ev3b2_b.jsonl` (output not kept; regenerate from `o_ev3b2_clean` / `p_ev3b2_b` in `private/archive/verify/v2-evidence/`):
the battle outcome is identical (same pre-attack hook `battle18`, Eru 66 -> 20 -> 0, `gameover` at the same script offset
within the label, `abnormal`). Differences listed are the known ones of the state-trace work (palette excursions and the
first-sample camera / sprite pixel offsets of the loaded save, BGM timing 24 s because the original waits for the click, enemy moves
(Sala walks (22,36) -> (22,33) in one action in the original, in two steps in the port; unit 18's move (21,27) -> (22,30) is
bucketed under `ev0` in the original because the sampler keeps reading the stale battle after the game over, under `ev3` in the port)).
None of them touches the defeat logic.

## 8. Soak after the change (final build, offscreen, formerly `tools/v2_soak.sh`, now `tools/soak.py`)

`farland <copy of gamedata/FS2 under out/> --fs2 --event N --autoplay --autobattle --turbo --max-ms 3600000`, `timeout 1500`,
6 runs in parallel, every copy deleted afterwards; the per-run logs were removed (results below).

| start | won | lost | end | rc |
|---|---|---|---|---|
| 2 | 2 | 1 | `GAME OVER (title)` after the EV3 solo battle (1063 s virtual) | 0 |
| 3 | 1 | 1 | `GAME OVER (title)` after the EV3 solo battle | 0 |
| 4 | 9 | 0 | time limit | 0 |
| 15 | 8 | 0 | time limit | 0 |
| 16 | 2 | 0 | time limit (EV16 boss battle won, run goes on into episode 17) | 0 |
| 17 | 1 | 0 | time limit | 0 |

No crash, no stalemate. Starts 2 and 3 now end at the first game over exactly where the original returns to the title; before the
change they went on into the hub and replayed (previous soak: start 2 = 10 won / 1 lost in one 60-minute run). Starts 4 / 15 win one battle less than
the earlier 60-minute soak (10 / 9); both runs end on the virtual time limit with no loss, so this is timing (not investigated further).
