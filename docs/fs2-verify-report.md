# FS2 verification soak (events 0-17)

Re-run 2026-11-30 after restoring extracted/TGL/FS2/FS.EXE (it had been overwritten at 12:20; earlier results are void). Exe checked: `MZ` header, md5 matches gamedata/FS2/FS.EXE.

Build: merged tree incl. town autoplay, AUTOSAVE battle entry (cleared at PLAYER_PHASE), party preload, state 9, generic id 8, town save/menu. Per event: `farland.exe <copy> --fs2 --event N --autoplay --autobattle --max-ms 900000`, timeout 950 s, 4 in parallel.

| N | won | lost | N | won | lost |
|---|---|---|---|---|---|
| 0 | 1 | 0 | 9 | 2 | 0 |
| 1 | 1 | 0 | 10 | 2 | 0 |
| 2 | 2 | 0 | 11 | 1 | 0 |
| 3 | 2 | 1 | 12 | 2 | 0 |
| 4 | 2 | 0 | 13 | 2 | 0 |
| 5 | 3 | 0 | 14 | 3 | 0 |
| 6 | 1 | 0 | 15 | 4 | 0 |
| 7 | 2 | 0 | 16 | 1 | 0 |
| 8 | 2 | 0 | 17 | 1 | 0 |

Total 34 won, 1 lost. No crashes (all rc=0). Most runs end at the 15-minute limit (FS2 episodes are longer).

The one loss is event 3's second battle: unit 2 fights alone while units 1 and 3 are hidden (state 9), and the defeat count follows the original rules (FS2 FS.EXE 0x4031fe). The rule is faithful; autobattle simply cannot win this solo fight.

## Turbo soak, 60 virtual minutes per start event (2026-11-30)

`--turbo --max-ms 3600000` (fixed 16 ms steps, validated against the real-time runs above: same battles, turns and saves), 8 in parallel, about 18 min wall time for all 18 start events. Each run chains on into later episodes.

| start | won | lost | start | won | lost |
|---|---|---|---|---|---|
| 0 | 8 | 1 | 9 | 15 | 0 |
| 1 | 9 | 1 | 10 | 14 | 0 |
| 2 | 10 | 1 | 11 | 14 | 0 |
| 3 | 10 | 1 | 12 | 13 | 0 |
| 4 | 10 | 0 | 13 | 11 | 0 |
| 5 | 9 | 0 | 14 | 8 | 1 |
| 6 | 8 | 0 | 15 | 9 | 0 |
| 7 | 11 | 0 | 16 | 0 | 1 |
| 8 | 16 | 0 | 17 | 1 | 0 |

No crashes, no game over. Losses: starts 0-3 all hit the event 3 solo battle (known, harness weakness). Starts 14 and 16 hit the event 16 story battle, which cannot be won in the port: after 60 turns the only enemies left are three race-66 units at (0,0) (one state 0 with 1 hp, two in state 9) - under investigation.

### Re-run after the SYS 46 fix (9f12d48) and the required-killer harness (37f3995)

Event 16 was not a victory-check bug: SYS 46 revived the wrong unit (the first generic unit instead of the hook target 0x4810a4), which brought back a hidden unit at (0,0). Fixed; bosses that only one unit may finish (EV16 beat25, EV14 beat22: unit 2) are handled by the harness.

| start | won | lost | start | won | lost |
|---|---|---|---|---|---|
| 0 | 8 | 1 | 9 | 15 | 0 |
| 1 | 9 | 1 | 10 | 14 | 0 |
| 2 | 10 | 1 | 11 | 14 | 0 |
| 3 | 10 | 1 | 12 | 13 | 0 |
| 4 | 10 | 0 | 13 | 12 | 0 |
| 5 | 9 | 0 | 14 | 9 | 0 |
| 6 | 8 | 0 | 15 | 9 | 0 |
| 7 | 11 | 0 | 16 | 2 | 0 |
| 8 | 14 | 0 | 17 | 1 | 0 |

No crashes, no stalemates, no game over; 188 won. The only losses are the event 3 solo battle (known).

### Re-run after range-exact palette fades (4a22015)

All 18 FS2 start events (60 virtual min) and all 50 FS1 events (30 virtual min): identical won/lost to the previous run except FS2 start 12 (12 won instead of 13: the exact fade timings make the run reach a slightly earlier script position, pc 1941 vs 2044, at the time limit). No crashes, stalemates or game overs; FS1: identical to the previous run (events 2,3,4,7,8,9,10,12 first looked stalled, but those runs had incomplete game-data copies from running 14 soaks at once; re-run cleanly they match exactly). Runners now refuse to start on a failed copy. (A first attempt of this soak lost most runs to a launcher failure before the game started - no logs were written; they were re-run.)

### Re-run after the BGM / episode choosers (93df703) and SYSTEM.APD battle overlays (f6b2db0)

FS2, all 18 start events (60 virtual min): identical to the previous run. FS1, all 50 events (30 virtual min): 329 won, 0 lost, 0 crashes, 0 stalemates, the same as before the palette work. 6 runs in parallel, every data copy checked.

### Re-run after the APD anim fix, battle weather and FS1 SYS completion (4c4f360), all runs offscreen

FS2, 18 start events (60 virtual min): 175 won; the only losses are still the 4 runs hitting the event 3 solo battle. FS1, 50 events (30 virtual min): 312 won, 0 lost, 0 crashes, 0 stalemates. Win counts are a little lower than before because anim lengths, BGM fades and weather change the timing, so slightly less is played within the time limit; no new loss, stall or crash.

## 2026-12-01 — after battle UI/controls parity (merge of 371a1f8, d3950f0)

FS1, 50 events (30 virtual min, offscreen): 309 won, 0 lost, 0 crashes, 0 stalemates. FS2, start events 1-17 (60 virtual min): 152 won; the only losses are the 3 runs reaching the event 3 solo battle (known). Event 18 does not exist (start 0 was not run this time). The EXP dialog after every rewarded attack (~0.4 s) makes battles slightly longer, so fewer are played within the limit.

## 2026-12-01 — after spell confirm, enemy dialog, scrolling, cursors (merge of 50cdcb7)

FS1, 50 events: 309 won, 0 lost, 0 crashes, 0 stalemates. FS2, start events 0-17: 160 won; the only losses are the 4 runs reaching the event 3 solo battle (known; to be checked against the original as V2).

## 2026-12-01 — after scene fixes (82bb219; includes D2/D3 status-spell fix and V2 game over)

FS1, 50 events: 324 won, 0 lost, 0 crashes, 0 stalemates (final battles of events 25 and 50 now play). FS2, start events 0-17: 125 won, 6 runs end in GAME OVER (title). Starts 0-3 reach the event 3 solo battle (winnable only with a better weapon; autobattle never shops). New: starts 9 and 14 lose an event 14 battle (after 61 and 5 turns) — under investigation (suspect status-spell rule changes applied to FS2 without FS2 verification).
