# Battle effects and popups: data survey (FS1)

Scope: `gamedata\FS\DATA\MAGIC.DAT`, `gamedata\FS\SPRITE\*.APD` and `*.BMP`, and the top level of `gamedata\FS\WAVE`. Read-only analysis. Reproduce with `python tools/fx_report.py` (prints the raw Markdown tables this file is based on). Helpers used: `tools/dump_apd.py` (`parse`) and `tools/dump_tables.py` (`decode_str`, Big5 first with Shift-JIS pairs marked `«»`).

Confidence tags follow `docs/formats/tables.md`: **confirmed**, **likely**, **guess**.

---

## 1. MAGIC records and their sprites

- MAGIC.DAT has **90 records of 54 bytes** (FS1). Names are Big5 at `0x00`. Records whose name is Shift-JIS show `«»` around each pair. Some names carry trailing bytes that do not decode (for example record 1 shows `«ト»`); the names are otherwise as stored.
- The ASCII animation ID is at `0x22`. A value of `0` (or an empty field) means no animation ID.
- **62 records have an ID. All 62 have a matching `SPRITE\<ID>.APD`. No ID is missing a sprite, and no ID resolves only to a `.BMP`.** The 28 records without an ID are: 0 (none), 6-8, 14-18, 26-28, 31, 36, 39, 42-43, 46, 48-49, 54, 56-57, 59, 61, 63, 66, 70. Of these, 28 (靜寂), 31 (號令), 61 (猛打) and 63 (滅神亂舞) have a non-zero sound number, so they play a sound without a sprite (likely, from the record layout).
- Records 67-70 are the item-animation pseudo spells (docs/formats/tables.md). Records 67-69 reuse the HEALING, RESTORE and RESSUREC sprites; record 70 has no ID.
- Some IDs are shared: HEAT (2, 3), BURST (1, 65, 83), HEALING (22, 32, 40, 67), RESTORE (13, 45, 68), MEICIA (29, 64), BREATH_2 (72, 84), BREATH_3 (73, 85), BREATH_4 (21, 23, 74, 86), PETRO (50, 75, 87), THUNDER1 (82, 89), CHARM (52, 88), FLASH (5, 51).
- Several sprites use the anim name `F.EFFECT`, which is the usual "the spell effect" anim. Some sprites carry only animation names for the caster or target (for example `B.RUN1`), which suggests the spell reuses a character pose (likely).

The table lists every record. Columns: `sound` is the 16-bit field at `0x2e` (see section 4). `anim names` are the anim names of the APD in stored order. Anim names are shown exactly as stored, so names such as `F.F.EFFECT3` (record 62) and `F.STANDA` (record 37) are not typos in this document.

| id | Big5 name | ASCII anim id (`0x22`) | sound (`0x2e`) | sprite | anim names |
|---|---|---|---|---|---|
| 0 | «な»«し» | - | 0 | (no id) | - |
| 1 | 火燄爆發«ト» | BURST | 1 | BURST.APD | F.EFFECT |
| 2 | 溶解 | HEAT | 7 | HEAT.APD | F.EFFECT |
| 3 | 熱刀 | HEAT | 3 | HEAT.APD | F.EFFECT |
| 4 | 爆發音«ョ»«ン» | EXPLODE | 1 | EXPLODE.APD | F.EFFECT |
| 5 | 閃光 | FLASH | 8 | FLASH.APD | F.EFFECT |
| 6 | «欠»«番» | - | 0 | (no id) | - |
| 7 | «欠»«番» | - | 0 | (no id) | - |
| 8 | «欠»«番» | - | 0 | (no id) | - |
| 9 | 鳳凰 | PHOENIX | 1 | PHOENIX.APD | B.EFFECT, F.EFFECT, PHOENIX |
| 10 | 淨化 | PURIFY | 2 | PURIFY.APD | F.EFFECT |
| 11 | 凍結 | FREEZE | 2 | FREEZE.APD | F.EFFECT |
| 12 | 暴風雪 | BLIZZARD | 12 | BLIZZARD.APD | SNOW3, SNOW2, SNOW1 |
| 13 | 復原 | RESTORE | 2 | RESTORE.APD | B.EFFECT, F.EFFECT |
| 14 | «欠»«番» | - | 0 | (no id) | - |
| 15 | «欠»«番» | - | 0 | (no id) | - |
| 16 | «欠»«番» | - | 0 | (no id) | - |
| 17 | «欠»«番» | - | 0 | (no id) | - |
| 18 | «欠»«番» | - | 0 | (no id) | - |
| 19 | 美人魚 | MERMAID | 15 | MERMAID.APD | STAR, ACTION |
| 20 | 搖曳閃電 | THUNDER | 4 | THUNDER.APD | F.EFFECT |
| 21 | 急速 | BREATH_4 | 11 | BREATH_4.APD | F.EFFECT |
| 22 | 援助 | HEALING | 2 | HEALING.APD | F.EFFECT |
| 23 | 沉默 | BREATH_4 | 11 | BREATH_4.APD | F.EFFECT |
| 24 | 搖籃曲 | LULLABY | 0 | LULLABY.APD | F.EFFECT |
| 25 | 激勵 | CHEER | 7 | CHEER.APD | F.EFFECT |
| 26 | «欠»«番» | - | 0 | (no id) | - |
| 27 | «欠»«番» | - | 0 | (no id) | - |
| 28 | 靜寂 | - | 5 | (no id) | - |
| 29 | 守護天使．梅喜雅 | MEICIA | 18 | MEICIA.APD | STAR, TOUCH_DOWN |
| 30 | 石尖 | EDGE | 16 | EDGE.APD | F.EFFECT |
| 31 | 號令 | - | 19 | (no id) | - |
| 32 | 大地 | HEALING | 2 | HEALING.APD | F.EFFECT |
| 33 | 衛護 | PROTECT | 21 | PROTECT.APD | B.EFFECT, F.EFFECT |
| 34 | 毒霧 | POISON | 22 | POISON.APD | F.EFFECT |
| 35 | 地震 | QUAKE | 6 | QUAKE.APD | ROCK8, ROCK7, ROCK6, ROCK5, ROCK3, ROCK2, ROCK1, ROCK4 |
| 36 | «欠»«番» | - | 0 | (no id) | - |
| 37 | 禿鷲 | VULTURE | 14 | VULTURE.APD | CRASH2, CRASH1, F.RUN, B.RUN, F.STANDA, F.STANDB |
| 38 | 暴走駝鳥 | OSTRICH | 23 | OSTRICH.APD | F.RUN, EFFECTA |
| 39 | «欠»«番» | - | 0 | (no id) | - |
| 40 | 痊癒 | HEALING | 2 | HEALING.APD | F.EFFECT |
| 41 | 復活 | RESSUREC | 3 | RESSUREC.APD | F.EFFECT, B.EFFECT |
| 42 | «欠»«番» | - | 0 | (no id) | - |
| 43 | «欠»«番» | - | 0 | (no id) | - |
| 44 | 魔法盾 | MSHIELD | 21 | MSHIELD.APD | B.EFFECT, F.EFFECT |
| 45 | 甦醒 | RESTORE | 2 | RESTORE.APD | B.EFFECT, F.EFFECT |
| 46 | «欠»«番» | - | 0 | (no id) | - |
| 47 | 守護天使．繪黎亞 | ELICIA | 7 | ELICIA.APD | ACTION2, ACTION4, STAR, ACTION3, ACTION1 |
| 48 | «欠»«番» | - | 0 | (no id) | - |
| 49 | «欠»«番» | - | 0 | (no id) | - |
| 50 | 石化霧 | PETRO | 22 | PETRO.APD | F.EFFECT |
| 51 | 邪惡之眼 | FLASH | 8 | FLASH.APD | F.EFFECT |
| 52 | 魅力 | CHARM | 7 | CHARM.APD | F.EFFECT |
| 53 | 夢魔 | MARE | 22 | MARE.APD | F.EFFECT |
| 54 | «欠»«番» | - | 0 | (no id) | - |
| 55 | 奪命 | LSTEAL | 3 | LSTEAL.APD | EFFECTA, EFFECTB |
| 56 | «欠»«番» | - | 0 | (no id) | - |
| 57 | «欠»«番» | - | 0 | (no id) | - |
| 58 | 月光 | BLOSSM | 24 | BLOSSM.APD | B.RUN2, B.RUN1, F.RUN1, F.RUN2, F.EFFECT |
| 59 | «欠»«番» | - | 0 | (no id) | - |
| 60 | 強打 | SLASHER | 17 | SLASHER.APD | B.EFFECT, F.EFFECT, B.RUN2, B.RUN1, F.RUN2, F.RUN1 |
| 61 | 猛打 | - | 18 | (no id) | - |
| 62 | 霸王吼 | SHOUT | 20 | SHOUT.APD | F.EFFECT4, F.F.EFFECT3, B.B.EFFECT3, F.B.EFFECT3, B.F.EFFECT3, B.EFFECT4, B.EFFECT2, B.EFFECT1, F.EFFECT2, F.EFFECT1 |
| 63 | 滅神亂舞 | - | 3 | (no id) | - |
| 64 | 犧牲 | MEICIA | 7 | MEICIA.APD | STAR, TOUCH_DOWN |
| 65 | 逢迎 | BURST | 1 | BURST.APD | F.EFFECT |
| 66 | «死»«神»«の»«首» | - | 0 | (no id) | - |
| 67 | («薬»«草»«系») | HEALING | 2 | HEALING.APD | F.EFFECT |
| 68 | («状»«態»«回»«復»«系») | RESTORE | 2 | RESTORE.APD | B.EFFECT, F.EFFECT |
| 69 | («蘇»«生»«系») | RESSUREC | 3 | RESSUREC.APD | F.EFFECT, B.EFFECT |
| 70 | («毒»«消»«し») | - | 0 | (no id) | - |
| 71 | «炎»«の»«ブ»«レ»«ス» | BREATH_1 | 1 | BREATH_1.APD | F.EFFECT |
| 72 | «氷»«の»«ブ»«レ»«ス» | BREATH_2 | 8 | BREATH_2.APD | F.EFFECT |
| 73 | «毒»«の»«ブ»«レ»«ス» | BREATH_3 | 22 | BREATH_3.APD | F.EFFECT |
| 74 | «風»«の»«ブ»«レ»«ス» | BREATH_4 | 9 | BREATH_4.APD | F.EFFECT |
| 75 | «石»«化»«の»«ブ»«レ»«ス» | PETRO | 22 | PETRO.APD | F.EFFECT |
| 76 | «地»«獄»«の»«炎» | BREATH_6 | 1 | BREATH_6.APD | F.EFFECT |
| 77 | «ボ»«ウ»«リ»«ン»«グ» | BOWL | 10 | BOWL.APD | B.RUN1, B.RUN2, F.RUN2, F.RUN1 |
| 78 | «ア»«イ»«シ»«ク»«ル» | ICE | 8 | ICE.APD | F.EFFECT, EFFECT1 |
| 79 | «ト»«ル»«ネ»«ー»«ド» | TORNADO | 9 | TORNADO.APD | F.EFFECT |
| 80 | «ス»«ト»«ー»«ン» | STONE | 14 | STONE.APD | F.EFFECT |
| 81 | «ド»«レ»«イ»«ン» | DRAIN | 3 | DRAIN.APD | EFFECTA, EFFECTB |
| 82 | «ヴ»«ォ»«ル»«ト»«レ»«イ»«ン» | THUNDER1 | 4 | THUNDER1.APD | F.EFFECT |
| 83 | «フ»«レ»«ー»«ム»«カ»«ノ»«ン» | BURST | 1 | BURST.APD | F.EFFECT |
| 84 | «フ»«リ»«ー»«ズ»«カ»«ノ»«ン» | BREATH_2 | 8 | BREATH_2.APD | F.EFFECT |
| 85 | «ア»«ー»«ス»«カ»«ノ»«ン» | BREATH_3 | 22 | BREATH_3.APD | F.EFFECT |
| 86 | «ス»«ト»«ー»«ム»«カ»«ノ»«ン» | BREATH_4 | 9 | BREATH_4.APD | F.EFFECT |
| 87 | «ペ»«ト»«ロ»«カ»«ノ»«ン» | PETRO | 22 | PETRO.APD | F.EFFECT |
| 88 | «チ»«ャ»«ー»«ム»«カ»«ノ»«ン» | CHARM | 7 | CHARM.APD | F.EFFECT |
| 89 | «ヴ»«ォ»«ル»«テ»«ッ»«ク»«シ»«ャ»«ワ»«ー» | THUNDER1 | 4 | THUNDER1.APD | F.EFFECT |

Records with an ID but no SPRITE APD/BMP: 0

---

## 2. Damage numbers and popups (`SPRITE\NUMBER.APD`)

`NUMBER.APD` is the only APD with `POP_*` anims (`3DPA`, sheet `Number.bmp`, 216 frames, 178 patterns). It also holds the popup texts. battle.md section 10 lists the same names.

### 2.1 Digit anims

| anim | pattern ids used | frames used |
|---|---|---|
| `POP_0` | 0-7 | 0-7 |
| `POP_1` | 16-23 | 16-23 |
| `POP_2` .. `POP_9` | 16k .. 16k+7 (`POP_2` 32-39, `POP_9` 144-151) | same |

- Each digit `d` owns a block of 16 frames at `16*d`. Only the first 8 (`16d .. 16d+7`) are used by the anim. The other 8 (`16d+8 .. 16d+15`) are not referenced by any anim (unused).
- Pattern `k` is a single frame `k` for the sampled indices (0-7, 16-23, 144-151, 160-175 checked; the rest of the pattern table was not walked). Patterns 160 and up are multi-frame popup groups (see 2.3).
- All digit frames are **16 x 32 px**, anchor `ox = -8, oy = -16`. So the glyph is centred horizontally on the position and its bottom is at `pos.y`.

Script, for `POP_0` (every digit uses the same shape with its own frame block):

```text
S30  P0-3   M0,-16  S60  P4-7   M0,-16  S60  P0-3   M0,16  S40  P4-7   M0,16  P0
```

That is: a 30 ms first step, a hop up 16 px over two 4-frame sub-steps, then back down. Step delays are ms (`S`, confirmed in apd.md section "Open questions").

### 2.2 Composing a multi-digit number

- A digit cell is **16 px wide** for every digit (all 10 digit blocks use the same 16 px cell, confirmed from the frame rects). So the advance between digits is 16 px (likely).
- **Confirmed (FS1 `0x402cf6..0x402edd`, H):** the value is `v = result value`; `v > 0` (damage) uses the anim prefix string at `0x44d0d0` (`B_`, i.e. `B_POP_d`), `v <= 0` (heal) negates it and uses the empty prefix (`POP_d`).
  - At most 3 digits, least significant first: digit `i` is at screen x + 8 - 16 i (so the number is right-aligned on the unit, not centred), y = unit screen y - `0x40` (`0x415528` + `0x402dc8`); higher digits are skipped once the remaining quotient is 0.
  - There is **no sign or minus glyph**: damage versus heal is only the `B_` prefix anims.
  - The port (`add_num_pop`) does exactly this.
- Each digit is played with its own `POP_d` anim, so digits in one number may hop at the same time (likely).

### 2.3 Popup texts

| anim | patterns (in script order) | notes |
|---|---|---|
| `MP_UP!` | 160, 161 | MP up |
| `STR_UP!` | 162, 163 | STR up |
| `WIS_UP!` | 164, 165 | WIS up |
| `MGR_UP!` | 166, 167 | MGR up |
| `AGR_UP!` | 168, 169 | AGR up |
| `DEF_UP!` | 170, 171 | DEF up |
| `MISS!` | 172, 173 | miss |
| `WELL` | 174, 175 | well (heal or other) (guess for meaning) |
| `HP_UP!` | 176, 177 | HP up |

- Popups use a similar script (`S30`, `M0,-8` hops, `S60`), alternating between 2 patterns. The pattern frames are **16 x 24** glyphs (a few 32 x 24) with anchor `oy = -16`. Each pattern draws several glyph frames at the same origin (apd.md "Pattern"), so a popup word is a set of letter frames (likely). Pattern 160 = frames 160-164, pattern 161 = frames 165-169, and so on.
- Note that the popups use the same anim script as the digits (`S30`, `M0,-8` hops, then `S60`), so the text bobs up and down.

---

## 3. Character battle anims (`SPRITE\CHAR_xx<variant>.APD`)

The variant letter selects a file for one character. Each file holds its own set of anims. Representative races (five): CHAR_00, CHAR_02, CHAR_06, CHAR_34, CHAR_51. The RACE.DAT mapping from `CHAR_xx` number to race name was not verified.

Anim names have a facing prefix: `F.` or `B.` (apd.md). `S.DEFENSE`, `S.DOWN_DAMAGE` and `S.STAND` exist in CHAR_51A, CHAR_52A and CHAR_54A (FS1 only) but are never selected: see section 5, item 5.

### 3.1 What each variant letter holds

| variant | CHAR_00 | CHAR_02 | CHAR_06 | CHAR_34 | CHAR_51 |
|---|---|---|---|---|---|
| A | damage (`S/`, `A/`, `DOWN_`, `UP_`, `MIDDLE_DAMAGE`), `DEFENSE`, `STAND`, `COMPLETE`, `F/B.DEAD` | damage, `DEFENSE`, `STAND`, `COMPLETE` (no DEAD) | damage, `DEFENSE`, `STAND`, `COMPLETE` (no DEAD) | damage, `DEFENSE`, `STAND`, `COMPLETE` | damage, `DEFENSE`, `STAND`, `COMPLETE` |
| B | `ATTACK1-5`, `DASH_ATTACK1` (A/B/C), `RUN`, `RUN1/2`, `JUMP1/2`, `DOWN1/2` | `ATTACK1-6`, `DASH_ATTACK1` (A/B/C), `RUN`, `RUN1/2`, `JUMP`, `DOWN` | `ATTACK1-6`, `DASH_ATTACK1` (A/B/C), `RUN`, `RUN1/2`, `JUMP`, `DOWN` | `ATTACK1`, `RUN1/2`, `JUMP1/2`, `DOWN1/2` (no DASH) | `ATTACK1`, `RUN1/2`, `JUMP1/2`, `DOWN1/2` |
| C | `LEVEL_UP` (3 frames) | `LEVEL_UP` (5 frames) | `LEVEL_UP` (10 frames) | none | none |
| D | `SURPRISE`, `RUN1/2`, `WALK1/2`, `SET` | `ROLL1/2`, `SURPRISE`, `RUN1/2`, `WALK1/2`, `EVENT1B-G` | `RUNA1/2`, `WALKA/B`, `SET1/2`, `EVENT1A/B` | none | `EVENTA/B` |
| E | `CAST1A/B`, `CAST2A/B` | `CAST1A/B`, `CAST2A/B` | `CAST1A/B`, `CAST2A/B` | none | none |
| V | `BOW`, `SURPRISE`, `RUN1/2`, `WALK1/2`, `SET` | `BOW`, `ROLL1/2`, `RUN1/2`, `WALK1/2`, `EVENT1B-G` | (no BOW; walk and run only) | none | none |
| Z | none | none | none | `DEAD` (A./S./plain) | `DEAD` |
| F, G, H, I | short event and walk sets (`EVENTA`, `EVENT`, `SET`, `WALK`) | | | | |

Reading the table:

- **Attack**: variant B (`ATTACK*`). Confirmed by the anim name.
- **Dash attack**: variant B (`DASH_ATTACK1`, `A/B/C` sub-anims). Present in CHAR_00/02/06 only.
- **Run**: variant B (`RUN`, `RUN1`, `RUN2`), with walk/run variants in D and V.
- **Cast**: variant E (`CAST1*`, `CAST2*`), in CHAR_00/02/06 only. CHAR_34 and CHAR_51 have no cast anims.
- **Level-up**: variant C (`LEVEL_UP`, front facing only).
- **Damage**: variant A (`*_DAMAGE`, `S/DAMAGE`, `A/DAMAGE`).
- **Defense**: variant A (`DEFENSE`). The `F./B.` pairs are the usual facing pairs.
- **Death**: `DEAD` in CHAR_00A (`F.DEAD`, `B.DEAD`) and in variant Z for CHAR_34 and CHAR_51. CHAR_02 and CHAR_06 have **no** `DEAD` anim; confirmed (`0x4244a4` state anim table, section 7.2): a dead unit (state 1) plays `DOWN_DAMAGE` and stays on its last pattern (H).

### 3.2 ATTACK1..ATTACK6 and weapon classes

- Attack anims per race: CHAR_00 has ATTACK1-5, CHAR_02 has ATTACK1-6, CHAR_06 has ATTACK1-6, CHAR_34 and CHAR_51 have only ATTACK1. So the number of attack anims differs per race (confirmed from names).
- ITEM.DAT has a weapon field at `0x30` (attack animation group, 0..5) and at `0x32` (weapon class, confirmed in docs/formats/tables.md). Counted over the category-0 weapons:

| attack group (`0x30`) | count | weapon classes present (`0x32` value: count) |
|---|---|---|
| 0 | 55 | 0 single target: 45, 3 bow: 10 |
| 1 | 29 | 0: 13, 1 line: 11, 3 bow: 5 |
| 2 | 8 | 0: 4, 1 line: 4 |
| 3 | 16 | 0: 6, 1 line: 10 |
| 4 | 7 | 0: 7 |
| 5 | 5 | 0: 3, 2 arc: 2 |

- **Confirmed (FS1 `0x4295e4`, H; see 7.1):** `ATTACKn` has `n = ITEM+0x30` (0 -> 1, so groups 0 and 1 both play ATTACK1; group k plays ATTACKk), 6 for a charged unit (`+0x64` == 1); weapon class 3 (bow) takes ATTACK1 / 2 from `0x429731` (flat or blocked arc). The old guess "n = group + 1" was wrong. Group and class are not one-to-one (group 0 holds melee and bow items).
- **Bows**: `BOW` (variant V) is only the dialogue pose; in battle a bow user plays ATTACK1 / ATTACK2 on CHAR_xxB (`0x429731`) plus a missile sprite (confirmed, see 7.1).
- **Bow shot, reversed (FS1; V38, display list steps 13 / 14 of `w1_steps.json`).** `0x429731(sx, sy, tx, ty)` returns 0 (flat, ATTACK1 / ARROW1) or 1 (blocked, ATTACK2 / ARROW2).
  - Line: `d` = float distance (`0x423977`), `q` = `|H(t) - H(s)| >> 5` with `H` = tile record word `<< 3` (`0x4141de`), steps `n` = min(255, trunc(sqrt(d*d + q*q) * 2.3)), at least 11; `0x4237cb` samples `n + 1` tiles on the line (float32 steps, round half away from zero, last = target).  If `d < 2` and `|H(t) - H(s)| <= 16` the shot is flat.  Otherwise, for i = 1 .. n-1 (skipping the start tile; the end tile only skips the unit test): terrain `|H(i) - H(s)| > 16` -> blocked; a unit other than the shooter on the tile (`0x4239ba` = unit lookup class 5, height `0x4236d6` = 0.8 x its frame height, port `fly_bonus`) with `|H(i) + h - H(s)| > 16` -> blocked.  Otherwise flat.
  - Arrow (`0x4279a0`, called from the attack setup `0x42762e` when the class flag `0x45e0c8` is set; the sprite `Missile` APD is loaded at `0x425de3`): `0x422c4b` is a copy of the same test with `q = dh / 24` and no minimum of 11 steps until the shot is blocked, then it re-lines with n >= 11, builds the height ramp `0x423763` (computed ONCE, with the first n: n0), the lift = trunc(d * 37 * 0.7) - ramp[n/2] (only when blocked) and `0x42fc14` = parabola `z(i) = trunc(4 lift / n^2 * (n/2 - i)^2 - lift)` added to the linear screen path (`dx, dy` between the two tile screen positions `0x415528`), entries 0..n (entry n is the exact end).  The flight stops at the first tile whose ground (or unit) is higher than `H(s) + 24 - z(i) + ramp(i)` (state 1 terrain, 2 unit); `0x4308ac` turns the path into an animation: one entry per pattern step (`ARROW<flag+1>`, `F.` / `B.` + hflip as every unit sprite: ARROW1 = 1 pattern, ARROW2 = 11 patterns of `S10`), start offset (0, -24) from the shooter's sprite position.
  - Timing (display list): the arrow appears when the shooter's anim reaches its first `A` pattern (ATTACK2 pattern 25), shows one path entry per rendered frame (about 13.6 ms, 12 frames for n = 11), the HITMARK / target reaction / numbers start in the frame the arrow reaches its last entry.  The arrow stays on its last entry until the sequence ends.  A miss (result value 0) or an arrow stopped by terrain (hit unit 0) also creates a second object (`0x427c86`, anim `ARROW2` on the end tile) that plays its 11 patterns while dropping 48 px (original step 14: (800,936) -> (800,979)); the port implements it from the same path (V37 w1m steps: checked point for point against a recorded original miss, drop 48 * k / 11 px per pattern).  Port: `bow_trace` / `bow_path` / `bow_update` in `battle.c`.  FS2 has the same strings (`ARROW%d` xref `0x42f9ed`, `ARROW2` `0x42fbee`, `Missile` `0x42dcb5` = FS1 + `0x7f3a`); the code (0x431580 / 0x4316cd / 0x42f8db / 0x42aa0b) is the same as FS1 except that the ray skips mode-7 units (0x42b77a), but FS2's MISSILE.APD has no ARROW anims and the original guest dies at the shot (V37 layout t2b): the port keeps the plain attack in FS2.
- **Arc and line weapons** (classes 1 and 2) have no dedicated presentation: `0x4295e4` only tests class 3 (bow); every other class plays ATTACK<group> (confirmed, H). The class only changes the target area.

---

## 4. Sound effects (`WAVE\*.WAV`, top level)

**Superseded by `docs/engine/audio.md`** (2026-12-03, traced from both exes): the guesses below are kept for history. In particular `SWING` is not played for a plain attack (only spell 65), the `BATTLEnn` waves are the `(n)` sound events of the APD scripts (attacks, falls, hit mark, footsteps), and `run.wav` is never played.

Top level has 75 files (the stage folders were excluded). Likely use from name alone (all guesses unless marked):

| file | guess |
|---|---|
| `SWING.WAV` | weapon swing (melee attack) |
| `LEVELUP.WAV` | level up (matches variant C `LEVEL_UP`) |
| `MAGIC01.WAV` .. `MAGIC24.WAV` | spell sound effects, indexed by MAGIC.DAT `0x2e` (section 4.1). **Confirmed** by file names and the value range 1..24 |
| `BATTLE01-18, 20, 21.WAV` | battle music or stingers (guess; sizes 0.7 KB to 30 KB; BATTLE07 and BATTLE17 are very short, so probably stingers) |
| `MYTURN.WAV` | "my turn" cue (guess) |
| `HORSE.WAV`, `NEIGH.WAV`, `RUMBLING.WAV`, `CARRIAGE.WAV`, `CHIRP.WAV`, `HOWL.WAV`, `SING.WAV`, `WHISTLE.WAV` | creature or ambient sounds (likely; maybe monster abilities) |
| `CRASH.WAV`, `FALL.WAV`, `FAULT.WAV`, `BOWL.WAV` | impacts or falls. `BOWL` may match MAGIC 77 (ボウリング, bowling), a monster ability (guess) |
| `ANGRY.WAV`, `BEAT.WAV`, `KNOCK.WAV`, `NOISE.WAV`, `FRAMES.WAV`, `METER.WAV` | hits, impacts or UI (guess) |
| `DOOR.WAV`, `OPEN.WAV`, `CLOSE.WAV`, `FIND.WAV`, `GATHER.WAV`, `REGISTER.WAV`, `RAISE.WAV`, `MOMENTS.WAV`, `FIRSTCRY.WAV`, `run.wav` | event or UI sounds (guess) |

Whether `SWING` is used for the `ATTACK*` anims or for the bow shot was not traced.

### 4.1 MAGIC.DAT sound field

- MAGIC.DAT has a field at **`0x2e` (s16)** that holds a sound number. The docs (tables.md) say `wave\magic%02d.wav`, 1..24 (likely). The data agree: 65 of the 90 records hold a value in 1..24 and the rest hold 0 or a value outside this range. The distinct non-zero values are 1-12 and 14-24; **13 is not used by any record**.
- Value 0 means no sound (for example LULLABY, record 24). This matches the `MAGICnn.WAV` naming with no file for 0.
- Other small-int fields that were checked for values 1..24, with the meaning already known from tables.md:

| field offset | records with value in 1..24 | distinct values |
|---|---|---|
| `0x14` | 54 | [1, 2, 4, 6, 8, 10, 12, 14, 15, 16, 20, 22, 24] |
| `0x16` | 38 | [1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20] |
| `0x18` | 11 | [1, 5, 10, 20] |
| `0x1a` | 19 | [1, 10, 20] |
| `0x1c` | 13 | [1, 10, 20] |
| `0x1e` | 56 | [1, 2] |
| `0x20` | 63 | [1, 3, 4, 5, 6, 8, 9] |
| `0x2e` | 65 | [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24] |
| `0x30` | 32 | [1, 2] |
| `0x32` | 46 | [1, 2, 3, 4, 5] |
| `0x34` | 25 | [1, 2, 4, 8, 16] |

The bitfield at `0x34` (learner mask) and the range/area fields are confirmed in tables.md and are not repeated here.

---

## 5. Open questions

Status as of 2026-12-03: 7 resolved, 0 open.

1. RESOLVED (`docs/engine/audio.md`): the exe plays no wave for a plain attack; the sounds come from the `(n)` events of the ATTACKn anims. `SWING.WAV` is played only with the spell-65 CAST1B pose (`cast_b_sound`).
2. RESOLVED: `ATTACKn` = weapon group (0 -> 1), 6 when charged; arc / line weapons play the same ATTACK<group>.
3. RESOLVED: right-aligned, 16 px advance, units digit at x + 8 (`0x402dc8`).
4. RESOLVED: `DOWN_DAMAGE` (state anim).
5. RESOLVED: the `S.` anims (`S.DEFENSE`, `S.DOWN_DAMAGE`, `S.STAND`) are in CHAR_51A, CHAR_52A and CHAR_54A (FS1 only; CHAR_51B has none, FS2 has none) and are unused data. The exe never builds them: the unit anim name is always the prefix from `0x437477` (`F.` for facing 0/1, `B.` for 2/3) plus a state name (`0x4361b8`..`0x43620d`: `STAND`/`COMPLETE`/`A/DAMAGE`/`S/DAMAGE`/`DOWN_DAMAGE`, and the hit table at `0x44dffc` for `DEFENSE`/`*_DAMAGE`). The only `S.` literal in FS.EXE is at `0x44d774`, used once at `0x417737` to build `S.TURN_<dir>` for the facing arrow under the mouse (SYSTEM.APD, already implemented in `src/bui.c`). No STAGE/EVENT/DATA file names an `S.` anim either. Race 51 (CHAR_51) is a common FS1 enemy from stage 1 on; it is drawn with `F.`/`B.` like every other unit, so the port (F./B. only) matches. No port change.
6. RESOLVED: the sprite file is `sprite\char_%02d<letter>.apd` and the number is the unit's race index (STAGE word 1), not a RACE.DAT field, so race N uses `CHAR_NN` (`docs/engine/engine-exe.md` M1 answers, Q2).
7. RESOLVED: the 8 unused frames (`16d+8 .. 16d+15`) are not referenced by any anim (section 2.1 of this file).

## 6. Reproducing

- `python tools/fx_report.py` prints sections 1-4 as Markdown. It reads `gamedata\FS` and writes nothing.
- Read-only: nothing under `gamedata` or `src` was changed.

---

## 7. Attack and cast presentation, traced from FS.EXE (FS1)

Entry points: `Execute` `0x403f3a` (weapon: `0x4254ae(unit, path, targets, n, dash)`; spell/item: `0x41b6c0(unit, targets, n, action)`), actor sequencer `0x4254ae..0x42a000`, spell effects `0x41b6c0` (setup) and `0x41d5b3` (per-frame runner). **Confidence H unless noted.**

### 7.1 Facing, anim name, sprite variant

- The unit turns before the action in `Targets` `0x401440`: `facing = dir(unit -> target tile)` (`0x43738d`, dominant axis, ties go to y) if the tile differs from the unit's. This is the only place the facing changes; the attack code reads it from unit +6. Diagonal and non-adjacent targets (bows, spells) use the same function.
- Name builder `0x4244a4` / `0x437477`: prefix `B.` if facing is 2 or 3, else `F.`; hflip (`0x10`) if facing is 1 or 2, **except races 66, 71, 72** (never flipped).
- Attack: sprite `CHAR_xxB`, anim `ATTACK<n>` (`0x4295e4`): `n` = ITEM `+0x30` of the weapon (0 -> 1, so groups 0 and 1 both play ATTACK1, group k plays ATTACKk), **6 if the unit's charged flag (`+0x64`, spell 63) is 1**.
  - Bows: ATTACK1 or ATTACK2 (flat arc vs blocked arc, `0x429731`) plus a "Missile" sprite.
  - A crit or charged attack adds three afterimage actors (`0x4268ad`, `DASH_ATTACK1`); the straight-line run of 6.2 uses `DASH_ATTACK1A/1B` (`0x42912d`).
  - The old guess "ATTACK = group + 1" was wrong.
- Spell: sprite `CHAR_xxE` for every spell with a learner mask (MAGIC `+0x34` != 0, i.e. all but 0 and 66-70, so items show no pose).
  - Pose `CAST<k>A` once, then `CAST<k>B` (loop, flags 3; spells 83-88 flags 1) while the effects run. k = 3 for spells 22-25 and 51, 2 for 31 37 38 60 63 64, else 1 (tables `0x41d403` / `0x421146`; CHAR_xxE of some races has no CAST3 or CAST2: no pose at all, the caster keeps its A sprite (0x41b89d plays the missing name; V19 for FS2, V37 display list for FS1 22-25 / 51)).
  - Spell 65 plays the SWING sound with CAST1B, 22-25 MAGIC07.
- The effect clock starts when the `A` pose has finished (`0x41d7ab`); the sound `magic%02d` and the effect sprites start then. V34: and not before the original's own clock time has passed (guest clock word `0x45d4cc`, 397 - 559 ms after the wave buffer was set for FS1 4 / 19 / 31 / 35 / 38 / 89, `fx_clock_set_ms`), see `docs/archive/verify/v34-window-start.md`.

### 7.2 Targets

- The target never turns. Reaction anim (`0x427116`, table `0x44dffc`): miss -> `DEFENSE`; hit -> by the impact tag of the attacker's ATTACK anim: tag A/B/C/D = 1..4 -> `UP_DAMAGE`, `MIDDLE_DAMAGE`, `DOWN_DAMAGE`, `UP_DAMAGE`; the first two swap when target facing == attacker facing (hit from behind).
- Impact tags: in the APD script a modifier `A(n)`..`D(n)` before a pattern number (`P22-A(10)24`, `PA(10)14`) tags that entry (compiler `0x42dd21`: flags A=2 B=4 C=8 D=`0x10` -> tag 1..4, `(n)` is a second parameter, `-` = range).
  - `0x432f24` lists the tagged entries; each one is a hit event (ATTACK5 has four).
  - The target reacts when the tagged entry starts, damage is split over the events.
  - `apd.c` ignores these modifiers; battle.c re-reads the script text (`anim_hits`).
- Death: state 1 shows `DOWN_DAMAGE` (state anim table, Q3); level-up: sprite `CHAR_xxC`, `F.LEVEL_UP`, front view whatever the facing.

### 7.3 Spell effect sprites (`SPRITE/<MAGIC +0x22>.APD`)

- Default (most spells, FS1 `0x41cda6` / FS2 `0x424aba`): for every tile of the **whole area** (V19: not only the tiles with targets: shape 0 radius 0, shape 1 level tier, shape 3 MAGIC `+0x20` around the cast tile; open cell only; an empty tile is skipped only when the spell targets friends, a unit that is not a target is skipped), **two** sprites at the tile: `F.EFFECT` in the front layer (type 5) and `B.EFFECT` in the back layer (type 3) when the APD has it; the sprites are **not** flipped or chosen by the caster's facing.
  - Start delay inside the effect clock: `200 + 150 * ripple index` ms (index = position of (dx, dy) from the cast tile in the 25-cell diamond table `0x44da40`: (0,0) (-1,0) (0,-1) (1,0) (0,1) ...; spell 30: 300 ms steps; spell 65: `100 + 200 * distance`).
- Breaths 71-76: a beam along the **caster's facing**: `F.EFFECT` on tiles r = `MAGIC+0x1e` .. `+0x20` ahead of the caster, 100 ms apart.
- 37 vulture / 38 ostrich (`F.RUN` moving sprite, hflip when the caster faces 1 or 2, starts off-screen), 62 shout (effect1-4 / f.effect3 / b.effect3 chosen by direction), 77 bowling, 60 slasher: moving or direction-dependent sprites (implemented as scripted sequences, `sq_*` in battle.c).

### 7.4 Remaining special sequences (spells 12 29 30 35 58 61 64 80), traced from FS.EXE `0x41b6c0` / `0x41d5b3` / `0x41d19e..0x420f97`

Dispatch tables (byte index + dword table, `jmp [idx*4+tbl]`): setup `0x41d42e`/`0x41d476` (spell), effect-start `0x421172`/`0x4211b2` (spell-3), per-frame `0x4211fd`/`0x42123d` (spell-3), per-entry activation `0x4212cc`/`0x421304` (spell-1), post-frame `0x42135c`/`0x421384` (spell-9).

- An effect entry is `0x18` bytes at `0x45d4e8`: +0 sprite, +8 x, `+0xc` y, `+0x10` start delay (ms after the effect clock `0x45d4cc`), `+0x14` spare.
- The spell goes on while any entry anim plays, any handler sets `[ebp-0x18]=1`, or the spell's wave file (`0x45de54`) is still playing (`0x420f97`).
- Palette helper `0x43de63`(first, count, pct, speed, wait) scales palette entries by pct %; pct 0 = black.
- Everything below is **H** (read from the code) unless marked *approx*.

| spell | what the exe does | port |
|---|---|---|
| 12 BLIZZARD (`0x41bbbc`, `0x41d8f4`, `0x41e87a`, `0x420a1d`) | 100 `SNOW1` sprites (back layer). Start: targets react (`0x4216c8`), field dims to 60 % (`0x43de63` `0x20..0xd0`, pct `0x3c`). Each frame with `dt = now - previous frame`: radius `r += dt/2` (wraps at 450 by -400, initial 50..449), angle `a += dt/4` (wraps at 360, initial 0..359); screen position = cast tile + (r cos a, -r sin a / 2) (`0x43e3fd` = cos, `0x43e31c` = sin, table `0x44efcc`); anim index `min(y / 200, 2)` (APD order SNOW3, SNOW2, SNOW1). Ends 4000 ms after the clock, then palette restore. | done (`sq_*` case 12) |
| 29 MEICIA (`0x41bdba`, `0x41ec27`, `0x420bf9`) | Field fades to black (`0x20..0x90` pct 0, speed 4); stage 0 waits for the fade, then `BMPSHINE.BMP` (`640x480`) replaces the background (units stay on top) and `TOUCH_DOWN` (screen 320,240, front layer) plays. Stage 1 waits for anim entry 10 (the landing): spell sound (MAGIC18), targets react, clock := now. Stage 2/3: **(V18, original traced: guest palette buffer + captures) the field stays black while TOUCH_DOWN descends; the picture appears at the landing, which came 1.47 s after TOUCH_DOWN started, and stays, with the angel held, until the 4000 ms end**; 4000 ms after the landing MAGIC13 plays, palette restored, end. The APD delays alone land the angel (entry 10) after 0.95 s; the original needs 1.47 s, so the sprite plays at 0.646 x speed (V18b). The colour cycle (`0x41ee7c`, from the landing until the 4000 ms end): every frame at least 10 ms after the previous step the 64 palette entries `0x20..0x5f` (the picture's pixels with BMP index `0x36..0x75`; `0x43dd17` had shifted the picture's indices down by `0x16`) rotate by one (`memmove` of 64 RGBQUADs at `0x45d040` plus a copy of entry 64 to entry 0, then `0x4087e6`); traced: one rotation per 10 ms (median 9.95 ms), from the landing to landing + 4.005 s. | done, including the colour cycle (`fx_shine_rot`, the picture is re-rendered from its 8-bit palette; rotation is time-based, k = elapsed / 10 ms; the units' own colours are not cycled). The sound is played at the landing, not at the effect start (the exe replays the buffer there) |
| 30 EDGE (`0x41eed0`, `0x41fe3b`) | Default F.EFFECT sprites with 300 ms ripple steps (already in). Extra: when an entry's anim reaches entry 12 the sprite gets the vibrate call `0x434357`(sprite, amplitude 8, duration 10, 1, 1) (the same call the death vibration of generic enemies uses with duration 100); every entry activation replays the spell sound if it is not playing. | not reproduced: the vibration lasts 10 (ms) = invisible; sound replay skipped |
| 35 QUAKE (`0x41db44`, `0x42046b..0x420a1d`) | Field palette (`0x20`, `0x70` entries) fades to black at the effect start (speed 8). Stage 0 (`0x420806`): after the fade the background is replaced by 90 concentric discs around (320, 240) (`0x4213bc` = filled circle; disc i has radius `600 sin(i deg)`, table `0x44efcc`, palette entry `0x20 + i`, i = 90 down to 1 so the small ones end on top; units stay on top). Ripple ticks (`0x4208d4`): when `(now - clock) / 20 >= s` (s starts at 2) every entry 0..min(s, 90) loses 2 red and 1 green, then entry s (if <= 90) is set to RGB (254, 127, 0) and s++; once s > 90 the ticks run every frame until entry 90's red is 0 (about 2.5 s more): an orange wave runs outwards from the centre, then fades. Stage -1: brightness back (pct `0x64`), rocks become visible, targets react, spell sound, **deadline = now + 4000 ms**. Stage -2 = **screen shake**: every frame the whole screen is blitted with offset `(rand(a+1) - 3, rand(a+1) - 3)` where `a = min((deadline - now) / 100, 6)` (`0x4205ec`); at the deadline the rocks are hidden, palette restored. | done (`fx_ripple_tick` / `fx_ring_img`); *approx*: discs by distance test instead of midpoint-circle spans, fixed 300 ms fade before the ripple; shake exact. V18 (original traced: s runs 2..91 in 1.80 s = 20.2 ms per tick, the tail of 127 ticks takes 0.405 s = 3.2 ms per tick, the port's tail now paces at 3.2 ms: it was 2.1 s with one tick per 16 ms frame) |
| 58 BLOSSM (`0x41c427`, `0x41f7eb`, `0x420072`, `0x420c4e`) | F.EFFECT on every target (delay 1 ms, no ripple), plus 40 petals: random screen position, direction `rand(4)`, anim `F./B.RUN1` (prefix by direction, hflip for 1 and 2, loop). Field fades to black, `BMPMOON.BMP` becomes the background (units on top), sound. Each frame a petal's position is read back (`0x4328d7`); leaving the screen in x maps its direction `{0,1,2,3} -> {1,0,3,2}`, in y `-> {2,3,0,1}` (tables `0x44db08` / `0x44db18`), the position is clamped and RUN1 restarts. After 5000 ms: MAGIC13 plays, palette restored, end. | done |
| 61 猛打 (`0x41dc33`, `0x420cf5`) | No sprite. Sound `fault`. The screen is captured and cut row by row at `xb = X + 2 (Y - row)` (caster facing 3 or 0) or `X - 2 (Y - row)` (facing 1, 2) where (X, Y) is the caster's screen position; the left part and the right part are kept as two surfaces. Every frame `c = elapsed / 100`: left part drawn at (-2c, +c), right at (+2c, -c) (facing 3/0), or (-2c, -c) and (+2c, +c) otherwise, on a black background. After c > 10 the palette fades to black, at c > 40 (4 s) targets react and the effect ends. | done (the caster is part of the snapshot instead of being drawn separately) |
| 64 MEICIA/sacrifice (`0x41c661`, `0x41f9dc`) | 100 `STAR` sprites (front layer), radius `rand(500)+200`, angle `rand(360)`, delay 1 ms; one-shot anim. Every frame with `t = elapsed / 40 ms`: `angle = (angle + t) mod 360` (accumulates), elevation `min(t, 90)`; position = (320, 240) + r sin(elev) (cos angle, sin angle). Ends when every star anim has finished (and the wave has ended). No palette change. | done (angle step at a fixed 33 ms) |
| 80 STONE (`0x41fb0c`, `0x42025a`) | Default F.EFFECT per target (ripple delay as usual). Each STONE sprite, when it reaches anim entry 2 (the landing), makes the target on its tile react (`0x4216c8`) and replays the spell sound. | done |

### 7.5 Effect window rules (V19, `docs/archive/verify/v19-effect-windows.md`)

The effect function ends when no entry anim plays, no handler keeps it going and the spell's wave has stopped (FS1 `0x420f97`, FS2 `0x428b11`); what extends it is traced per spell:

- Entry start delays: ripple `200 + 150 * rank` over the whole area, overridden after the setup (FS1 `0x41d19e` / FS2 `0x424e1c`): 5 51 -> 1 ms, FS1 32 40 45 / FS2 10 32 45 -> 1000 ms, 67..69 -> 100 ms. FS2 4 has 13 entries up to 3.8 s (traced), FS1 4 21.
- The wave (MAGIC `+0x2e`) starts at an entry, not at the clock: activation (FS1 `0x41fc94` / FS2 `0x42722d`: 1 4 5 51 restart every time; 2 10 13 45 68 react + replay when idle; 3 11 30 34 50 52 53 55 79 81 (FS1 also 78, FS2 also 35) replay when idle) or per frame when an entry shows pattern 1
  (3 10 21 22 23 32 33 40 44 65 67: every time the pattern becomes 1; 41 69 once; 20 and FS1 82: pattern 5).
  41 / 69 (revive, own handler FS1 `0x41e78d` / FS2 `0x42618f`): the wave starts once when entry 0's F.EFFECT shows **pattern 20 in FS1** (FS1 RESSUREC
  F.EFFECT is `P20-27,36-43,35`, it never shows 1; the port waited for 1 and so never played MAGIC03 for a FS1 revive) / pattern 1 in FS2
  (`P1-12,11-1,0`). Once per action (flag FS1 `0x45d440` / FS2 `0x46f6f8`, cleared at the effect clock `0x41d3e8`) the entry's F.EFFECT at
  **pattern 27 (FS1) / 12 (FS2)** reloads the unit on its tile (`0x4374eb(5,x,y)` -> `0x4366a8` / FS2 `0x43f208` -> `0x43e311`): the revived unit
  leaves the DOWN_DAMAGE pose for STAND and its DEAD status sprite (SYSTEM.APD, put up by the reload `0x435ee0`) goes, while the pillar is still
  fading. Execute (`0x403f3a`) has set state 0 / HP long before (at the start of the action), but nothing reloads the target until then, so the
  DEAD sprite stays over the kneeling unit through the cast pose and the rising pillar. Port: `Unit.dead_hold` (set when a result revives,
  cleared by any reload), `battle.c` "41/69 RELOAD". The window of such a spell is "last start + wave length". `0x432c70` / `0x43a6e3` return the **pattern number**. FS2 14 54 63 and FS1 63 fire a plain "magic03" and end at once.
- FS2 spell numbers differ from FS1: only 12 (BLIZZARD), 19 (MDRAGON: dim 60 %, COMEHERE after 500 ms for 1.65 s, 99 SNOWn drifting for 4.0 s, 1.0 s of palette fades), 26 (T_DRAGON: dragon 2.6 s, 19 THUNDER bolts rand(2000) + 30 ms, bolts restart the wave), 29 (20 F.EFFECT on random tiles, 200 ms apart),
  39 (20 meteors rand(3000) + 10 ms) and 53 / 55 / 81 have sequences; the cast pose family is per game (FS2 CAST2: 14 37 38 54 60 63 64, CAST3: 31, no CAST1 fallback; a caster without that anim shows no pose).
- FS1 19 MERMAID: ACTION (500 ms delay, ~7 s, pattern 1 / 12 / 24 restart the wave, 35 resets the clock, plays magic07 and releases the stars) then 1.5 s of fades; FS1 29 / 35: +0.5 s fade tail; 47: the scatter stage lasts 1.9 s.
- APD scripts: commands may be glued (`P1-6M0,0`) and pattern lists wrap over lines (V19 parser fix, `docs/formats/apd.md` open question 1).

V24 additions (`docs/archive/verify/v24-effect-gaps.md`): FS2 77 = CRACK on the caster's tile, then the walker; FS2 78 = pose A + B (not looping), 6 UP_MISSILE2, DOWN_MISSILE2 per target at 300 ms x k, wave restarts at each landing; FS2 53 = MARE alone, then the target F.EFFECT; FS2 83 = 5 s starfield (80 STAR, perspective z); FS2 40 entries start at 1000 ms; FS2 71 .. 76 restart the wave at every entry activation; FS1 89 restarts the wave at every entry on a target's tile.

LEVEL_UP / EXP display time: the exe has **no** `LEVEL_UP` string (FS.EXE and FS2.EXE searched).

- The after-action EXP step (state 7 of `0x402f51`, code `0x403226`) runs a meter: every 20 ms `delta = max(1, pool/100)` is moved from the pool into the unit's EXP (loop at `0x403247..0x403300`; a level threshold crossing plays `levelup`).
- The level-up display therefore lasts `20 ms x steps` for the EXP just earned: the port holds the CHAR_xxC pose, then the stand pose, until that time (`exp_meter_ms`, e.g. pool 40 = 800 ms, pool 100 = 2.0 s, pool 300 = about 3.7 s) instead of the previous 2.5 s cap.
- The pose itself (variant C) is the port's embellishment, the original shows only the meter.

Test aids (battle.c, `auto_best_spell`): `FARLAND_ONLY_SPELL=<id>` casts only that spell, `FARLAND_PREFER_SPELL=<id>` ranks it first when usable; the spell is offered to every autobattle caster (known or not, MP ignored). Combine with `FARLAND_ATKSHOTS=<dir>` (a frame every 100 ms during the cast) and `FARLAND_DEBUG=1`.

V27 additions (`docs/archive/verify/v27-finish.md`, `docs/engine/audio.md` sections 4 and 7): FS1 9 PHOENIX entry 0 plays `magic09` and lifts the palette to `(v + 192) / 2` (4 ms), entries 1..29 restart the wave, the last entry (exe index 50) flashes `(v' + 192) / 2` and fades back in 16 ms; FS1 64 plays `magic03` at the clock (no wave gate); FS1 77 loops `bowl` for ever; FS2 53 plays `loud` once at pattern 4 of the MARE sprite; FS1 19 sets the wave volume per pattern (1 / 12 / 24: -12 dB, 6 / 17 / 43: 0 dB, all restart it).
