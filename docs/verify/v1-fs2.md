# V1 (FS2, events 0-17): original vs port by state trace

Date 2026-12-01. Method: `docs/state-trace.md` (original in DOSBox on a hidden desktop, guest memory read at 30 Hz; port
`--trace`), compared with `tools/origtrace/diff.py`. Port = master eb9cae2 + the test-only hooks listed in section 6.
Nothing in `src/` that changes gameplay was touched.

## 1. How the events were reached

A full new-game play-through of the original is too long and it exits to the desktop after many injected town picks, so the
original was driven from **saves written by the port** and from the exe's own script interpreter:

* **Hub saves** (`FS2_TEST_SAVE_EACH`): one port run, `--event 0 --autoplay --autobattle --turbo`, writes a save at the first
  hub visit of every (episode, Flag[2]) state (49 saves) and a **battle-start save** (slot 30) at every battle start (32 saves).
  The original loads a copy of each (injected before boot as `SAVE05.DAT`); the port loads the same file with `--load 5`.
* **Hub segments** (`a*` below): from a hub save both sides pick town locations by the same rule (the original through the
  injected `FF 3C ev "label"` script), play the story pages and stop at the first battle's **second player phase** (original:
  `F10` + Alt+Y presses end the turn; port: `FS2_TEST_ENDTURN=1`), or at the hub of the next episode.
* **Battle segments** (`b*`): from a battle-start save: first stable player phase, end turn once (enemy phase), second player
  phase, then **victory is forced**: the port runs `RunEvent(event, "complete")` exactly as its battle-end does; the original gets
  the same call injected (`FF 3C ev "complete"` into the script pointer). This is what reaches the post-battle story.
* `--adv 300 --skip-waits` for the hub segments (page dwell 0.3 s, WAIT deadlines zeroed): their **timing deltas are meaningless**
  (the diff's TIMING section is ignored in this report; BGM / palette timing too).
* The original runs the story with Win32 modal boxes the sampler cannot read (script pointer invalid while a nested message loop
  runs): SYS 8 confirm (Alt+Y), shop item lists (Alt+R then Alt+Y), the reward **EXP split box** `分配經驗值` (Alt+B, Tab, Tab,
  Space) are answered blind (`Driver.fail`, `run_orig.py`).

Per-segment results are in section 3 (summary), the raw material is `out/v1/{o,p,dn}_NAME.*` (deleted with the worktree; the
commands are in section 6, every segment is reproducible from the port-written saves).

## 2. Summary by event

Pages = dialogue pages the original showed (distinct `pc` per event over all segments that touch the event). "No port
counterpart" = page text the diff could not align (see the stop asymmetry in section 5: 157 of the 189 are pages after the
point where the port harness had already stopped). "Differing" = aligned pages with any difference (unit field, face, BGM,
vars, camera, ...); "real" drops two noise classes: the forced-victory artifact (`unit 8 extra in port`) and hp / maxhp / mp
of units >= 8 (enemy stats are rolled at spawn). The big "differing" numbers come from three causes that touch almost every page
(C1 sprite variant, C4 party stats after the reward split, C5 unit 11): see section 4.

| event | segments | orig pages | no port counterpart | port-only pages | differing | real | battles (start / enemy phase checked) |
|---|---|---|---|---|---|---|---|
| 0 | e0n (new game) | 17 (+110 event-1 pages of the same run, counted under 1) | 0 | 0 | 11 | 11 | 1 / 1 (e0n: battle 1 start + enemy phase) |
| 1 | a01, b01, s03 | 140 | 1 | 5 | 85 | 65 | 1 / 1 |
| 2 | a02 (cap 1000 s), b02 | 115 | 0 | 90 | 115 | 115 | 1 / 1 |
| 3 | a03r, a04, b03, b04b, b05 | 133 | 2 | 1 | 119 | 119 | 3 / 3 (one scripted duel, one scripted loss not completed) |
| 4 | a04, b06 | 132 | 0 | 8 | 18 | 16 | 1 / 1 |
| 5 | a05, a06, b07, b08, b09 | 173 | 12 | 24 | 83 | 81 | 3 / 3 |
| 6 | b10r | 20 | 1 | 1 | 19 | 18 | 1 / 1 (hub pages of episode 6 not covered) |
| 7 | a08, b11, b12, b10r | 102 | 36 | 18 | 30 | 22 | 2 / 2 |
| 8 | b13, a09 | 74 | 2 | 62 | 9 | 9 | 1 / 1 |
| 9 | a09, b14 | 97 | 0 | 0 | 88 | 82 | 1 / 1 |
| 10 | a10, b15 | 52 | 0 | 0 | 22 | 8 | 1 / 1 |
| 11 | a11, b16, a12 | 118 | 11 | 4 | 33 | 33 | 1 / 1 |
| 12 | a12, b17r, b18 | 94 | 0 | 0 | 94 | 85 | 2 / 2 |
| 13 | a13, b18, b19, b20, b21 | 136 | 60 | 1 | 46 | 41 | 3 / 3 |
| 14 | a14, b22 | 18 | 0 | 0 | 14 | 14 | 1 / 1 |
| 15 | a15, b22, b23-b29 | 218 | 61 | 31 | 118 | 103 | 7 / 7 |
| 16 | b30 | 3 | 0 | 44 | 3 | 3 | 1 / 1 (begin pages unreachable) |
| 17 | a17, b31, b32 | 109 | 2 | 42 | 107 | 107 | 2 / 2 |
| total | 47 segments + e0 | 1737 | 189 | | | | 32 battles |

Battle checks over all segments: 47 battle snapshots sets (start of the first player phase, "player turn N", end of the enemy phase)
were compared; the enemy phase (who moves where, who loses how much HP, in which order) was **identical in 29 of 47** phases (moves
merged per unit). The 18 others: 12 differ only in HP numbers (damage RNG; a08, a12, b30 by one point), 3 are port runs without an enemy phase
(b04 and b05 from the first harness whose turn counter check failed on a stale turn, a11 where the port never reached the battle's
second phase), 3 end a unit on another tile (a17 8#8 / 8#10, b23 units 8..8#3, b32 8 / 8#2).

## 3. Segment table

`orig / port` = page counts, `aligned` = pages the diff matched, `differing` as above (before dropping noise), battle = original
snapshots / port snapshots / compared / differing. Segment -> save: a01 V1_01, a02 V1_04, a03r V1_09, a04 V1_15, a05 V1_19, a06
V1_21, a08 V1_25, a09 V1_29, a10 V1_31, a11 V1_34, a12 V1_39, a13 V1_42, a14 V1_46, a15 V1_47, a17 V1_49; `bNN` = battle save VB_NN.
Failed boots ("could not locate the game in guest memory", 3 times: b10, b17, b03r) were rerun except b03r (b03 is from the first
harness: its port never ended its turn, so its battle part is not valid).

| segment | events | pages orig / port | aligned | differing | only orig | only port | battle |
|---|---|---|---|---|---|---|---|
| a01 | 1 | 110 / 110 | 109 | 55 | 1 | 1 | 1 / 3 / 1 / 0 |
| b01r | 1 | 30 / 34 | 30 | 30 | 0 | 4 | 3 / 3 / 3 / 1 |
| a02 | 2 | 109 / 199 | 109 | 109 | 0 | 90 | 0 / 1 / 0 / 0 |
| b02 | 2,3 | 7 / 6 | 6 | 6 | 1 | 0 | 1 / 3 / 1 / 0 |
| a03r | 3 | 64 / 64 | 63 | 62 | 1 | 1 | 1 / 3 / 1 / 1 |
| b03 | 3 | 31 / 31 | 31 | 31 | 0 | 0 | 3 / 1 / 1 / 1 |
| b04 | 3 | 1 / 0 | 0 | 0 | 1 | 0 | 1 / 1 / 1 / 1 |
| b04b | 3 | 1 / 1 | 1 | 1 | 0 | 0 | 4 / 3 / 3 / 3 |
| b05 | 3 | 18 / 18 | 18 | 18 | 0 | 0 | 1 / 1 / 1 / 1 |
| a04 | 3,4,0 | 147 / 147 | 147 | 23 | 0 | 0 | 1 / 3 / 1 / 1 |
| b06 | 4 | 1 / 9 | 1 | 1 | 0 | 8 | 3 / 3 / 3 / 2 |
| a05 | 4,5 | 85 / 85 | 84 | 13 | 1 | 1 | 3 / 3 / 3 / 3 |
| a06 | 5 | 10 / 10 | 10 | 1 | 0 | 0 | 3 / 3 / 3 / 3 |
| b07 | 5 | 16 / 16 | 16 | 16 | 0 | 0 | 3 / 3 / 3 / 2 |
| b08 | 5 | 32 / 22 | 22 | 22 | 10 | 0 | 1 / 3 / 1 / 1 |
| b09 | 5 | 33 / 55 | 32 | 32 | 1 | 23 | 3 / 3 / 1 / 1 |
| b10r | 6,7 | 56 / 20 | 19 | 19 | 37 | 1 | 1 / 3 / 1 / 0 |
| a08 | 7 | 36 / 36 | 36 | 7 | 0 | 0 | 1 / 3 / 1 / 1 |
| b11 | 7 | 8 / 8 | 8 | 8 | 0 | 0 | 1 / 3 / 1 / 1 |
| b12 | 7 | 22 / 77 | 22 | 15 | 0 | 55 | 3 / 5 / 3 / 2 |
| b13 | 8 | 49 / 72 | 48 | 9 | 1 | 24 | 3 / 3 / 3 / 3 |
| a09 | 8,9 | 105 / 105 | 104 | 71 | 1 | 1 | 3 / 3 / 3 / 3 |
| b14 | 9 | 17 / 17 | 17 | 17 | 0 | 0 | 3 / 3 / 3 / 3 |
| a10 | 10 | 44 / 44 | 44 | 14 | 0 | 0 | 3 / 3 / 3 / 3 |
| b15 | 10,0 | 9 / 8 | 8 | 8 | 1 | 0 | 5 / 3 / 3 / 3 |
| a11 | 11,0 | 101 / 101 | 97 | 22 | 4 | 4 | 1 / 3 / 1 / 1 |
| b16 | 11 | 11 / 4 | 4 | 4 | 7 | 0 | 1 / 3 / 1 / 1 |
| a12 | 11,12 | 82 / 82 | 82 | 82 | 0 | 0 | 3 / 3 / 3 / 3 |
| b17r | 12 | 11 / 11 | 11 | 11 | 0 | 0 | 1 / 3 / 1 / 0 |
| b18 | 12,13 | 68 / 8 | 8 | 8 | 60 | 0 | 4 / 3 / 3 / 2 |
| a13 | 13 | 60 / 60 | 60 | 34 | 0 | 0 | 1 / 3 / 1 / 1 |
| b19 | 13 | 8 / 8 | 8 | 8 | 0 | 0 | 3 / 3 / 3 / 3 |
| b20 | 13 | 4 / 4 | 4 | 4 | 0 | 0 | 1 / 3 / 1 / 1 |
| b21 | - | 0 / 1 | 0 | 0 | 0 | 1 | 3 / 3 / 3 / 3 |
| a14 | 13,14 | 9 / 9 | 9 | 1 | 0 | 0 | 3 / 3 / 3 / 3 |
| b22 | 14,15 | 30 / 30 | 30 | 30 | 0 | 0 | 5 / 5 / 5 / 5 |
| a15 | 15 | 60 / 60 | 60 | 21 | 0 | 0 | 1 / 3 / 1 / 1 |
| b23 | 15 | 66 / 6 | 6 | 6 | 60 | 0 | 1 / 3 / 1 / 1 |
| b24 | 15 | 4 / 4 | 4 | 4 | 0 | 0 | 1 / 3 / 1 / 1 |
| b25 | 15 | 31 / 31 | 30 | 30 | 1 | 1 | 3 / 3 / 3 / 3 |
| b26 | 15 | 7 / 7 | 7 | 7 | 0 | 0 | 1 / 3 / 1 / 1 |
| b27 | 15 | 9 / 9 | 9 | 9 | 0 | 0 | 3 / 3 / 3 / 3 |
| b28 | 15 | 15 / 39 | 15 | 15 | 0 | 24 | 1 / 3 / 1 / 1 |
| b29 | 15 | 9 / 59 | 9 | 9 | 0 | 50 | 1 / 5 / 1 / 1 |
| b30 | 16 | 3 / 43 | 3 | 3 | 0 | 40 | 1 / 3 / 1 / 1 |
| a17 | 17 | 88 / 88 | 86 | 86 | 2 | 2 | 1 / 3 / 1 / 1 |
| b31 | 17 | 9 / 9 | 9 | 9 | 0 | 0 | 1 / 3 / 1 / 1 |
| b32 | 17 | 12 / 12 | 12 | 12 | 0 | 0 | 3 / 3 / 3 / 3 |


## 4. Differences by cause

Judgement: **port bug** (something the port should change), **RNG noise**, **tool limit** (the tool / harness, not the game).
Counts are aligned pages (a page counts once per difference line).

### C1. Party sprite variant (APD file) differs (port bug, high confidence) - 1998 unit-page differences in 38 segments
At the same page the original and the port use different sprite files for the party, and the difference flips direction inside one
scene. Example `b07` (event 5 `complete`): pc 7813 original unit 1 `B.SET` APD [35 anims, 60 patterns], port `B.STAND` [25, 30];
pc 8753 reversed (original [25, 30] `B.COMPLETE`, port [35, 60] `B.SET`). Units 2 ([26,48] vs [26,30]), 3 ([31,49] vs [25,30]),
4 ([30,44] vs [25,30]), 5 ([22,40] vs [23,22]) behave the same: the variants change in the port a few script steps later than in the
original (or earlier), so the port shows the other file for stretches of 3-30 pages. Seen in every event with a battle (1, 3-5,
7, 9-15, 17). Event 0/1 version: unit 2 in the welcome / guild pages uses `B.SET` [26,48] in the original but `F.EVENT06` /
`F.EVENT08` [16,33] in the port (ev0 pc 1993..2222, ev1 pc 9329..10816, 14 pages): the port selects the `F.EVENT` sprite file
where the original keeps the `B` one.

### C2. Camera / scroll differs, units drawn elsewhere (port bug candidate, needs a visual check) - 141 camera lines, 799 px lines
The world positions are equal but `cam` differs, so the on-screen position of the whole scene differs by the camera offset. Original `cam`
stays [0,0] while the port scrolls; example (a09, event 9 `outfield`, 64 pages pc 2427..9643): original unit 2 on screen (384,336), port
(96,64), port cam [288,272]. Others: ev3 `goodnight` pc 1713..2267 (port cam [288,216]), ev4 `harbor` pc 7827..7964 and `rest` pc
8810..8862 (port cam [544,256], units at x = -224..-128, i.e. off screen), ev5 `macdogal` pc 5950..7239 (cam [512,480]),
ev5 `complete` pc 8093..8651 ([832,640]), ev7 `roof_fall` ([96,160]), ev11 `outfield` pc 10844..10896 ([464,94]), ev15 `comp_b1` pc
12023..12529, ev13 `up_to_3f` ([0,352]). Possible explanation on the original side: a scripted scene camera that does not update the
scroll words 0x46f0e0/4; but the sprite screen positions (`sx sy`, read from the sprite instances) are what the original draws, and
they show the party near the screen centre where the port's are in a corner or off screen. Treat as a port bug until a screenshot
of the same page says otherwise.

### C3. Stale battle turn counter after loading a hub save (port bug, verified) - every hub segment that reaches a battle
`battle.c:3050 b->turn = g->resume_turn; /* 0 for a new battle */` but `game_load` sets `resume_turn = s.turn` also for hub saves, and the
port writes the turn of the **previous** battle into hub saves (`game_save`: `battle.turn - 1`). After loading such a save the next battle
starts with that turn number: a04 (event 4) the port's first player phase is turn 9 (V1_15 follows a 10-turn battle), a03 11, a06 6 (original: 0 in all of them,
`0x45e6d4` is -1 in the hub and 0 at battle start). Consequences: turn-keyed scripts (`battleNN` hooks, reinforcement turns) and the
turn display start wrong. `diff.py --turn-norm` aligns the snapshots anyway.

### C4. Reward EXP is not the original's split dialog (port bug, medium confidence) - party level / exp / hp after the rewards
Original SYS 9 opens the Win32 dialog `分配經驗值` (a pool of EXP per party member, buttons 均衡分配(B) / 公平分配(E) / 決定); the
port gives the amount to **every** unit (`fs2.c` case 9, `unit_gain_exp(u, a[1])`). After the same hub save the port's party is stronger:
a03r (event 3 pages 2508..8816, 62 pages) unit 1 level 6 / exp 581 / maxhp 41 (original) vs 8 / 736 / 44 (port), unit 2 level 6 / exp 581
vs 9 / 826; a12 (event 12) unit 1 level 32 vs 38, a17 (event 17) 50 vs 65 (hp 168 vs 212, mp 30 vs 213). The original also shows
unit 1 `hp 0` at those pages (a03r) - not explained (a dead record the port heals?).

### C5. Port keeps guest unit 11 (race 62) alive and visible after the first battle (port bug candidate) - 119 pages
Event 1 `complete` pc 13455.. (10 pages) and every event 2 page of a02 (109 pages): port unit table has id 11 (race 62, hp 59, `B.SET`,
`vis 1`, tile 14,23, next to the party), the original has none. It is the guest of the first battle. The port's table keeps it
across the hub; whether it is drawn was not checked.

### C6. Party members 3-7 visible in the port while the original hides / has not loaded them (port bug candidate) - 421 pages
`visible 0 != 1, sprite none in orig / present in port` for units 3..7 and some NPCs: ev5 `roof` pc 9272..11008 (unit 3, 22 pages), ev5
`boathouse` (unit 3, 29 pages), ev8 `complete` (3, 4, 5), ev13 `happen` (2, 3, 4 hidden in the original: 5 pages), ev15 `inn` / `comp_1a` / `comp_b1`
/ `comp_1b` / `comp_2a` / `comp_2b` (units 3-7), ev17 `complete` / `comp_sorn` (unit 2), ev17 `guild` / `weapon` / `church` (unit 8#7..9, 30 pages),
ev12 `vipor` (unit 22), ev3 `sala_attack` (unit 14). Same family at the battle start of the scripted duel (b04b, ev3 `battle18`): units 1 and 3 are
not on the duel map in the original, present in the port.

### C7. Script sprites that stay in the original and are not in the port's table (tool limit, partly real)
`script sprite N missing in port` (174 pages in 13 segments): ev1 `gohome` F.SWORD at 14,21 (29 pages, a01; the sword lying on the cafe floor, known
"F.SMOKE / F.SWORD are not kept in the port's unit table"), ev3 `next` / `sala2` (sprites 13, 14), ev5 `begin` / `boathouse` (13, 19, 100),
ev7 `happen` (10, 13), ev7 `roof_fall` sprites 1000..1005 (12 pages), ev10 `client` (10), ev13 `guild` (10, 13), ev15 `comp_b1` (100). The port draws
effect sprites outside the unit table, so this is a tool limit unless a screenshot shows the object missing.

### C8. Forced-victory artifacts (tool limit)
* `unit 8 extra in port` (2757 page lines, 24 battle segments, never in hub segments except a15): after the forced `complete` the original removes
  the (living) enemies at the start of the script, the port keeps them (its SYS 12 only frees dead units). With a real win they are dead.
  Possible semantic difference (SYS 12 / `complete` frees all id-8 units regardless of HP) but no gameplay effect.
* The original lands in mode 7 when the injected script ends (no caller for the END); `win` runs stop there. The port continues into the next hub or
  battle, hence the "port-only pages" of b12, b28-b30 (55 / 24 / 50 / 40 pages) and orig-only pages in b10r, b18, b23 where the port stopped at
  the hub first (the stops are not symmetric, see section 5).
* b06 (event 4 `complete`): the original's script ends after 1 page (branch on unit state), the port plays 9 pages.

### C9. Enemy and party stat noise (RNG noise)
`unit 8..: hp / maxhp / mp` differ by a few points at spawn in 18 segments (enemy stats are rolled per spawn; e.g. b07 `complete` unit 8 maxhp 67 vs 63);
party MP differs by 3-5 after the first turn in the old-harness battle segments (b03, b05: the original regenerates MP in the enemy phase,
the port's turn was not ended: harness artifact).

### C10. Smaller port-vs-original items
* ev1 `gohome` unit 10 (cafe NPC) faces 0 in the original, 3 in the port, pc 3684..4338 (9 pages) - **known, confirmed**.
* ev1 `gohome` unit 14 visible in the original, hidden in the port, pc 6368..6493 (3 pages) - **known, confirmed**.
* ev0 unit 2 hidden in the original until `ANIM 2 "f.event05"` (`vis 0`, pattern 0xffff), visible in the port - **known**, see section 4a.
* ev1 page split: orig `我不是叔叔．．．咦？` vs the port's page that joins the previous SAY line - **known** (reader joins touching lines only).
* ev3 `morning` pc 7935..8816 (14 pages) unit 3 facing 1 in the original, 2 in the port.
* ev4 `request` unit 1 anim `B.SET` / `F.SET` in the original vs `F.RESTORE` in the port (flip 1 vs 0), 4 pages; ev4 `backdoor` unit 20 x 13 vs 11 (1 page);
  ev4 `goodnight` unit 12 facing 3 vs 0 (1 page).
* ev8 `complete` unit 1 anim `F.SET` vs `F.LOOK` (1 page), ev15 `begin` same (3 pages).
* ev11 `outfield`: unit 4 y 37 vs 29 / 23 (2 pages, a dead unit lying elsewhere), anim `B.DEAD` vs `B.DOWN_DAMAGE`, unit 8 flip 1 vs 0 (2 pages);
  ev11 `retail` units 8..8#6 anim `F.HIDE` (orig) vs none (port), unit 24 visible in the port (7 pages); ev11/ev13/ev15/ev17 `F.HIDE` vs `B.HIDE`
  (36 pages): the port starts a hide animation with the other variant.
* ev14 `complete` pc 1456..2172 unit 2 anim `B.SET` vs `B.DOWN_DAMAGE` (9 pages), unit 22 faces 0 vs 1 and is visible in the port only (13 pages).
* ev15 `comp_2b` unit 10 facing 3 vs 0 (7 pages).
* ev7 `roar` pc 4249: units 1-5 not yet loaded in the original (`sprite [0,0]`), visible in the port (1 page).
* One-poll glitches of the reader (ignored): `label '' vs 'happen'`, `map -1`, `bgm 0`, `gold 0`, `vars 0` at the first page after a map load (b12 pc 5031).

### C11. Enemy AI: event 11 battle after a hub-save load (open, possibly C3 / C4)
a11 (event 11 `outfield`, 5 units id 24, modes 4 and 6): in the original's first enemy phase three of them walk 3 tiles toward the party
(21,24 -> 21,27; 23,26 -> 22,29; 24,23 -> 21,25), in the port **none moves** and the phase lasts 0.6 s (same HP, same tiles). The same battle from its
battle-start save (b16) is "identical (0 actions)": both sides idle. So the trigger depends on something that differs on the hub path (stale
turn 2 in the port, C3; party level / position, C4). The other 29 identical enemy phases say the AI itself matches; this one needs the fix
agent's attention (V4).

### C12. BGM, palette (tool limit / small)
* BGM value `-1` (stop / fade) appears 22 times in the original with no port counterpart and 11 times in the port only; values 1 / 2 / 8 / 9
  occasionally start in one side only (e.g. a02 ev2 port `bgm 8` at 9.2 s). Times are not comparable (fast segments).
* Battle palette: the original raises the unit class (0xd0-0xef) to **119 %** during the player phase (pulse every ~1 s, from the first
  player phase on: a01 / s03 / 22 segments) - the port stays at 100 %. Cosmetic, probably the unit-highlight cycling; not investigated.
* The port's fades are applied to all classes at once (known, `docs/state-trace.md`).

## 4a. Event 0 / known differences

Segment `e0n`: **new game -> opening -> hub -> inn / guild / inn / guild -> `welcome` -> `outfield` -> battle 1 -> end turn -> second player phase**
(original driven with `--new --until turn+1`, port `--event 0 --play --autoplay`; the original needed the blind SYS 8 answer, no crash).
127 story pages on both sides, 126 aligned, the same five hub visits (inn, guild, inn, guild, outfield), the battle start identical in
tiles / facings / hp / mp / level / exp / sprite file / anim name of the 8 units (battle 1 snapshot: orig 1 / port 3, compared 1, 0
differing), enemy phase **identical (6 actions)**. Differences (all already known or listed in section 4):

* **Known, confirmed**: ev0 unit 2 (Karen) hidden in the original (`vis 0`, no anim) at pc 629..759 until `ANIM 2 "f.event05"`, visible with
  `B.SET` [16,33] in the port (3 pages) - plus, new, her pose / flip / screen position at pc 1090..1221 (3 pages: original flip 1 at (352,240),
  port flip 0 at (408,202), i.e. the other side of the knock-down animation); ev1 `gohome` unit 10 facing 0 vs 3 (pc 3684..4338, 9 pages);
  unit 14 visible vs hidden (pc 6368..6493, 3 pages); the page split `我不是叔叔`; the opening length: first BGM change after it (`bgm -> 1`)
  original 173.8 s, port 126.0 s (the port's opening is 120 s virtual), and the port-only `bgm -> -1` at 120 s.
* **New**: script sprites F.SMOKE (pc 1090..1221) and F.SWORD (pc 1387, and again ev1 `gohome` pc 7201..9027, 29 pages) exist in the original's
  unit table only (C7); unit 2's sprite file after the opening: orig `B.SET` [26,48] vs port `F.EVENT06` / `F.EVENT08` [16,33] (ev0 pc 1993..2222, ev1 pc
  9329..10816, 14 pages, C1); reader glitch at ev0 pc 1169 (`bgm 0`, `gold 0`, `map 0`, `vars a:0` for one page).
* BGM times after the opening differ by +10..16 s (original later) in the hub scenes; dwell times differ (the original runs at `--adv 300`).
* Unit 1 / 15 flagged hidden at ev0 pc 1857 in the earlier proof did **not** recur.


## 5. Unreachable parts, tool limits, what was not covered

* **Post-battle flows past the injected `complete`**: the original stops in mode 7 when the injected script ends. The story *after* a `complete`
  (night, inn `goodnight`, next episode `begin`) was therefore reached only through a hub save written after the battle (segments `a02`,
  `a03r`, `a04`, `a05`, ...). Episode 16's begin pages and the story between VB_29 and VB_30 are not covered (3 pages of event 16).
* **Episode 6 hub** (V1_22..V1_25, guild / weapon / store / cemetery pages before the battle) and the episode 7 hub before `happen` were not run
  (queue pruning for the time cap); episode 6 is covered by the battle segment b10r only (20 pages). Episode 14 has no hub (begin -> battle).
* **Scripted loss** (event 3 `duel`, VB_04, the port's chain ends it as "battle lost after 3 turns"): the start and enemy phase were checked
  (b04b); the loss itself was not (V2).
* **Mouse-only states**: battle selection, shop purchases, the town hover, popup menus. The original's shop item lists and the EXP split box are
  closed blind; their contents are not compared.
* **Stop asymmetry** in the `win` segments: the port stops 0.5 s into the next hub, the original 2 s after the script mode ends (mode 7 or hub);
  when they differ the longer side shows "only in port / only in original" pages (b10r 36, b18 60, b23 60, b12 55, b28 24, b29 50, b30 40).
* **Timing** (page time, BGM time, palette time) is not evaluated: the hub segments run with `--adv 300 --skip-waits`; known earlier results (opening
  170 s vs 120 s, cafe page 24 s) stand.
* The original is hit by random boot failures ("could not locate the game in guest memory"), 3 of 53 runs; the original reached the desktop
  after injected picks only in the very first harness (which could not answer the SYS 8 box: the "exit" was the unanswered confirm box, see section 6).
* Hub segments make up to 12 injected town picks (a11) without a crash. The "quit to desktop after many picks" of the earlier proof run did not
  recur once the modal boxes were answered, so that was probably the unanswered SYS 8 box too (not proven).

## 6. Tools and reproduction

Test-only hooks added (all env-driven, no effect without the variable): `fs2.c` `FS2_TEST_SAVE_EACH=K` (+ `FS2_TEST_SAVE_DIR`) hub saves,
`fs2_test_battle_save` (called after the slot-30 autosaves in `game.c`) battle-start saves, `FS2_TEST_STOP_EP=N`, `FS2_TEST_STOP_HUB`,
`FS2_TEST_STOP_CHANGE`; `battle.c` `FS2_TEST_ENDTURN=N` (end the player phase N times, 4 s after it starts), `FS2_TEST_WIN` (declare victory at
the next player phase and quit at the next battle).
`tools/origtrace`: `run_orig.py` `--until seg:M | chg | win:0`, blind modal handling, `complete` injection; `origstate.py` event number falls
back to the episode for loaded battle saves; `sampler.py` failure callback; `diff.py` `--turn-norm`, enemy moves merged per unit; `v1sum_fs2.py`,
`v1table.py`, `v1events.py` (this report's tables).

```
# 1. saves (one port run, ~15 min): FS2_TEST_SAVE_EACH=1 FS2_TEST_SAVE_DIR=<copy of gamedata/FS2> SDL_VIDEODRIVER=offscreen \
#      farland <copy> --fs2 --event 0 --play --autoplay --autobattle --turbo --trace chain.jsonl --max-ms 90000000
# 2. hub segment: original from SAVE05.DAT (a copy of V1_nn.DAT)
python tools/origtrace/run_orig.py --inst 5 --game 2 --save SAVE05.DAT --slot 5 --settle 2 --until seg:N --after-keys "F10 WAIT700 A+Y" \
       --adv 300 --skip-waits --secs 1000 --out o.jsonl
FS2_TEST_ENDTURN=1 FS2_TEST_STOP_EP=N farland <copy with SAVE05.DAT> --fs2 --load 5 --autoplay --turbo --trace p.jsonl --max-ms 6000000
# 3. battle segment (VB_nn.DAT as SAVE05.DAT)
python tools/origtrace/run_orig.py ... --until win:0 --after-keys "F10 WAIT700 A+Y" --secs 600 --out o.jsonl
FS2_TEST_ENDTURN=1 FS2_TEST_WIN=1 FS2_TEST_STOP_HUB=1 farland <copy> --fs2 --load 5 --autoplay --turbo --trace p.jsonl
python tools/origtrace/diff.py o.jsonl p.jsonl --turn-norm
```

## 7. Fix pass (2026-12-01, master e2b2066 + this branch): status per cause, re-measured against the original

The sweep of sections 2-6 ran on eb9cae2. Master e2b2066 already contained the scene fixes 3c0f164 / ca80bbb / 396dd66 / cac83ec / 3aa22b6, so every
cause was **re-checked on the current build first**: new hub saves written by the port (`FS2_TEST_SAVE_EACH`, event 0 chain + event 4 chain), the original
loading them (`run_orig.py --until seg:M`), old build (e2b2066) and fixed build both diffed against the same original trace (`diff.py --turn-norm`).
Segments run: a01 (V1_01, events 1), a02 (V1_04: ev1 -> 2), a05 (ev5), a09 (ev9), a11 (ev11), a15 (ev15), a17 (ev17).

| cause | status | evidence |
|---|---|---|
| C1 party sprite variant | **fixed already in e2b2066** (3c0f164 / 396dd66 / cac83ec); one residual, open | a01: 55 differing pages -> 6 (timing only); a09: no variant differences left (old build too); a05 / a15 / a17 clean. Residual: ev11 `outfield` after a hub visit (a11, pc 9026..11130, 5 pages): the original shows the party as `..A` (`[25,30]` ...) after `LOAD_MAP 74; LOAD_UNITS 74`, the port `..V`. The exe frees the rows on leaving the town (0x43feb6) and LOAD_UNITS keeps the party races, so the first load picks the letter; why it is `a` there (a mode word other than 4 at that moment) was not isolated. Not changed. |
| C2 camera | **fixed** (`LOAD_MAP` resets the scroll to 0,0, exe 0x41bbee; the port kept the previous scene's scroll) | a05 `macdogal` pc 5950..7239 `cam [0,0]!=[512,480]` (old) gone; a17 `macdogal` `cam [0,0]!=[516,238]` gone; the captures of the original show cam 0,0 with the party near the screen centre. Not visible in a09 on the old build because that save's previous scene had scroll 0. Remaining: enemy-phase camera follow in the battle (a05 enemy-end `[224,432]` vs `[0,448]`, a15 `[512,208]` vs `[352,256]`, a11 start `[0,208]` vs `[176,200]`) - battle code, not touched. |
| C3 stale turn | **fixed** (`game_load`: hub save -> `resume_turn` 0) | a11: enemy phase of the first turn "identical (8 actions)" (before: original 3 moves, port 0); the other segments' first player phase is turn 0. The event 11 enemy-AI difference (C11) was this. |
| C4 reward EXP | **fixed**: SYS 9 opens the EXP split dialog (docs/fs2.md section 7); default = balanced split, autoplay takes it | exe disassembly 0x414e4a (init presses 均衡分配 itself; sort-and-level rule, 公平, bar drag, 決定 adds, level-up loop 0x4136b8). Verified in the port: pool 200 over exp 135 / 160 -> +113 / +87, both level 3. Not compared against the original's dialog (modal Win32 box, blind answers only). |
| C5 guest unit 11 | **fixed** (SYS 1 frees every slot >= 10 record with mode word 1, exe 0x41329b; the port freed only script sprites) | a02: `unit 11 extra in port` 109 pages -> 9 (those are pages before the first SYS 1 of a save written by the pre-fix build). SYS 12 (0x4137e6) was a no-op in the port and is now implemented (frees the story enemies, also removes the `unit 8 extra in port` forced-victory artifact). |
| C6 party 3-7 / state-9 records visible | **fixed** (state 9 records load no sprite in the exe: `sprite none`, `vis 0`; the port keeps them hidden until SYS 15 / 18 / 46 / 48 reveal them) | a15 `rush` units 3-7 and battle-start units 4-7 gone; a17 `guild / weapon / church / macdogal / departure` units 8#7..9 (state-9 reinforcements) gone: 46 differing pages -> 5. |
| C7 / C8 / C9 / C10 | unchanged (tool limits, RNG noise, known small items) | |
| C11 event 11 enemy AI | **fixed by C3** | see C3 |
| C12 palette 119 % | **not a grade**: the unit class (0xd0..0xef) reads 119 % in 44 of 141 battle samples of the original (a01 `palg`), 100 % in the port. It is the highlight palette cycle (0x41b873, docs/battle.md "Battle overlays and battle palette": 0xd0..0xdf are rotated every >= 60 ms in the phases 1-4 and 7); the port draws the same rotation inside the APD sheets (`apd_hl_cycle`), so its palfx class grade stays 100 %. No palfx change needed. |

Remaining diffs of the re-run segments are the known tool limits (stop asymmetry, enemy HP rolls, timing, first-poll map -1 glitch).

### Soak vs master c1b58c9 (offscreen, `--turbo --max-ms 3600000`, data copies, timeout 1500, 4 parallel; won / lost per start event 0..17)

| start | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 | 17 | total |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| master c1b58c9 | 3/1 | 3/1 | 2/1 | 1/1 | 8/0 | 1/1 | 6/0 | 7/0 | 12/0 | 10/0 | 12/0 | 13/0 | 11/0 | 11/0 | 9/0 | 0/1 | 2/0 | 1/0 | 112 / 6 |
| this branch | 3/1 | 3/1 | 2/1 | 1/1 | 8/0 | 1/1 | 6/0 | 7/0 | 11/0 | 10/0 | 12/0 | 13/0 | 12/0 | 11/0 | 9/0 | 0/1 | 2/0 | 1/0 | 112 / 6 |

No crashes (rc 0 everywhere), no new losses or stalemates; the six losses are the same in both (event 3 solo duel on starts 0-3, and the event 5 / 15 ones already on master). Starts 8 / 12 differ by one won battle (virtual time budget).
`--autobattle` gives every record the whole SYS 9 pool (see docs/fs2.md section 7); with the balanced split alone the event 11 chain stalemated in the event 12 boss fight (weaker party), so the soak harness keeps the old economy. rules_test: 3555 checks passed.

## 8. Remaining-differences pass (2026-12-02)

* **Event 11 `outfield` party letter (`..A` vs `..V`): driver artefact, port correct.** The town click handler calls 0x43cf45(0), which runs 0x43feb6 (frees every unit sprite and the race-row cache 0x475194) before RunEvent; entering the town (OP36 -> 0x43cf45(1)) reloads all units in mode 9 (letter `a`). The injected pick of `run_orig.py` skips the click handler, so the hub's `a` rows survive into `outfield` (no CLEAR_SCENE before its LOAD_UNITS). A real click frees them and LOAD_UNITS loads `v` like the port. A real difference found in the same trace: FIELD_UI (op 0x30, FS2 0x412823) sets mode word 1 and reloads all units, so rows are `a` with battle poses (COMPLETE / DEAD), no SET pose; the port now does that for FS2 (the a11 sprite diffs after FIELD_UI are gone).
* **Camera, enemy phase (item 2).** FS2 end of the enemy phase centres on the first slot whose state is not in {1,3,4,5,8,9} (0x4229b6..0x422a48); FS1 on slot 0 (0x41b4f0); battle start (op 1D 0x4121d7) on the first slot whose state is not 9; an FS2 `AUTOSAVE; END` battle start centres on that unit as well (a11 `[0,208]`, was the scene's `[176,200]`; FS1 keeps the script camera, V1 D6). While an enemy walks the camera follows it every step (original: 8 px per step along the path, jump to the next unit's tile at the start of its step); the port jumped once per unit. Implemented in `battle.c` (`camera_unit`, follow in `BS_ACTING`). FS1 not re-traced (same code shape). The a11 enemy-end sample is mid-pan in the original (sampling).
* a11 still shows the unit-8 state-9 records (`state 0 hp 1` in the original, `9 / 0` in the port); not touched.
