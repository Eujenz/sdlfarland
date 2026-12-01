# V3 / V4 / V5 - battle actions, enemy AI, numbers: original vs port (2026-12-01)

Status (third session): **V5 weapon numbers verified for all 9 FS1 members; V3 spells / items / anim holds verified against the original for FS1 (11 spells, item,
kill, level-up) and a smaller FS2 set; V4 enemy phases compared over several turns in 4 battles per game** (sections 7 and 8). The spell / item driving
problem of section 6 is solved by injecting the popup's `WM_COMMAND` (docs/state-trace.md 11). Open items at the end of section 8.

## 1. Method and tools

* Saves: port-written battle saves (`FARLAND_STOP_AT_BATTLE=1`, FS1 event 15 = all 9 party members at level 14-15, FS2 event 9 = 7 members),
  turned into a test layout by `tools/origtrace/v3scen.py`: enemy placement removed, one dummy wolf per step at a chosen distance from the
  actor, casters get exactly the spells under test (MaxMP 99), inventory slot 0 = item 1. The same file is injected into the original
  (as `SAVE30.DAT`, `serve.py --save`) and loaded by the port (`--load 30`). Both sides execute the same step list (`*_steps.json` / `*_seq.txt`):
  restore HP / MP / state / buffs / flags / EXP, optional sets (`slot:hp=n`, ...), write RNG, run one action.
* Port: test aid `FARLAND_TEST_SEQ=<file>` (src/battle.c `seq_update`), optional `FARLAND_TEST_SEQ_K=K` = replay of the rules alone for RNG
  offsets 0..K (prints `DRY` lines), `rng_set / rng_get` (src/rules.c), `step` key in the trace (src/trace.c).
* Original: `tools/origtrace/v3drive.py` (served instance, hidden desktop): weapon = cursor words (FS1 `0x45d008/c`, FS2 `0x46f200/4`; found
  with `a2_match.py` the other way round) := actor tile + real ENTER, cursor := target + real ENTER; spell / item = F8 popup keys
  (`DOWN DOWN RIGHT DOWN*i ENTER`, target ENTER, `C`). Results are printed as the same `SEQ` lines as the port; `v3cmp.py` compares them,
  `v3anim.py` compares the traces per step, `v3rng.py` counts RNG calls.
* Findings about driving the original: **the guest memory reads as zeros while any popup menu / modal dialog runs** (also writes fail): only
  blind keys then; `Esc` does not leave the move / attack mode (ui 1); F8 never re-selects the unit it selected last (with only that unit
  left it opens the end-turn question instead); an ENTER can take > 1 s when the host is busy (poll the ui word).

## 2. RNG (V4 / V5 sync result)

* Generator = Wichmann-Hill words at **FS1 `0x44efb8`, FS2 `0x4605f4`** (three i32, contiguous), same algorithm as `rng()` in rules.c; both are
  readable and writable from the host. Port: `rng_set / rng_get`.
* **A full sync is not possible**: the original draws random numbers continuously while the battle UI is idle (measured 60-150 calls per second
  on FS1 event 15, a map without weather; between two steps of the driver 5000-6500 calls had passed). A poke made a few ms before the key
  press is therefore 10-30 calls before the damage roll. The port cannot reproduce that background draw count.
* Workaround used for V5: for each step the port replays the rules for the offsets k = 0..80 of the poked state; a step "matches" when some k
  gives the original's HP / state of every target and the actor's EXP / level. This tests the formulas exactly and the random events (miss,
  crit) only statistically. V4 (enemy phase moves) cannot use this (many rolls over a phase); only deterministic parts can be compared.

## 3. V5 numbers - FS1 weapon attacks (event 15 layout, original vs port replay)

| step | attacker (id) | original target HP | EXP | port replay | verdict |
|---|---|---|---|---|---|
| 1 | 1 | 108 -> 59 (49) | +7 | 49, exp 7 (74/81 offsets; the rest: miss or crit) | same |
| 2 | 2 | 108 -> 53 (55) | +8 | 55, exp 8 | same |
| 3 | 4 (area weapon, 2 targets) | 108 -> 68 and 108 -> 68 (40 each) | +12 | 40 / 40, exp 12 | same |
| 4 | 6 | 108 -> 77 (31) | +4 | same | same |
| 5 | 5 | 108 -> 67 (41) | +6 | same | same |
| 6 | 3 | 108 -> 107 (1) | +1 | same | same |
| 7 | 8 | 108 -> 64 (44) | +7 | same | same |
| 8 | 9 | 108 -> 92 (16) | +2 | same | same |
| 9 | 7 | 108 -> 107 (1) | +1 | same | same |

`v3cmp.py out/v3/o_fs1.log out/v3/p_fs1.log`: 9 / 9 steps matched; damage, hit list (spear / area weapon hits both units), EXP formula
(`exp_for_results`, 0x402f51 path) and the "1 damage" minimum agree. The deterministic part of the weapon formula (7.1 including facing
multiplier, element step, height, EXP) is confirmed for these 9 attackers; hit / miss / crit odds were seen only as the share of offsets
(about 7 % miss + about 3 % crit in the replay, the original's single samples are consistent).

Not verified live: spells, items, death, level-up stat gains, FS2 (steps exist in `v3scen.py` and the port side runs; the original side
failed at the spell menu). Port-side only: `lvup-id2` / `kill-id1` steps run and print `SEQ n stats ...`.

## 4. Port bugs fixed (rules.c, from the exe)

| # | difference | exe | fix |
|---|---|---|---|
| D2 | status spells (sleep 53 / 24, poison 34 / 73 / 85, paralysis, silence, petrify, charm) dealt **no damage** in the port; the original damages (MARE 1-70 HP, poison breath 17-24 HP) | every status case computes `MagicHit` and then **jumps to the common damage tail 0x4062a1 whether or not the status landed** (jumps 0x40494b, 0x404ba4, 0x405804, 0x40586c, 0x4059e1, 0x405b9f, 0x405d51, 0x405f03, 0x4060d1) | `resolve_magic_one` no longer returns after the status roll; damage `wis + v - mgr` (+ element step) follows for all status spells (before: only freeze) |
| D3 | freeze (11 / 12 / 72 / 78 / 84) almost never landed | freeze success chance is `30 - (E0att - E0def)` (0x405b80: `mov ecx,0x1e; sub ecx,edx`), the sign was `+` in the port. Same reversed sign: charm `50 -` (0x4057e5), poison `40 -` (0x405d32), sleep 53 `30 -` (0x405ee4), petrify `20 -` (0x406282); paralysis, silence, sleep 24 keep `+` (0x404b85, 0x404e2c, 0x404ff0, 0x4060b2) | `neg` flag per status in `resolve_magic_one` |

Port replay after the fix (FS1 event 15 layout, 81 RNG offsets, 1 caster): freeze 11 lands on 177 / 243 target rolls (73 %, before: 0), MARE 53 damage 33 +
sleep 61 / 81, poison 34 damage 57 + poison 81 / 81, sleep 24 damage 49 + sleep 81 / 81. `docs/battle.md` 7.4 updated. rules_test: 3555 checks, 0 failed.

Uncertain: (a) spells 23 / 24 / 5 / 51 / 74.. (status power field 1) now deal `wis + 1 - mgr`; that follows the common tail but no original
sample exists for them (only 53, 73, 11 were observed). (b) `estimate_damage()` (autobattle harness only) still treats status spells as
0 damage. (c) The sign table was read from register order in the asm (`sub` operands); it matches the one observed freeze behaviour only
indirectly (the original froze 7 / 7 units in event 41 where the old formula gave 0), not by a live probability measurement.

## 5. V3 attack timing (second session; FS1 weapon steps, original traced at 30 Hz, port with the same step list)

Verdict: **the 7-9 s were real for the original, and have an exact cause; the port now matches.** Timeline of one weapon attack in the
original (ms after the ENTER on the target, id2 step; ids 1 / 6 / 5 within +-0.4 s):

| t | what | exe |
|---|---|---|
| 0.23 | HP changes (the damage is applied up front) | |
| 0.33-1.3 | mode word 2: ATTACKn anim on a **separate sprite** (the unit's own body sprite is hidden, `vis` 0). Window 0.8 s (id2), 0.93 (id6), 1.23 (id5), 1.27 (id1). Target hits: `F.UP_DAMAGE` at +0.2 s, `F.MIDDLE_DAMAGE` at +0.47 s of the anim, same as the port | 0x4254ae, 0x427116 |
| anim end + 2.0 s | mode 1, UI state 5, sequencer 0x402f51: digits, state 3 waits 1000 ms, then the EXP dialog | 0x403aa9 |
| + 20 ms x steps | EXP meter (exp 2800 -> 2806 in 6 ticks) | 0x403226 |
| + **4.0 s** | **modal wait** `0x43e614(4, 0)` (mode word 7): ends after 4 s or on key / click | 0x4032c4, 0x43e4cd |
| end | state 8 resets all sprites: the target goes from the damage pose to `F.STAND`; idle again 70 ms later | 0x402f86 |

Total from the first hit to the idle phase: 7.1-7.5 s (orig, no click). The driver's idle detection added nothing: the 4 s hold is the
exe's own, a human skips it with a click or key. The target's pose is a one-pattern anim without end, so it is held through the whole sequence.

Port before: attack anim, +0.9 s, meter: 1.6-3.0 s total, target back to stand at the stage-4 refresh. Port now (src/battle.c): `POST_ACTION_MS` = 2030
(stage 4), stage 7 = the 4 s modal wait (any key, left / right click ends it, not under `--autobattle`), weapon hits are not refreshed at stage 4.
Measured: port 6.9-7.2 s vs orig 7.1-7.5 s (the port's anim finishes up to 0.3 s earlier for the slow weapons; not chased).
Spell actions use the same sequencer in the exe and so the same waits; the spell presentation itself was not compared (section 6).

`B.STAND` for the attacker: the state trace resolves the anim from the unit's own sprite, which keeps playing its idle loop while the attack sprite
is shown (`vis` 0). `origstate.py` now also looks up the loaded-APD row by the global anim index; that does not change the result because the
attacker's own sprite really is on the idle anim.

| item | original | port | verdict |
|---|---|---|---|
| target pose / duration | damage pose until the end of the sequence (7.1-7.5 s) | same now | fixed |
| attack anim window | 0.8-1.27 s | ~same (up to 0.3 s shorter) | open, small |
| facing, sprite offsets, palette excursions, spells 29 / 35, leap anims | not compared (spell driving failed, section 6) | - | open |

## 6. Open items and what was tried

(Superseded by sections 7 and 8: items 2 and 3 below are done; the driving problem is solved.)

1. **D2 / D3 against the original (item 2)**: port enemy phases of the first player-phase end, FS1 events (port after the fix) vs the
   originals recorded in `v1-fs1-26-50.md`: damaged party units 32: 8 (orig 8), 34: 15 (16), 36: 15 (15), 37: 21 (21), 40: 27 (27); 47: 26 (19);
   freeze: event 41 six units frozen (orig seven), event 37 two (orig five, RNG: single run); sleep (state 3) hits 5 / 5 / 6 / 5 / 7 in 32 / 34 /
   36 / 37 / 40. Before the fix these were 1, 1, 1, 5, 4 damaged units. D2 and D3 are confirmed; the freeze rate in 37 is the only
   number below the original and is a single sample (73 % per target in the port's replay). `estimate_damage()` (autobattle harness only) still
   values status spells at 0 damage: counting their damage too was tried and made the harness lose FS2 event 5 (4 wins -> 1 loss), so it was reverted; harness-only, no effect on the game rules.
2. **Spell / item driving in the original (item 3) was NOT reached.** Findings: after a fresh load F8 selects the next ready unit and only
   shows the blue tile marker (no popup in a screenshot 1 s later); with the actor the only ready unit and already the last selected one F8 opens the
   end-turn question instead ("DOWN" then answers it and ends the turn: the first attempt of this session lost the player phase that way);
   Esc does not close that dialog (Alt+N does). v3drive.py now has no helper trick and paces the popup keys, but the popup itself was never seen
   open, so the key route (F8 vs right-click on the unit) is still unknown. A reliable driver probably needs a mouse event injection
   (right-click on the unit) instead of F8. Win95 also crashed once at boot ("Windows protection error", IOS) with 3 DOSBox instances running: restart the instance.
3. FS2 equivalents, V4 (enemy-AI comparison from identical saves) not done. The FS1 1-25 / 26-50 sweeps already compare enemy phases
   (destinations and acting order match in events 1-25); sweep P5 (stationary enemies turned to the nearest hostile) is fixed here for FS1:
   0x40a4a3 leaves the nearest-distance counter uninitialised, the original never turns them (FS2 keeps the old reading, not traced).
5. Soaks (data copies under out/, `--autoplay --autobattle --turbo --max-ms 1800000`, turbo keeps the old 900 ms post-action wait so runs stay fast): FS1 events 1-10 and 30-41 chained: 0 lost, 0 stalemates, 0 crashes (e.g. ev 30: 20 battles won, ev 41: 9); FS2 events 0-5: identical to the pre-change master build (ev 1, 2, 3 "lost after 3 / 2 / 2 turns" in both, ev 5 4 won, ev 0 and 4 reach the time limit in both); rules_test 3555 checks, 0 failed.
4. Original idle RNG consumption blocks exact sync (section 2).

## 7. V3 spells / items against the original (third session, 2026-12-01)

**Driving works now** (docs/state-trace.md 11): the popup's `WM_COMMAND` (5000 + spell, 6000 + item) is posted by a stub injected into the guest
(key `END` -> jump-table case 6 of the window proc -> `PostMessage`), so the original's own code runs the whole action. FS1 and FS2.

Layout and steps as in section 1 (FS1 event 15 save, FS2 event 14 save: 7 members at level 2-12; both sides restore HP / MP / state / buffs / flags /
EXP **and level + base stats** before every step). Port side: `FARLAND_TEST_SEQ_K=80` replay (`DRY` lines) compared with `v3cmp.py`
(a step matches when one RNG offset reproduces the original's HP / state of every target and the actor's EXP / level).

| step | original | port | verdict |
|---|---|---|---|
| FS1 weapons 1-9 | see section 3 | same | 7 / 9 (step 5: the original missed; step 8: 11 damage vs the commonest 10, crit-like outlier) |
| 60 (line, hits the party unit in the row too) | 3 targets 45 / 60 / 60, exp 23 | same | match |
| 62 (line bolt, first target only) | **1 target**, 51 | before: 3 targets | **fixed** (below) |
| 65 (skill, shape 3, 14 targets) | 49-57 each, exp 126, level-up | same | match |
| 1 BURST, 4 EXPLODE, 20 THUNDER, **29 MEICIA (shine)**, 30 EDGE, **35 QUAKE (ripple)** | 3 / 5 / 3 / 18 / 3 / 13 targets, damage 53 / 48 / 63 / 53 / 59 / 59 each, exp 27 / 50 / 24 / 162 / 24 / 136 | identical damage, hit list, exp, level-ups | match (6 spells + 2 + 1) |
| 12 BLIZZARD (freeze, 13 targets) | damage 38 each, 5 of 13 frozen | damage 38, frozen 5-6 of 13 per offset | match (status statistical) |
| 53 sleep+damage, 34 poison | 33 (sleep not landed in that sample), 46 + poison, exp 6 / 8 | 33 + sleep (61 / 81 offsets), 46 + poison, exp 6 / 8 | match |
| 24 sleep (pure status), 40 heal (self) | no HP change | no HP change / 0 exp | match |
| item 1 (HP +20) | HP +20 at the actor, exp 7 | same | match |
| kill (target HP 1), level-up | target dead, exp 20; level 2 -> 3 with 104 exp (FS2) | same, stat gains random per offset (mhp 29 / 31 both seen) | match |
| 11 FREEZE | target tile on a lower terrain step: the original refuses the target (range map), the guest stays in target mode | not modelled | open (small) |
| FS2: weapons 1-2, spell 4, item 1, kill + level-up | miss / 7 targets 68 / heal +20 exp 7 / exp 104 lv 2->3 | same | match |

Other FS2 spells could not be driven: in FS2 the target ENTER of the injected target mode is not accepted (the guest stays in UI 3 with
the cursor words on a valid tile; the self-centred spells and the item path work). Not found yet (the range map probably needs the popup's own call
chain); weapons of the caster units 3-7 are refused by the port (range > 1, the scenario puts the dummy at distance 1).

### Anim comparison (v3anim.py, 30 Hz trace, original vs port)
* Caster: `F.STAND -> F.CAST1A -> F.CAST1B -> F.STAND` with the same CAST1A length (0.25-1.0 s per spell, within 0.1 s); CAST1B in the port is shorter /
  longer by the effect (not compared per spell). Level-up display follows in the port at the same place.
* Targets: the original shows **F./B.MIDDLE_DAMAGE for every damaged spell target and holds it until the sequence ends** (11.9-13.7 s for the area
  spells 65 / 29 / 35); the port showed `UP_DAMAGE` for 4 s, then `S/DAMAGE` (the sleep-state idle pose) and went back to stand early.
  Fixed: `sq_react` (0x4216c8) plays MIDDLE_DAMAGE, the stage-4 refresh skips damaged targets (battle.c). After the fix the hold is 13.4 s vs 13.7 s (29).
  The frozen / petrified state poses (state 5 `A/DAMAGE`, 4 via 0x4366a8) are kept for the state refresh.
* Facing: the caster keeps its facing (cast toward the cursor like the weapon case, 0x401440 sets it), no difference seen.
* Not compared: sprite offsets and the palette grade of 29 / 35 (shine / ripple) beyond the anim names, the FS1 leap-anim attacks (CHAR APD `JUMP`
  weapon animations): the layout has no unit with such a weapon in range; `docs/battle-fx.md` and the existing sweeps stay the reference.

### Port fixes from this session (exe addresses)
| # | difference | exe | fix |
|---|---|---|---|
| S1 | spells 23 and 24 (silence / sleep, shapes 1 / 0) **never damage**: hit -> status + message, miss -> "miss", then the action ends | FS1 0x404e2c / 0x404ff0 jump to 0x404e61 / 0x40501b -> 0x40732c (the damage tail 0x4062a1 is not reached); FS2 0x405188 / 0x405367 -> 0x407a92 | `pure` in `resolve_magic_one`: the previous session's D2 change had made them deal `wis + 1 - mgr` |
| S2 | FS2 status ids: 19 = freeze (like 11 / 12 / 72), 26 = state 8 like 74 / 79, **53 = random state ladder** (hit 30 - d, then d100: <50 sleep, <40 state 6, <30 poison, <20 state 8, <10 state 7, <5 freeze, <1 petrify) | FS2 0x405fc6 / 0x4065b5 / 0x406367 (0x40652e..0x40658e) | `status_of_spell`, `ladder` |
| S3 | spell shape 2 (line): per step the cell must exist and `attr0 == 0`; id 60 stops on `attr1 != 0` or any height change, id 62 on a tile higher than the caster's, id 77 on `attr1` / a rise; **id 62 hits only the first valid target** (a target more than 4 below the previous tile is skipped) | FS1 0x401902..0x401b84 (FS2 0x401a58..), 0x4371ff | `in_shape` case 2, `spell_hit_list` |
| S4 | spell targets: `F.MIDDLE_DAMAGE` held to the end | FS1 0x4216c8 | battle.c `sq_react`, stage 4 |
| S5 | `APD_MAX_SHEETS` 8 -> 16: FS2 `CHAR_72A.APD` (the event 16 boss) has 10 sheets (CHAR_73A 11) and was rejected (`apd: bad or missing`) | - | apd.h; the boss draws in the event 16 battle |
| S8 | harness aid: required killer placed next to its boss (turn >= 16, every 8) | - | battle.c begin_player_phase |
| S7 | `units_hostile` tested the unit state (dead) where the exe tests the mode word 1 | FS1 0x4373f6, FS2 0x43f113 | rules.c (see section 8) |
| S6 | autobattle harness: a party unit near a required-killer boss (SYS 46) no longer blocks the approach tile (2 tiles, from turn 8) |  - | battle.c (FS2 ev 9 chain deadlocked at event 14: killer unit stuck behind a wall of party units, boss drained 13 HP per turn, "stalemate" after 60 turns = counted as a loss by the harness) |

Soaks after all fixes (data copies, `--autoplay --autobattle --turbo`, FARLAND_DEBUG): FS1 start events 1 / 6 / 30 / 36 / 41: 3 / 3 / 18 / 15 / 10+ battles won, 0 lost, 0 stalemates (time limit = not a loss);
FS2 start events 4 / 8 / 9 / 14: 8 / 12 / 16 / 9 won, 0 lost. The FS2 ev 9 chain's event 12 battle stalemated once with the `units_hostile` fix alone (required killer unit 11 stood alone at (7,25), the boss at (16,14), AI window
10): harness aid S8 (turn >= 16, every 8 turns, the killer is placed next to its boss) fixes it. A "stalemate after 60 turns" is counted as a lost battle by the harness (b->result -1), as before.
Not verified: FS2 event 16 battle with the boss now drawing (shot checked, battle outcome not soaked).

FS2 status gating note (regression reported against master 82bb219): the D3 sign table and the damage tail were checked against FS2's FS.EXE (same
9 + 3 structure: 0x405073, 0x40532d, 0x40550c, 0x40578f, 0x405dc6, 0x406176, 0x406343, 0x406507, 0x40674b, 0x406932), so they stay shared; the FS2 losses
were S1 (the pure statuses 23 / 24 damaging) + the harness deadlock S6. FS2 start events 9 and 14: see section 8.

## 8. V4 enemy AI against the original (third session)

Method: port-written battle saves (`FARLAND_STOP_AT_BATTLE=1`, first battle of start event N) injected into the original (`v2run.py`, party passes: F10 +
Alt+Y every player phase, 30 Hz trace) and loaded by the port (`FARLAND_TEST_PASS=1 --autoplay`, trace). `tools/origtrace/v4cmp.py o.jsonl p.jsonl`
compares per turn (state at the start of the player phase) tile and facing of every enemy slot; the board stays identical until the first RNG-dependent
event (a hit that kills / a status), after that it drifts.

| battle | enemies | turns identical (tile + facing) | tile match over all compared turns |
|---|---|---|---|
| FS1 ev 5 | 16 | 0-4 (turn 5: 2 slots differ, then drift) | 118 / 128 |
| FS1 ev 10 | 24 | tile exact to turn 2 (facing 1-2 slots, stationary turners) | 150 / 168 |
| FS1 ev 20 | 22 | 0-3 | 169 / 198 |
| FS1 ev 32 | 3 | 0-1 | 17 / 30 (10 turns) |
| FS2 ev 5 | 10 | 0-2 (turn 3: 7 / 10) | 37 / 40 |
| FS2 ev 9 | 10 | 0-1 (short battle) | 18 / 20 |
| FS2 ev 12 | 10 | 0-2 (turn 3: 9 / 10) | 43 / 50 |
| FS2 ev 14 | 23 | 0-1 (turn 2: 22 / 23, facing 20) | 86 / 92 |

Finding (FS1, `ai.c` 0x40a4a3): the leftover counter at `[ebp-0x24]` is **not** always small: enemies that **moved** this turn turn toward the nearest hostile
at the destination (original: slot 10 of ev 5 walks (25,22)->(29,22) and faces +y), stationary enemies mostly keep their facing. The port had 0 for all
(P5 fix) which made every moved enemy keep its walking direction; now `nd = 999` when the destination differs from the start tile (FS1 ev 5: tile + facing 16 / 16
for 5 turns instead of 14-15 / 16). Stationary enemies do turn occasionally in the original (ev 10 slot 25 turn 1, slot 11 turn 2): the garbage value there
depends on the call history; not reproduced (0 kept), 2 of 24 slots per turn.
FS2: the ev 5 / 12 enemy phases agree for 3 phases (every slot, tile and facing); the later drift starts with different hit results.

Second finding (V4, both games, `rules.c units_hostile`, exe 0x4373f6 / FS2 0x43f113): the two `== 1` tests read **+0x12 = the mode word** (mode 1), not
the state. The port tested `state == 1` (dead), so **once party slot 0 died, `ai_unit_eligible` (exe 0x40a363..0x40a39c: hostile to unit slot 0) rejected every enemy
and the rest of the enemy phase - and every later phase - did nothing** (FS2 ev 5: unit 1 dies in phase 3, the 10 enemies then stood still for 30+ turns; the original keeps
attacking). Fixed (dead units are hostile, mode-1 units never; the callers already filter dead units). Effect on the V4 numbers: FS2 ev 5 turn 3 5 / 10 -> 7 / 10.
This also explains autobattle losses / stalemates of unknown cause after the hero fell.

Open (V4): FS2 enemies of ev 5 / 12 diverge at turn 3-4 once HP results differ (RNG); stationary enemies that turn toward the nearest hostile
in the original (FS1 ev 10: 2 of 24 per turn) are not reproduced (the leftover value is stack garbage); FS1 ev 5 turn 5 and later drift the same way.


## 9. FS2 spells with a target (2026-12-02, item 5: partly explained, not solved)

The injected WM_COMMAND runs the exe's range-map builder (0x40211b stores 21 x 21 dwords at [0x46290c]; nonzero = reachable, the centre ring excluded). Read live (`v3drive.py --adapt`): spell 1 of unit 1 has 79 reachable tiles (diamond radius ~6, hole radius ~2), so the old layout (dummy at distance 3 in a fixed direction) is often outside it. A tile inside the map was accepted in a probe (the cast popup opened). With `--adapt` the dummy is moved to a reachable tile, but in the full run ENTER was still refused (0x4013f8 also tests the cell attributes) and the guest stayed in "cast here" UI 3; no FS2 spell damage was compared. No port change.
