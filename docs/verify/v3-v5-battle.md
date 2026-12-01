# V3 / V4 / V5 - battle actions, enemy AI, numbers: original vs port (2026-12-01)

Status: **V5 weapon numbers verified live for all 9 FS1 party members; V3 anim / timing only partly compared; V4 and the FS2 / spell
parts of V3-V5 were NOT completed** (the keyboard-only drive of the original's spell menu was too flaky, see section 6). Two port bugs
(status spells without damage, freeze never landing) were fixed from the exe code, they were reported by the FS1 26-50 sweep
(`docs/verify/v1-fs1-26-50.md` D2 / D3).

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
