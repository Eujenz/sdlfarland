# V15 - self-centred spells and battle items against the original, FS1 and FS2 (2026-12-02)

Goal: close what v13 left open - (1) the self-centred spell shapes (3 / 4 / 5: nothing to aim at, or a direction only) of **both games**, every
spell id, and (2) every item that can be used in battle, every distinct effect type, again in both games. **251 steps against the original: 250 match,
1 is a three-way random roll that was judged by its parts** (section 3). Six port divergences (F1-F6, section 4) and five neighbouring bugs (G1-G5, section 5) were found and fixed.

## 1. Method (v13's, extended)

- Layout: the port-written battle saves (`FARLAND_STOP_AT_BATTLE=1`: FS2 event 14, 7 members at level 2-12; FS1 event 15, 9 members at level 14) become test
  layouts with `tools/origtrace/v15scen.py <game> <save> <prefix>`: enemies removed, a pool of 6 enemy dummies (copies of the first enemy, HP 500, MGR 20), MaxMP
  99, the learned list of every caster = the self-centred spells it casts, inventory = every battle item x 9. Injected into the original as slot 30 (`serve.py`).
- Original (`tools/origtrace/v15drive.py`; imports v13drive / v3drive / v3lib): the caster is selected with the cursor words + ENTER; dummies, party positions
  and `sets` (hp / mp / state / max HP ...) are poked **after** the selection (a dead party unit poked at idle blocked the next selection; a poke can also fail
  silently, so every poke is read back and the PLAN line records the state the original really had); the RNG words are written; then
  * spell: the injected `WM_COMMAND` 5000 + id (state-trace.md 11) -> the cast question appears by itself (shapes 3 / 4; memory unreadable while it runs) ->
    `C`. Shape 5 (FS1 38 / 61) opens the target mode first: the tile of the first dummy on the facing axis is chosen. A spell with nobody in its area gets the
    greyed "no target" popup (only the give-up entry) and is not cast (`A`, or the 90 s settle timeout then `A`, is logged as `NOPOPUP-TARGET`).
  * item: `WM_COMMAND` 6000 + id -> target mode (UI 4) -> cursor on the chosen tile -> ENTER (an item runs at once). A tile the original refuses leaves target
    mode untouched ("item ENTER refused"); the driver then uses the item on the user to get back to idle (FS1 ignores ESC there).
  * after the sequence (`settle`): every changed unit field (HP, MP, EXP, level, state, **max HP / MP, STR DEF WIS MGR AGR, moved / acted / charged flags,
    persist counter, buff words**) and the **inventory** (80 id / count pairs, FS1 `0x462c98`, FS2 `0x4752c0`) are written as `SEQ` lines.
- Port (`v13port.py --game N`, battle.c `seq_update`): the PLAN lines become a `FARLAND_TEST_SEQ` file; `FARLAND_TEST_SEQ_K=80` replays the rules for the RNG
  offsets 0..80 (`DRY`, `DRYB`, and new `DRYU` lines: MP, max HP / MP, base stats, charged, persist, HP and state of the actor and every target); the live run
  prints the new `SEQ n x slot ..` (flags, persist, base stats) and `SEQ n inv ..` lines and refuses what the original refuses (`SEQ n refused ..`).
  Test-aid fields added: `mhp mmp bst bdf bwi bmg bag per`; every step restores the inventory and `charged / persist` like the original driver.
- Comparison (`tools/origtrace/v15cmp.py`): a step **matches** when some replay offset reproduces every compared field of the actor and of every target (a level-up
  skips the random stat gains) and nobody else changes; flags and inventory come from the port's live run. `v15table.py` writes the tables below.

## 2. Coverage

- **Spells**: every shape 3 / 4 / 5 spell id of the data - FS2: 4 9 12 14 19 26 28 29 31 39 53 54 63 78 82 83 (16); FS1: 4 9 12 19 28 29 31 35 38 47 58 61 63 64
  65 66 89 (17; 66 and 89 are monster abilities with garbled names). Per spell 2-3 steps: dummies at distance `min-1 / min / mid / max / max+1` (variant a), at tiles
  of different height and other directions (b: height differences of 1-4 and > 4 inside the ring), friend / both-side spells with every party member hurt (HP 10),
  and a dead party member (`-dead`).
- **Items**: every consumable the popup can list - FS1 1-9 175-184 (19 ids), FS2 1-9 155 156 161 162 163 (14 ids) and the ids the exe still has cases for but the popup does
  not list (FS2 157-160 and 164) - on: a hurt target, a full-HP target, a dead target, a target in each of the states 2 3 4 5 6 8 (items with a state code or a special
  case), the user itself or a friend on the next tile, and an enemy on the next tile (refused).
- **Extra casts** (FS2): 26 four times more (EXP question), 19 once, 53 six times (the state ladder).

## 3. Results

Columns: `original` = changed units after the action and the caster's changes (`persist` = the state timer written with a status, `acted` / `charged` flags);
`port` = commonest outcome of the 81 replay offsets (unit, HP, MP, state); `offsets` = replay offsets that reproduce **every** compared field (random status
rolls make this smaller than 81); `refused` = the original did not run the action (greyed "no target" popup, or an item target it does not accept) and the
port refuses it too. Dummies are slots 10+, party members 0-8.

### 3.1 FS2 (130 steps: 38 spell steps, 81 item steps, 11 extra casts)

| step | id / name | shape / effect | original | port | offsets | verdict |
|---|---|---|---|---|---|---|
| 1 | 4 火雷爆發 | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 500>440; #11 hp 500>440; #12 hp 500>440 ; actor mp 99>59 exp 1100>1118 acted 0>1 | #10 hp 440 mp 48 st 0, #11 hp 440 mp 48 st 0, #12 hp 440 mp 48 st 0 ; exp 18 | 81/81 | match |
| 2 | 4 火雷爆發 | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 250>190; #11 hp 250>190; #12 hp 250>190 ; actor mp 99>59 exp 1100>1118 acted 0>1 | #10 hp 190 mp 48 st 0, #11 hp 190 mp 48 st 0, #12 hp 190 mp 48 st 0 ; exp 18 | 81/81 | match |
| 3 | 9 爆火燃擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>426; #11 hp 500>426; #12 hp 500>426 ; actor mp 99>19 exp 1100>1118 acted 0>1 | #10 hp 426 mp 48 st 0, #11 hp 426 mp 48 st 0, #12 hp 426 mp 48 st 0 ; exp 18 | 81/81 | match |
| 4 | 9 爆火燃擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>176; #11 hp 250>176; #12 hp 250>176 ; actor mp 99>19 exp 1100>1118 acted 0>1 | #10 hp 176 mp 48 st 0, #11 hp 176 mp 48 st 0, #12 hp 176 mp 48 st 0 ; exp 18 | 81/81 | match |
| 5 | 12 暴風雪 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>499; #11 hp 500>499; #12 hp 500>499 ; actor mp 99>59 exp 100>103 acted 0>1 | #10 hp 499 mp 48 st 0, #11 hp 499 mp 48 st 0, #12 hp 499 mp 48 st 0 ; exp 3 | 72/81 | match |
| 6 | 12 暴風雪 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 250>249; #11 hp 250>249; #12 hp 250>249 ; actor mp 99>59 exp 100>103 acted 0>1 | #10 hp 249 mp 48 st 0, #11 hp 249 mp 48 st 0, #12 hp 249 mp 48 st 0 ; exp 3 | 61/81 | match |
| 7 | 14 勁力衝擊 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 8 | 14 勁力衝擊 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 9 | 14 勁力衝擊 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 10 | 19 冰雪結凍 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>492; #11 hp 500>492; #12 hp 500>492 ; actor mp 99>19 exp 100>103 acted 0>1 | #10 hp 492 mp 48 st 0, #11 hp 492 mp 48 st 0, #12 hp 492 mp 48 st 0 ; exp 3 | 75/81 | match |
| 11 | 19 冰雪結凍 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>242 st 0>5 persist 0>100; #11 hp 250>242; #12 hp 250>242 ; actor mp 99>19 exp 100>103 acted 0>1 | #10 hp 242 mp 48 st 0, #11 hp 242 mp 48 st 0, #12 hp 242 mp 48 st 0 ; exp 3 | 6/81 | match |
| 12 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>492; #11 hp 500>492; #12 hp 500>492 st 0>8 persist 0>100 ; actor mp 99>19 acted 0>1 | #10 hp 492 mp 48 st 0, #11 hp 492 mp 48 st 0, #12 hp 492 mp 48 st 0 ; exp 0 | 3/81 | fixed (F4, cause not found) |
| 13 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>242; #11 hp 250>242; #12 hp 250>242 ; actor mp 99>19 acted 0>1 | #10 hp 242 mp 48 st 0, #11 hp 242 mp 48 st 0, #12 hp 242 mp 48 st 0 ; exp 0 | 68/81 | fixed (F4, cause not found) |
| 14 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #1 st 0>6 persist 0>100; #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 99>59 st 0>6 exp 100>121 persist 0>100 acted 0>1 | #1 hp 10 mp 99 st 6, #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #10 hp 500 mp 48 st 6, #11 hp 500 mp 48 st 6, #12 hp 500 mp 48 st 6, #13 hp 500 mp 48 st 6, #14 hp 500 mp 48 st 6, #15 hp 500 mp 48 st 6 ; exp 21 | 81/81 | match |
| 15 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #1 st 0>6 persist 0>100; #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 99>59 st 0>6 exp 100>121 persist 0>100 acted 0>1 | #1 hp 10 mp 99 st 6, #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #10 hp 250 mp 48 st 6, #11 hp 250 mp 48 st 6, #12 hp 250 mp 48 st 6, #13 hp 500 mp 48 st 6, #14 hp 500 mp 48 st 6, #15 hp 500 mp 48 st 6 ; exp 21 | 81/81 | match |
| 16 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 59>19 exp 100>120 persist 0>100 acted 0>1 | #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #10 hp 500 mp 48 st 6, #11 hp 500 mp 48 st 6, #12 hp 500 mp 48 st 6, #13 hp 500 mp 48 st 6, #14 hp 500 mp 48 st 6, #15 hp 500 mp 48 st 6 ; exp 20 | 81/81 | match |
| 17 | 29 放電破擊 | shape 3 ring around the caster, side enemies, range 1..9 | #10 hp 500>447; #11 hp 500>447; #12 hp 500>447 ; actor mp 99>59 exp 1100>1118 acted 0>1 | #10 hp 447 mp 48 st 0, #11 hp 447 mp 48 st 0, #12 hp 447 mp 48 st 0 ; exp 18 | 81/81 | match |
| 18 | 29 放電破擊 | shape 3 ring around the caster, side enemies, range 1..9 | #10 hp 250>197; #11 hp 250>197; #12 hp 250>197 ; actor mp 99>59 exp 1100>1118 acted 0>1 | #10 hp 197 mp 48 st 0, #11 hp 197 mp 48 st 0, #12 hp 197 mp 48 st 0 ; exp 18 | 81/81 | match |
| 19 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1100>1116 acted 0>1 | no target change ; exp 16 | 81/81 | match |
| 20 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1100>1116 acted 0>1 | no target change ; exp 16 | 81/81 | match |
| 21 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1100>1114 acted 0>1 | no target change ; exp 14 | 81/81 | match |
| 22 | 39 隕石重落 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>430; #11 hp 500>430; #12 hp 500>430 ; actor mp 99>19 exp 1100>1118 acted 0>1 | #10 hp 430 mp 48 st 0, #11 hp 430 mp 48 st 0, #12 hp 430 mp 48 st 0 ; exp 18 | 81/81 | match |
| 23 | 39 隕石重落 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 250>180; #11 hp 250>180; #12 hp 250>180 ; actor mp 99>19 exp 1100>1118 acted 0>1 | #10 hp 180 mp 48 st 0, #11 hp 180 mp 48 st 0, #12 hp 180 mp 48 st 0 ; exp 18 | 81/81 | match |
| 24 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435 st 0>8 persist 0>100; #11 hp 500>435; #12 hp 500>435 st 0>8 persist 0>100 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 0/81 | match (random: 3 independent d100 state rolls; HP, MP, EXP identical) |
| 25 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 250>185 persist 0>100; #11 hp 250>185; #12 hp 250>185 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 185 mp 48 st 0, #11 hp 185 mp 48 st 0, #12 hp 185 mp 48 st 0 ; exp 18 | 2/81 | match |
| 26 | 54 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 27 | 54 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 28 | 54 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP, F2 charge) |
| 29 | 63 快刀斬亂麻 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP) |
| 30 | 63 快刀斬亂麻 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP) |
| 31 | 63 快刀斬亂麻 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 100>107 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1 MP) |
| 32 | 78 (unnamed) | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>457; #11 hp 500>457; #12 hp 500>457 ; actor mp 99>89 exp 1100>1109 acted 0>1 | #10 hp 457 mp 48 st 0, #11 hp 457 mp 48 st 5, #12 hp 457 mp 48 st 0 ; exp 9 | 10/81 | match |
| 33 | 78 (unnamed) | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>207; #11 hp 250>207; #12 hp 250>207 ; actor mp 99>89 exp 1100>1109 acted 0>1 | #10 hp 207 mp 48 st 0, #11 hp 207 mp 48 st 5, #12 hp 207 mp 48 st 0 ; exp 9 | 7/81 | match |
| 34 | 82 (unnamed) | shape 3 ring around the caster, side both, range 1..15 | no target change ; actor mp 99>-1 exp 100>117 acted 0>1 | no target change ; exp 17 | 81/81 | fixed (F3) |
| 35 | 82 (unnamed) | shape 3 ring around the caster, side both, range 1..15 | no target change ; actor mp 99>-1 exp 100>117 acted 0>1 | no target change ; exp 17 | 81/81 | fixed (F3) |
| 36 | 82 (unnamed) | shape 3 ring around the caster, side both, range 1..15 | no target change ; actor mp 99>-1 exp 100>115 acted 0>1 | no target change ; exp 15 | 81/81 | fixed (F3) |
| 37 | 83 無力化 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>442; #11 hp 500>442; #12 hp 500>442 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 442 mp 48 st 0, #11 hp 442 mp 48 st 0, #12 hp 442 mp 48 st 0 ; exp 18 | 81/81 | match |
| 38 | 83 無力化 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 250>192; #11 hp 250>192; #12 hp 250>192 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 192 mp 48 st 0, #11 hp 192 mp 48 st 0, #12 hp 192 mp 48 st 0 ; exp 18 | 81/81 | match |
| 39 | item 1 薄荷草 | hp 20 mp 0 code 0 (hurt) | no target change ; actor hp 10>30 exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 40 | item 1 薄荷草 | hp 20 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 41 | item 1 薄荷草 | hp 20 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 42 | item 2 解毒草 | hp 0 mp 0 code 2 (hurt) | no target change ; actor exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 43 | item 2 解毒草 | hp 0 mp 0 code 2 (full) | no target change ; actor exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 44 | item 2 解毒草 | hp 0 mp 0 code 2 (dead) | no target change ; actor exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 45 | item 2 解毒草 | hp 0 mp 0 code 2 (st2) | #4 st 2>0 ; actor exp 100>107 acted 0>1 | #4 hp 10 mp 99 st 0 ; exp 7 | 81/81 | match |
| 46 | item 2 解毒草 | hp 0 mp 0 code 2 (st3) | no target change ; actor exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 47 | item 3 妖精之淚 | hp 40 mp 10 code 0 (hurt) | no target change ; actor hp 10>50 mp 10>20 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 48 | item 3 妖精之淚 | hp 40 mp 10 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 49 | item 3 妖精之淚 | hp 40 mp 10 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 50 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (hurt) | no target change ; actor hp 10>64 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 51 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 52 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 53 | item 5 復原藥 | hp 100 mp 0 code 0 (hurt) | no target change ; actor hp 10>64 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 54 | item 5 復原藥 | hp 100 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 55 | item 5 復原藥 | hp 100 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 56 | item 6 治療之花 | hp 10 mp 0 code 0 (hurt) | no target change ; actor hp 10>20 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 57 | item 6 治療之花 | hp 10 mp 0 code 0 (full) | no target change ; actor exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 58 | item 6 治療之花 | hp 10 mp 0 code 0 (dead) | no target change ; actor exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 59 | item 6 治療之花 | hp 10 mp 0 code 0 (st2) | #0 hp 10>20 st 2>0 ; actor exp 1100>1107 acted 0>1 | #0 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 60 | item 6 治療之花 | hp 10 mp 0 code 0 (st3) | #4 hp 10>20 st 3>0 ; actor exp 100>107 acted 0>1 | #4 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 61 | item 6 治療之花 | hp 10 mp 0 code 0 (st4) | #1 hp 10>20 st 4>0 ; actor exp 1100>1107 acted 0>1 | #1 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 62 | item 6 治療之花 | hp 10 mp 0 code 0 (st5) | #4 hp 10>20 st 5>0 ; actor exp 1100>1107 acted 0>1 | #4 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 63 | item 6 治療之花 | hp 10 mp 0 code 0 (st6) | #3 hp 10>20 st 6>0 ; actor exp 100>107 acted 0>1 | #3 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 64 | item 6 治療之花 | hp 10 mp 0 code 0 (st8) | #0 hp 10>20 st 8>0 ; actor exp 1100>1107 acted 0>1 | #0 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 65 | item 7 興奮劑 | hp 20 mp 0 code 1 (hurt) | no target change ; actor hp 10>30 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 66 | item 7 興奮劑 | hp 20 mp 0 code 1 (full) | no target change ; actor exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 67 | item 7 興奮劑 | hp 20 mp 0 code 1 (dead) | #6 hp 0>20 st 1>0 ; actor exp 1100>1107 acted 0>1 | #6 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 68 | item 7 興奮劑 | hp 20 mp 0 code 1 (st2) | #2 hp 10>30 ; actor exp 1100>1107 acted 0>1 | #2 hp 30 mp 99 st 2 ; exp 7 | 81/81 | match |
| 69 | item 7 興奮劑 | hp 20 mp 0 code 1 (st3) | #0 hp 10>27 st 3>0 ; actor exp 100>107 acted 0>1 | #0 hp 27 mp 99 st 0 ; exp 7 | 81/81 | match |
| 70 | item 7 興奮劑 | hp 20 mp 0 code 1 (st4) | #4 hp 10>30 ; actor exp 1100>1107 acted 0>1 | #4 hp 30 mp 99 st 4 ; exp 7 | 81/81 | match |
| 71 | item 7 興奮劑 | hp 20 mp 0 code 1 (st5) | #1 hp 10>30 ; actor exp 1100>1107 acted 0>1 | #1 hp 30 mp 99 st 5 ; exp 7 | 81/81 | match |
| 72 | item 7 興奮劑 | hp 20 mp 0 code 1 (st6) | #5 hp 10>30 ; actor exp 100>107 acted 0>1 | #5 hp 30 mp 99 st 6 ; exp 7 | 81/81 | match |
| 73 | item 7 興奮劑 | hp 20 mp 0 code 1 (st8) | #2 hp 10>30 ; actor exp 1100>1107 acted 0>1 | #2 hp 30 mp 99 st 8 ; exp 7 | 81/81 | match |
| 74 | item 8 伏特加 | hp 100 mp 40 code 1 (hurt) | no target change ; actor hp 10>64 mp 10>50 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 75 | item 8 伏特加 | hp 100 mp 40 code 1 (full) | no target change ; actor exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 76 | item 8 伏特加 | hp 100 mp 40 code 1 (dead) | #6 hp 0>57 st 1>0 ; actor exp 1100>1107 acted 0>1 | #6 hp 57 mp 99 st 0 ; exp 7 | 81/81 | match |
| 77 | item 8 伏特加 | hp 100 mp 40 code 1 (st2) | #4 hp 10>75 ; actor exp 1100>1107 acted 0>1 | #4 hp 75 mp 99 st 2 ; exp 7 | 81/81 | match |
| 78 | item 8 伏特加 | hp 100 mp 40 code 1 (st3) | #3 hp 10>92 ; actor exp 100>107 acted 0>1 | #3 hp 92 mp 99 st 3 ; exp 7 | 81/81 | match |
| 79 | item 8 伏特加 | hp 100 mp 40 code 1 (st4) | #0 hp 10>27 ; actor exp 1100>1107 acted 0>1 | #0 hp 27 mp 99 st 4 ; exp 7 | 81/81 | match |
| 80 | item 8 伏特加 | hp 100 mp 40 code 1 (st5) | #3 hp 10>92 st 5>0 ; actor exp 1100>1107 acted 0>1 | #3 hp 92 mp 99 st 0 ; exp 7 | 81/81 | match |
| 81 | item 8 伏特加 | hp 100 mp 40 code 1 (st6) | #2 hp 10>63 ; actor exp 100>107 acted 0>1 | #2 hp 63 mp 99 st 6 ; exp 7 | 81/81 | match |
| 82 | item 8 伏特加 | hp 100 mp 40 code 1 (st8) | #5 hp 10>64 ; actor exp 1100>1107 acted 0>1 | #5 hp 64 mp 99 st 8 ; exp 7 | 81/81 | match |
| 83 | item 9 白蘭地 | hp 999 mp 80 code 1 (hurt) | no target change ; actor hp 10>64 mp 10>90 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 84 | item 9 白蘭地 | hp 999 mp 80 code 1 (full) | no target change ; actor exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 85 | item 9 白蘭地 | hp 999 mp 80 code 1 (dead) | #6 hp 0>57 st 1>0 ; actor exp 1100>1107 acted 0>1 | #6 hp 57 mp 99 st 0 ; exp 7 | 81/81 | match |
| 86 | item 9 白蘭地 | hp 999 mp 80 code 1 (st2) | #1 hp 10>39 ; actor exp 1100>1107 acted 0>1 | #1 hp 39 mp 99 st 2 ; exp 7 | 81/81 | match |
| 87 | item 9 白蘭地 | hp 999 mp 80 code 1 (st3) | #5 hp 10>64 ; actor exp 100>107 acted 0>1 | #5 hp 64 mp 99 st 3 ; exp 7 | 81/81 | match |
| 88 | item 9 白蘭地 | hp 999 mp 80 code 1 (st4) | #2 hp 10>63 ; actor exp 1100>1107 acted 0>1 | #2 hp 63 mp 99 st 4 ; exp 7 | 81/81 | match |
| 89 | item 9 白蘭地 | hp 999 mp 80 code 1 (st5) | #0 hp 10>27 st 5>0 ; actor exp 1100>1107 acted 0>1 | #0 hp 27 mp 99 st 0 ; exp 7 | 81/81 | match |
| 90 | item 9 白蘭地 | hp 999 mp 80 code 1 (st6) | #4 hp 10>75 ; actor exp 100>107 acted 0>1 | #4 hp 75 mp 99 st 6 ; exp 7 | 81/81 | match |
| 91 | item 9 白蘭地 | hp 999 mp 80 code 1 (st8) | #1 hp 10>39 ; actor exp 1100>1107 acted 0>1 | #1 hp 39 mp 99 st 8 ; exp 7 | 81/81 | match |
| 92 | item 155 蘑菇 | hp 999 mp 0 code 0 (hurt) | no target change ; actor mhp 64>69 hp 10>64 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 93 | item 155 蘑菇 | hp 999 mp 0 code 0 (full) | #3 mhp 92>97 ; actor exp 100>107 acted 0>1 | #3 hp 92 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 94 | item 156 魔法秘笈 | hp 0 mp 999 code 0 (hurt) | no target change ; actor mmp 99>104 mp 10>99 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 95 | item 156 魔法秘笈 | hp 0 mp 999 code 0 (full) | #3 mmp 99>104 mp 104>99 ; actor exp 1100>1107 acted 0>1 | #3 hp 92 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 96 | item 161 魔力恢復劑 | hp 0 mp 30 code 0 (hurt) | no target change ; actor mp 10>40 exp 100>107 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5 value) |
| 97 | item 161 魔力恢復劑 | hp 0 mp 30 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 98 | item 162 楚麻花 | hp 0 mp 100 code 0 (hurt) | no target change ; actor mp 10>99 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5 value) |
| 99 | item 162 楚麻花 | hp 0 mp 100 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 100 | item 163 長壽藥 | hp 999 mp 999 code 1 (hurt) | no target change ; actor hp 10>92 mp 10>99 exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 101 | item 163 長壽藥 | hp 999 mp 999 code 1 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 102 | item 163 長壽藥 | hp 999 mp 999 code 1 (dead) | #6 hp 0>57 st 1>0 ; actor exp 100>107 acted 0>1 | #6 hp 57 mp 99 st 0 ; exp 7 | 81/81 | match |
| 103 | item 163 長壽藥 | hp 999 mp 999 code 1 (st2) | #2 hp 10>63 st 2>0 ; actor exp 1100>1107 acted 0>1 | #2 hp 63 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 104 | item 163 長壽藥 | hp 999 mp 999 code 1 (st3) | #0 hp 10>27 st 3>0 ; actor exp 1100>1107 acted 0>1 | #0 hp 27 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 105 | item 163 長壽藥 | hp 999 mp 999 code 1 (st4) | #4 hp 10>75 st 4>0 ; actor exp 100>107 acted 0>1 | #4 hp 75 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 106 | item 163 長壽藥 | hp 999 mp 999 code 1 (st5) | #1 hp 10>39 st 5>0 ; actor exp 1100>1107 acted 0>1 | #1 hp 39 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 107 | item 163 長壽藥 | hp 999 mp 999 code 1 (st6) | #4 hp 10>75 st 6>0 ; actor exp 1100>1107 acted 0>1 | #4 hp 75 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 108 | item 163 長壽藥 | hp 999 mp 999 code 1 (st8) | #3 hp 10>92 st 8>0 ; actor exp 100>107 acted 0>1 | #3 hp 92 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 109 | item 157 能源果實 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1100>1107 str 92>97 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 110 | item 157 能源果實 | hp 0 mp 0 code 0 (full) | #3 str 92>97 ; actor exp 1100>1107 acted 0>1 | #3 hp 92 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 111 | item 158 守護石 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 100>107 def 27>32 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 112 | item 158 守護石 | hp 0 mp 0 code 0 (full) | #5 def 60>65 ; actor exp 1100>1107 acted 0>1 | #5 hp 64 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 113 | item 159 百科辭典 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1100>1107 wis 75>80 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 114 | item 159 百科辭典 | hp 0 mp 0 code 0 (full) | #0 wis 27>32 ; actor exp 100>107 acted 0>1 | #0 hp 27 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 115 | item 160 護身符 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1100>1107 mgr 52>57 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 116 | item 160 護身符 | hp 0 mp 0 code 0 (full) | #1 mgr 18>23 ; actor exp 1100>1107 acted 0>1 | #1 hp 39 mp 99 st 0 ; exp 7 | 81/81 | fixed (F5) |
| 117 | item 164 (unnamed) | hp 0 mp 0 code 0 (hurt) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 118 | item 164 (unnamed) | hp 0 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 119 | item 164 (unnamed) | hp 0 mp 0 code 0 (dead) | no target change ; actor exp 1100>1107 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 120 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>492; #11 hp 500>492; #12 hp 500>492 ; actor mp 99>19 acted 0>1 | #10 hp 492 mp 48 st 0, #11 hp 492 mp 48 st 0, #12 hp 492 mp 48 st 0 ; exp 0 | 52/81 | fixed (F4, cause not found) |
| 121 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>492; #11 hp 500>492; #12 hp 500>492 ; actor mp 99>19 acted 0>1 lv 2>20 | #10 hp 492 mp 48 st 0, #11 hp 492 mp 48 st 0, #12 hp 492 mp 48 st 0 ; exp 0 | 55/81 | fixed (F4, cause not found) |
| 122 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 40>32; #11 hp 40>32; #12 hp 40>32 ; actor mp 99>19 acted 0>1 | #10 hp 32 mp 48 st 0, #11 hp 32 mp 48 st 0, #12 hp 32 mp 48 st 0 ; exp 0 | 61/81 | fixed (F4, cause not found) |
| 123 | 19 冰雪結凍 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>492; #11 hp 500>492; #12 hp 500>492 ; actor mp 99>19 exp 100>103 acted 0>1 | #10 hp 492 mp 48 st 0, #11 hp 492 mp 48 st 0, #12 hp 492 mp 48 st 0 ; exp 3 | 62/81 | match |
| 124 | 26 雷光電擊 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>242; #11 hp 250>242; #12 hp 250>242 ; actor mp 99>19 acted 0>1 | #10 hp 242 mp 48 st 0, #11 hp 242 mp 48 st 0, #12 hp 242 mp 48 st 0 ; exp 0 | 54/81 | fixed (F4, cause not found) |
| 125 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435; #11 hp 500>435; #12 hp 500>435 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 12/81 | match |
| 126 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435; #11 hp 500>435; #12 hp 500>435 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 12/81 | match |
| 127 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435 st 0>2 persist 0>100; #11 hp 500>435; #12 hp 500>435 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 1/81 | match |
| 128 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435; #11 hp 500>435; #12 hp 500>435 persist 0>100 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 5/81 | match |
| 129 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435 persist 0>100; #11 hp 500>435; #12 hp 500>435 persist 0>100 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 3/81 | match |
| 130 | 53 星雨攻擊 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>435 persist 0>100; #11 hp 500>435 persist 0>100; #12 hp 500>435 ; actor mp 99>49 exp 1100>1118 acted 0>1 | #10 hp 435 mp 48 st 0, #11 hp 435 mp 48 st 0, #12 hp 435 mp 48 st 0 ; exp 18 | 1/81 | match |

### 3.2 FS1 (121 steps: 40 spell steps, 81 item steps)

| step | id / name | shape / effect | original | port | offsets | verdict |
|---|---|---|---|---|---|---|
| 1 | 4 (unnamed) | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 500>427; #11 hp 500>427; #12 hp 500>427 ; actor mp 99>59 exp 1300>1306 acted 0>1 | #10 hp 427 mp 19 st 0, #11 hp 427 mp 19 st 0, #12 hp 427 mp 19 st 0 ; exp 6 | 81/81 | match |
| 2 | 4 (unnamed) | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 250>177; #11 hp 250>177; #12 hp 250>177 ; actor mp 99>59 exp 1300>1306 acted 0>1 | #10 hp 177 mp 19 st 0, #11 hp 177 mp 19 st 0, #12 hp 177 mp 19 st 0 ; exp 6 | 81/81 | match |
| 3 | 9 鳳凰 | shape 3 ring around the caster, side enemies, range 1..9 | #10 hp 500>451; #11 hp 500>451; #12 hp 500>451 ; actor mp 99>19 exp 1300>1303 acted 0>1 | #10 hp 451 mp 19 st 0, #11 hp 451 mp 19 st 0, #12 hp 451 mp 19 st 0 ; exp 3 | 81/81 | match |
| 4 | 9 鳳凰 | shape 3 ring around the caster, side enemies, range 1..9 | #10 hp 250>201; #11 hp 250>201; #12 hp 250>201 ; actor mp 99>19 exp 1300>1303 acted 0>1 | #10 hp 201 mp 19 st 0, #11 hp 201 mp 19 st 0, #12 hp 201 mp 19 st 0 ; exp 3 | 81/81 | match |
| 5 | 12 暴風雪 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 500>461; #11 hp 500>461; #12 hp 500>461 st 0>5 persist 0>100 ; actor mp 99>59 exp 1300>1303 acted 0>1 | #10 hp 461 mp 19 st 0, #11 hp 461 mp 19 st 5, #12 hp 461 mp 19 st 0 ; exp 3 | 13/81 | match |
| 6 | 12 暴風雪 | shape 3 ring around the caster, side enemies, range 1..6 | #10 hp 250>211; #11 hp 250>211 st 0>5 persist 0>100; #12 hp 250>211 st 0>5 persist 0>100 ; actor mp 99>59 exp 1300>1303 acted 0>1 | #10 hp 211 mp 19 st 0, #11 hp 211 mp 19 st 5, #12 hp 211 mp 19 st 0 ; exp 3 | 5/81 | match |
| 7 | 19 美人魚 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>417; #11 hp 500>417; #12 hp 500>417 ; actor mp 99>19 acted 0>1 | #10 hp 417 mp 19 st 0, #11 hp 417 mp 19 st 0, #12 hp 417 mp 19 st 0 ; exp 0 | 81/81 | fixed (F4, cause not found) |
| 8 | 19 美人魚 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>167; #11 hp 250>167; #12 hp 250>167 ; actor mp 99>19 acted 0>1 | #10 hp 167 mp 19 st 0, #11 hp 167 mp 19 st 0, #12 hp 167 mp 19 st 0 ; exp 0 | 81/81 | fixed (F4, cause not found) |
| 9 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #1 st 0>6 persist 0>100; #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #7 st 0>6 persist 0>100; #8 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 99>59 st 0>6 exp 1300>1323 persist 0>100 acted 0>1 | #1 hp 10 mp 99 st 6, #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #7 hp 10 mp 99 st 6, #8 hp 10 mp 99 st 6, #10 hp 500 mp 19 st 6, #11 hp 500 mp 19 st 6, #12 hp 500 mp 19 st 6, #13 hp 500 mp 19 st 6, #14 hp 500 mp 19 st 6, #15 hp 500 mp 19 st 6 ; exp 23 | 81/81 | match |
| 10 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #1 st 0>6 persist 0>100; #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #7 st 0>6 persist 0>100; #8 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 99>59 st 0>6 exp 1300>1323 persist 0>100 acted 0>1 | #1 hp 10 mp 99 st 6, #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #7 hp 10 mp 99 st 6, #8 hp 10 mp 99 st 6, #10 hp 250 mp 19 st 6, #11 hp 250 mp 19 st 6, #12 hp 250 mp 19 st 6, #13 hp 500 mp 19 st 6, #14 hp 500 mp 19 st 6, #15 hp 500 mp 19 st 6 ; exp 23 | 81/81 | match |
| 11 | 28 靜寂 | shape 4 whole map, side both, range 0..0 | #1 st 0>6 persist 0>100; #2 st 0>6 persist 0>100; #3 st 0>6 persist 0>100; #4 st 0>6 persist 0>100; #5 st 0>6 persist 0>100; #6 st 0>6 persist 0>100; #7 st 0>6 persist 0>100; #10 st 0>6 persist 0>100; #11 st 0>6 persist 0>100; #12 st 0>6 persist 0>100; #13 st 0>6 persist 0>100; #14 st 0>6 persist 0>100; #15 st 0>6 persist 0>100 ; actor mp 99>59 st 0>6 exp 1300>1322 persist 0>100 acted 0>1 | #1 hp 10 mp 99 st 6, #2 hp 10 mp 99 st 6, #3 hp 10 mp 99 st 6, #4 hp 10 mp 99 st 6, #5 hp 10 mp 99 st 6, #6 hp 10 mp 99 st 6, #7 hp 10 mp 99 st 6, #10 hp 500 mp 19 st 6, #11 hp 500 mp 19 st 6, #12 hp 500 mp 19 st 6, #13 hp 500 mp 19 st 6, #14 hp 500 mp 19 st 6, #15 hp 500 mp 19 st 6 ; exp 22 | 81/81 | match |
| 12 | 29 守護天使．梅喜雅 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>411; #11 hp 500>411; #12 hp 500>411 ; actor mp 99>19 exp 1300>1309 acted 0>1 | #10 hp 411 mp 19 st 0, #11 hp 411 mp 19 st 0, #12 hp 411 mp 19 st 0 ; exp 9 | 81/81 | match |
| 13 | 29 守護天使．梅喜雅 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>161; #11 hp 250>161; #12 hp 250>161 ; actor mp 99>19 exp 1300>1309 acted 0>1 | #10 hp 161 mp 19 st 0, #11 hp 161 mp 19 st 0, #12 hp 161 mp 19 st 0 ; exp 9 | 81/81 | match |
| 14 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1300>1315 acted 0>1 | no target change ; exp 15 | 81/81 | match |
| 15 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1300>1315 acted 0>1 | no target change ; exp 15 | 81/81 | match |
| 16 | 31 號令 | shape 3 ring around the caster, side both, range 1..6 | no target change ; actor mp 99>95 exp 1300>1313 acted 0>1 | no target change ; exp 13 | 81/81 | match |
| 17 | 35 地震 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>426; #11 hp 500>426; #12 hp 500>426 ; actor mp 99>19 exp 1300>1306 acted 0>1 | #10 hp 426 mp 19 st 0, #11 hp 426 mp 19 st 0, #12 hp 426 mp 19 st 0 ; exp 6 | 81/81 | match |
| 18 | 35 地震 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>176; #11 hp 250>176; #12 hp 250>176 ; actor mp 99>19 exp 1300>1306 acted 0>1 | #10 hp 176 mp 19 st 0, #11 hp 176 mp 19 st 0, #12 hp 176 mp 19 st 0 ; exp 6 | 81/81 | match |
| 19 | 38 暴走駝鳥 | shape 5 along the facing axis, side enemies, range 1..9 | #10 hp 500>421; #12 hp 500>421 ; actor mp 99>59 exp 1300>1304 acted 0>1 | #10 hp 421 mp 19 st 0, #12 hp 421 mp 19 st 0 ; exp 4 | 81/81 | match |
| 20 | 38 暴走駝鳥 | shape 5 along the facing axis, side enemies, range 1..9 | #10 hp 250>171 ; actor mp 99>59 exp 1300>1302 acted 0>1 | #10 hp 171 mp 19 st 0 ; exp 2 | 81/81 | match |
| 21 | 47 守護天使．繪黎亞 | shape 4 whole map, side friends, range 0..0 | #1 hp 10>102; #2 hp 10>94; #3 hp 10>82; #4 hp 10>83; #5 hp 10>63; #6 hp 10>72; #7 hp 10>76; #8 hp 10>64 ; actor hp 10>86 mp 99>19 acted 0>1 | #1 hp 102 mp 99 st 0, #2 hp 94 mp 99 st 0, #3 hp 82 mp 99 st 0, #4 hp 83 mp 99 st 0, #5 hp 63 mp 99 st 0, #6 hp 72 mp 99 st 0, #7 hp 76 mp 99 st 0, #8 hp 64 mp 99 st 0 ; exp 0 | 81/81 | fixed (F4, cause not found) |
| 22 | 47 守護天使．繪黎亞 | shape 4 whole map, side friends, range 0..0 | #1 hp 10>102; #2 hp 10>94; #3 hp 10>82; #4 hp 10>83; #5 hp 10>63; #6 hp 10>72; #7 hp 10>76; #8 hp 10>64 ; actor hp 10>86 mp 99>19 acted 0>1 | #1 hp 102 mp 99 st 0, #2 hp 94 mp 99 st 0, #3 hp 82 mp 99 st 0, #4 hp 83 mp 99 st 0, #5 hp 63 mp 99 st 0, #6 hp 72 mp 99 st 0, #7 hp 76 mp 99 st 0, #8 hp 64 mp 99 st 0 ; exp 0 | 81/81 | fixed (F4, cause not found) |
| 23 | 47 守護天使．繪黎亞 | shape 4 whole map, side friends, range 0..0 | #1 hp 10>102; #2 hp 10>94; #3 hp 10>82; #4 hp 10>83; #5 hp 10>63; #6 hp 10>72; #7 hp 10>76 ; actor hp 10>86 mp 99>19 acted 0>1 | #1 hp 102 mp 99 st 0, #2 hp 94 mp 99 st 0, #3 hp 82 mp 99 st 0, #4 hp 83 mp 99 st 0, #5 hp 63 mp 99 st 0, #6 hp 72 mp 99 st 0, #7 hp 76 mp 99 st 0 ; exp 0 | 81/81 | fixed (F4, cause not found) |
| 24 | 58 月光 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 500>417; #11 hp 500>417; #12 hp 500>417 ; actor mp 99>19 exp 1300>1306 acted 0>1 | #10 hp 417 mp 19 st 0, #11 hp 417 mp 19 st 0, #12 hp 417 mp 19 st 0 ; exp 6 | 81/81 | match |
| 25 | 58 月光 | shape 3 ring around the caster, side enemies, range 1..8 | #10 hp 250>167; #11 hp 250>167; #12 hp 250>167 ; actor mp 99>19 exp 1300>1306 acted 0>1 | #10 hp 167 mp 19 st 0, #11 hp 167 mp 19 st 0, #12 hp 167 mp 19 st 0 ; exp 6 | 81/81 | match |
| 26 | 61 猛打 | shape 5 along the facing axis, side both, range 1..9 | #4 hp 10>0 st 0>1; #10 hp 500>442; #11 hp 500>442; #12 hp 500>442 ; actor mp 99>59 exp 1300>1310 acted 0>1 | #4 hp 0 mp 99 st 1, #10 hp 442 mp 19 st 0, #11 hp 442 mp 19 st 0, #12 hp 442 mp 19 st 0 ; exp 10 | 81/81 | fixed (F1) |
| 27 | 61 猛打 | shape 5 along the facing axis, side both, range 1..9 | #4 hp 10>0 st 0>1; #10 hp 250>192; #12 hp 250>192 ; actor mp 99>59 exp 1300>1309 acted 0>1 | #4 hp 0 mp 99 st 1, #10 hp 192 mp 19 st 0, #12 hp 192 mp 19 st 0 ; exp 9 | 81/81 | fixed (F1) |
| 28 | 61 猛打 | shape 5 along the facing axis, side both, range 1..9 | #4 hp 10>0 st 0>1; #10 hp 500>442; #11 hp 500>442 ; actor mp 99>59 exp 1300>1309 acted 0>1 | #4 hp 0 mp 99 st 1, #10 hp 442 mp 19 st 0, #11 hp 442 mp 19 st 0 ; exp 9 | 81/81 | fixed (F1) |
| 29 | 63 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 1300>1307 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1) |
| 30 | 63 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 1300>1307 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1) |
| 31 | 63 滅神亂舞 | shape 3 ring around the caster, side friends, range 0..0 | no target change ; actor mp 99>59 exp 1300>1307 charged 0>1 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F1) |
| 32 | 64 犧牲 | shape 4 whole map, side friends, range 0..0 | no-target popup | refused ; exp 0 | 0/0 | match |
| 33 | 64 犧牲 | shape 4 whole map, side friends, range 0..0 | no-target popup | refused ; exp 0 | 0/0 | match |
| 34 | 64 犧牲 | shape 4 whole map, side friends, range 0..0 | #8 hp 0>24 st 1>0 ; actor hp 10>0 mp 99>79 st 0>1 exp 1300>1307 acted 0>1 | #8 hp 24 mp 99 st 0 ; exp 7 | 81/81 | match |
| 35 | 65 逢迎 | shape 3 ring around the caster, side enemies, range 1..4 | #10 hp 500>449; #11 hp 500>449; #12 hp 500>449 ; actor mp 99>59 exp 1300>1303 acted 0>1 | #10 hp 449 mp 19 st 0, #11 hp 449 mp 19 st 0, #12 hp 449 mp 19 st 0 ; exp 3 | 81/81 | fixed (F1) |
| 36 | 65 逢迎 | shape 3 ring around the caster, side enemies, range 1..4 | #10 hp 250>199; #11 hp 250>199; #12 hp 250>199 ; actor mp 99>59 exp 1300>1303 acted 0>1 | #10 hp 199 mp 19 st 0, #11 hp 199 mp 19 st 0, #12 hp 199 mp 19 st 0 ; exp 3 | 81/81 | fixed (F1) |
| 37 | 66 (unnamed) | shape 4 whole map, side enemies, range 0..0 | #10 hp 500>461; #11 hp 500>461; #12 hp 500>461; #13 hp 500>461; #14 hp 500>461; #15 hp 500>461 ; actor exp 1300>1306 acted 0>1 | #10 hp 461 mp 19 st 0, #11 hp 461 mp 19 st 0, #12 hp 461 mp 19 st 0, #13 hp 461 mp 19 st 0, #14 hp 461 mp 19 st 0, #15 hp 461 mp 19 st 0 ; exp 6 | 81/81 | match |
| 38 | 66 (unnamed) | shape 4 whole map, side enemies, range 0..0 | #10 hp 250>211; #11 hp 250>211; #12 hp 250>211; #13 hp 500>461; #14 hp 500>461; #15 hp 500>461 ; actor exp 1300>1306 acted 0>1 | #10 hp 211 mp 19 st 0, #11 hp 211 mp 19 st 0, #12 hp 211 mp 19 st 0, #13 hp 461 mp 19 st 0, #14 hp 461 mp 19 st 0, #15 hp 461 mp 19 st 0 ; exp 6 | 81/81 | match |
| 39 | 89 (unnamed) | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 500>411 st 0>8 persist 0>100; #11 hp 500>411 st 0>8 persist 0>100; #12 hp 500>411 st 0>8 persist 0>100 ; actor mp 99>39 exp 1300>1309 acted 0>1 | #10 hp 411 mp 19 st 8, #11 hp 411 mp 19 st 8, #12 hp 411 mp 19 st 8 ; exp 9 | 18/81 | match |
| 40 | 89 (unnamed) | shape 3 ring around the caster, side enemies, range 1..3 | #10 hp 250>161; #11 hp 250>161 st 0>8 persist 0>100; #12 hp 250>161 ; actor mp 99>39 exp 1300>1309 acted 0>1 | #10 hp 161 mp 19 st 0, #11 hp 161 mp 19 st 8, #12 hp 161 mp 19 st 0 ; exp 9 | 13/81 | match |
| 41 | item 1 藥草 | hp 20 mp 0 code 0 (hurt) | no target change ; actor hp 10>30 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 42 | item 1 藥草 | hp 20 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 43 | item 1 藥草 | hp 20 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 44 | item 2 解毒 | hp 0 mp 0 code 2 (hurt) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 45 | item 2 解毒 | hp 0 mp 0 code 2 (full) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 46 | item 2 解毒 | hp 0 mp 0 code 2 (dead) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 47 | item 2 解毒 | hp 0 mp 0 code 2 (st2) | #4 st 2>0 ; actor exp 1300>1307 acted 0>1 | #4 hp 10 mp 99 st 0 ; exp 7 | 81/81 | match |
| 48 | item 2 解毒 | hp 0 mp 0 code 2 (st3) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 49 | item 3 妖精的眼淚 | hp 40 mp 10 code 0 (hurt) | no target change ; actor hp 10>50 mp 10>20 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 50 | item 3 妖精的眼淚 | hp 40 mp 10 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 51 | item 3 妖精的眼淚 | hp 40 mp 10 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 52 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (hurt) | no target change ; actor hp 10>70 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 53 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 54 | item 4 南瓜的種子 | hp 60 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 55 | item 5 復原藥 | hp 100 mp 0 code 0 (hurt) | no target change ; actor hp 10>63 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 56 | item 5 復原藥 | hp 100 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 57 | item 5 復原藥 | hp 100 mp 0 code 0 (dummy) | refused by the original | refused ; exp 0 | 0/0 | fixed (F6) |
| 58 | item 6 治療之花 | hp 10 mp 0 code 0 (hurt) | no target change ; actor hp 10>20 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 59 | item 6 治療之花 | hp 10 mp 0 code 0 (full) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 60 | item 6 治療之花 | hp 10 mp 0 code 0 (dead) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 61 | item 6 治療之花 | hp 10 mp 0 code 0 (st2) | #5 hp 10>20 st 2>0 ; actor exp 1300>1307 acted 0>1 | #5 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 62 | item 6 治療之花 | hp 10 mp 0 code 0 (st3) | #0 hp 10>20 st 3>0 ; actor exp 1300>1307 acted 0>1 | #0 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 63 | item 6 治療之花 | hp 10 mp 0 code 0 (st4) | #3 hp 10>20 st 4>0 ; actor exp 1300>1307 acted 0>1 | #3 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 64 | item 6 治療之花 | hp 10 mp 0 code 0 (st5) | #6 hp 10>20 st 5>0 ; actor exp 1300>1307 acted 0>1 | #6 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 65 | item 6 治療之花 | hp 10 mp 0 code 0 (st6) | #3 hp 10>20 st 6>0 ; actor exp 1300>1307 acted 0>1 | #3 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 66 | item 6 治療之花 | hp 10 mp 0 code 0 (st8) | #6 hp 10>20 st 8>0 ; actor exp 1300>1307 acted 0>1 | #6 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 67 | item 7 興奮劑 | hp 20 mp 0 code 1 (hurt) | no target change ; actor hp 10>30 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 68 | item 7 興奮劑 | hp 20 mp 0 code 1 (full) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 69 | item 7 興奮劑 | hp 20 mp 0 code 1 (dead) | #8 hp 0>20 st 1>0 ; actor exp 1300>1307 acted 0>1 | #8 hp 20 mp 99 st 0 ; exp 7 | 81/81 | match |
| 70 | item 7 興奮劑 | hp 20 mp 0 code 1 (st2) | #4 hp 10>30 ; actor exp 1300>1307 acted 0>1 | #4 hp 30 mp 99 st 2 ; exp 7 | 81/81 | match |
| 71 | item 7 興奮劑 | hp 20 mp 0 code 1 (st3) | #7 hp 10>30 st 3>0 ; actor exp 1300>1307 acted 0>1 | #7 hp 30 mp 99 st 0 ; exp 7 | 81/81 | match |
| 72 | item 7 興奮劑 | hp 20 mp 0 code 1 (st4) | #2 hp 10>30 ; actor exp 1300>1307 acted 0>1 | #2 hp 30 mp 99 st 4 ; exp 7 | 81/81 | match |
| 73 | item 7 興奮劑 | hp 20 mp 0 code 1 (st5) | #6 hp 10>30 ; actor exp 1300>1307 acted 0>1 | #6 hp 30 mp 99 st 5 ; exp 7 | 81/81 | match |
| 74 | item 7 興奮劑 | hp 20 mp 0 code 1 (st6) | #1 hp 10>30 ; actor exp 1300>1307 acted 0>1 | #1 hp 30 mp 99 st 6 ; exp 7 | 81/81 | match |
| 75 | item 7 興奮劑 | hp 20 mp 0 code 1 (st8) | #4 hp 10>30 ; actor exp 1300>1307 acted 0>1 | #4 hp 30 mp 99 st 8 ; exp 7 | 81/81 | match |
| 76 | item 8 白蘭地 | hp 50 mp 0 code 1 (hurt) | no target change ; actor hp 10>60 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 77 | item 8 白蘭地 | hp 50 mp 0 code 1 (full) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 78 | item 8 白蘭地 | hp 50 mp 0 code 1 (dead) | #8 hp 0>50 st 1>0 ; actor exp 1300>1307 acted 0>1 | #8 hp 50 mp 99 st 0 ; exp 7 | 81/81 | match |
| 79 | item 8 白蘭地 | hp 50 mp 0 code 1 (st2) | #2 hp 10>60 ; actor exp 1300>1307 acted 0>1 | #2 hp 60 mp 99 st 2 ; exp 7 | 81/81 | match |
| 80 | item 8 白蘭地 | hp 50 mp 0 code 1 (st3) | #5 hp 10>60 ; actor exp 1300>1307 acted 0>1 | #5 hp 60 mp 99 st 3 ; exp 7 | 81/81 | match |
| 81 | item 8 白蘭地 | hp 50 mp 0 code 1 (st4) | #2 hp 10>60 ; actor exp 1300>1307 acted 0>1 | #2 hp 60 mp 99 st 4 ; exp 7 | 81/81 | match |
| 82 | item 8 白蘭地 | hp 50 mp 0 code 1 (st5) | #5 hp 10>60 st 5>0 ; actor exp 1300>1307 acted 0>1 | #5 hp 60 mp 99 st 0 ; exp 7 | 81/81 | match |
| 83 | item 8 白蘭地 | hp 50 mp 0 code 1 (st6) | #0 hp 10>60 ; actor exp 1300>1307 acted 0>1 | #0 hp 60 mp 99 st 6 ; exp 7 | 81/81 | match |
| 84 | item 8 白蘭地 | hp 50 mp 0 code 1 (st8) | #3 hp 10>60 ; actor exp 1300>1307 acted 0>1 | #3 hp 60 mp 99 st 8 ; exp 7 | 81/81 | match |
| 85 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (hurt) | no target change ; actor hp 10>102 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 86 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (full) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 87 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (dead) | #8 hp 0>64 st 1>0 ; actor exp 1300>1307 acted 0>1 | #8 hp 64 mp 99 st 0 ; exp 7 | 81/81 | match |
| 88 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st2) | #1 hp 10>102 ; actor exp 1300>1307 acted 0>1 | #1 hp 102 mp 99 st 2 ; exp 7 | 81/81 | match |
| 89 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st3) | #5 hp 10>63 ; actor exp 1300>1307 acted 0>1 | #5 hp 63 mp 99 st 3 ; exp 7 | 81/81 | match |
| 90 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st4) | #0 hp 10>86 ; actor exp 1300>1307 acted 0>1 | #0 hp 86 mp 99 st 4 ; exp 7 | 81/81 | match |
| 91 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st5) | #3 hp 10>82 st 5>0 ; actor exp 1300>1307 acted 0>1 | #3 hp 82 mp 99 st 0 ; exp 7 | 81/81 | match |
| 92 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st6) | #6 hp 10>72 ; actor exp 1300>1307 acted 0>1 | #6 hp 72 mp 99 st 6 ; exp 7 | 81/81 | match |
| 93 | item 9 銘酒『火神的讚美』 | hp 999 mp 0 code 1 (st8) | #3 hp 10>82 ; actor exp 1300>1307 acted 0>1 | #3 hp 82 mp 99 st 8 ; exp 7 | 81/81 | match |
| 94 | item 175 蘑菇 | hp 5 mp 0 code 0 (hurt) | no target change ; actor mhp 82>87 hp 10>15 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 95 | item 175 蘑菇 | hp 5 mp 0 code 0 (full) | #1 mhp 102>107 ; actor exp 1300>1307 acted 0>1 | #1 hp 102 mp 99 st 0 ; exp 7 | 81/81 | match |
| 96 | item 176 魔導書 | hp 0 mp 5 code 0 (hurt) | no target change ; actor mmp 99>104 mp 10>15 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 97 | item 176 魔導書 | hp 0 mp 5 code 0 (full) | #0 mmp 99>104 ; actor exp 1300>1307 acted 0>1 | #0 hp 86 mp 99 st 0 ; exp 7 | 81/81 | match |
| 98 | item 177 力量之果實 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1300>1307 str 78>83 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 99 | item 177 力量之果實 | hp 0 mp 0 code 0 (full) | #7 str 74>79 ; actor exp 1300>1307 acted 0>1 | #7 hp 76 mp 99 st 0 ; exp 7 | 81/81 | match |
| 100 | item 178 守護石 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1300>1307 def 52>57 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 101 | item 178 守護石 | hp 0 mp 0 code 0 (full) | #6 def 53>58 ; actor exp 1300>1307 acted 0>1 | #6 hp 72 mp 99 st 0 ; exp 7 | 81/81 | match |
| 102 | item 179 百科辭典 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1300>1307 wis 83>88 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 103 | item 179 百科辭典 | hp 0 mp 0 code 0 (full) | #4 wis 96>101 ; actor exp 1300>1307 acted 0>1 | #4 hp 83 mp 99 st 0 ; exp 7 | 81/81 | match |
| 104 | item 180 護身符 | hp 0 mp 0 code 0 (hurt) | no target change ; actor exp 1300>1307 mgr 76>81 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5) |
| 105 | item 180 護身符 | hp 0 mp 0 code 0 (full) | #4 mgr 70>75 ; actor exp 1300>1307 acted 0>1 | #4 hp 83 mp 99 st 0 ; exp 7 | 81/81 | match |
| 106 | item 181 魔力恢復劑 | hp 0 mp 30 code 0 (hurt) | no target change ; actor mp 10>40 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5 value) |
| 107 | item 181 魔力恢復劑 | hp 0 mp 30 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 108 | item 182 楚麻花 | hp 0 mp 100 code 0 (hurt) | no target change ; actor mp 10>99 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | fixed (F5 value) |
| 109 | item 182 楚麻花 | hp 0 mp 100 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 110 | item 183 長壽藥 | hp 999 mp 999 code 1 (hurt) | no target change ; actor hp 10>82 mp 10>99 exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |
| 111 | item 183 長壽藥 | hp 999 mp 999 code 1 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 112 | item 183 長壽藥 | hp 999 mp 999 code 1 (dead) | #8 hp 0>64 st 1>0 ; actor exp 1300>1307 acted 0>1 | #8 hp 64 mp 99 st 0 ; exp 7 | 81/81 | match |
| 113 | item 183 長壽藥 | hp 999 mp 999 code 1 (st2) | #7 hp 10>76 st 2>0 ; actor exp 1300>1307 acted 0>1 | #7 hp 76 mp 99 st 0 ; exp 7 | 81/81 | match |
| 114 | item 183 長壽藥 | hp 999 mp 999 code 1 (st3) | #2 hp 10>94 st 3>0 ; actor exp 1300>1307 acted 0>1 | #2 hp 94 mp 99 st 0 ; exp 7 | 81/81 | match |
| 115 | item 183 長壽藥 | hp 999 mp 999 code 1 (st4) | #6 hp 10>72 st 4>0 ; actor exp 1300>1307 acted 0>1 | #6 hp 72 mp 99 st 0 ; exp 7 | 81/81 | match |
| 116 | item 183 長壽藥 | hp 999 mp 999 code 1 (st5) | #1 hp 10>102 st 5>0 ; actor exp 1300>1307 acted 0>1 | #1 hp 102 mp 99 st 0 ; exp 7 | 81/81 | match |
| 117 | item 183 長壽藥 | hp 999 mp 999 code 1 (st6) | #5 hp 10>63 st 6>0 ; actor exp 1300>1307 acted 0>1 | #5 hp 63 mp 99 st 0 ; exp 7 | 81/81 | match |
| 118 | item 183 長壽藥 | hp 999 mp 999 code 1 (st8) | #0 hp 10>86 st 8>0 ; actor exp 1300>1307 acted 0>1 | #0 hp 86 mp 99 st 0 ; exp 7 | 81/81 | match |
| 119 | item 184 預備 | hp 0 mp 0 code 0 (hurt) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 120 | item 184 預備 | hp 0 mp 0 code 0 (full) | no target change ; actor acted 0>1 | no target change ; exp 0 | 81/81 | match |
| 121 | item 184 預備 | hp 0 mp 0 code 0 (dead) | no target change ; actor exp 1300>1307 acted 0>1 | no target change ; exp 7 | 81/81 | match |

Statistical check (the status rolls): FS2 spell 53's state ladder (one `d100` per target picks sleep / silence / poison / paralysis / charm / frozen / petrify) was
cast 8 times on 3 targets each; every cast matches in HP, MP and EXP, and the 7 other casts reproduce the states with at least one replay offset; step c53-a
shows paralysis on two of three dummies, a joint outcome (about 1 % per offset) that 81 offsets do not necessarily contain, so it is judged by its parts.

## 4. Port divergences found and fixed (F1-F6)

| # | difference | exe / original | fix |
|---|---|---|---|
| F1 | **skills (negative cost) were free**: the port paid MP only for `cost > 0`; the original pays `abs(cost)` (FS2 14 / 54 / 63 and FS1 61 / 63 / 65 at -40: MP 99 -> 59; the popup and the AI already used the absolute value) | observed in 14 steps | battle.c (live action and test replay) |
| F2 | **FS2 14 / 54 / 63 are all the charge skills** (`target.+0x64 := 1`, message 0x15f90); the port charged only id 63 (FS1's) | FS2 0x40659c (jump table 0x407b61 index 7: ids 14 54 63) | rules.c `resolve_magic_one` |
| F3 | **FS2 82** (cost 100, range 1-15, both sides): the original changes nothing but the message (9 units, EXP 7+3+1x7 = 17); the port ran the damage tail and **killed the party** | FS2 0x406953 (index 28) | rules.c: message only |
| F4 | **(retracted) "no EXP for FS1 19 / 47, FS2 26"** was a harness artefact: the summon animation (MERMAID / ELICIA / T_DRAGON, 10+ s) outlasts the driver's `settle` window, so the EXP of the result phase was read before it was paid. Re-run in the original with the animation waited out (`v15drive.py --memdump`, FS2 spell 26): the dragon animation, then the 獲得 3點的經驗值 bar, i.e. the normal EXP rule (screenshot evidence, not committed) | observed | the per-id hack `action_earns_exp` is removed; every spell earns EXP by `exp_for_results` |
| F5 | **item rules** (FS1 0x404502.. / FS2 0x4049e3..): (a) the dead / object check has no exemption for the special items: 6 on a dead unit is a miss (the port cured it); (b) the heal happens **before** the special cases, so +5 max HP / MP / stat items heal HP first (175: HP +5; 155: HP to the old maximum) and a cure keeps the heal; (c) **FS2's special ids are 155-160 (+5 max HP, max MP, STR, DEF, WIS, MGR) and 163 (state := 0)**, FS1's 175-180 and 183 - the port knew only FS1's, so FS2 155 / 156 / 157-160 were plain heals and 163 cured only the dead; (d) an MP-only potion reports `-heal` as a plain number (the port reported "MP up", shown as `!`); (e) a state code that does not match overrides the heal value with miss; (f) no "HP 0 -> 1" guard | the table below | rules.c `item_case`, `resolve_item_one` |
| F6 | **item targets**: the original accepts only units that are not hostile to the user (itself, friends, a dead friend) within the item's range 0..1; an enemy on the next tile is refused (target mode stays). The port highlighted every unit within 1 | observed (4 + 4 steps), range map flags 2 (friend) only | battle.c `item_target_ok` (target mode and test replay) |

Exe item cases (byte tables on `id - 6`, FS1 0x40735d / FS2 0x407ac3, 11 jump targets): `6` any state -> well else miss (state cleared either way); `7` states 1 / 3;
`8 9` states 1 / 5; `+5` cases cap at 999 and report 0x15f98 / 99 / 91 / 92 / 93 / 94; FS1 `183` / FS2 `163` state := 0; every other id uses `+0x34`.
Both games read identically (same code, other addresses).

## 5. Other bugs found on the way (fixed)

- **G1 battle item list** (FS2 0x41fa1a, FS1 0x418789): the original lists the ITEM ids 1.. in **id order** with a count > 0 (the first inventory slot holding the id)
  and, in FS2, `ITEM+0x30 != 0`; FS1 has no such filter and so also lists equipment in the pack (not used up: 0x436b89 consumes only `cat >= 3`). The port went
  over the inventory slots in slot order and filtered `cat >= 3` (FS2 164, `cat 3` but no animation, was listed). battle.c popup builder.
- **G2 spell side filter**: side 0 needs `hostile(caster, unit)`, side 1 needs `!hostile` (the caster and mode-1 units count as not hostile), side 2 everyone (FS2
  0x401f1e..0x401f51). The port's `units_same_side` ignored the mode-1 rule, so enemy spells could hit mode-1 units and friend spells missed them. rules.c.
- **G3 STR buff cap**: FS2 spell 3 caps the new buff at `str / 4` (`sar eax, 2`, 0x404e63); DEF / MGR / AGR (and every FS1 buff) cap at `stat / 2`. The port used `/ 2`
  for all (found by reading the exe, the original steps stay below the cap). rules.c.
- **G4 no-target spells in the test replay** now print `SEQ n refused no target` like the original's greyed popup (the real UI already did that).
- **G5 tools**: `v3lib.Orig.restore` refilled HP / MP from the *old* maximum (after a +5 max item the unit started the next step with HP above its maximum), and
  silent poke failures; `v15drive.py` refills from the layout and reads every poke back.

Rules tests (tests/rules_test.c, 3566 -> 3588 checks): FS1 item 183 / 175 / 177 / 6-on-dead and the FS1 charge skill; FS2 items 6 7 155 157 161 163 2 (miss / well /
heal-first / value), spell 82, charge skills 14 54 63, the STR (`/4`) and DEF (`/2`) buff caps.

## 6. Observations that are not divergences

- Shape 3 has no height rule (only the shape-0 hit list tests the height difference): the ring is `min <= distance <= max` from the caster, height 1-4 and > 4 alike
  (variant b of every spell). Shape 4 reaches every unit on the map (FS2 28 silenced 13 units, the parked dummies and the caster included, with no target mode);
  shape 5 needs a tile (target mode), then hits the units on the facing axis within range, in front and behind (FS1 38: front and back dummies, the off-axis one not).
- Side 2 spells include the caster only when the distance 0 is in range (shape 4 / range 0): FS2 28 and FS1 28 silence the caster too.
- Skills (negative cost) that do nothing but set `charged` still pay MP and give the support EXP 7.
- FS1 64 (犧牲) with nobody dead gets the "no target" popup; with a dead friend it revives it (HP 24) and the caster dies (HP 0, state 1).
- A cast with nobody in the area is refused before any MP is paid; a refused item target uses nothing (inventory unchanged), an item on a full-HP unit is used up
  (count -1) and earns no EXP (value 0).
- The popup/key behaviour of the driver: after a status spell the units keep the status overlay sprite although the state word was restored; this did not change any result.

## 7. Not explained / open

- **F4** (resolved, see section 6): the `exp 0` rows of spells 19 / 47 (FS1) and 26 (FS2) in the tables above are the artefact, not original behaviour; the port now pays them EXP like every other spell.
- FS2 state 11 (levitate), 163 / 183 on levitating units and the 157-160 / 164 "unlisted" items were tested only through the injected command, which the popup would not
  offer. Equipment used as an item in FS1 (the list shows it; the target range 1..1 of a sword would exclude the user) was **not** run.
- Item area / range beyond 0..1 and items on mode-7 objects were not tested.

## 8. Files

`tools/origtrace/v15scen.py` (layout + steps), `v15drive.py` (original), `v15extra.py` (extra probe steps), `v15cmp.py` (strict comparison), `v15table.py` (these tables);
port side `v13port.py --game N` (added), `src/battle.c` seq aids. Run (instance numbers must be unique per concurrent agent; private copy under out/origtrace/instNN):

```bash
python tools/origtrace/v15scen.py 2 out/v15/sv/fs2_ev14.DAT out/v15/l2      # sv: FARLAND_STOP_AT_BATTLE=1 --fs2 --event 14 --autoplay --autobattle (FS1: event 15)
python tools/origtrace/v15extra.py out/v15/l2_steps.json out/v15/l2x_steps.json "c26-x1=c26-a:" ...        # optional extra casts
python tools/origtrace/serve.py --inst 77 --game 2 --save out/v15/inj2/SAVE30.DAT --slot 30                # inj2/SAVE30.DAT = l2_SAVE30.DAT
python tools/origtrace/v15drive.py --game 2 --inst 77 --steps out/v15/l2x_steps.json --layout out/v15/l2_SAVE30.DAT --out out/v15/o2    # ~20 s per step
python tools/origtrace/v13port.py --steps out/v15/l2x_steps.json --olog out/v15/o2.log --park out/v15/o2_park.json --layout out/v15/l2_SAVE30.DAT \
       --data out/v15/fs2data --exe build3/farland.exe --out out/v15/p2 --game 2 --only 1,2,...     # at most 128 steps per replay file
python tools/origtrace/v15cmp.py out/v15/o2.log out/v15/p2.log out/v15/p2_steps.json out/v15/l2_SAVE30.DAT --json out/v15/rows2.json
```

All evidence (logs, saves, screenshots) stays under `out/v15/` (git-ignored, local only). `FS_BASE` must point at the folder holding `gamedata/` and
`Win95 on DOSBox/` when the repo is a nested worktree.

## 9. Gates

Build (MSYS2 UCRT64, `cmake -S . -B build3 -G Ninja`) ok. `tools/check_all.sh`: build, rules_test (3588 checks, 0 failed), ai_test, regress smoke all PASS (a worktree
nested under `port/.claude/worktrees` needs `../extracted` next to it for the two default data paths; with the explicit data dir both pass anyway).
`tools/regress.py --full`: **68 / 68 ok**, a second run of the same build identical. Digests against the base commit `3a5d733` (built separately): **46 of 68 changed**
(40 FS1 runs, FS2 11-16); lost = 0 everywhere, the won counts are equal except fs1_05 (5 -> 6), fs1_17 (5 -> 4), fs1_27 (19 -> 20) and fs1_29 (21 -> 20) (battles reached
at the time limit), the per-battle turn counts differ. Cause: skills now cost MP (the autobattle AI uses fewer of them: F1), item and spell
side filters (G1 G2, F6). No run lost a battle, none stalled or crashed. `python tools/uiflow/run_all.py`: 462 check cells passed, 0 failed.
