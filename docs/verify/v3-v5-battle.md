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

## 5. V3 animation / timing (weapon steps 1-9, `v3anim.py`)

| item | original | port | verdict |
|---|---|---|---|
| target pose | `F.UP_DAMAGE` / `F.MIDDLE_DAMAGE` from the hit, **held 5-7 s** until the action ends | same anim name, held about 1.4 s, then `F.STAND` | **timing differs** (orig busy window 7.1-9.1 s per attack, port 1.6-3.0 s); the original's window includes the EXP dialog / meter and the idle detection of the driver; whether the original really holds the damage pose that long is not resolved |
| attacker anim | the reader names it `B.STAND` (the ATTACK sprite row is not resolved by `apdnames.py`) | `F.ATTACKn` | tool limit, not comparable |
| facing, sprite offsets, palette excursions, spells 29 / 35, leap anims | not compared (no spell runs) | - | open |

## 6. Open items

1. Spells / items in the original: the popup flow works for some steps (e.g. F8 -> 魔法 -> spell -> target -> `C`, ui 3 / 4 reached for FS1
   id 5 spell 20, id 2 skill 62) but not reliably: after a helper popup the driver loses sync (memory unreadable while a menu is open).
   A robust version should wait for readable memory after every popup key and avoid the helper-popup trick (see v3drive.py).
2. FS2 run (`g2/SAVE30.DAT`, 22 steps, port side ready) and V4 (enemy phase with identical states) not done. The coordinator's FS1 26-50 sweep (D2-D5)
   already compares enemy phases of 25 events; D4 / D5 there are consequences of D2 / D3.
3. Original idle RNG consumption (cause unknown: timer-driven cosmetic randomness) blocks exact sync; a suspended-guest poke would still
   leave the key-to-roll latency.
4. Attack timing (section 5) and spell presentation (29 shine, 35 ripple) are unverified.
