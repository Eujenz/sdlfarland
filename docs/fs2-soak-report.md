# FS2 soak report (events 0-17)

Command per event: `FARLAND_DEBUG=1 FARLAND_TRACE=1 timeout 700 ./build_fs2soak/farland.exe out/fs2soak_N --fs2 --event N --autoplay --autobattle --max-ms 600000 --shots out/fs2soak/shotN 60000`
Logs: `out/fs2soak/evNN.log`. Screenshots: `out/fs2soak/shotN/ev_NNNN.bmp` (3-10 per event).
Binary: `build_fs2soak/farland.exe` built from the current tree.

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

### Event 01 (wait 2, fx)
Log tail (last trace lines):
```
[599854] 0977 op 08 sub 0 args 15 1 0 *f.event01
[599854] 0986 op 02 sub 0 args 8 0 0
[599854] 0989 op 09 sub 0 args 0 0 0
event 1: time limit at pc=254 wait=2
```
The town autoplay re-selected `inn` 71 times in the run, so the hub loop never leaves town. Script context near offset 0x0989 (`parse_event.py event01.dat`, decimal offsets; the trace offset does not line up exactly with a parsed command, so treat this as approximate):
```
 2391  18 HOURGLASS   0
 2394  05 FACE_BOTTOM 10 "c"
 2399  10 WAVE        "stage01\\1-021"
 2415  06 SAY         "哼！我．．．我名門出身，怎麼可以"
 2450  06 SAY         "輕易透露出我的身份和職業呢？」"
 2483  18 HOURGLASS   0
 2486  04 FACE_TOP    14 "*"
```

### Event 04 (wait 2, fx)
Log tail:
```
[599489] 0233 op 2c sub 0 args 2 3 0
[599489] 2b69 op 1c sub 0 args 1 15 21
[599489] 2b6e op 1f sub 0 args 1 2 0
[599489] 2b72 op 02 sub 0 args 8 0 0
[599489] 2b75 op 09 sub 0 args 0 0 0
event 4: time limit at pc=1037 wait=2
```
The block 2b6e-2bd3 repeats in the final 60 s, and the run waits on a fx that never completes. Script context near 0x2b75 (dec 11125):
```
11127  18 HOURGLASS   0
11130  04 FACE_TOP    0
11133  05 FACE_BOTTOM 0
11136  01 WAIT        500
11143  05 FACE_BOTTOM 3 "d"
11148  10 WAVE        "stage04\\27"
11161  06 SAY         "[S32]爸爸！？[S16]」"
11184  01 WAIT        500
```

### Event 09 (wait 2, fx)
Log tail:
```
[599618] 2bbe op 04 sub 0 args 0 0 0
[599618] 2bc1 op 19 sub 0 args 1 0 0 walk
[599618] 2bce op 03 sub 0 args 8 0 0
[599618] 2bd1 op 09 sub 0 args 0 0 0
event 9: time limit at pc=1046 wait=2
```
The last 60 s repeat the 2bc1-2bd3 block (op 11 at 2bd3 about 12 times). Script context near 0x2bd1 (dec 11217):
```
11188  25 COPY_POS    2 4
11192  05 FACE_BOTTOM 4 "k"
11197  10 WAVE        "stage09\\guild\\11"
11216  06 SAY         "艾魯當然是投我一票囉？」"
11246  18 HOURGLASS   0
11249  25 COPY_POS    4 2
11262  10 WAVE        "stage09\\guild\\12"
```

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
