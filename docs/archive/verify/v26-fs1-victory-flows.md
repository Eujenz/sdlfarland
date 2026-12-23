# V26: FS1 real victories, event 50 boss hooks, GAMEOVER path (original under DOSBox vs port)

Date 2026-12-03. This record closes items 1-3 of `docs/archive/verify/v20-fs1-26-50.md` section 7. Item 4 (enemy-phase determinism) was not attempted.

Tools (all in `tools/origtrace/`): `v26win.py` (real kills + victory flow), `v26hook.py` (boss hooks), `v26lose.py` (defeat). They use the served instance of `serve.py` (`v3lib.Orig`: guest pokes, cursor words, ENTER).

Saves: `FARLAND_SAVE_MIRROR=hi` slots (battle starts of events 26..50), DOSBox instances 210-213.

Port side: `--load N --autoplay --autobattle --trace`, new test aid `--force-lose` (`src/main.c`).

## 1. Natural victories (no debug jump)

Method: each kill is an ordinary weapon attack through the exe's UI (cursor words + ENTER). The target gets HP 1 and a free tile next to the attacker (poke). Kill 1 of a battle also gets a poked EXP word (`level*100-1`) so the attacker levels up. One enemy per battle gets an item (poked when it has none).

Battles: event 30 (16 kills, then the 9-page `complete`, then battle 31), 32 and 33 (chained), 39 and 40 (chained). Victory flow left alone after the last kill.

Observed in the original, and what the port does:

| point | original | port |
|---|---|---|
| after the last kill of an EXP-earning actor | EXP meter (20 ms ticks), then mode word 7 modal wait of 4 s, then `complete` script starts (measured 4.0 s) | same (`act.modal`, stage 7); skipped only under `--autobattle` |
| level-up | EXP word reaches `level*100`; the level itself is applied only after the 4 s modal wait (lvsum 361 -> 362 at the end of the wait) | same order (levelup pose + meter, level applied at the end) |
| BGM at victory | unchanged (23 / 15 stay), no fanfare; `complete` scripts change it themselves | same |
| gold | unchanged by a victory | same |
| unit table at `complete` | dead generic (id 10) enemy removed (10 -> 9 units); a looted kill stays as chest (race 69, mode 7) | same (port trace: only the chest left) |
| `complete` pages | event 30: 9 pages, faces 1,2,6,5,8,1,7,9,8 and boxes identical to the port (the V20 page-4 text difference is the known SAY / FACE merge in the trace); event 39: 2 pages | same |
| next episode | `begin(E+1)` units appear (12 units at ev 33); first stable player phase about 3.3 s after the `complete` end | same sequence |
| gold / item loot | a kill of a looted unit leaves the object (chest) in place **even when the attacker stands next to it**. The loot is taken only when the acting unit stands ON the object tile (distance 0). Then the exe sits in a modal wait (mode 7, UI 0) with **no timer**: untouched for more than 12 s, ended by any key | **divergence, fixed**: the port took the loot at distance 1 with a 1.5 s message and never at distance 0 |

Fix (`src/battle.c`, stage 6 pickups): loot is taken at distance 0 only. The hidden-object reveal at distance 1 is unchanged. Outside harness runs, the pickup starts the same key / click modal wait (`b->banner`, the mechanism of the phase-start wait). The wait shows nothing on the original's frame (Ctrl+F5 capture). The port still shows the message text (kept, harmless).

Not driven: the text of the pickup message in the original (capture shows none). EXP numbers per kill are V3 / V5.

## 2. Event 50 boss hooks (`battle12`, `beat12`)

Labels in EVENT50:

- `battle12:` = `VAR_CMP a 1; IF_LT_GOTO 1 "battle12a"; END_24` (one-shot through script variable a);
- `battle12a` = 9 pages;
- `beat12` = `SYS 6`.

Driven in the original (instance loaded from the event-50 battle start; boss = unit id 12, HP 372, lv 45):

1. Control attack on a generic (id 10) enemy at HP 1: no script, no pages.
2. First weapon attack on the boss at full HP: the script starts at the moment the attack is confirmed (before the attack animation). `a` becomes 1, and 9 pages are shown (pc 1184 .. 1875, faces 7 12 8 9 1 9 6 9 7, boxes bottom/top alternating). Then the attack continues (acted flag set, boss shows `F.DEFENSE`, EXP, 4 s modal).
3. Second attack on the boss: `battle12` runs but ends at once, 0 pages, damage dealt (372 -> 305).
4. Boss at HP 1, third attack: attack, 4 s modal, `beat12` (no pages), `complete`: 17 pages (pc 2030 .. 3165), then the ending (mode 8).

So the hook is not an HP threshold. It fires on the first attack (any action whose target list holds the boss) between the boss and a party unit, once. Total 26 pages = V20's 9 + 17.

Port: `battle12` is run for every such pair in stage 2 (log of a `--autobattle` run: first at a party spell with 4 targets in turn 0, again later; later runs end at once). `beat12` runs after the kill, then `complete`. Same page counts and order.

Not driven in the original: the boss attacking first (enemy phase). The rule (hostile pair, neither id 10, one side mode 0) is identical in both by `docs/engine/battle.md` 4.2 and the port code.

## 3. Defeat (FS1 `GAMEOVER`)

- Leader alone dead (slot 0 at HP 1 next to an enemy, F10): the enemy phase kills it, **no game over**, the battle goes on (8 units alive). The defeat test counts all party units (`docs/engine/battle.md` 4.2); the port tests the same.
- Last party unit dead (others poked dead, the last one at HP 1, F10, enemy kills it): `GAMEOVER` of EVENT99: BGM fade 1 s, fade out, BGM 14, picture `gameover` (click wait), fade, BGM -1, picture `title`, `SYS 30`, `END`.
  - Port trace of the same script (`--force-lose`): BGM 23 -> fade -> 14 at pc 274 -> click -> -1 at pc 296, same ops, same order.
- After `END` the **original FS1 leaves the program** (the capture shows the Windows desktop, guest mode word 0). FS2 returns to the title's load dialog (V2).
  - The port goes back to its title / load dialog (interactive), or ends the run with status `GAME OVER (title)` (tests). Kept: a standalone port has no desktop to return to.
- Harness note: Ctrl+F5 is a key press for the game; it advances click waits and ends modal waits.

## 4. Enemy-phase determinism

Not attempted (time).

## 5. Reproduce

```bash
python tools/origtrace/serve.py --inst 210 --game 1 --save SAVE07.DAT --slot 7
python tools/origtrace/v26win.py --inst 210 --out out/v26/r210 --chain 2 --shots --giveitem 1      # kills, victory flow
python tools/origtrace/v26hook.py --inst 213 --out out/v26/h213                                   # slot 25 save
python tools/origtrace/v26lose.py --inst 210 --out out/v26/l210 --shots
build3/farland.exe <FS copy> --load 7 --force-lose --autoplay --turbo --nodraw --trace p.jsonl     # port defeat
```
