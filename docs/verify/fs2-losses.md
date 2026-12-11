# FS2 autobattle losses after battle round 3 (start events 5 and 15)

This record covers the FS2 autobattle losses that appeared after the `units_hostile` fix (`c1b58c9`), the verdict for each, and the harness changes made in response. The regression losses at the end were found later.

Soaks: `--fs2 --event N --autoplay --autobattle --turbo --max-ms 3600000`, data copy under out/, `FARLAND_DEBUG=1`.
Master `0a6ea79` lost both (GAME OVER); master `3088b95` did not.

## Why they did not lose before

`units_hostile` (exe 0x4373f6 / FS2 0x43f113) tested the unit state where the exe tests the mode word. Once party slot 0 died
the whole enemy phase went idle, so a battle that was going badly "stabilised" by itself. With the fix (`c1b58c9`) the enemies keep
attacking, which is the original behaviour. The two losses below are battles that were really lost; they were hidden before.

## Lost battles

| run | battle | party vs enemies | what happened | verdict |
|---|---|---|---|---|
| start 5 | 2nd battle (after the 17-turn win): units 1, 2, 4 at level 11 (hero 54 hp), unit 3 absent (state 9) vs 8 enemies (race 43 x6, 29 x2, hp ~65) | 3 vs 8 | turn 5: hero killed by 3 attackers, units 2 / 4 chased down by turn 9, "battle lost after 9 turns" | (c) harness |
| start 15 | 1st battle: units 1, 2 at level 25 vs 7 (races 18, 19), then the 2nd battle (units 1, 2, 3 vs 7 incl. races 55, 70) | 2 vs 7 and 3 vs 7 | 1st: hero (96 hp) walked next to two enemies, 96 -> 22 -> 0 in two phases, unit 2 followed; 2nd: unit 3 (healer, 1 damage per blow, def 127) walked to the front alone (123 -> 36 -> 0), the remaining pair did ~190 damage per turn against 959 enemy hp | (c) harness |

Not (a): the enemy damage was printed per blow (temporary debug, not kept): `base = atk - def` with enemy atk 190-230 (explicit stats, not
level-scaled) against party def 127 (healer) / 143 (hero) / 183 (unit 2) at level 32, i.e. 4-70 per blow, times the 115-125 % facing/height
factor. These are the formulas verified against the original in V3 (sections 3 and 7 of `v3-v5-battle.md`, weapons 7/9 + 6 spells +
status exact) and the enemy phases of FS2 ev 5 / 12 agree with the original for three phases (section 8). The enemy phase of these
two battles was not recorded in the original (no new DOSBox session): the verdict rests on that earlier verification.

Not (b): both are plain
"all party units dead" defeats (`defeat:` lines: every deployed unit hp 0 state 1; the units in state 9 are the scripted absentees), no
scripted defeat branch is involved (V2 found only EVENT02 beat01/02).

## Harness changes (only under `--autobattle`, no rule change; battle.c, rules.c `estimate_damage_threat`)

1. `harness_normalise_party`: the lone-fighter level bonus is generalised to a party outnumbered 2:1 (2+ active units): target level
   = enemy average + `3 * (enemies - active)`, at most +12 (a player would have trained). The lone fighter (+3 / +6) is unchanged.
2. `auto_party_plan`: a weapon blow worth <= 3 damage (not a kill, not a required-killer target) is no longer a reason to walk up to an
   enemy (the healer poking for 1 damage); `auto_is_support`: such a unit (no damage spell either, FS2 Rie) keeps within 2 tiles of the
   other active units instead of the "approach the nearest attack tile" pull.
3. `outnumbered` (enemies >= 2 x active party): the risk penalty of a tile counts double, so small parties do not split up.
4. Enemy threat model (`threat_build` / `enemy_dmg_vs`) counts the damage of status spells too (`estimate_damage_threat`; FS2 boss spell 82
   is an area attack that also sets a state and was valued at 0). The attack-value side `estimate_damage` is unchanged (counting it
   there lost start 5 in an earlier session).
5. `only_req`: when every enemy left is a required-killer boss, party units that may not touch it keep 8 tiles away (FS2 ev 13: seven
   units crowded the corridor, unit 2 stood 3 tiles from the 4-hp boss and the "stalemate after 60 turns" counted as a loss; item 2/3
   made the crowd form, master did not stall there).
6. Wipe rescue (`auto_has_area_boss`: stationary named boss with 250+ hp, FS2 ev 16): at even turns >= 6 with half of the deployed party
   dead the fallen (id <= 9) stand up with half hp and MP is refilled. Without it the soak lost the ev 16 boss fight (area spell 82
   every 4th turn, 96-123 damage to up to 9 units, no revive items in the harness).

> **過時（2026-12-05 補註）**：本頁寫於 V15（`19b3e0e`，2026-12-02 16:19）之前。V15 對原版確認 FS2 82（天使的召喚）不造成傷害，只顯示訊息並召喚關卡裡藏著的天使
> （docs/archive/verify/v15-self-spells-items.md 第 4 節 F3；召喚見 src/battle.c `summon_spell82`）。上面第 4、6 項與下方「Not verified」說的「每 4 回合對最多 9 人
> 96-123 點傷害」，是當時重製版的錯誤行為，不是原版；ev 16 首戰的輸贏與救援輔助是否仍需要，本補註沒有重測。

## Results (final build, data copies, `--autoplay --autobattle --turbo`)

FS2 start events 0-17 (`--max-ms 3600000`, timeout 1500): 0 lost, 0 stalemates, 193 battles won in total; every chain ends at the
time limit (not a loss). Per start event, won: 0: 9, 1: 10, 2: 11, 3: 12, 4: 11, 5: 11, 6: 11, 7: 12, 8: 15, 9: 14, 10: 14, 11: 14, 12: 14,
13: 13, 14: 10, 15: 7, 16: 2 (first battle 57 turns), 17: 1+.
FS1 start events 1-50 (`--max-ms 1800000`, timeout 900): 0 lost, 0 stalemates, 321 battles won.
rules_test: 3555 checks, 0 failed.

Intermediate runs: the first harness version (levels + futile blows + support) fixed start 5 and 15 but moved FS2 ev 8 / 12 / 13 into a
60-turn stalemate (item 5) and ev 16 into a loss on turn 17 (items 4 and 6); master `0a6ea79` itself ran ev 13 / 16 to the time limit.

## Not verified

The enemy phases of the two lost battles were not recorded in the original (no new DOSBox session); (a) is excluded by the earlier damage
and enemy-phase comparisons, not by a fresh trace. The FS2 ev 16 boss fight is not winnable without the rescue aid in this harness; whether
the original gives a party of that level a similar mauling from spell 82 (hit chance, range 9, 96-123 damage per unit) was not traced
(FS2 spells other than 4 could not be driven in the original, v3-v5-battle.md section 7). V15 later drove spell 82 in the original:
it deals no damage (see the note under item 6).

## Regression losses after master `b46245e`: fs1_04 and fs2_11 (`tools/regress.py --full`)

| run | battle | what happened | verdict |
|---|---|---|---|
| fs2_11 | 1st battle (L12): party level 18, 5 active units (units 3 / 4 absent, full hp, never act) vs 8 enemies (hp 865) | hero (75 hp, caster) dead in turn 2's enemy phase, unit 7 in turn 3, the rest picked off over 12 turns | (c) harness. Cause is the exe-correct corpse filter (`weapon_targets_from`, 0x40bf95; v12-owner-slot2.md item 4): the enemies used to waste blows on fallen members. Not reverted. |
| fs1_04 | 4th battle (W21 W13 W18 then L15): level 7 party of 6 vs 16 enemies (hp 867) | units 4, 3, 6 died by turn 10, the hero at turn 14, wiped at turn 15 | (c) harness. Same effect: a party outnumbered 2.7:1 that used to get by on enemies wasting turns on corpses; moved/acted (FIELD_UI, facing sets only moved) were not the cause (unit logs show the usual move-then-act plans). |

Fix (harness only, `harness_normalise_party`): the outnumbered level bonus (target = enemy average + 3 * (enemies - active), at most +12)
now applies to FS1 as well and from a 1.5:1 ratio (`2 * enemies >= 3 * active`, was `enemies >= 2 * active`, FS2 only). The lone-fighter bonus stays
FS2 only. No game rule changed.

Result: `regress.py --full` 68 runs, 0 lost, 0 stalemate, 0 crash (fs1_04 W5 W5 W3 W7 W8 W10, fs2_11 15 battles won); `--verify-nodraw --events fs1:1,fs2:0`
identical; uiflow 177 / 0; rules_test 3555 passed. Many FS1 sequences change (early battles are won with a higher level party, so more battles fit in the time limit).
