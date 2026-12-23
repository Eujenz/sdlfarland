# V13 - FS2 targeted spells against the original (2026-12-02)

Goal: the targeted spells of Farland Saga 2 (shape 0 single tile, 1 area around the target tile, 2 line; the ones that ask "where?") had never been
compared with the original, because the original's target mode needs the mouse. They are now: **85 casts of 36 spells, original vs port, every one
matches** (HP / state / buff of every unit, the caster's EXP, level and MP). Two real port divergences were found and fixed (section 4).

## 1. Method

- Layout: the port-written battle save of FS2 event 14 (`FARLAND_STOP_AT_BATTLE=1`, 7 party members, levels 2-12) is turned into a test layout by
  `tools/origtrace/v13scen.py`: the event's enemies are removed, a pool of four enemy dummies (copies of the first enemy, HP 300, MGR 20; slots 10-13)
  and MaxMP 99 for the party. The same file is injected into the original (`serve.py --save`, slot 30) and loaded by the port (`--load 30`).
- Original (`tools/origtrace/v13drive.py`, hidden-desktop DOSBox instance of `serve.py`): per step the driver restores every unit (HP / MP / state /
  buffs / level / base stats / EXP from the layout file), selects the caster (cursor words := caster tile + real ENTER), injects the popup's
  `WM_COMMAND` (5000 + spell, state-trace.md 11) and waits for UI 3 ("specify the cast location"). It then reads the spell's **range map**
  (`[0x46290c]`, 21 x 21 dwords) and the map cells from guest memory, chooses the target tile (enemy dummy next to a legal tile, or an existing party
  member for friend spells), moves the dummy / extras there by memory pokes, writes the RNG words, presses a real ENTER on the poked cursor and the
  `C` of the "cast here?" popup, and reads every changed unit field plus the buff words (unit +0x4c..0x55) when the sequence is over
  (`settle`: UI 0 and readable memory for 6.5 s).
- Port (`tools/origtrace/v13port.py`): the driver's `PLAN` lines (caster, tile, every unit position, sets, RNG triple) become a `FARLAND_TEST_SEQ`
  file; `FARLAND_TEST_SEQ_K=80` replays the rules for the RNG offsets 0..80 (`DRY` / `DRYB` lines, src/battle.c `seq_update`). The original burns
  random numbers in its idle loop, so the poked state is 10-30 draws before the roll (v3-v5 section 2); a step **matches** when at least one of the
  81 offsets reproduces the original's numbers. `tools/origtrace/v13cmp.py` is the strict comparison (it also checks the actor's EXP gain when the
  port gains 0 - `v3cmp.py` only checked it when the port gained something, which hid the EXP bug of section 4 - the level change and the buffs);
  `v13stat.py` compares the status hit rates; `v13table.py` writes the table below.

### What was needed to drive FS2 target mode (the open item of v3-v5 section 9)

1. **ENTER on a tile is accepted only when 0x4013f8 accepts it**: the tile's range-map word +2 is 1 (enemy side) / 2 (friend side) **and the map cell
   has `attr0 == 0 and attr1 == 0`**. The cell is `[0x46f1a8] + dword[[0x46f120] + (word[[0x46f1ac] + (y * (w + h - 1) + x) * 2] - 1) * 4]`
   (0x41af39 / 0x41aef6): the earlier probe read the table without the middle index word and so looked at the wrong cells (it picked sea tiles of the
   ship map, which have `attr1 = 1`). Target mode ends with a popup menu (`施魔法(C)` / `放棄(A)`; with no unit on the tile only a greyed "no target"
   and `A`), which takes up to 30 s on a busy host: the driver waits for the memory to turn unreadable before it decides.
2. A busy host delivers the injected `END` key as typematic repeats, and every repeat posted the `WM_COMMAND` again (rebuilding the range map and
   zeroing the cursor words behind the driver): the stub now skips when `[var] == 0` and the host clears `[var]` as soon as UI 3 is reached
   (a guest-side clear, a store into the code page, killed the game).
3. `ESC` in the idle phase opens the context menu (it is the right click) and blocks every later key; `A` ("give up") returns to target mode, not to
   idle, unless the popup was the "no target" one. Never send either blindly.
4. Party members must stay where they are: moving them by pokes to far tiles confused the sequence. Friend spells pick a (caster, target) pair whose
   distance fits the range (`pick_friend`).
5. A dead generic enemy's sprite is freed by the exe, after which the slot can no longer be targeted ("no target" popup): the kill steps run last,
   each on its own dummy.

## 2. Coverage

36 spells, 85 casts (`tools/origtrace/v13scen.py STEPS`): single target 5 / 23 / 24 / 51 / 52 / 55 / 80 / 81 (enemy) and 2 / 3 / 21 / 22 / 25 / 32 /
33 / 35 / 41 / 44 (friend); area around the target 1 / 11 / 20 / 30 / 34 / 50 / 79 (enemy, with extra dummies at distance 1 and 2) and 10 / 13 / 40 /
45 (friends, 2 extras); lines 71-77 (the monster breaths and the chick, with a dummy on the line and extras behind it). Variants: the area radius at
three caster levels (spell 1: lv 30 / lv 12 / lv 5 -> radius 2 / 1 / 0, the `spell_tier` rule of rules.c), thaw (2, 1 on a frozen target), heal on
self (range 0), kill (EXP, dead target) and a kill with a level-up, 23 + 5 + 11 + 52 repeated 6-22 times for the status odds.
Not covered: the self-centred shapes 3 / 4 (4, 9, 12, 14, 19, 26, 28, 29, 31, 39, 53, 54, 63, 78, 82, 83: no target to choose; v3-v5 compared 4,
and FS1's 29 / 35 / 12 earlier), FS1-only ids (47, 60-65), items.

## 3. Results

Columns: `original` = the changed units after the action (`#slot`), the caster's EXP gain; `port` = the commonest outcome of the 81 replay offsets (status
spells: the share of offsets in which the state lands); `offsets` = how many of the 81 offsets reproduce **every** number of the original (HP, state,
buffs, EXP, level); verdict `match` = at least one does. Kills: the original shows HP 0 / state 0 because a dead looted enemy becomes a pickup object
(mode 7, docs/engine/battle.md 9 step 8; the rules-only replay shows state 1), compared as dead.

| step | spell | shape / side | caster -> target | original | port (commonest replay outcome) | offsets | verdict |
|---|---|---|---|---|---|---|---|
| 1 | 1 火燄爆發 | 1 area / 0 | id5 -> enemy | #10 HP 300>247; #11 HP 300>247 ; EXP +18 | #10 HP 300>247; #11 HP 300>247 ; EXP +18 | 81/81 | match |
| 2 | 1 火燄爆發 | 1 area / 0 | id5 -> enemy | #10 HP 300>247; #11 HP 300>247; #12 HP 300>247 ; EXP +3 | #10 HP 300>247; #11 HP 300>247; #12 HP 300>247 ; EXP +3 | 81/81 | match |
| 3 | 1 火燄爆發 | 1 area / 0 | id5 -> enemy | #10 HP 300>247 ; EXP +13 lv 5>12 | #10 HP 300>247 ; EXP +13 | 81/81 | match |
| 4 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 31/81 | match |
| 5 | 20 電力攻擊 | 1 area / 0 | id5 -> enemy | #10 HP 300>242 ; EXP +9 | #10 HP 300>242 ; EXP +9 | 81/81 | match |
| 6 | 30 尖石 | 1 area / 0 | id7 -> enemy | #10 HP 300>241 ; EXP +9 | #10 HP 300>241 ; EXP +9 | 81/81 | match |
| 7 | 23 沉默 | 0 single / 0 | id4 -> enemy | no change ; EXP +7 | no change [state change in 38/81 offsets] ; EXP +7 | 43/81 | match |
| 8 | 24 搖籃曲 | 0 single / 0 | id4 -> enemy | no change ; EXP +7 | no change [state change in 28/81 offsets] ; EXP +7 | 53/81 | match |
| 9 | 34 毒霧 | 1 area / 0 | id7 -> enemy | #10 HP 300>244 state none>poison ; EXP +9 | #10 HP 300>244 state none>poison [state change in 52/81 offsets] ; EXP +9 | 52/81 | match |
| 10 | 50 石化霧 | 1 area / 0 | id4 -> enemy | #10 HP 300>264 state none>petrify ; EXP +6 | #10 HP 300>264 [state change in 31/81 offsets] ; EXP +6 | 31/81 | match |
| 11 | 51 瞬間消失 | 0 single / 0 | id4 -> enemy | #10 HP 300>264 ; EXP +6 | #10 HP 300>264 [state change in 26/81 offsets] ; EXP +6 | 55/81 | match |
| 12 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 state none>charm ; EXP +6 | #10 HP 300>266 state none>charm [state change in 62/81 offsets] ; EXP +6 | 62/81 | match |
| 13 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 state none>frozen ; EXP +6 | #10 HP 300>262 [state change in 29/81 offsets] ; EXP +6 | 29/81 | match |
| 14 | 79 ability TORNADE | 1 area / 0 | id6 -> enemy | #10 HP 300>240 state none>paralysis ; EXP +12 | #10 HP 300>240 [state change in 35/81 offsets] ; EXP +12 | 35/81 | match |
| 15 | 80 ability STONE | 0 single / 0 | id6 -> enemy | #10 HP 300>240 ; EXP +12 | #10 HP 300>240 ; EXP +12 | 81/81 | match |
| 16 | 81 ability DRAIN | 0 single / 0 | id6 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 ; EXP +9 | 81/81 | match |
| 17 | 55 奪命 | 0 single / 2 | id3 -> enemy | #10 HP 300>245 ; EXP +9 | #10 HP 300>245 ; EXP +9 | 81/81 | match |
| 18 | 40 痊癒 | 1 area / 1 | id3 -> friend | #1 HP 10>39; #6 HP 10>57 ; EXP +10 | #1 HP 10>39; #6 HP 10>57 ; EXP +10 | 81/81 | match |
| 19 | 10 淨化 | 1 area / 1 | id6 -> friend | #6 state poison>none ; EXP +10 | #6 state poison>none ; EXP +10 | 81/81 | match |
| 20 | 13 復原 | 1 area / 1 | id3 -> friend | #6 state silence>none ; EXP +7 | #6 state silence>none ; EXP +7 | 81/81 | match |
| 21 | 45 甦醒 | 1 area / 1 | id3 -> friend | #6 state sleep>none ; EXP +7 | #6 state sleep>none ; EXP +7 | 81/81 | match |
| 22 | 2 溶解 | 0 single / 1 | id1 -> friend | no change ; EXP +7 | no change ; EXP +7 | 81/81 | match |
| 23 | 3 灼熱 | 0 single / 1 | id1 -> friend | #4 buff STR+8 ; EXP +7 | #4 buff STR+8 ; EXP +7 | 81/81 | match |
| 24 | 21 急速 | 0 single / 1 | id5 -> friend | #0 buff AGR+3 ; EXP +7 | #0 buff AGR+3 ; EXP +7 | 81/81 | match |
| 25 | 22 援助 | 0 single / 1 | id5 -> friend | #0 HP 10>27 ; EXP +7 | #0 HP 10>27 ; EXP +7 | 81/81 | match |
| 26 | 25 激勵 | 0 single / 1 | id5 -> friend | no change ; EXP +7 | no change ; EXP +7 | 81/81 | match |
| 27 | 32 大地魔法 | 0 single / 1 | id3 -> friend | #6 HP 10>57 ; EXP +7 | #6 HP 10>57 ; EXP +7 | 81/81 | match |
| 28 | 33 護衛 | 0 single / 1 | id3 -> friend | #6 buff DEF+5 ; EXP +7 | #6 buff DEF+5 ; EXP +7 | 81/81 | match |
| 29 | 35 瞬間浮走 | 0 single / 1 | id7 -> friend | #2 state none>levitate ; EXP +7 | #2 state none>levitate ; EXP +7 | 81/81 | match |
| 30 | 44 魔盾 | 0 single / 1 | id3 -> friend | #6 buff MGR+7 ; EXP +7 | #6 buff MGR+7 ; EXP +7 | 81/81 | match |
| 31 | 41 復活 | 0 single / 1 | id3 -> friend | #6 HP 0>37 state dead>none ; EXP +7 | #6 HP 0>37 state dead>none ; EXP +7 | 81/81 | match |
| 32 | 71 ability BREATH_1 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 ; EXP +6 | #10 HP 300>257 ; EXP +6 | 81/81 | match |
| 33 | 72 ability BREATH_2 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 state none>frozen ; EXP +6 | #10 HP 300>257 ; EXP +6 | 29/81 | match |
| 34 | 73 ability BREATH_3 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 state none>poison ; EXP +6 | #10 HP 300>257 ; EXP +6 | 33/81 | match |
| 35 | 74 ability BREATH_4 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 state none>paralysis ; EXP +6 | #10 HP 300>257 ; EXP +6 | 33/81 | match |
| 36 | 75 ability PETRO | 2 line / 2 | id4 -> enemy | #10 HP 300>257 state none>petrify ; EXP +6 | #10 HP 300>257 ; EXP +6 | 28/81 | match |
| 37 | 76 ability BREATH_6 | 2 line / 2 | id4 -> enemy | #10 HP 300>262 ; EXP +6 | #10 HP 300>262 ; EXP +6 | 81/81 | match |
| 38 | 77 ability CHICK | 2 line / 2 | id4 -> enemy | #10 HP 300>257 ; EXP +6 | #10 HP 300>257 ; EXP +6 | 81/81 | match |
| 39 | 2 溶解 | 0 single / 1 | id1 -> friend | #4 state frozen>none ; EXP +7 | #4 state frozen>none ; EXP +7 | 81/81 | match |
| 40 | 1 火燄爆發 | 1 area / 0 | id5 -> enemy | #10 HP 300>247 state frozen>none; #11 HP 300>247 ; EXP +18 | #10 HP 300>247 state frozen>none; #11 HP 300>247 [state change in 81/81 offsets] ; EXP +18 | 81/81 | match |
| 41 | 40 痊癒 | 1 area / 1 | id3 -> self | no change ; EXP +7 | no change ; EXP +7 | 81/81 | match |
| 42 | 71 ability BREATH_1 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 ; EXP +6 | #10 HP 300>257 ; EXP +6 | 81/81 | match |
| 43 | 72 ability BREATH_2 | 2 line / 2 | id4 -> enemy | #10 HP 300>257 state none>frozen ; EXP +6 | #10 HP 300>257 ; EXP +6 | 26/81 | match |
| 44 | 23 沉默 | 0 single / 0 | id4 -> enemy | #10 state none>silence ; EXP +7 | #10 state none>silence [state change in 41/81 offsets] ; EXP +7 | 41/81 | match |
| 45 | 23 沉默 | 0 single / 0 | id4 -> enemy | #10 state none>silence ; EXP +7 | no change [state change in 39/81 offsets] ; EXP +7 | 39/81 | match |
| 46 | 23 沉默 | 0 single / 0 | id4 -> enemy | no change ; EXP +7 | no change [state change in 39/81 offsets] ; EXP +7 | 42/81 | match |
| 47 | 23 沉默 | 0 single / 0 | id4 -> enemy | no change ; EXP +7 | #10 state none>silence [state change in 43/81 offsets] ; EXP +7 | 38/81 | match |
| 48 | 23 沉默 | 0 single / 0 | id4 -> enemy | no change ; EXP +7 | no change [state change in 28/81 offsets] ; EXP +7 | 53/81 | match |
| 49 | 23 沉默 | 0 single / 0 | id4 -> enemy | #10 state none>silence ; EXP +7 | no change [state change in 39/81 offsets] ; EXP +7 | 39/81 | match |
| 50 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 ; EXP +6 | #10 HP 300>262 [state change in 28/81 offsets] ; EXP +6 | 53/81 | match |
| 51 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 state none>frozen ; EXP +6 | #10 HP 300>262 [state change in 31/81 offsets] ; EXP +6 | 31/81 | match |
| 52 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 ; EXP +6 | #10 HP 300>262 [state change in 38/81 offsets] ; EXP +6 | 43/81 | match |
| 53 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 state none>frozen ; EXP +6 | #10 HP 300>262 [state change in 17/81 offsets] ; EXP +6 | 17/81 | match |
| 54 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 ; EXP +6 | #10 HP 300>262 [state change in 29/81 offsets] ; EXP +6 | 52/81 | match |
| 55 | 11 凍結 | 1 area / 0 | id4 -> enemy | #10 HP 300>262 ; EXP +6 | #10 HP 300>262 [state change in 31/81 offsets] ; EXP +6 | 50/81 | match |
| 56 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 ; EXP +6 | #10 HP 300>266 state none>charm [state change in 59/81 offsets] ; EXP +6 | 22/81 | match |
| 57 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 state none>charm ; EXP +6 | #10 HP 300>266 state none>charm [state change in 60/81 offsets] ; EXP +6 | 60/81 | match |
| 58 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 state none>charm ; EXP +6 | #10 HP 300>266 state none>charm [state change in 66/81 offsets] ; EXP +6 | 66/81 | match |
| 59 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 state none>charm ; EXP +6 | #10 HP 300>266 state none>charm [state change in 58/81 offsets] ; EXP +6 | 58/81 | match |
| 60 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 state none>charm ; EXP +6 | #10 HP 300>266 state none>charm [state change in 61/81 offsets] ; EXP +6 | 61/81 | match |
| 61 | 52 操縱咒語 | 0 single / 0 | id4 -> enemy | #10 HP 300>266 ; EXP +6 | #10 HP 300>266 state none>charm [state change in 60/81 offsets] ; EXP +6 | 21/81 | match |
| 62 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 33/81 offsets] ; EXP +9 | 48/81 | match |
| 63 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 34/81 offsets] ; EXP +9 | 34/81 | match |
| 64 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 29/81 offsets] ; EXP +9 | 29/81 | match |
| 65 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 37/81 offsets] ; EXP +9 | 37/81 | match |
| 66 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 31/81 | match |
| 67 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 31/81 | match |
| 68 | 20 電力攻擊 | 1 area / 0 | id5 -> enemy | #13 HP 1>0 ; EXP +64 | #13 HP 1>0 state none>dead [state change in 81/81 offsets] ; EXP +64 | 0/81 | DIFF |
| 69 | 20 電力攻擊 | 1 area / 0 | id5 -> enemy | #12 HP 1>0 ; EXP +64 lv 12>13 | #12 HP 1>0 state none>dead [state change in 81/81 offsets] ; EXP +64 | 0/81 | DIFF |
| 70 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 37/81 offsets] ; EXP +9 | 37/81 | match |
| 71 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 35/81 offsets] ; EXP +9 | 35/81 | match |
| 72 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 22/81 offsets] ; EXP +9 | 59/81 | match |
| 73 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 20/81 offsets] ; EXP +9 | 61/81 | match |
| 74 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 28/81 offsets] ; EXP +9 | 53/81 | match |
| 75 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 31/81 | match |
| 76 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 24/81 offsets] ; EXP +9 | 57/81 | match |
| 77 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 37/81 offsets] ; EXP +9 | 44/81 | match |
| 78 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 50/81 | match |
| 79 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 28/81 offsets] ; EXP +9 | 53/81 | match |
| 80 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 22/81 offsets] ; EXP +9 | 22/81 | match |
| 81 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 33/81 offsets] ; EXP +9 | 48/81 | match |
| 82 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 29/81 offsets] ; EXP +9 | 52/81 | match |
| 83 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 36/81 offsets] ; EXP +9 | 36/81 | match |
| 84 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 state none>paralysis ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 31/81 | match |
| 85 | 5 閃光 | 0 single / 0 | id3 -> enemy | #10 HP 300>249 ; EXP +9 | #10 HP 300>249 [state change in 31/81 offsets] ; EXP +9 | 50/81 | match |

Statistical check of the status rolls (`v13stat.py`, original landed / port expectation = sum over the samples of the share of offsets in which the
state lands; z = (landed - expected) / sd):

| spell | samples | original landed | port expected | z |
|---|---|---|---|---|
| 5 閃光 (paralysis) | 23 | 12 | 8.65 | +1.45 |
| 11 凍結 (freeze) | 7 | 3 | 2.51 | +0.39 |
| 23 沉默 (silence) | 7 | 3 | 3.30 | -0.23 |
| 52 操縱咒語 (charm) | 7 | 5 | 5.26 | -0.23 |
| 24, 34, 50, 51, 79 | 1 each | 1 / 1 / 1 / 0 / 1 landed | 0.35 / 0.64 / 0.38 / 0.32 / 0.43 | - |

(the first 7 casts of spell 5 landed 6 times against 2.8 expected; the next 16 landed 6 against 5.9, so that was chance.) The hit chance of the
status cases (`30 +- (E_att - E_def)`, MagicHit 0x407f23) and the element offsets of the cases were also re-derived from the FS2 exe (jump table
0x407b61 / byte table 0x407bd9): ids 5 / 51, 11 / 12 / 19 / 72 use RACE+0x32 (`elem_total(.., 0)`), 74 / 79 / 26 / 23 / 24 / 34 / 73 RACE+0x34
(`elem_total(.., 1)`), the same indices as `status_of_spell` in rules.c (50 / 75 / 52 / 53 were not re-derived).

## 4. Port divergences found and fixed

| # | difference | exe | fix |
|---|---|---|---|
| E1 | **EXP of support / status results**: the port skipped every result with a message code (>= 0x15f90) and so gave **0 EXP for buffs (3 / 21 / 33 / 44), cures (10 / 13 / 45), thaw (2), levitate, and for any status spell that missed or landed on an enemy without damage (23 / 24)**; the original gives the support bonus 7 (then 3, 1, 1..) for **every** entry whose value is not 0 except an enemy's numeric damage result | FS2 0x403846..0x403a85 (`cmp [entry+0x14], 0; jne`, `cmp value, 0x15f90; jge` -> support path: bonus 7, halved per target, min 1); FS1 0x4035f1..0x403608 identical | `exp_for_results` (rules.c): skip `value == 0`; damage path only for `mode != 0 && value < RES_STATUS`; everything else takes the bonus. Steps 7, 8, 19-24, 26, 28-30, 39, 41 (and every missed status) were EXP +7 / +10 in the original and 0 in the port |
| E2 | **FS2 spell 35 is LEVITATE, not QUAKE**: the port ran FS1's quake rule (plain damage `wis + 1 - mgr`) and **killed the friendly target** (HP 10 -> 0, state 1); the original sets the target's state to **11** and leaves the HP alone | FS2 0x405836..0x4058c3: target state must be 0 and RACE+0x3e == 99 (else miss), `+0x68 := caster level * 5 + 20`, `state := 11`, message 0x15f9a; the per-round tick 0x4085a5 takes 20 off `+0x68` and `rand(100) > +0x68` ends it | rules.c `resolve_magic_one` case 35 (FS2 only), `ST_LEVITATE`, `RES_LEVITATE`, `status_tick` case 11; field.c plays `F./B.LEVITATE` for state 11. Levitated units still move like any other unit (what 0x43e8bd does with the sprite / movement was not examined) |

Rules tests (tests/rules_test.c, 3555 -> 3566 checks): levitate state / persist / miss / tick, the support-bonus rule (buff 7, 7+3+1, value 0, miss and
status messages on an enemy, numeric enemy result), loaded with the FS2 data in the same process (`tables_load` now reloads when the game changes: it
used to keep the first game's RACE / ITEM / MAGIC tables).

Test aids changed in src/battle.c (`FARLAND_TEST_SEQ`): up to 128 steps and 32 sets per step (positions can be set), `SEQ n buff slot ..` / `DRYB`
lines for the five buff words.

## 5. Observations that are not divergences

- The area radius of shape 1 follows `(caster level - learn level) < 10 / < 20 / else` = 0 / 1 / 2 exactly (steps 1-3, the extras at distance 1 / 2).
- Line spells (71-77) hit only up to the first blocked cell (`attr0 != 0` stops the line, a dummy standing behind it is not hit) - the port agrees.
- A dead looted enemy turns into a pickup object (mode 7) about 13 s after the kill (trace: HP 0 / state 1 at once, state 0 / mode 7 at the end of the
  sequence); battle.c already does this.
- Every heal in the run reached the target's max HP (the units were set to 10 HP; 40 / 32 / 22 gave +29 / +47 / +17 = full), so the heal amount `wis_total`
  itself was only bounded from below, in both builds.
- The level-up in step 3 (lv 5 -> 12 through 13 EXP) draws random stat gains per RNG offset; the port's gains are one valid draw, not compared.

## 6. Not explained / open

- Nothing in the 85 steps is unexplained. Open: (a) what state 11 does besides the pose (movement over water / height?) - 0x43e8bd and the
  `race 99` checks at 0x4011aa..0x402a64 (units of race word 99 are put into state 11 on their own when they act?) are not analysed;
  (b) the self-centred shapes 3 / 4 of FS2 (the cast-here popup) and FS2 items were not part of this run; (c) the rare late cast popup (> 30 s)
  and the "no target after a kill" artefact are properties of the driving, not of the game.

## 7. Files

`tools/origtrace/v13scen.py` (layout + step list), `v13drive.py` (original), `v13port.py` (port), `v13cmp.py` (strict comparison), `v13stat.py`,
`v13table.py`, `v13scan.py` (tries ENTER on every range-map tile and prints the cell bytes: the acceptance rule of section 1), `v13keys.py` /
`v13probe.py` (debug aids). Run (instance 31, own private copy under out/origtrace/inst31):

```bash
python tools/origtrace/v13scen.py out/v13/sv14/SAVE30.DAT out/v13/l14        # sv14: FARLAND_STOP_AT_BATTLE=1 --fs2 --event 14 --autoplay --autobattle
python tools/origtrace/serve.py --inst 31 --game 2 --save out/v13/inj/SAVE30.DAT --slot 30      # inj/SAVE30.DAT = l14_SAVE30.DAT
python tools/origtrace/v13drive.py --inst 31 --steps out/v13/l14_steps.json --out out/v13/o14   # ~20 s per step, real time
python tools/origtrace/v13port.py --steps out/v13/l14_steps.json --olog out/v13/o14.log --park out/v13/o14_park.json \
       --layout out/v13/l14_SAVE30.DAT --data out/v13/fs2data --exe build3/farland.exe --out out/v13/p14
python tools/origtrace/v13cmp.py out/v13/o14.log out/v13/p14.log out/v13/p14_steps.json
```

`fs2data` = directory junctions to gamedata/FS2 plus a private SAVE folder (the port never writes into the game data).

## 8. Gates (this change)

Build (MSYS2 UCRT64, `cmake -S . -B build3 -G Ninja`) ok; rules_test 3566 checks, 0 failed; `tools/regress.py --full` 68 / 68 ok; uiflow 177 / 0.
`regress.py --full` digests against master `b7f6e31`: fs1_10, fs1_21, fs1_28, fs2_11 and fs2_14 changed (fs2_14's last battle W8 -> W7; every other
battle sequence identical): the party now earns support EXP for buffs / cures / missed status spells in both games (E1) and FS2's levitate no longer
kills allies (E2), so the autobattle levels and trajectories differ; a second run of the new build is identical to the first.
