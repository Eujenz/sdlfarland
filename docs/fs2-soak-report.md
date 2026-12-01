# FS2 soak report (events 0-17)

Command per event (historical; the `build_fs2soak/` dir was removed from the tree): `FARLAND_DEBUG=1 FARLAND_TRACE=1 timeout 700 ./build_fs2soak/farland.exe out/fs2soak_N --fs2 --event N --autoplay --autobattle --max-ms 600000 --shots out/fs2soak/shotN 60000`
Logs: `out/fs2soak/evNN.log`. Screenshots: `out/fs2soak/shotN/ev_NNNN.bmp` (3-10 per event).
Binary: `build_fs2soak/farland.exe` (historical build dir) built from the tree at the time of the run.

Notes on the data:
- Each event was run once in the final pass. Earlier passes were discarded because two runners overlapped on the same game-dir names and corrupted the results, and screenshots were deleted by a cleanup mistake; these are not used.
- "battle lost after 61 turns" appears in every battle that ends the run with `END`; the autobattle turn cap appears to count as a loss (see problems).
- `cannot load` lines are all `audio: cannot load WAVE/*.WAV` (missing WAV files), not event loads.

## Results

| N | Furthest point reached | Battles won/lost | Stuck | Errors (cannot load) |
|---|---|---|---|---|
| 0 | Town outfield, battle turn loop at pc 1073, not resolved at 592 s | 0/0 | no (time limit, still advancing) | 0 |
| 1 | Town hub: `inn` re-picked 71 times; last trace pc 254 | 0/0 | **yes** (wait 2 fx) | 0 |
| 2 | event 2 END at 479.7 s | 0/1 | no | 5 |
| 3 | event 3 END at 479.8 s | 0/1 | no | 5 |
| 4 | stage04 dialogue, time limit at pc 1037 | 1/0 | **yes** (wait 2 fx) | 5 |
| 5 | Town outfield, battle at pc 1073 unresolved | 0/0 | no (time limit) | 5 |
| 6 | **CRASH** (exit 127) at 381 s, text box | 0/0 | n/a | 0 |
| 7 | **CRASH** (exit 127) at 372 s, stage01 1-081 text | 0/0 | n/a | 1 |
| 8 | event 8 END at 311.8 s | 0/1 | no | 0 |
| 9 | stage09 guild dialogue, time limit at pc 1046 | 2/0 | **yes** (wait 2 fx) | 17 |
| 10 | event 10 END at 531.6 s | 0/1 | no | 5 |
| 11 | stage01 1-124 dialogue, time limit at pc 1341, click wait | 1/0 | no (advancing, click wait) | 13 |
| 12 | **CRASH** (exit 127) at 65 s, dialogue | 0/0 | n/a | 0 |
| 13 | **CRASH** (exit 127) at 531 s, event02 call | 1/0 | n/a | 13 |
| 14 | event 14 END at 427.5 s | 0/1 | no | 3 |
| 15 | event 15 END at 166.5 s | 0/1 | no | 3 |
| 16 | event 16 END at 391.2 s | 0/1 | no | 5 |
| 17 | Town outfield, battle at pc 1073 unresolved | 0/0 | no (time limit) | 4 |

## Stuck events

Raw trace tails and script excerpts removed (re-run the command above and `parse_event.py eventNN.dat` to reproduce).

- Event 01: the town autoplay re-selected `inn` 71 times; the hub loop never left town (last pc 254, wait 2 fx; script context near 0x0989, HOURGLASS / SAY of stage01 1-021).
- Event 04: block 0x2b6e-0x2bd3 repeats in the last 60 s, waiting on a fx that never completes (pc 1037, script near 0x2b75, stage04 27 dialogue).
- Event 09: block 0x2bc1-0x2bd3 repeats (op 11 about 12 times), same fx wait (pc 1046, script near 0x2bd1, stage09 guild 11/12 dialogue).

## Crashes (non-zero exit, no time limit)

- Event 06: exit 127 at 381 s; last trace `[381082] 2126 op 18` (HOURGLASS, dialogue wait). No error line in the log.
- Event 07: exit 127 at 372 s; last trace `[372475] ... stage01\1-081`. No error line.
- Event 12: exit 127 at 65 s; last trace `[64860] 07cf op 18`. No error line.
- Event 13: exit 127 at 531 s; last trace `[530799] 3035 op 01 ... WAIT 1000` during a battle (`b.down_damage`). No error line.

## Problems

1. Event 01 hub loop: the town autoplay keeps choosing `inn` (71 times) and never progresses. Cause: autoplay hub selection does not advance after the inn visit.
2. Events 04 and 09: the script waits on a fx (wait 2) that never completes during dialogue/walk ops. Cause: fx completion not signalled in these sequences.
3. Events 06, 07, 12, 13: process exits 127 mid-script with no error line. Cause not identified from logs; needs a run under a debugger or with the exit path logged.
4. Events 00, 05, 17: battle turn loop at pc 1073 not resolved within 600 s. Progressing, not stuck, but no completion. Likely slow turn cadence in autobattle.
5. Events 11 and 13: dialogue click waits near the time limit (wait 4). Autoplay did not clear them.
6. Autobattle turn cap: battles ending with "lost after 61 turns" are treated as losses and the event still reaches END (events 2, 3, 8, 10, 14, 15, 16). Cause: turn-cap path counted as a loss.
7. Missing audio: `cannot load WAVE/SWING.WAV` and similar missing WAVs in events 2-17 (not fatal).
