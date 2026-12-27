# Farland Saga (FS1) - battle system, recovered from FS.EXE

Static analysis of `gamedata\FS\FS.EXE` (FS1). Written for implementation of milestone 3 (stage 1 battle).
Behaviour is described, not copied. Addresses are VAs (image base `0x400000`).
Confidence: **H** = code read and cross-checked against data, **M** = code read, not independently checked, **L** = inferred.
Nothing here was run; the numbers in section 12 are hand computations from the data files.
FS2 was not analysed (MAGIC record is `0x40` there; offsets below are FS1).

Conventions: "slots" = the four equipment words of a unit (`+0x14` weapon, `+0x16` armour, `+0x18` accessory 1, `+0x1a` accessory 2).
`rand(n)` = section 1. Integer division and shifts are C-style (truncate toward zero) unless noted.

## 0. Function index

| addr | what | conf |
|---|---|---|
| `0x41b484` | battle phase state machine (game mode 1), state var `0x45cfdc` | H |
| `0x41622e` | window proc: mouse/keys/menu commands of the player phase | M |
| `0x40a320` / `0x40a4a3` / `0x40a800` / `0x40bf95` | enemy phase driver / one unit's turn / AI evaluator / melee-reach test | M |
| `0x402066` (`+0x40268d`, `0x402893`) | build move range + attackable list (`BuildRange(unit, action)`) | H |
| `0x401000` | rebuild step path (dir array `0x450900`, 4 = end) from the range grid | H |
| `0x401440` | build target list for an action (`Targets(x, y, action)`), list at `0x450120` (`0x1c`-byte entries), count `0x450990` | H |
| `0x403f3a` | execute action (`Execute(action)`; <0 = resume `0x45098c`) | H |
| `0x403e21` | pre-attack `battleNN` script trigger | H |
| `0x40448a` | resolve one attack/spell/item on one target | H |
| `0x4074f4` / `0x40780b` | physical/"agility" success roll / magic success roll | H |
| `0x402f51` | post-action state machine (`0x45099c`): drops, labels beatNN/afterNN, EXP, level-up, victory/defeat | H |
| `0x402a2a` | builds floating result numbers/messages ("Number" APD, `POP_%d`) | M |
| `0x407cf6` / `0x407d47` | per-phase status tick (poison, recovery) | H |
| `0x438626` | end-of-round reset (flags, MP regen, buff decay) | H |
| `0x437c0d` / `0x437f3d` / `0x4376de` | AddUnit / LoadStageUnits / LevelUp | H |
| `0x4372e2` | move cost of a cell for a unit | H |
| `0x4373f6` | "are hostile" | H |
| `0x4374eb` | FindUnit(mode, key) | H |
| `0x43d0c8` | rand(n) | H |

## 1. Random numbers (`0x43d0c8`) - H

Wichmann-Hill style integer generator, three states at `0x44efb8`/bc/c0, **never reseeded**: initial values (`0x00a7`, `0x4df8`, `0x141e`).
Step: `x = 171*(x%177) - 2*(x/177)`, `y = 172*(y%176) - 35*(y/176)`, `z = 170*(z%178) - 63*(z/178)`;
if a value is negative add 30269 / 30307 / 30323 respectively. Result: `rand(n) = (x+y+z) % n` for n>0, so **rand(n) is in [0, n-1]**.
Every roll in the engine is `rand(100) < p` (chance exactly p%, p>=100 means always) or `rand(3) - 1` (noise in {-1,0,+1}).
Because the seed is fixed, a deterministic port can reproduce the original rolls exactly if it makes the same number of calls in the same order (not attempted here).

## 2. Data tables - field meanings

Offsets are inside the record. All words are s16 unless noted. Full table with evidence is in `formats/tables.md` (updated).

### 2.1 RACE.DAT (`0x56` bytes) - H unless noted

| off | field | use |
|---|---|---|
| `0x00` | name[20] Big5 | shown for ids 10 and >=30 |
| `0x14` | **EXP value** | enemy kill EXP base (section 9). 0 for party classes/chests, 14-26 enemies |
| `0x16` / `0x18` | base HP / HP per level | AddUnit / LevelUp |
| `0x1a` / `0x1c` | base MP / MP per level | |
| `0x1e` / `0x20` | base STR / per level | |
| `0x22` / `0x24` | base DEF / per level | |
| `0x26` / `0x28` | base WIS / per level | |
| `0x2a` / `0x2c` | base MGR (magic resist) / per level | |
| `0x2e` / `0x30` | base AGR (agility) / per level | |
| `0x32`, `0x34`, `0x36` | element affinity 0, 1, 2 of the race (signed) | element step of damage, section 7.5 (M for the names: 0 fire+/ice-, 1 wind-thunder+/earth-, 2 light+/dark-) |
| `0x38` | size class 1..4 | shadow sprite SMALL/MIDDLE/LARGE/HUGE (M1 notes) |
| `0x3a` | **max climb** (height step up allowed) | movement; 3/4/8/99(fliers=unlimited) |
| `0x3c` | **max drop** | movement; 4/6/8/99 |
| `0x3e` + 2*t, t=0..7 | **move cost** on terrain t | movement; 99 = impassable; fliers 90 on t=0 |
| `0x4e` | **4 spell ids (4 words)**, 0 = none (e.g. imp 53, fairy 13/40/53, general 13/53, dragons 71-75 breath) | copied to unit `+0x38` (learned list slots 0-3) for ids >= 10; **not a name** (earlier note was wrong) |

### 2.2 ITEM.DAT (`0x38` bytes) - H unless noted

| off | field | use |
|---|---|---|
| `0x14` | price | shop (L) |
| `0x16` / `0x18` | HP restore / MP restore (consumables) | |
| `0x1a` | **ATK bonus** (STR) | |
| `0x1c` | **DEF bonus** | |
| `0x1e` | **WIS bonus** | |
| `0x20` | **MGR bonus** | |
| `0x22` | **AGR bonus** (signed; armour -1..) | hit rolls |
| `0x24` / `0x26` / `0x28` | element affinity 0/1/2 | element step |
| `0x2a` / `0x2c` | **range min / max** (Manhattan) | weapons 1..1, spear 1..2/3, bows 1..5/6/7; consumables 0..1 |
| `0x2e` | category: 0 weapon, 1 armour, 2 accessory, 3 consumable | slot choice (M for slots) |
| `0x30` | weapon: attack animation group 0..5; consumable: 67-70 = MAGIC record whose animation is played | M |
| `0x32` | **weapon class**: 0 single target, 1 line forward (spear/club), 2 front arc (3 cells), 3 bow (single, ignores height); >3 = no targets. Consumables: unknown 1..14 | H |
| `0x34` | **status code**: weapon = state inflicted (20% roll); consumable = state it cures (1 = revives) | H |
| `0x36` | equip class mask (who may equip) | L |

### 2.3 MAGIC.DAT (`0x36` bytes in FS1) - H unless noted

| off | field | use |
|---|---|---|
| `0x00` | name[20] | |
| `0x14` | **learn level** (0 = never auto-learned) | LevelUp; also tier: `tier = 0 if (level-learn)<10, 1 if <20, else 2` (`0x41b660`) |
| `0x16` | **MP cost** (stored signed; **negative = physical skill**: uses STR/DEF, cost is the absolute value) | |
| `0x18` / `0x1a` / `0x1c` | **power values** (signed) - the first non-zero one is the spell's strength `abs(v)`; sign = element (+ fire / thunder / light, - ice / earth / dark) | damage |
| `0x1e` / `0x20` | **range min / max** (Manhattan distance from caster) | cast range and area |
| `0x22` | 8-char animation id (APD name) | |
| `0x2a`, `0x2c` | unused (0) | |
| `0x2e` | sound/effect number (`wave\magic%02d.wav`, 1..24) | M |
| `0x30` | **target side**: 0 enemies, 1 allies (incl. self), 2 both | |
| `0x32` | **area shape** 0..5, section 7.7 | |
| `0x34` | **learner mask**: bit (party id-1) set = that character learns it | |

Records 67-70 are "pseudo spells" used only for item animations; 71-89 are monster abilities (learn level 0).

### 2.4 Unit states (word `+0x10`) - H

`0` normal, `1` dead (HP 0), `2` poison, `3` sleep, `4` petrified, `5` frozen, `6` silence, `7` charm, `8` paralysis, `9` (FS2 only: scripted unit not revealed yet), `10` hidden placeholder/chest.
Labels come from the debug strings of the spell cases (痲痺 paralysis, 沈默 silence, 昏睡 sleep, 結凍 frozen, 中毒 poison, 石化 petrify, 出神 charm).
"Disabled" set D = {1, 3, 4, 5, 8}: cannot act, cannot be selected as active, exerts no zone of control, is hit x3. **FS2 adds 9** (FS1's exe has no compare of `+0x10` with 9 anywhere).

#### FS2 state 9 (verified against the real FS2 exe, `gamedata/FS2/FS.EXE`, 425984 bytes) - H

State 9 is never written as a constant; it comes from unit records (LOAD_UNITS: EVENT16's three id-8 units at (0,0), EVENT03 map-26 party units 1 and 3 at (0,0)). Every place FS2 tests D also tests 9 (about 60 `cmp reg, 9` after `mov reg16, [unit+0x10]`):

- **Defeat** (`0x403181..0x40320e`, inside `0x40313d` state 8): party slots `0x477360..0x477838` (slots 0..9), id != 0, state not in {1,4,5,3,8,**9**} (`0x4031b8` / c6 / d4 / e2 / f0 / **`0x4031fe`**). Count 0 -> `push "GAMEOVER"` (`0x403214`), `push 0`, `call 0x410460`: label `GAMEOVER` of **EVENT00** (lstrcmpiA match on EVENT00's `gameover:`; FS2's EVENT99 is the town hub, no such label).
- **Victory** (`0x403223..0x403291`): slots `0x477838..0x478b98` (10..49), id != 0, `(s16)HP > 0` (`0x403254`), mode != 1, **state != 9 (`0x403273`)**, mode != 7. Count 0 -> `COMPLETE` of the current event ([`0x46f184`]). No position / visibility test: (0,0) units are excluded only through state 9.
- AI target gate `0x402b6b..0x402bbd` and dodge gate `0x406dd5..0x406e37` test the same 6 states.
- **Op `0x1D` PLAYER_PHASE** (`0x41200e`, entry `0x1D` of the op table `0x4130a4`): all used slots HP := maxHP, MP := maxMP/2; then `HP == 0 || state == 1` -> HP 1, state 0 (`0x4120bb..0x4120e2`; **applies to state-9 records too**: a state-9 stub whose max HP is 0, e.g. the EVENT5 / 11 / 13 / 17 object records, becomes state 0 / HP 1 here, V21; a state-1 unit starts the battle with HP 1); **`state != 9` -> state 0** (`0x4120f4`), i.e. a state-9 record with HP > 0 survives; the camera loop `0x41216d` starts at slot 0 and skips state-9 units.
- **SYS 15 U I** (`0x41395c`, entry 14 of the SYS table `0x414d66`, index = sub-op - 1): `state == 9 && mode != 1 && I != 0` -> **state := 0** (`0x4139ac`) and the sprite is rebuilt (`0x43e311`).

Note: an earlier analysis (commit b5f8baf) quoted "defeat `0x403112..0x403191`, GAMEOVER at `0x403197`, victory `0x4031a3` without state" - those are **FS1** addresses: `extracted/TGL/FS2/FS.EXE` had been overwritten (2026-11-30 12:20) with a text disassembly of the FS1 exe, so that analysis read FS1 code.

- Consequence for EVENT03 battle18 (map 26, Eru alone vs units 4/18/19, units 1 and 3 hidden in state 9): if unit 2 falls, the original goes to GAMEOVER - that is a genuine loss, not a false one.

#### FS2 hook target [`0x4810a4`] (EVENT16 beat25 stalemate) - H

The battle loop (`0x403d3c`..) walks the per-action result list (entries `0x1c` bytes at `0x462078`) and stores the result's unit in **[`0x4810a4`]** (`0x403d6f`) and the acting unit in [`0x481208`] (`0x403d66`) before running the `beatNN` / `afterNN` label (id 8 targets are skipped, `0x403d8a`).

- SYS 41 / 42 / 46 (`0x414370..0x4147ca`) act on [`0x4810a4`], i.e. **the unit the hook is about**, not on "the unit with the generic id".
- SYS 46 U (`0x41477c`): EQ := actor == U; if not, the hook target gets HP 1 / state 0 (`0x4147b9` / `0x4147c4`).
- EVENT16 `beat25` (boss Eruvis, unit 25): only unit 2 may kill it (`beat_by_alu`); anyone else -> SYS 46 revives unit 25 with HP 1 and the boss fights on.
- The port used the first id-8 unit (generic enemy, slot 16) instead, so the boss stayed dead and an unreachable id-8 unit at (0,0) was revived to HP 1 / state 0 (it no longer is state 9), blocking the victory forever (turbo soak: 60 turns, "stalemate").
- Fixed: `Game.hook_target` is set before each beat/after hook (battle.c) and SYS 41/42/46 use it (fs2.c).
- The soak AI never casts revive and unit 2 is the only one allowed to land the killing blow, so autobattle now revives fallen party units every 4th turn of a long fight (harness aid, battle.c begin_player_phase).
- Verified: EV16 boss battle won after 49 turns, EV14 won, EV9 won=15 lost=0.

## 3. Runtime unit (`0x7c` bytes, 50 slots at `0x463840..0x465078`)

**Slots 0-9 (`0x463840..0x463d18`) = player-team units, slots 10-49 = everything else.** Slot index is the order of creation; ids are in the record.

| off | type | field | conf |
|---|---|---|---|
| `0x00` | u16 | id (0 = empty slot). 1-9 party characters, 10 generic enemy, 11-29 and >=31 named enemies/NPC, 30 special | H |
| `0x02` | u16 | race index | H |
| `0x04` | u16 | level | H |
| `0x06` | u16 | facing: 0 +y, 1 +x, 2 -x, 3 -y, 4 none (same as movement direction codes) | H |
| `0x08` / `0x0c` | i32 | tile x / y | H |
| `0x10` | u16 | state (2.4) | H |
| `0x12` | u16 | **mode** = team + AI class (section 8): 0 player team; non-zero = enemy team | H |
| `0x14` `0x16` `0x18` `0x1a` | u16 | equipment ITEM indices: weapon, armour, accessory 1, accessory 2 | H |
| `0x1c` | u16 | loot ITEM index (dropped on death / chest contents) | H |
| `0x1e` | u16 | loot gold | H |
| `0x24` | s16 | max HP | H |
| `0x26` | s16 | HP | H |
| `0x28` | s16 | max MP | H |
| `0x2a` | s16 | MP | H |
| `0x2c` | s16 | EXP, starts `(level-1)*100`, cap 9899 | H |
| `0x2e` `0x30` `0x32` `0x34` `0x36` | s16 | STR, DEF, WIS, MGR, AGR (cap 999) | H |
| `0x38` | u16[10] | learned magic ids (party; rebuilt at every level-up). For ids >= 10 the first 4 words are the race spell list copied from `RACE+0x4e` (the rest stays 0) | H |
| `0x4c` `0x4e` `0x50` `0x52` `0x54` | s16 | temporary buffs STR, DEF, WIS, MGR, AGR (spells; decay by 1 toward 0 each round) | H |
| `0x56` `0x58` `0x5a` | s16 | temporary element bonuses 0/1/2 (read by damage code; no writer found in battle code) | M |
| `0x5c` | i32 | **moved** flag | H |
| `0x60` | i32 | **acted** flag (a unit whose both flags are set shows the COMPLETE pose) | H |
| `0x64` | i32 | charged flag (spell 63): next physical attack x3, no crit/dodge rolls; cleared when a result number is shown | M |
| `0x68` | i32 | status persistence 0..100 (set to 100 when a spell inflicts a status; see 6.3) | H |
| `0x6c` | i32 | sprite id cache | M |
| `0x70` `0x74` `0x78` | i32 | sprite handles (body, shadow, status overlay) | M |

### 3.1 LoadStageUnits(n) `0x437f3d`

1. Every slot 10..49 that is in use is freed (sprites released, `0x7c` bytes zeroed). **Slots 0-9 survive between stages.**
2. Unreferenced race sprite cache is freed.
3. For each `0x1c`-byte STAGE record: zero a `0x7c` temp unit, copy the record into it, then **move the 4 bytes at `+0x18..0x1b` to `+0x1c..0x1f` and zero `+0x18..0x1b`**.
   So STAGE words 12 and 13 are **loot item and loot gold, not accessories**; every STAGE unit starts with empty accessory slots. (Verified on stage 1: chest = item 101 軟皮, enemies carry 藥草 or gold 240.)
   Party accessories are therefore only ever set by the equip dialogs.
4. AddUnit(temp):
   - limit = 10 slots if `mode == 0`, else 50.
   - `mode == 0` (party): look for an existing slot 0..9 with the same id. **If found, only x, y, facing and state are overwritten** (level/stats/equipment persist). Otherwise take the first free slot in 0..9.
   - `mode != 0`: first free slot in **10..49**.
   - Not found/no free slot: abort load (returns 0).
   - New unit, if `race < raceCount` and `mode != 7`: copy base stats (maxHP=`RACE+0x16`, HP=maxHP, maxMP=`+0x1a`, MP=maxMP, STR `+0x1e`, DEF `+0x22`, WIS `+0x26`, MGR `+0x2a`, AGR `+0x2e`), then apply LevelUp `level-1` times with `randflag = (mode != 0)` (so **enemies get noise, new party members do not**), then `state==1` -> HP=0; `state != 0` (other) -> `+0x68` = 100; EXP = (level-1)*100; if id >= 10 copy `RACE+0x4e` name.
   - `mode == 7` (chests/loot bags): no stats at all.
   - Finally `+0x5c` = `+0x60` = 1 (so units start in the "done" pose until the phase script resets them), sprite refresh.

### 3.2 LevelUp(unit, randflag, announce) `0x4376de` - H

For each stat pair (stat, growth): `stat = min(999, stat + growth + noise)`, `noise = randflag ? rand(3)-1 : 0`.
Order and sources: HP(`+0x24`) += `RACE+0x18`, MP(`+0x28`) += `+0x1c`, STR += `+0x20`, DEF += `+0x24`, WIS += `+0x28`, MGR += `+0x2c`, AGR += `+0x30`.
Then HP = maxHP, MP = maxMP.
Then (party `mode==0` and race != 12): rebuild the learned list: for magic i = 1.. with `MAGIC[i].mask & (1 << (id-1))` and `0 < MAGIC[i].learnLevel <= level`, append i (max 10). With `announce` and `learnLevel == level` it plays "levelup" and shows a "learned" message.

Level scaling is therefore `stat(L) = base + (L-1)*growth + sum of (L-1) noise terms` (noise only for enemies; mean 0).

## 4. Turn structure - H (flow), M (UI details)

There is **no per-unit initiative**. It is player phase -> enemy phase, repeated.

State machine in `0x41b484`, variable `0x45cfdc` (`0x45be2c` = "state to go to when the busy state finishes"):

| state | meaning |
|---|---|
| 7 | start of battle: camera to unit `0x463848`.., then -> 6 (next=0) |
| 6 | busy: runs the per-phase status tick one unit per call (`0x407d47`, 6.3) until done, then state := `0x45be2c` |
| 0 | **player phase**, free cursor. Entering it from 6 plays `myturn`, autosaves slot `0x1f`, increments the turn counter (`0x45cf90`) |
| 1 | choosing a destination / attack target ("目的地 或 欲攻擊的對象 請按左鍵") |
| 2 | choosing facing ("請指定方向") for Wait |
| 3 | choosing the cast tile ("請指定施魔法的地點", needs confirm "您確定要在這裡施魔法嗎？") |
| 4 | choosing the item target ("請指定使用對象") |
| 5 | post-action resolution (`0x402f51`, section 9), then back to the saved state |

- **Player phase.** Any unit of slots 0-9 may be selected in any order (right-click = popup menu, see 10). F10 / menu "回合結束" (command `0x9c49`) asks for confirmation; if no unit has an action left it just says "沒有可行動的角色". When units remain un-acted the engine does not force the end.
- **End of player phase** (after the yes): `0x45be2c = 7`, state 6, status tick over **enemy** units (`0x407cf6`(0): slots 10..49) -> state 7.
- **Enemy phase** (state 7): `0x40a320(0)` is called repeatedly; it walks the slot table 0..49 in order and gives each unit that is non-empty, `mode != 1`, `mode != 7`, and **hostile to unit slot 0** (`0x4373f6`(unit, slot0)) one `0x40a4a3` call (section 8); disabled units (D) are skipped.
  - After the last unit it runs **`0x438626` (round reset)** and returns "done"; then `0x41b484` centres the camera on the first party unit, runs the status tick over the **party** (`0x407cf6`(1): slots 0..9), then state 0 (new player phase, turn counter +1).
- **Round reset `0x438626`**, for every non-empty unit: `+0x5c` = `+0x60` = 0; `MP = min(maxMP, MP + (maxMP+9)/10)`; each buff word (`+0x4c`,`+0x4e`,`+0x50`,`+0x52`,`+0x54`) moves 1 toward 0 (`v -> sign(v)*(|v|-1)`).
- A unit's own turn: it may **move once** (`+0x5c`) and **act once** (`+0x60`), in either order; the game does not force an order. A unit whose both flags are set is skipped by "next unit" cycling. Wait (command `0x68`, choose facing) sets `+0x5c` (L: it may leave `+0x60` untouched; the exe cycles over `+0x5c==0 || +0x60==0` units).
- Debug-menu items found: invincible (all party level 99, stats 999), rich, force-win (`complete`), restore turn (clear flags).

### 4.1 Team / hostility - H

There is **no team field**.

- `0x4373f6(a, b)` (hostile?): false if a==b, or either has `mode == 7` or `mode == 1` (both tests read `+0x12`, the mode word - **not** the state: dead units stay hostile, verified in the V4 traces; the older reading `state == 1` stopped the whole enemy phase once slot 0 died); otherwise `(a.mode != 0) != (b.mode != 0)` XOR `(a.state == 7)` (the test applies to a only).
- So the player team = `mode 0` (always in slots 0-9, all player-controlled), everything else is the enemy team.
- **Charm (state 7) flips the charmed unit's alliances**; a charmed party unit is then moved by the enemy AI (it is hostile to slot 0), a charmed enemy is skipped by the enemy phase.
- There are no AI-controlled allies.
- `mode 1` units are on the enemy team, can be attacked, never act and do not count for victory.

### 4.2 Victory / defeat - H (all in `0x402f51` state 8, run after every action)

- Defeat: count party units (slots 0..9, id != 0) whose state is not in D. If 0: open label **`GAMEOVER` of EVENT99** (`0x40c0f0(0x63, "GAMEOVER")`). FS2: D includes 9, label `GAMEOVER` of EVENT00 (2.4).
  After the `GAMEOVER` script's `END` the original shows the title's load dialog (traced in FS2: `SYS 20` sets the episode 0, then the title; V2). It never continues into the story; the port ends the run with status `GAME OVER (title)`.
- Victory: count units in slots 10..49 with id != 0, HP > 0, `mode != 1`, `mode != 7` (FS2 also `state != 9`). If 0: open label **`COMPLETE` of the current EVENT** (`0x45cf8c`). (Menu "強制過關" jumps straight to it.)
- Other script hooks (labels of the current EVENT file, looked up with `lstrcmpi`):
  - `battleNN` - before an attack: for each target in the list that is hostile to the attacker, where neither unit has id 10 and at least one is `mode 0`, NN = id of the non-party one. If the label exists it runs (script mode 4, END resumes `Execute(-1)`), otherwise the attack proceeds (`0x403e21`).
  - `beatNN` - after an action, for each target with `mode != 0`, id != 10, whose state is 1 (killed). NN = target id. (FS1 `0x403b9a`.)
  - `afterNN` - same, target survived.
  - **FS2 (`0x403d3c..0x403e3b`, V2: `docs/archive/verify/v2-scripted-defeats.md`)**: the loop has no `mode` test.
    - Every result target except the generic id 8 (`0x403d8a`) gets a hook, party members included; an actor with `mode 0` acting on another `mode 0` unit runs `ASSIST<actor id>` (`0x403daa..0x403de7`) instead; otherwise `BEAT%02d` when the target's state is 1 else `AFTER%02d` (`0x403df7` / `0x403e03`), `RunEvent([0x46f184], label)` (`0x403e3b`).
    - Live proof: EVENT02 `beat01 -> beat02` (SYS 35 = no unit 1/2 left) ran `gameover` when the party units 1 and 2 fell.
    - `WIN<actor id>` (`0x403e7c..0x403f31`): for a target in state 1 whose own hook label does not exist (id 8 always gets here), when the actor has `mode 0`.
      EVENT10 `win23` counts John's kills in Flag[3]; `complete` gives item 75 for 1..3 and item 122 for 4 or more. Port: `win_hook` (battle.c).
    - `levelup<unit id>` of **EVENT00** (`0x403451..0x403477`): after the EXP box, when the unit gained a level (the `CHAR_xxL` poses). Port: `game_hook_event`.
  - Both are looked up in `0x402f51` state 3, one second after the effect animation ends.

## 5. Movement - H

Direction codes everywhere (path array, facing, `0x4371ff`): `0 = +y, 1 = +x, 2 = -x, 3 = -y`. `0x43738d(x1,y1,x2,y2)` = direction from 1 to 2: if `|dx| > |dy|` -> `dx<0 ? 2 : 1`, else -> `dy>=0 ? 0 : 3`.

**There is no Move stat. Every unit has a movement budget of 30** (grid centre value `0x1e`), spent by the RACE terrain cost table:

- Step cost into cell c = `RACE+0x3e+2*t` where `t` = cell terrain (byte +4) **but `t = 0` if cell attr1 (byte+3) != 0 or if any unit that is not a chest (mode 7) stands on it** (`0x4372e2`). Cell `attr0 (byte+2) != 0` is not enterable at all (`0x4371ff` returns 0). Cells outside the world pixel rect are not enterable.
- Reachable iff `remaining = 30 - total_cost >= 1`; the engine relaxes neighbours depth first (value = max remaining), recursing only while remaining > 1; the result is the same as Dijkstra with budget 29. Example: hero (race 0): 7 tiles of terrain 1 (cost 4), 4 tiles of terrain 3 (cost 6).
- Because terrain 0 costs 99 for ordinary races, **units cannot pass through any other unit, friend or foe** (and cannot end on one). Races with cost 4 on terrain 0 (ids 8, 60, 61, 65: ghost-like) can; fliers have cost 90 (still blocked by the budget) and unlimited height limits.
- **Height**: step from cur to nb allowed iff `h(nb) - h(cur) <= RACE+0x3a` (climb) and `h(cur) - h(nb) <= RACE+0x3c` (drop); h = cell s16 +0 (M1). Typical 4 / 4-6 (infantry), 8 (some), 99 (fliers).
- **Zone of control** (`0x402893`): applies only to units with `RACE+0x3e == 99` (ordinary ground units). A cell that is 4-adjacent to a living, non-disabled (not in D) hostile unit whose height differs by `< 8` is reachable but is a dead end: its value is forced to 1, no expansion from it. (The origin cell is exempt.)
- Mode 3 units never run the flood: reach = own cell only.
- Path (`0x401000`): from the destination, repeatedly step to the neighbour with the **highest remaining value** (respecting the height limits), ties prefer continuing straight; the dir list is reversed. The unit walks it and then updates x,y.
- Moving sets `+0x5c` only if the path is non-empty. A unit may move even after it acted, and act after moving (they are independent).

## 6. Actions

### 6.1 Attack range and target lists - H

Weapon attack (`action 0`): BuildRange marks hostile units at Manhattan distance `ITEM.min..max` of the weapon from the unit's current tile; for height `|dh| > 4` the target is skipped unless weapon class 3 (bow); class 1 additionally needs the target on the same row or column. Before executing, the unit turns to face the target tile (`facing = dir(unit -> target)`).
Target list built by `0x401440` per weapon class (units at `|dh| > 4`, dead (state 1) or chests are not hit):

- class 0 single: the unit at the chosen tile (hits friends too if you click one; the UI only offers enemies).
- class 1 line: every unit on the tiles `r = min..max` straight ahead in the facing direction (spear pierces).
- class 2 arc: the 3 tiles front, front-left, front-right of the facing (table `0x44d030`: facing 0 -> dirs {2,0,1}, 1 -> {3,1,0}, 2 -> {0,2,3}, 3 -> {1,3,2}).
- class 3 bow: single target at the chosen tile.

### 6.2 Dash attack - M

In `Execute`, a **party** unit with `+0x64 == 0` that has targets, whose path is a **straight line of >= 3 steps** starting in its facing direction, with every step's height change `<= 2` (bows: target must be at distance 1) gets `crit = 1` pre-set on every target ("DASH_ATTACK" animation). No counter-attacks exist in the executable.

Presentation (FS1 `0x426488`, `0x42fed9`, `0x42fc14`, `0x4268ad`, `0x41abaa`; FS2 `0x42e5fd` / `0x43136c`, same code) - H, ported
(`dash_test` / `dash_begin` / `dash_update` / `dash_draw` / `zoom_draw` in battle.c):

- The test runs **before the walk** (Execute), on the planned path; the walk then stops **2 tiles short** (`0x427f51`).
- **Screen zoom** `0x414a62(1)` unless `DisableZoom`: each presented frame stretches the centred source rect
  `(640/k/2, 480/k/2) .. (640 - x0, 480 - y0)` of the composed frame (HUD included) to the screen, k = 8, 7, ... held at 2
  (1.14x .. 2x, centred on the screen, the camera does not move). `0x418c7e` turns it off as the damage numbers start.
  The original steps k once per main-loop pass (no Flip in zoom mode); the port steps it every 16.7 ms.
- **Leap**: one composite step `DASH_ATTACK1` moved along a 32 px parabola over the last 2 tiles (N = its entries, each entry
  keeps its own delay, point c = `(c*dx/N, c*dy/N + 4H/N^2*(N/2-c)^2 - H)`, truncated), then `DASH_ATTACK1C` on the end tile;
  the impact tags of both drive the target reactions (CHAR_02 / 06 strike inside the arc).
- **Afterimages**: three silent copies of that step at dither levels 2 / 4 / 6, starting after the first 1 / 3 / 5 entries.
- Checked against a DOSBox capture of FS1 battle 1 (拉魯福 -> the wolf dog three tiles ahead): walk 1 tile, leap, the same
  2x framing.
- The crit does not depend on the sprite: a unit whose sprite lacks the dash anims still dashes (crit, zoom) with a plain ATTACKn.
- **Flyers** (RACE `+0x3e != 99`; the dashers are FS1 race 8 女妖 and FS2 race 4 翼人族; FS1 `0x42912d`, FS2 `0x431068`): no walk,
  the whole path is flown: take-off (`JUMP1`, `JUMP2` twice rising 48 px; FS2 `TAKE_OFF1 / 2`), `DASH_ATTACK1A` one tile per step
  (20 ms entries) with the altitude going from 48 px over the start to 24 px over the far tile, `DASH_ATTACK1B` into the last tile
  (entries of `70 + (D-2) * ((20-70)/D)` ms, its tags are the hits, three afterimages along it), landing (`DOWN2` twice, `DOWN1`;
  FS2 `TOUCH_DOWN2` twice and once more, string `0x45f994`). FS1 aims at the first target's tile, FS2 at the tile past the path end.
  No arc.
- **Afterimages of a plain attack** (`0x4275e4` -> `0x4268ad`): when the first result is a critical hit or the attacker is charged
  (`+0x64`), the ATTACKn step gets the same three afterimages.
- **Camera follow of a weapon attack**: the sequencer (`0x4254ae`) sets follow mode 1 on the attacker (`0x42456e`), and every frame
  `0x4245ff` centres the view on its tile plus the sprite offsets, clamped (`0x415395`). So the view tracks the dash leap and the
  flyer's flight (and snaps to the attacker at the start of the attack). In battle 1 the scroll sits at the clamp, so the
  DOSBox capture shows no movement there.
- **Ordinary move of a flyer** (FS1 `0x428430`, FS2 `0x43036b`; every RACE `+0x3e != 99` unit, enemies too, FS2 also levitating
  units): take-off at the start tile (`JUMP1`, `JUMP2` twice rising 48 px; FS2 `TAKE_OFF1 / 2`), one `RUN1` / `RUN2` step per tile
  (FS2 `FLY1 / 2`, own delays) 48 px over a polyline per straight run (`0x42867e` / `0x42896f` / `0x428bab`: key = 8h of the tile
  + 0.8 x the frame height of a unit standing there, the run climbs early to the highest key ahead and the last run slopes down to
  the end tile), landing (`DOWN2` twice, `DOWN1`). An attack after the move is played on the ground. Path length 0: no flight.
  The depth tile of a step is the front-most of its two tiles. No hover at rest.

### 6.2a Unit panel and camera on selection - H

- The unit panel (`0x436d31` / FS2 `0x43ea2e`) is drawn into the HUD overlay, which keeps it until the next write. The mouse
  handler (`0x417427`) writes it when the pointer reaches a new valid tile whose unit differs from the one shown last (`0x45d010`);
  an invalid tile (outside the idle state: no range mark, or a move cell with another unit on it, `0x40131d`) clears it. Arrow
  keys write it on every step (a centring step clears it), F8 writes the F8 unit at the pointer. Selecting a unit, starting a
  target choice, cancelling and the end of an action wipe the overlay but keep `0x45d010`: so after a selection no panel shows,
  hovering units in move mode shows nothing except attackable (red) enemies, and the target choice shows marked units.
- Selecting a unit (cmd `0x66`, FS1 `0x417f90`, FS2 `0x41f1d7`) and starting a spell / item target choice (`0x418378` / `0x4184eb`)
  centre the view on the unit (clamped). An invalid tile also hides the tile cursor until the pointer reaches a valid one (or an
  arrow key moves it).

### 6.3 Status ticks (`0x407d47`), once per phase per side - H

Run for the side that is about to act (enemies when the player phase ends, party when the enemy phase ends), for each unit by state:

- **2 poison**: damage = `min(HP, maxHP/10 + 1)` (HP 0 -> state 1); then persistence -10.
- 3 sleep -15, 5 frozen -10, 6 silence -15, 7 charm -10, 8 paralysis -10; **4 petrified: never recovers by time**.
- After the decrement (floor 0): `rand(100) > +0x68` -> state := 0 ("recovered"). Statuses cast by spells start at 100, so the first tick never cures; the chance per tick is `(99 - persistence)/100`. Statuses written by weapons (7.6) do not set `+0x68` (so they use the old value, usually 0: cured at the first tick) - L.

### 6.4 Item use (action >= 1000, ITEM index = action-1000) - H

- Dead (state 1) or mode 7 target: no effect unless `ITEM.+0x34 == 1` (revive items).
- HP: `heal = min(ITEM.hp, maxHP-HP)`, MP likewise; result value is the negative heal.
- `ITEM.+0x34 != 0`: if `target.state == +0x34` the state becomes 0 ("well"), else "miss".
- Special ids (byte table `0x40735d`): 6 治療之花 cures any state; 7 興奮劑 cures states 1 or 3; 8, 9 cure 1 or 5; 175-180 add +5 to max HP / max MP / STR / DEF / WIS / MGR; 183 cures all.
- Consumables (cat 3) are removed from the inventory (`0x436b89`, inventory = 80 pairs of (id,count) at `0x462c98`, max 99).

### 6.5 Success rolls - H

`HitRoll(att, def, base, label)` (`0x4074f4`):

```text
p = max(base, 1)
if def.state in {1,3,4,5,8}:            p *= 3
elif att.facing == def.facing:           p *= 2          # attacker behind
elif att.facing != (def.facing ^ 3):     p += p/2        # side; front = no change
A = att.AGR + att.bonusAGR + sum(ITEM.agr over 4 slots)
D = def.AGR + def.bonusAGR + sum(ITEM.agr over 4 slots)
p = max(1, p * A / D)
success = rand(100) < p
```

`MagicHit` (`0x40780b`) is identical except `A = WIS + bonusWIS + sum ITEM.wis + AGR + bonusAGR + sum ITEM.agr` and `D = MGR + bonusMGR + sum ITEM.mgr + AGR + bonusAGR + sum ITEM.agr`.

## 7. Attack / spell resolution `0x40448a(attacker, result, action)` - H

`result` entry (`0x1c` bytes): +0 target unit, +4/+8 attacker x/y at attack time, `+0xc` hit flag (1), `+0x10` crit/dash flag, `+0x14` **value** (>0 damage, <=0 heal, values >= `0x15f90` are message codes), `+0x18` status code to apply.
Message codes: `0x15f90` status applied/no text, `0x15f91` STR up, 92 DEF, 93 WIS, 94 MGR, 95 AGR, 96 "miss/no effect", 97 "well/cured", 98 HP up, 99 MP up.

### 7.1 Physical attack (action 0)

```text
atk = STR + bonusSTR + ITEM[weapon].atk + ITEM[acc1].atk + ITEM[acc2].atk          # slots +0x14,+0x18,+0x1a
def = DEF + bonusDEF + ITEM[armour].def + ITEM[acc1].def + ITEM[acc2].def          # slots +0x16,+0x18,+0x1a
base = max(1, atk - def)
```

1. If target is asleep (state 3) it wakes (state 0).
2. If attacker `+0x64 == 0`: crit roll `HitRoll(att, tgt, 3)`; success sets crit.
3. If attacker `+0x64 == 0` and target not in D: **dodge roll `HitRoll(tgt, att, 3)`** (note: arguments swapped, so the facing/state modifiers apply with roles reversed). Success: crit and hit flags cleared, value = "miss" (`0x15f96`), target turns to face the attacker, stop.
4. If `tgt.mode == 0` or `tgt.id == 10`: weapon status: if `ITEM[weapon].+0x34 != 0` and `HitRoll(att, tgt, 20)`: `result.+0x18` = that state code; later (`0x402f51` sub-state 8) the target's state is set to it.
5. element step (7.5), then multiplier `Lc` (percent):

```text
Lc = 100
if attacker.+0x64 != 0: Lc += 200
if result.crit:         Lc += 80
if attackerDir == target.facing:          Lc += 25      # behind (attackerDir = 0x43738d(attacker x/y at attack time, this target's x/y), 0x4044ed; NOT the attacker's facing, which differs for the side tiles of an arc weapon)
elif attackerDir != target.facing ^ 3:    Lc += 15      # side
Lc += 2 * (h(attacker tile) - h(target tile))           # +2% per height level
damage = max(1, base * Lc / 100)
```

6. `value = min(damage, HP)`, `HP -= value`; `HP == 0` -> state 1 (dead). There is **no terrain defence in damage** (table `0x44eb98` is used only by the AI, section 8).

### 7.2 Magic (action 1..89, MP cost > 0)

Cost is paid by the UI/AI (`MP -= |MAGIC+0x16|`) before the call.

```text
wis = WIS + bonusWIS + sum ITEM.wis (4 slots);  mgr = MGR + bonusMGR + sum ITEM.mgr (4 slots)
v   = |first non-zero of MAGIC[+0x18,+0x1a,+0x1c]|
base = max(1, wis + v - mgr)
```

then element step (7.5). **No facing/height/crit multiplier and no dodge** for spells and skills. Result `min(base, HP)`.

### 7.3 Skills (MP cost field <= 0: ids 60-65)

Same as 7.1's `atk`/`def`, `base = max(1, atk + v - def)`, element step, no multiplier. They are physical but never crit/dodge. Silence (state 6) blocks anything whose |cost| > 0, i.e. also skills (AI check).

### 7.4 Spell effects that are not plain damage (case table `0x40747f` -> `0x40740f`) - M

Everything not listed is plain damage (7.2/7.3).

- **Every status spell (rows 5/51/74.. paralysis, 53, 11/12/72/78/84, 34/73/85, 50/75/87, 52/88) also deals the plain damage `max(1, wis + v - mgr)` (7.2, element step included)**: each status case computes its MagicHit and then - hit or miss - jumps to the common tail `0x4062a1` (jumps at `0x40494b`, `0x404ba4`, `0x405804`, `0x40586c`, `0x4059e1`, `0x405b9f`, `0x405d51`, `0x405f03`, `0x4060d1`), which is the damage code of 7.2.
- Verified live: MARE (53) hit 7 targets for 1-70 HP plus sleep, poison breath 73 24 / 17 HP, FS1 events 32..47 (docs/archive/verify/v1-fs1-26-50.md D2).

| ids | effect |
|---|---|
| 1, 9, 71 | thaw a frozen target (state 5 -> 0) then damage (71: FS1 `0x4059ca`, FS2 `0x405faa`) |
| 2 溶解 | thaw only (state 5), else miss |
| 3 熱刀 / 21 急速 / 33 衛護 / 44 魔法盾 | buff STR / AGR / DEF / MGR: `bonus = min(bonus + stat/10 + 1, stat/2)` |
| 10 淨化 | cure poison (state 2) |
| 13 復原 / 45 甦醒 | cure any state except dead |
| 22 援助, 32 大地, 40 痊癒 | heal `min(wis_total, maxHP-HP)` (living only) |
| 41 復活 | revive a dead target: HP = `min(wis_total/2, maxHP)`, state 0 |
| 47 守護天使繪黎亞 | heal to full and state 0 |
| 25 激勵 | clear target's moved and acted flags (extra turn) |
| 31 號令 | make the target face the caster's direction, `p = 60 - (E1att - E1def)` |
| 28 靜寂 | silence (state 6) everyone in the area, no roll |
| 55, 81 | drain: damage target, caster's own entry heals the same amount |
| 63 滅神亂舞 | set `+0x64 = 1` on the caster |
| 64 犧牲 | caster HP 0, state 1; target revived with `HP = min(wis_total/2, maxHP)` |
| 5, 51, 74, 79, 82, 86, 89 | paralysis (8) |
| 23 | silence (6), **pure status**: hit -> status, miss -> "miss", no damage (FS1 `0x404e2c` -> `0x404e61` -> `0x40732c`, FS2 `0x405188`) |
| 24 | sleep (3), **pure status** like 23 (FS1 `0x404ff0` -> `0x40501b`, FS2 `0x405367`) |
| 53 | sleep (3) + damage (FS1); **FS2: random state ladder** after the hit (30 - d): d100 < 50 sleep, < 40 state 6, < 30 poison, < 20 state 8, < 10 state 7, < 5 frozen, < 1 petrify (FS2 `0x406367`, `0x40652e..0x40658e`) |
| FS2 only | 19 = freeze like 11 / 12, 26 = state 8 like 74 / 79, 82 = message only (`0x406953`) |
| 11, 12, 72, 78, 84 | frozen (5) + damage (the status check runs first, damage after); **FS2 78 is plain damage, no freeze** |
| 34, 73, 85 | poison (2) |
| 50, 75, 87 | petrify (4) |
| 52, 88 | charm (7) |

**Which states let a new one through** (tgt not dead; D = the disabled states otherwise block): FS1 5/51 and 74/79/82/86/89 also work on a sleeping unit (3); 11/12/72/78/84 and 50/75/87 on a sleeping or paralysed one (3, 8). FS2 5/51 and 26/74/79: sleeping; 11/12/19/72 and 50/75: sleeping or paralysed. Enemies of one race never turn to stone (FS1 45, FS2 50). 31 號令 also works on named enemies. Port: `status_allowed`.

Status application (all of the above except 31): only if `tgt.mode == 0 or tgt.id == 10` (**named enemies are immune**), tgt not in D (and not dead), then `MagicHit(att, tgt, p)` with
`p = base + (E_att - E_def)` where `E_k = RACE.elem[k] + unit.elemBonus[k] + sum ITEM.elem[k]` for the attacker/defender:
with `d = E_att - E_def` (MagicHit pushed as (att, def, p), `0x40780b`): `p = base + d` for paralysis 5/51 (30, E0, `0x404b85`), silence 23 (40, E1, `0x404e2c`), sleep 24 (30, E1, `0x404ff0`) and paralysis 74/79/82/86/89 (30, E1, `0x4060b2`); **`p = base - d` (reversed, like 號令) for charm 52/88 (50, E2, `0x4057e5`), freeze 11/12/72/78/84 (30, E0, `0x405b80`), poison 34/73/85 (40, E1, `0x405d32`), sleep 53 (30, E2, `0x405ee4`) and petrify 50/75/87 (20, E2, `0x406282`)** - the `mov ecx, base; sub ecx, (att - def)` tail.

- (Earlier versions of this file used `+ d` everywhere, which made an ice freeze almost never land.) The element index of each case comes from the `+0x32`/`+0x34`/`+0x36` race offsets read in the case (M). 號令 (31) is `60 - (E1att - E1def)`, i.e. reversed sign.
- On success: `state = code`, `+0x68 = 100`, message `0x15f90`.

### 7.5 Element step - H (compared with the original code, see 7.7)

For k = 0..2: `A_k` = attacker `RACE.elem[k] + unit.elemBonus[k] + sum ITEM.elem[k]` (4 slots), `D_k` likewise for the defender.
Element k is *active* if `A_k != 0`, `D_k != 0` and `sign(A_k)` equals the sign of the attacker's race element k **or** of a second source: the attacker's weapon element k for a weapon attack, the **spell's own element** k (`MAGIC+0x18+2k`) for a spell or skill. FS1 remembers the **last** active k (its running maximum is never updated); FS2 does update it (`0x406d7b`, `0x407576`) and takes the k with the **largest `|A - D|`**, the first of equals.
With the chosen k:

- same sign (both >= 0 or both < 0): `m = (|D| - |A| + 100) / 4`; `base = max(1, base * (100 - m) / 100)` (resist).
- opposite sign: `m = |D - A| / 2`; `base = max(1, base * (100 + m) / 100)` (weakness).

### 7.6 Spell targets / areas - H (`0x401440` + `0x402066`)

Shape `MAGIC.+0x32`:

| shape | meaning |
|---|---|
| 0 | single chosen tile; castable tiles = distance `min..max` from caster, at most 10 per axis, attr0 and attr1 clear |
| 1 | area radius `tier` (0,1,2 from level - learn level) around the chosen tile; castable tiles `min..max` from caster |
| 2 | line from the caster toward the chosen tile, which may lie in **any of the four directions** (marked: r = `min..max-1`); the effect runs `r = 1..max`, counted from `min`. Per step (`0x4371ff`) the cell must exist, not be an outermost one (centre at least 16 / 8 px inside the world rect) and have `attr0 == 0`, else the line ends before it. Id 60 also ends on `attr1 != 0` or any height change to the previous tile, id 62 on a tile higher than the caster's, id 77 on `attr1 != 0` or a rise; **id 62 hits only the first valid target** (a target more than 4 below the **caster** is skipped). Every tile is an entry, with or without a unit, so the cast can be confirmed on an empty line (not 62). FS2 passes over units of state 9 (except id 8). FS1 `0x401902..0x401b84`, FS2 `0x401a58`.. (V3, traced against the original) |
| 3 | diamond around the **caster**, radius `max`, excluding radius < `min`; no tile to choose |
| 4 | the whole battlefield; no tile to choose |
| 5 | the row/column through the caster along the chosen direction (both ways), `min..max`; chosen like shape 2 |

Side filter `+0x30`: 0 hostile only, 1 allies (including the caster), 2 both. Targets exclude dead units, except ids 41 and 64 which want dead units (state 1) and id 35 which needs `RACE.+0x3e == 99` (ground units only, "earthquake"). Spells 55 and 81 also add the caster as a target.

### 7.7 How 7.4 - 7.6 were checked (2026-12-14)

The original's own functions (Targets `0x401440` / `0x401528`, Resolve `0x40448a` / `0x40496b`, BuildRange `0x402066` / `0x40211b`) were executed in a small x86
interpreter on random maps and units and compared with `rules.c`: marked tiles, tiles of the effect, targets and their order, HP / state / buffs of every unit and the
number of random numbers drawn, for every usable spell and skill (FS1 85, FS2 79 ids) and the plain weapon attack (76,682 cases). One difference is left on purpose: 41 revives with at least 1 HP, the original gives 0 for a caster with WIS 0 or 1.

## 8. Enemy AI - M (structure), L (exact weights)

Per unit (`0x40a4a3`): BuildRange(unit, 0); `0x40a800` picks a destination tile and an action; path; Execute (`0x403e21`/`0x403f3a`). `0x40a320` re-runs the same unit if only one of the two flags changed.

AI type in `0x40a800`: `type = mode` (mode 0 = charmed party unit -> 4); **if `type != 6` and the unit already acted (`+0x60`) or is in D: type = 5**.
Each tile of a 21x21 window (+-10, only tiles that the range grid made reachable) gets a score; the best score wins, ties go to the smaller Manhattan distance from the current tile (`0x40bd64`..).

Tile score ingredients:

- Weapon: for every hostile unit attackable from that tile (weapon class, range, height rules): `w + dir bonus`, `w` = 20 (types 2,3,4), 5 (type 5), 40 (type 6); +10 to `w` for type 2 attacking from its own tile; direction bonus 8 (attacking the target's back), 4 (side), 0 (front) (divided by 4 for type 5); a charmed target (state 7) is worth only 5; a charmed party unit (mode 0) gets +40 for a target in line at distance >= 3 (`0x40aec6`).
  - The best target per tile is kept (table `0x453ad0`).
- Spells: for each learned spell with enough MP (silence blocks all costs), scores by effect: damage spells count enemies in the area (about 40 each, -20 for allies), heals score the missing HP % of allies (+1 if centred), cure/revive 50-100 by state, status spells are skipped if the target already has the state; the best spell of the tile is stored with the weapon score and compared (cell field +4 vs +2).
- Position: `-(count*3)/2` summed over hostile units within 1..4 tiles of the tile (danger; **not applied to type 6**); if no hostile is in weapon reach (or type 5): type 5 adds the distance to the nearest hostile (flee), the others subtract `(distance_to_nearest_hostile - 4)` (type 6 doubles the distance first) -> they walk toward the nearest hostile.
- Terrain: `+ TERRAIN[t] / 10` (`/5` for type 5), `TERRAIN = [0,10,15,20,40,15,20,10]` (`0x44eb98`, dwords, via `0x43714d`). Terrain 4 is the best cover.
- Staying put: type 2 gives its own tile +10; type 5 gives its own tile +10 only if no hostile non-disabled unit is within distance 4 (`0x40aa13`).

Resulting behaviours:

| mode (STAGE word 9) | behaviour |
|---|---|
| 0 | player team (party). If charmed the AI plays it as type 4 |
| 1 | inert enemy team unit, never acts, ignored by victory check |
| 2 | **guard**: prefers to stay (+10 on own tile) and attacks what is in reach, otherwise walks toward the nearest hostile |
| 3 | **stationary**: the range flood is skipped (only its own tile); attacks only what is in weapon/spell reach |
| 4 | **aggressive**: moves toward hostiles, avoids tiles with many hostiles nearby, picks the best target |
| 5 | **flee/retreat**: after acting every unit switches to this; also settable in data. Maximises distance, favours cover |
| 6 | **charger/support**: ignores the danger penalty, doubles the approach term, weapon weight 40 |
| 7 | object (chest/loot), not a unit |

An action chosen with a spell: MP cost subtracted, `+0x60 = 1`, spell cast at `cell.+0x10/+0xc` (x,y). Weapon: the unit moves along the path and attacks the planned target. If no target: faces the nearest hostile (`0x43738d`).

## 9. After an action (`0x402f51`, sub-state `0x45099c` 2..8; 8 -> done) - H

State numbers are visited in the order 2,3,4,5,6,7,8 (the jump table index is state-2, listed here in visiting order):

2. wait for effect sprites to finish.
3. +1000 ms: free sprites; for each target with `mode != 0` and `id != 10`: run label `BEAT%02d` (state 1) or `AFTER%02d` of the current EVENT.
4. for each target with `mode != 0` and `HP == 0`: state := 1 and start the death animation (generic enemies id 10 / > 30 only).
5. wait for death animations.
6. **EXP**, only if the acting unit is a party unit:

```text
for each target entry with a numeric result v (v < 0x15f90):
   if target.mode != 0 (enemy):
        e = RACE[target.race].+0x14 * v / target.maxHP
        if target.HP == 0: e += RACE[target.race].+0x14          # kill bonus (the enemy's own race: a loot drop is made later, V37)
        if target.id != 10: e *= 2                                # named enemy
        f = max(10, (target.level - attacker.level) * 20 + 100)   # percent
        e = max(1, e * f / 100)                                   # party target -> 0
   else (support effect on any non-enemy target, value != 0):
        e = bonus (7 for the first such target, then halved each time, minimum 1)
   pool += e
```

   `pool == 0` skips to 8.
**Real-time durations (V3, original traced at 30 Hz, FS1 weapon attacks of 4 party members, docs/archive/verify/v3-v5-battle.md 5):**

- mode word `0x45de6c` = 2 during the attack animation (0.8-1.27 s depending on the weapon anim), then 1 + UI state 5 (`0x418c7e`) while this sequencer runs.
- From the end of the animation to the first EXP meter tick: **about 2.0 s** (states 2..6: digit sprites revealed 100 ms apart, wait for their anims (about 190 ms), state 3 waits 1000 ms after that (`0x403aa9`), the rest is the exe's own latency).
  - Port: `POST_ACTION_MS = 2030` (stage 4).
  - V18b: when every result of a spell / item is a plain status (no number sprites) the 0.7 s reveal is absent in the original (release -> EXP meter 1.25 s): stage 4 waits 740 ms less in real time.
- Meter: 20 ms per tick, `delta = max(1, pool/100)`.
- After the meter (pool < 0, `0x4032c4`) the exe calls `0x43e614(4, 0)`: a **modal message loop of 4000 ms** (word `0x45de6c` = 7, SetTimer id `0x65` = 4 s, id `0x64` animates the cursor); the window proc `0x43e4cd` ends it early on WM_KEYDOWN, WM_LBUTTONDOWN or WM_RBUTTONDOWN.
  - Nothing is redrawn meanwhile, so the **targets keep their damage pose (F.UP_DAMAGE / F.MIDDLE_DAMAGE, one-pattern anims with no end) until state 8 (`0x402f86`) resets the sprites** (measured 7.1-7.5 s from the first hit to the idle player phase; the sampler's guest memory shows mode 7 / zeros during the wait).
  - Only party actors that earned EXP get this wait (the EXP states are skipped for enemies).
  - Port: stage 7 (`act.modal`), key / left or right click ends it, skipped under `--autobattle`.
- The attacker's body sprite (`+0x70`) is hidden (`vis` 0) during the animation: the ATTACKn anim runs on a separate sprite, which is why the state trace names the attacker `B.STAND` (its idle loop) - tool artefact, not a port issue.

7. animate: each 20 ms `delta = max(1, pool/100)`, `exp += delta` (cap 9899); when `exp >= (level + gained) * 100` another level is gained (sound "levelup"). After the pool is empty: `level += gained`, LevelUp(unit, randflag=1, announce=1) once per gained level (+1 level, stats grow, HP/MP refilled, new spells learned).
8. results: for each target that died and is `mode != 0`: if loot (`+0x1c` item or `+0x1e` gold) exists the unit becomes a pickup object (state 0, mode 7, race 69 chest if item else 70 gold bag), otherwise ids 10 and > 30 are removed; weapon-inflicted states (result `+0x18`) are applied; then the victory / defeat tests of 4.2.

Pickups (`0x418cf1`, after each player action): an object (mode 7) within distance 1 of the acting unit: at distance 0 the loot is taken (item added to the inventory or "can't carry" message; gold added, "獲得%dGold"); at distance 1 a hidden object (state 10) becomes visible ("發現了什麼！").
Level cap 99 (exp cap 9899); stat cap 999; HP/MP cap 999.

## 10. Battle UI essentials - M/L

- Player phase: **right-click a unit** builds a popup (`0x4186b0`): "`<name>的行動 (HP:cur/max)`" (command `0x66`, greyed if both flags are set), "`<name>的魔法/特技 (MP:cur/max)`" submenu with entries `%s<TAB>MP:%d` (ids `0x1388` + magic id, greyed if MP < cost or the unit is disabled/silenced), "使用道具(&U)" submenu `%s<TAB>%3d個` (ids `0x1770` + item id; inventory items with count > 0), "偵錯模式(&D)" when the debug flag is on.
- `0x66` = move/attack: shows the reach, state 1; left-click on a reachable tile moves there (the unit is virtually moved, range recomputed from there); clicking a highlighted enemy attacks (path + attack in one `Execute(0)`). `0x68` = choose facing / wait (state 2, arrows `TURN_EAST/WEST/SOUTH/NORTH`). `0x69` = confirm/execute. `0x1388`+m = cast spell m (state 3), `0x1770`+i = use item i (state 4).
- Menu bar: 地圖 > 角色一覽 (unit list F2), 整體地圖 (F3), 回合結束 (F10), 全畫面 (F4), 過關條件 (victory condition text, table `0x44e56c` indexed by event number); 系統 > load/save/options/quit.
- Cursor / overlays (SYSTEM.APD anims present in the file): `CURSOR`, `MOVE`, `ATTACK`, `ENEMY`, `FRIEND`, `WAIT`, `TURN_*`, status overlays `DEAD POISON MUTE SLEEP CHARM`, size shadows `SMALL MIDDLE LARGE HUGE` (+`.M`), `F./B.SWEAT`.
  - `0x40131d(x,y)` picks the cursor style under the mouse: -1 invalid tile, `ENEMY` for hostile marks, `FRIEND` for ally marks.
  - The tile highlights and the cursor are traced, see "Battle overlays and battle palette" below.
- Floating numbers: APD "Number" with frames `POP_<digit>`; text popups `hp_up! mp_up! str_up! def_up! wis_up! mgr_up! agr_up! miss! well`.
- Unit info dialogs (resources 107/144/145, procs `0x43addb`/`0x43c7cf`) show `L%d`, `%3d/%3d` HP/MP and `%3d(%c%2d)` stat with equipment bonus; renderer `0x438a1b`.

## 11. Implementation notes for stage 1

- Party units come from STAGE001 via AddUnit; they need persistent slots 0-9, so save/load must keep unit structs.
- STAGE001 enemies are race 34 (醜小鬼, modes 2 and 4) and 51 (狼犬, modes 4 and 6) with weapon ITEM 150 (敵劍a ATK 2) and accessories empty; loot: item 1 (藥草) on three imps, gold 240 on one.
- The chest at (17,32) (race 69, mode 7) holds ITEM 101 (軟皮).

## 12. Numeric checks (hand computed from data)

Hero (id 1, race 0 劍士, L1): HP 34 MP 10 STR 28 DEF 13 WIS 10 MGR 14 AGR 24; weapon 短劍 ATK 5, armour 軟皮 DEF 6 AGR -1.
Imp (race 34 醜小鬼, L1, mode 2): HP 31 MP 4 STR 23 DEF 18 WIS 6 MGR 8 AGR 21, weapon 敵劍a ATK 2; wolfhound (race 51): HP 25 STR 21 DEF 19 AGR 26.

- Hero hits imp from the front: atk 28+5 = 33, def 18, damage 15 (HP 31 -> 16 -> 1 -> dead on the 3rd hit, the last hit clamped to 1). With a dash crit (+80%): 15*180/100 = 27.
- Imp hits hero: atk 23+2 = 25, def 13+6 = 19, damage 6 (hero HP 34).
- Crit chance of the hero on the imp: `3*(24-1)/21 = 3` -> 3%. Dodge of the imp: `3*21/23 = 2` -> 2%.
- EXP for the 3 hits on an id-10 imp (EXP base 16): 16*15/31 = 7, 7, then 16*1/31 + 16 = 16 -> 30 EXP at equal level; 100 EXP per level, so about 3.3 kills.
- Hero move budget on road (cost 4): 7 tiles; terrain 3 (cost 6): 4 tiles from a fresh budget (30-6k >= 1 -> k <= 4).

## 13. Still unknown

- Exact AI scoring constants of the spell part and the per-spell evaluation table (`0x40beb0..0x40bf21`); direction/height bonuses above are read but not tested. For a faithful port transcribe `0x40a800`.
- Meaning of the unit word `+0x6c`..., ITEM `+0x32` on consumables, ITEM `+0x36` mask, MAGIC `+0x2a`/`+0x2c` (zero), states 9.
- Where unit `+0x64` is cleared besides the number popup, how Wait sets the acted flag, the exact weapon-status application (`+0x68`).
- FS2: MAGIC record is `0x40` bytes, offsets above are for FS1 only; FS2 AI/damage was not compared.

## 8.x AI transcription (`0x40a320` / `0x40a4a3` / `0x40a800`, `0x40bf95`, tables `0x40beb0..0x40bf51`) - H

Read instruction by instruction; implemented in `src/ai.c`. This corrects section 8 in three places: the approach term depends on the *danger count being 0* (not on weapon reach), a silenced unit casts nothing at all, and a spell chosen for another tile only moves the unit (8.x.6).

### 8.x.1 Driver

- `0x40a320(0)` (enemy phase): keeps a slot pointer; picks the next slot with id != 0, `mode != 1`, `mode != 7`, `hostile(unit, slot0)`. No more units -> round reset (section 4) and "done". A unit in D is skipped. Otherwise one `0x40a4a3` call.
- **Replay rule**: flags before the step: moved (`+0x5c`), acted (`+0x60`). After the step the same unit is run again iff (moved changed and acted == 0) or (acted changed and moved == 0). So a unit that attacks without moving gets a second step as type 5 (acted -> flee: hit and run), and a unit that only moved gets a second step to attack or cast.
- `0x40a4a3` = BuildRange(unit, 0), `0x40a800` (destination), path (`0x401000`), action choice (8.x.6), then `0x403e21` (script battleNN) / `0x403f3a` (Execute).

### 8.x.2 Type, window, tile validity

- `type = mode` (mode 0 = charmed party unit -> 4). If `type != 6` and (acted or state in D) then `type = 5`.
- Window: dx, dy = -10..10 around the unit (21x21, cell `[dx+10][dy+10]`, evaluation order dy outer, dx inner). Cell record: base s16, best weapon score, best spell score, spell id, weapon target index+1, cast tile.
- A tile is usable iff: map cell exists, `attr0 == 0` **and `attr1 == 0`**, move-range value > 0 (own tile always; if the unit already moved only the own tile, because the flood is skipped; mode 3 floods nothing), and no other unit of any kind (chests and dead units included) stands on it. Unusable tiles get -9999 (`0xd8f1`) and are never selected.
- Nothing is random: the AI never calls rand().

### 8.x.3 Base score of a usable tile (s16 word arithmetic)

```text
base = 0
own tile:  type 2 -> 10.   type 5 -> 10, then set to 0 for every hostile non-D unit within distance 1..4 (hostile(that, self))
base += TERRAIN[t] / (type == 5 ? 5 : 10)          TERRAIN = {0,10,15,20,40,15,20,10}
danger (not for type 6): for each unit within 1..4 (slot order) with hostile(self, that) and not in D:
              base -= (cnt*3)/2 ; cnt++            -> 0,1,3,4,6,7,... cumulative
if type == 5 or cnt == 0:                          (cnt = danger count, NOT "no target in reach")
    nd = min distance to any hostile unit (alive, mode != 7; disabled ones count), 999 if none
    if type == 6: nd *= 2
    type 5: base += nd           others: base -= (nd - 4)
```

### 8.x.4 Weapon score (only if not acted and not in D)

`mn..mx` = ITEM[weapon] `+0x2a`/`+0x2c`. For every unit in slot order within distance mn..mx of the tile (any unit, hostile or not):

```text
w0 = 20 (types 2,3,4 and others), 5 (type 5), 40 (type 6)
(quirk) type 2 on its own tile: for each unit of that list, attackable or not: base := 0 and w0 += 10
        (the own-tile +10 is wiped as soon as any unit is in weapon range; w0 grows by 10 per unit seen so far)
skip unless attackable(tile, that): hostile(self,that), that alive, not mode 7,
        weapon class != 3 -> |h(tile)-h(that)| <= 4;  class 1 -> same row or column as the tile
w  = (that.state == 7 charmed) ? 5 : w0
d  = dir_between(tile -> that); bonus = 8 if d == that.facing (back), 0 if (d^3) == that.facing (front), else 4 (side)
type 5: bonus /= 4
charmed party unit (mode 0): if tile, that and unit share x or share y, and dist(unit, tile) >= 3: bonus += 40
total = w + bonus
table[that] keeps the best (tile, total); cell.weapon = max total, cell.target = that entry (strict '<': first unit wins ties)
```

### 8.x.5 Spell score (only if not acted, not in D, not silenced; each learned spell i = 0..9)

Skipped when id == 0, state == 6 (silence blocks everything, skills too), MP < |cost| (cost = |`MAGIC+0x16`|), id == 31, or shape not in 0..4. Units in the area are taken in slot order from the *current* unit table (the caster still counts at its old tile).

| shape (`MAGIC+0x32`) | cast tiles t (cy outer, cx inner) | area around t |
|---|---|---|
| 0 | distance min..max from the candidate tile, cell attr0 == 0 | distance 0 |
| 1 | same | 0..tier, tier = 0/1/2 for (level - learn level) < 10 / < 20 / else |
| 3 | the candidate tile only | distance min..max |
| 4 | the candidate tile only | 0..9999 (everything) |
| 2 | line, see below | - |

For shapes 0,1,3,4: `v` = running total over the units of the area. A dead unit or object (mode 7) is only considered when the side filter agrees with `hostile(self, that)` (side 1 -> yes for dead/objects, side 0 -> no, side 2 -> always). Per-unit contribution by spell id (`H` = hostile(self,that), `centre` = unit stands on t):

| spell ids | contribution |
|---|---|
| 13, 45 (cure all) | if !H and state != 0: **assign** v = 60 poison, 50 sleep, 80 petrify, 70 frozen, 80 charm, 60 paralysis (silence, dead: unchanged); then if v > 0 and centre: v += 1 |
| 32, 40 (heal) | if !H, alive, not mode 7, hp < maxHP: v += (maxHP-hp)*100/maxHP; then if v > 0 and centre: +1 |
| 41 (revive) | if !H and (dead or mode 7): **assign** v = 100 (a chest or a dead party unit counts for an enemy caster) |
| 47 (full heal) | if !H: dead/mode 7 -> v += 40, else v += (maxHP-hp)*10/maxHP |
| 55, 81 (drain) | if caster hp < maxHP and H: v += (caster maxHP - hp) - that.MGR/10 |
| all other ids (damage, status, 1-12, 14-31, 33-39, 42-44, 46, 48-54, 56-80, 82-89) | if H: v += 30 (type 6: 50), +1 if centre; then -20 if the target already has the status: ids 11,12,78 state 5; 50 state 2; 52 state 7; 53 state 3. If !H (ally, or the caster itself): v -= 20 (type 6: 10) |

After the area: `if v > 0 and the candidate tile is the unit's own tile: v += 5`; `v -= i*10` (list position); if `v > cell.spell` store id, t, score (first t in scan order wins ties). Ids such as 22 (heal-like) fall in the "other" row, i.e. the AI treats them as attacks and never casts them on allies.

Shape 2 (line): units within min..max of the candidate tile, excluding dead, mode 7 and the caster, side-filtered (side 2 passes, else `(side==0) == H`), and sharing the tile's x or y.

- `dir = dir_between(tile -> that)`.
- Hostile: `arr[dir] += 20` (type 6: 40), minus 20 for ids 72 / 73 / 74 / 75 when the target is already in state 5 / 2 / 8 / 4; id 77 also walks the line tile by tile (`0x4371ff`: cell exists, attr0 == 0, inside the world rect) and drops the target if the ground rises on the way.
- Not hostile: `arr[dir] -= 40`.
- The last unit seen in a direction supplies that direction's cast tile.
- The best direction needs `arr > 0` (first maximum wins, i.e. lowest direction code) and `> cell.spell`.
- No +5 and no `-i*10` here.
- Id 62 is skipped.

### 8.x.6 Tile total, tie-breaks, action

- `total = base + max(cell.weapon, cell.spell)` (signed words).
- Best tile: highest total; on equal total the smaller Manhattan distance from the current tile; remaining ties go to the first scanned (dy outer from -10, dx inner from -10). The initial best is -9999, so a tile worth exactly -9999 is never taken; with no candidate the unit stays.
- Action at the chosen tile `c`: if `c.spell_id != 0 and c.spell > c.weapon`: on the unit's own tile cast it at the stored cast tile (MP -= |cost|, acted = 1); **on any other tile only walk there and face the cast tile** (`face = dir(dest -> cast tile)`, no action; the replay rule then runs the unit again).
  - Else if `c.target != 0`: walk there and use the weapon on table entry `c.target-1` (target tile = that unit's tile).
  - Else: walk there and face the nearest hostile (strictly smaller distance wins; the exe's initial minimum ([`ebp-0x24`] of `0x40a4a3`, compared at `0x40a78e`) is an uninitialised local.
  - **Traced (FS1 1-25 sweep P5): the original never turns these units** - stationary enemies keep their facing - so the port uses 0 (`d < 0` never true); the old 999 turned 31 enemies in 11 events to the nearest hostile).
- Then path `0x401000`, `0x403e21` (battleNN) and Execute. The AI never uses items.

### 8.x.7 Summary per type

| type | own-tile term | weapon w | danger | approach / flee | terrain |
|---|---|---|---|---|---|
| 2 guard | +10 (wiped to 0 when any unit is in weapon range; w0 +10 per unit) | 20 | yes | -(nd-4) if no danger | /10 |
| 3 stationary | only tile reachable (no flood) | 20 | yes | - | /10 |
| 4 aggressive, charmed party (0) | - | 20 | yes | -(nd-4) if no danger | /10 |
| 5 retreat, after acting | +10 only if no active hostile within 4 | 5, bonus/4 | yes | +nd always | /5 |
| 6 charger | - | 40 | **no** | -(2nd-4) always | /10 |

### 8.x.8 Open points

- RESOLVED: the first 4 magic words of units with id >= 10 are `RACE+0x4e..0x55` (a spell list, not a name); `unit_enemy_spells()` in rules.c fills them in AddUnit and again in battle_start (loaded saves lose them because save.c stores a name there).
- The status-avoid ids of the "other" row do not all match 7.4: id 50 checks state 2 (poison) although 7.4 lists 50 as petrify (not verified against the MAGIC names).
- The byte tables were decoded for ids 11..78 (status penalties) and 13..81 (cases); ids outside them are "other / no penalty".

### Harness: required-killer bosses

When SYS 46 revives a hook target because the acting unit was not U, it records (target, U) in `Game.req_tgt/req_killer` (test aid only, reset in `battle_start`).

- In `--autobattle` planning (`auto_att_value`), party units other than U get zero value for hitting that target (weapon and spell), while U gets +300 and so prioritises and walks toward it; a fallen U is revived by the long-fight aid even if its id is above 9.
- The first kill attempt by a wrong unit still triggers one revive, which is how the pair is learned.

Planning details: required killers act last in the party phase (others wound, killer finishes); non-killers get -60 for tiles adjacent to the boss so they do not wall it in; non-killers never land a blow that would leave the boss within the killer's damage. Verified (turbo, 900 s): EV12 won=13 lost=0, EV13 won=12 lost=0, EV16 won=2 lost=0, no stalemates (before: ev12 5/1, ev13 3/1 stalemate on the beat22 boss of the EV14 battle, killer unit 2).

## Battle overlays and battle palette (FS.EXE and FS1.EXE share all of it; FS2 addresses, FS1 in brackets)

- **Tile highlights** are not blended: the map redraw (`0x41b51a`, pass flag 2 = the ground layer of the cell, before the
  sprites of its diagonal) asks `0x4013f8(x,y)` for a pattern and draws it with the colour key at the tile centre
  (-8 x height). The answer comes from the 21x21 range grid (`0x46290c`, cell = {u16 reach value, u16 mark}): mark 1 -> anim
  `ENEMY` (pattern 20, reds), mark 2 -> `FRIEND` (pattern 19, blues); an unmarked reachable cell is `FRIEND` too (own tile
  or empty tile; occupied tiles give none). Marks: weapon reach marks the tiles of attackable hostile units (1); a spell
  marks every tile of its range, 2 when `MAGIC+0x30` == 1 (allies) else 1 (`0x4025e6` / `0x4026eb`). The grid is built per
  player phase 1/3/4 and freed (`0x4013d2`) for the facing phase.
- The patterns are plain frames of SYSTEM.BMP, already **stippled** (every other pixel, colour key 249): frame 19 (move)
  uses indices `0x5a..0x61`, frame 20 (attack) `0x62..0x69` (8 shades each). No blending, no dither code: the ground shows
  through the gaps.
- **Cursor** (the mouse tile): a sprite of the SYSTEM sheet, pattern 0 (`CURSOR`, indices `0x50` `0x52` `0x53` and `0x0a`, a
  stippled blue/white diamond), plus pattern 1 (thin outline) drawn over the finished frame at the same place (`0x422510`).
- **Palette cycle** (`0x41b873` [`0x414986`], called at the end of every map redraw): in phases 1, 2, 3, 4 and 7 and at least
  60 ms after the last step, the 16 colours of `0x481060` (the sheet's `0x5a..0x69` relocated to `0xd0..0xdf`, see `0x44017b`)
  rotate by one entry inside each group of 8 (entry i := old entry i-1, entry 0 := old entry 7) and are written with
  `0x408df0(buf, 0xd0, 0x10, 0, 0)`. The result is marching colour bands on the highlight stipple.
- **Facing phase (state 2)** (`0x41f353` [`0x4180ff`]): `0x44602e(0x20, 0x70, 80 %, speed 0)` dims the map entries
  `0x20..0x90` (units `0x90..0xd0` and the UI keep their colours); leaving it (`0x41dae5` after the facing is chosen, `0x41f4ed`)
  restores 100 %. No other palette change belongs to the player phases. The battle start (`0x41ff7e`) itself touches no
  palette; battle weather is a separate map feature, see "Map weather" below (ported: `src/weather.c`).
- Port: `Field.hl` kinds `HL_FRIEND` / `HL_ENEMY` (field.h) are drawn with the `FRIEND` / `ENEMY` anims of SYSTEM.APD
  (field.c `draw_hl_tile`); the cursor is `CURSOR` + pattern 1; `apd_hl_cycle` (apd.c) rotates the sheet's `0x5a..0x69`
  master colours (every >= 60 ms of drawn highlights, `Field.hl_phase`), graded through palfx in FS2; `battle_update`
  dims `palfx_set_all(0x20, 0x70, 80 %)` while `BS_FACING`. FS1 now also runs the palette model (palfx_on = 1, identity
  state, `palfx_reset(0)` at start) so that its facing phase dims like the original. Test aid:
  `FARLAND_SHOW_RANGE=1|2|3|100+spell` shows reach / facing / weapon targets / spell range for the first party unit at the
  start of each player phase (screenshots in `out/ovl_shots/`).

## Map weather (FS1 `0x41adb0`, FS2 `0x420aea` case 4) - H

Weather is a per-map overlay of the field screen (not a battle feature: it also runs in script scenes on those maps); the map number
(`STAGEnn`) selects it. It uses the shared RNG (`rand`, `0x43d0c8` / `0x445218`) and no sound. The port draws it in `field_draw`
(`src/weather.c`) with a private RNG (the original's draw count depends on the frame timing anyway, so sharing the battle stream would
make battles non-reproducible).

- **FS1** (`0x41adb0`(now, draw), map number [`0x45cfb8`] - 8 -> byte table `0x41b2e3` -> jump table `0x41b2d7`): maps 8 12 13 14 28 78 = **snow**,
  map 16 = **rain**; everything else none. 60 particles (`[0x45ccb8] = 0x3c`), images `MAP/SNOW.BMP` (48x16: three 16x16 flakes, key = pixel 0,0)
  and `MAP/RAIN.BMP` (key = pixel 0,0), loaded at the first use with the palette relocated like a map sheet. Drawn over the finished frame (before the
  UI layer), stepped when `now - last >= 50 ms` (one step per call). Skipped when the option `DisableEffectAnime` ([`0x45cf9c`]) is set.
  - Snow init: `x = rand(740) - 100`, `y = rand(480)`, `state = rand(6) + 8 * rand(100)`. Type = `state & 7` (0..5), counter = `state >> 3`.
    Frame = row `type / 2` of SNOW.BMP. Draw at `x + amp[type] * sin(10 deg * counter) + counter`, `y` (`0x43e31c` = integer `r * sin(deg)`, table `0x44efcc`
    = trunc(65536 sin)). Step: `y += dy[type]`, `state += 8`; while `y >= 480`: `x = rand(740) - 100`, `y -= 488`, `state &= 7`.
    `amp = {2, 8, 4, 10, 8, 16}` (`0x44d638`), `dy = {1, 1, 1, 1, 2, 2}` (`0x44d63a`).
  - Rain init: `x = rand(640)`, `y = rand(480) - 48`, `state = rand(15)`. Every drop is drawn as the cell (0, 0, 16, 32) of RAIN.BMP (the original
    never offsets the source rect: only the slant differs). Step: `x += dx[s]`, `y += dy[s]`; while `x + 16 <= 0`: `x += 656`; while `y >= 480`: `y -= 528`
    (no new random numbers). `dx = {-5 -4 -3 -2 0 | -9 -7 -5 -4 0 | -12 -9 -7 -5 0}`, `dy = {32 x5, 48 x5, 64 x5}` (`0x44d5fc`).
- **FS2** (`0x420aea`(now, x, y, draw), stage [`0x46f188`] - `0x10` -> byte table `0x422177` -> dword table `0x42214b`; called per frame with draw = 1 from the
  background-layer builder `0x42091d` and with draw = 0 from the tick `0x422926`): the same function holds the other animated map backgrounds
  (stage 16 / 21 / 33 / 42 / 48 / 52 / 53 / 54 / 57 water, carts, drifting sky ...); the only weather is **case 4 = maps 35 36 37 78** (`0x4211b5..0x4215a6`):
  a **storm sky** drawn on the background layer `0x463640` (behind the map tiles, fixed to the screen, layer cleared to colour 0 first):
  - `MAP/ST35B.BMP` (`640x480`, key = pixel (639, 431)): 11 cloud strips, strip i = source rows `32 i + 16 min(i, 5)` .. + (`0x30` if i < 5 else `0x20`), width
    `640 - 32 i`, tiled horizontally from `off[i]` at screen y = `16 i`, drawn from i = 10 down to 0. Update: `off[i] += 11 - i`; while `off[i] > 0`: `off[i] -= 640 - 32 i`.
  - `MAP/ST35C.BMP` (`320x384`: 5x2 lightning cells of 64x192). Counter `c = [0x46f168]`: each update `if c > 0: c--`, then `if rand(c + 1) == 0` (always at c = 0):
    `bolt x = rand(640)`, `c = 10`, and **in a battle (mode word `0x47020c` == 1) the flash**: `0x408df0(St35c palette entries, 0x20, 0x70, speed 0)` (map entries `0x20..0x8f` take the
    bolt image's colours: the whole map is recoloured blue/white), then `0x408df0(master, 0x20, 0xb0, speed 2, 1)` (fade back, 2 ms per step = 256 ms). While c > 0 the bolt cell `c % 10`
    (col `(c%10)%5`, row `(c%10)/5`) is stamped at x = bolt x, y = `0xa0` and `0x160` (drawn before the clouds, so the strips overlap it). Expected interval between strikes: uniform 1..10 updates.
  - Timing: the exe gates the update with `now - [0x46f20c] >= 50 ms` but never stores `now` for this case, so it runs once per main-loop spin; the port uses the intended 50 ms.
  - Not reproduced exactly: the bolt is blitted opaque into the shared `0x20`.. palette range (it only looks like a bolt while the flash palette is up); the port keys black out and
    draws it in its own colours.
  - Case 9 (`0x421db2`, with its own flash `0x422037`: 1/50 per frame, 4 images, palette fade 8 ms) is unreachable: the stage table only maps stage `0x60` (no such map) to it.
- **FS2 animated sea (cases 3 and 5 of `0x420aea`, maps 33 / 42 and 48 / 57; src/weather.c `WX_WATER`)** - H, checked live against the original (ship map of event 14, 5 camera offsets):
  the sea is not part of the map sheets (their sea area is the colour-key index 249, and STAGE57 has no background picture), it is six 340 x 170 frames loaded at the first call by `0x4221c8`
  (`St<nn><c>.bmp`, palette relocated to the map range, no colour key) and tiled over the background layer `0x463640` with `x = (X % 340) - 340 ... < 640 step 340`, `y = (Y % 170) - 170 ... < 480 step 170`
  (C remainder). Letters: map 48 `c..h`, map 57 `f..k` (`0x63` + 3 when the map is not `0x30`), maps 33 / 42 `c..h`. `(X, Y)` = the parallax background origin when the map has a background picture
  (`0x420992` skips the computation otherwise), so with none **the grid is fixed to the screen at (0, 0)** (the original shows the same water phase at every camera offset; maps 33 / 42 never use the origin).
  Tick: the frame index [`0x46f13c`] steps 0..5 when more than 200 ms passed (draw flag 0, `0x46f20c` := now). Before this the port drew a black sea (the layer was never filled).
- **Map background animations - every case of the two jump tables** (FS2 `0x420aea`, FS1 `0x419766`; `src/weather.c`, `map_set_bg_shift` / `map_pal_*` in `src/map.c`). Order of the
  FS2 layer builder `0x42091d`: the layer is cleared to colour 0, the map's background picture is drawn at the parallax origin, **then** `0x420aea`(now, x, y, draw = 1) draws on top
  (`weather_draw_stars` = the after-background hook in the port; maps without a picture are drawn by `weather_draw_back`); `0x422926` calls it per frame with draw = 0 (state step).
  Status: **done** = ported, **n/a** = nothing visible, **open** = not ported.
  FS2 (stage = [`0x46f188`], case = byte table `0x422177`[stage - `0x10`], 11 cases):

  | case | stages | what | status |
  | --- | --- | --- | --- |
  | 0 (`0x420b45`) | 16 | candle flames: `St16d` / `St16e` (240 x 288, key = pixel (0,0)) blitted over the bg picture (the church) at (x + `0x3f0`, y + `0x80`); frame [`0x46f13c`] 0..4 each > 100 ms, image = frame < 3 ? frame : 1, and image 2 does not exist (frame 2 shows the plain picture) | done, **verified live** (LOAD_MAP 16 + a spawned unit that scrolls the camera to the altar, `bgstage.py --spawn`: the candles sit at bg origin + (`0x3f0`, `0x80`), position and flame image pixel-identical to the port's (box around the candles, 0 % of the pixels differ by > 4); the gate compares with `0x46f20c` which nothing stores for this case: the exe steps once per main-loop spin (guest: frame word changes every ~10 ms), the port once per presented frame, see "Spin-rate stepping").

  - **Frames 0 and "none" verified live** (`bgcandle.py`: the frame word [`0x46f13c`] held at 0..4 by rewriting it every 0.2 ms, Ctrl+F5 captures; three distinct flame states appear, the picture shows the held value or its successor (tick then draw in one spin): frame 0 = image 0 (the rare state), 1 = image 1, 2 = the plain picture, 3 = image 1; the port forced to each frame (`FARLAND_FORCE_CANDLE=n`) renders pixel-identical states in the same order: 0 -> the original's state C, 1 -> A, 2 -> B, 3 and 4 -> A) |

  | 1 (`0x420cb2`) | 21 | looped `WAVE\SPECTATE.WAV` (crowd noise, DirectSound Play(looping)), loaded once, freed with the map | done (`audio_play_loop`, own mixer channel at the SFX volume) |
  | 2 (`0x420cf7`) | 23 26 52 | the bg picture is rotated one pixel column to the left every >= 100 ms (all rows memmove'd, `now` stored; counter `0x46f0d0` mod width).

  - Stage 52 also draws `St52c` at (x, y) and `St52d` at (x + `0x190`, y) (400 x 480, key (0,0): mountains) over the picture | done, **verified live** (stage 52: pixel match incl. the mountains; guest cadence 99.9 ms; stages 23 / 26 share the code) (the picture is drawn in two parts, `map_set_bg_shift`) |

  | 3 (`0x421065`) | 33 42 | animated sea, grid fixed at (0,0) | done (previous commit) |
  | 4 (`0x4211b5`) | 35 36 37 78 | storm sky + lightning | done; **layout verified live** (stage 35: cloud strips match the original's position / phase to a few px; the black void below y = 190 is correct; the lower strips looked ~3 % brighter in the port: not the palette (St35B has exactly St35A's palette) but the capture, see "Capture colour quantization" in `docs/formats/map-palette.md`) |
  | 5 (`0x4219a6`) | 48 57 | animated sea anchored at the bg origin | done (previous commit) |
  | 6 (`0x4215b5`) | 53 | returns "redraw" every 10 ms while the screen-shake amplitude [`0x46f1a4`] != 0 (the quake of the script op); no pictures | n/a |
  | 7 (`0x4215ea`) | 54 | mine-cart ride, all fixed to the screen: ground `St54d` (1024 x 1408) window (640 x 480) at source (gx, gy) -> (0,0) plus, when gx < 0, the window shifted by (+1024, -512) (clip as `0x409554`); rails `St54c` (192 x 480, key) from (rx, ry) in steps (+192, -96) while x < 640; cart `St54b` (2 x 2 cells of 176 x 112, key) cell (f & 1, f >> 1) at (`0xe0`, `0xb8`).

  - Start gx = `0x180`, gy = `0x140`, rx = 0, ry = `0x120`, f = 0.
  - Step every >= 50 ms (`now` stored): gx -= 2, gy += 1 (gx < `-0x280`: gx += `0x400`, gy -= `0x200`); rx += `0x18`, ry -= `0xc` (rx > 0: rx -= `0xc0`, ry += `0x60`); f = (f + 1) & 3 | done, **verified live** (stage 54: ground, rails and cart cell pixel-identical to the original's capture; guest cadence 49.9 ms; the state words follow these formulas) (before: 95 % black) |

  | 8 (`0x421b2b`) | 69 | three sky strips on the lower part: images `St69c..h` (480 x 112, key), layer i = 2, 1, 0 (far to near) draws images 2i / 2i + 1 alternately from x = X + off[i] (X = bg origin x) in steps of 480 at y = `0x190` - 64 i; off[i] += 3 - i every >= 50 ms (not stored), `while off > -0x1e0: off -= 0x3c0` | done, **verified live** (stage 69: strips and image alternation pixel-match the original; **the original steps every main-loop spin** (4.5 ms in DOSBox, the gate is never stored), the port steps once per presented frame, see "Spin-rate stepping") (before: lower 80 % black) |
  | 9 (`0x421db2`) | 96 (no such map) | unreachable | n/a |
  | none (table value 10) | all other stages | - | - |

  **Spin-rate stepping (decision).** Where the exe never stores `now` (FS2 cases 0 and 8, FS1 case 0) the gate stays open and the animation steps once per main-loop spin.

  - The loop (FS2 `0x429a55..0x429bd0`, FS1 `0x421d3c..0x421e9d`) is `PeekMessage; if none: timeGetTime; dispatch on the mode word; loop`: no Sleep (not even imported), WaitMessage, vsync wait or frame limiter anywhere, and a map tick that returns "redraw" repaints the whole layer on every spin.
  - So on real hardware the rate is the machine's redraw rate (a late-90s PC: well above 60 steps / s; DOSBox: 1.7 / 4.5 / ~10 ms).
  - The faithful choice, now implemented, is no time gate: one step per presented frame (`weather_update` call), i.e. 60 steps / s on a 60 Hz display (candle flame cycle of 5 frames = 12 per second, sky strips 3 / 2 / 1 px per frame, shimmer 12 cycles / s); the former 100 / 50 ms gates were an assumption about the intended speed that the code does not support.
  - The gated cases (stored `now`: 50 / 100 ms) are unchanged and were measured exactly in the guest.

  Live check (tools/origtrace/bgstage.py + bgport.py + bgmatch.py + bgcadence.py: the original on a hidden-desktop DOSBox, `LOAD_MAP n` from an injected script, Ctrl+F5 captures + guest state words, compared with port frames at camera 0,0 and no units):
  FS2 54 / 69 / 52 pixel-identical (only the two party sprites differ), 35 layout matches, 16: the candles (bg origin + (`0x3f0`, `0x80`)) are off screen at camera 0,0; `bgstage.py --spawn "terrace,1001,12,8,open"` (SCROLL_UNIT on a spawned object) brings the altar into view in both the original and the port (`objport.py`): **verified**, see the table.
  Cadence in the guest: case 7 (54) 49.9 ms (stored gate), case 2 (52) 99.9 ms (stored), but **cases 0 and 8 (16, 69) change at every main-loop spin** (1.7 ms / 4.5 ms / ~10 ms in DOSBox): the exe never stores `now` there (see "Spin-rate stepping").
  FS2 stage 90 (church scene of event99 `church:`): `St90a.bmp` is **not in the FS2 data** (only ST09A..D); the original's LOAD_MAP returns early at `0x41bacf` when the bg picture fails to load, so the scene has no map. The port shows a black screen; nothing to fix.
  FS2 stage 26 (rotating sky, 5 sheets, grass meadow) renders as designed (9 % black = tree shadows); stage 35 / 36 black lower part is the storm void (strips cover y < 192).
  FS1 (map = [`0x45cfb8`], case = byte table `0x41aaae`[map - 1], 9 cases; the snow / rain function `0x41adb0` is separate and done):

  | case | maps | what | status |
  | --- | --- | --- | --- |
  | 0 (`0x41979d`) | 1 6 9 81 89 95 | palette shimmer: every step the map-palette entries `0x82..0x87` (sheet colours 108..113) take the colours T[phase] of table `0x44d51c` (116 / 117 / 118 / 119 permutations), phase + 1 mod 5.

  - Runs on a tick (draw = 0) only when the mode word `0x45de6c` != 4 (**not in a script scene**), [`0x45cfc4`] == 0, [`0x45cfdc`] != 2 and no palette fade is running (`0x40859e`: the fade weight [`0x44d300`] == `0x80`); **no time gate**: one step per main-loop spin | done (`weather_update_map`, `map_pal_copy`; once per presented frame, same gates as the waterfall) |

  | 1 (`0x41998b`) | 16 22 64 | the bg picture (clouds) rotates one column per 50 ms; map 16 only: in battle (mode 1) 1/50 per frame a lightning picture (`St16C..F`) at a table position, sound `magic04` and a palette flash (`0x20`.. to white and back) | rotation done; lightning done (`pic_flash`, `weather_update`): in a battle 1 / 50 per layer build (= per presented frame, see "Spin-rate stepping"): picture i = rand(4) of `St16C / D / E / f` (opaque, blitted into the bg layer at x = bg origin + {496, 0, 144, 0}[i] - rotation + 950 (-950 when >= 640), y = origin + {48, 48, 192, 16}[i], shown for that one layer build = one presented frame), sound `magic04` with the pitch lowered by {200, 400, 1000, 1400} Hz (`audio_play_sfx_rate`), and for i < 2 the palette flash: entries `0x20..0x8f` := the bg picture's palette, `0x90..0xcf` (characters) to 40 %, fade back at 8 ms / step.

  - Gates, **all verified live**: draw path only (`rand(50)` is drawn per layer build, not per 50 ms), mode word `0x45de6c` == 1, [`0x45cfdc`] == 0, **no palette fade running** (`0x40859e`), the picture loaded.
  - **Verified live** (`bgbolt.py`: event 16 `restart` = the battle on map 16 in mode 1, RNG seeds `0x44efb8`.. rewritten every 2 ms so each build strikes with picture i; `boltpos.py` locates the picture and the cloud picture in the Ctrl+F5 capture: bolt x - cloud shift = LX[i] and bolt y - bg y = LY[i] for pictures 0, 2, 3 (the exe tables `0x44d598` = {496,48, 0,48, 144,192, 0,16}), picture 2 / 3 at 0.98 / 0.90+ pixel match; picture 1 shares the code, not caught), pitch table `0x44d5ec` = {-200,-400,-1000,-1400} read from the exe.
  - **Palette flash verified live** (`bgpal.py`: a battle on map 16 with units, RNG forced; guest palette buffers `0x450ad0` current / `0x450ed0` base / `0x4512d4` target and the fade weight [`0x44d300`] read per tick): at a strike entries `0x20..0x8f` hold the bg picture's palette entries `10..0x7f` (the shared map palette; 112 / 112 entries equal, shift `0x16`), entries `0x90..0xcf` hold base * 40 / 100 truncated (64 / 64 entries), target = the base palette; the fade runs at speed 8 (start stamps of successive flashes exactly 1024 = 128 * 8 ms apart, weight steps every 8 ms, 128 steps = 1024 ms guest time), the interpolation `cur + (tgt - cur) * w / 128` truncating toward zero = `palfx_rgb`; a new strike starts 1..70 ms after the fade ends (the next layer build).
  - All as the port's `pic_flash` / `palfx`.
  - With the fade gate, after a picture 0 / 1 strike no new strike can start until the 8 ms-per-step fade back is done (the port now gates with `palfx_busy`) |

  | 2 (`0x419869`) | 19 | waterfall: palette entries `0x88..0x8f` (colours 114..121) rotate by one every 50 ms; `WAVE\FALL.WAV` looped, played 2000 Hz below its own rate.

  - Gates as case 0: **no rotation in a script scene** (mode word 4: the guest's work buffer `0x45c928` stays zero while the script runs), none while a palette fade is running | done, **cadence verified live** (field mode on map 19 after the script ends, `bgstage.py --noexit`: the stored stamp [`0x45d01c`] advances by exactly 50 ms per step, 238 steps over 12 s, mean 50.0 ms; the entry `0x88` sequence is F G H A B C D E (file order of sheet colours 114..121 = F G H A B C D E), i.e. entry i := entry i + 1, period 8 = the port's `map_pal_cycle`) |

  | 3 (`0x419da3`) | 23 | 80 sparkles of `st23b.bmp` (32 x 32 cells, random positions on a 32 grid, frame table `0x44d5b8`, every > 100 ms) drawn over the filled layer (the 1 x 1 bg picture is wiped by the fill; cells are blitted opaque) | done (`WX_SPARK`): x = (rand(`0x500`) & ~31) - `0x140`, y = (rand(`0x3c0`) & ~31) - `0xf0` (`and al, 0xe0` only masks the low byte), column rand(10), frame rand(20) -> +1 per > 100 ms, respawn past 20, cell row table {4 3 2 1 0 0 0 0 0 1 2 3 4}, frames >= 13 hidden |
  | 4 (`0x41a031`) | 24 | the layer is filled with colour `0x20` (sheet colour 10 = (1,1,1)) after the 32 x 32 picture | n/a (black, as drawn) |
  | 5 (`0x41a054`) | 25 61 76 | star field | done (previous commits) |
  | 6 (`0x41a6aa`) | 30 31 32 | fill colour `0x20` / `0x3f` / `0x31` (all black), two animated sprites of the bg picture (`0x40` x `0x50` cells, frames 0..5) and a 1/200 lightning flash with `magic04` in battle | done (`WX_TWIN`): the fill, then sprite A = cell (f, row 0) of the picture sheet (448 x 160, key pixel (0,0)) at tile (12, 15) screen position - (`0x20`, `0x70`), sprite B = row 1 at tile (16, 15) - (`0x20`, `0x88`) (wall torches); f = 0..6 steps per > 50 ms; the flash is the map 16 one (`pic_flash`, verified live for map 16: same code `0x41a7f6`); **the flash is gated by the current EVENT number [`0x45cf8c`] in 40..49** (`0x41a787`: `cmp [0x45cf8c], 0x28 / 0x31`), so the battles of events 30..39 on maps 30..32 never flash (`weather_set_event`, called from `game_start_event`'s event load); the roll is `rand(200)` per layer build on the draw path (the frame step call returns before it): the port rolls once per presented frame, the frame counters still step per > 50 ms |
  | 7 (`0x41a490`) | 77 | fill colour `0x80` (sheet colour 106 = (1,1,1)) | n/a |
  | 8 (`0x41a4b5`) | 82 99 | the bg picture rotates one column per 60 ms | done |
  | 9 (`0x41aa7f`) | the rest | - | - |
  **FS1 map 16 layout (checked, no port bug).** After the `restart` injection the original showed only sky at camera (0,0): the injected save has no unit 1, so `SCROLL_UNIT 1` leaves the scroll at (0,0) (the port's own restart scene scrolls to (448, 688) because the unit exists).

  - The port's `--stage 16` at camera (0,0) is sky only as well (FARLAND_STAGE_SCROLL=0,0), so both agree.
  - A scene that really moves the camera (`bgstage.py --game 1 --stages 16 --spawn char_02f,1001,20,20,EVENTA`, compared with `objport.py`): the sky / ground boundary and the graveyard tiles are at the same pixels in the original and the port (only the cloud rotation phase and the rain differ).

  Palette flash / candle checks: `bgpal.py` (battle with units on map 16: set the injection with `restart` re-pointed to the real battle start at offset 6716 = LOAD_MAP 16; the battle start waits for a key before mode 7 -> 1) and `bgcandle.py`.
  FS1 live (same tooling): map 23 (fill + sparkles) matches (only the random sparkle cells differ; 0.1 % of the pixels), map 30 torches pixel-identical (both sprites, position, frame), guest cadence 50.6 ms and both counters step together; map 16 clouds match at the guest's rotation count and step every 50.0 ms.

  - The sparkle frames of case 3 only advance when the layer is rebuilt (the update sits in the draw = 1 path, the per-frame tick returns 0 so it never requests a redraw): in a still script scene they are frozen (guest: constant for 6 s), in a battle the constant redraws make them run; the port always animates.
  - The FS1 lightning (map 16 / 30..32 battles) needs mode 1: provoked with `bgbolt.py` (see case 1 of the FS1 table; maps 30..32 not checked).

  Window glass of FS1 map 30 (sheet C palette index 17) was black in the port and (32,16,56) in the original: the original has ONE shared 256-colour palette for all map images and the **last sheet in the file's sheet list** defines it (not the first); fixed, see `docs/formats/map-palette.md` (live: FS1 30 / 31 / 32 / 47 now match; the background sky of map 47 was a completely different colour before).
- Test aids: `FARLAND_FORCE_CANDLE=n` (FS2 stage 16: hold the candle flame frame n), `FARLAND_FORCE_BOLT=i` (FS1 map 16: every layer build strikes with lightning picture i, like the live check that forces the exe's RNG), `bgstage.py --noexit` (the last stage ends the script after FADE_IN: the original then runs the scene in its field mode, not the script mode 4), `FARLAND_STAGE_SCROLL=x,y` (camera of --stage), `FARLAND_STAGE_EVERY=prefix` (every frame as prefix_NNN.bmp); `FARLAND_TRACE_WX=1` logs the map selection and every flash; `FARLAND_STAGE_FRAMES=N` (with `--stage N --fs2 --shot`) draws N frames 50 ms of virtual time apart before the shot (`--fs2` is needed for the FS2 backgrounds).
  - FS1 battles with weather: events 8 12 13 14 (snow), 16 (rain); FS2: events 16 17 (maps 35 36 37 78).
