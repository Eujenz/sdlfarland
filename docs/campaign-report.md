# Campaign report (FS1 events 1-50, `--campaign`)

Binary `build_soak/farland.exe`; per event: `farland.exe out/camp_fs_N --event N --autoplay --autobattle --max-ms 1400000` with `FARLAND_DEBUG=1`; runner timeout 1500 s; 4 in parallel. PASS = `event N complete -> event N+1 begin` seen (engine killed there).

Counts: END=3, PASS=47 (total 50)

| N | result | battle turns | duration (s) | notes |
|---|---|---|---|---|
| 01 | PASS | 12 | 272 | battle won |
| 02 | PASS | 19 | 643 | battle won |
| 03 | PASS | 13 | 569 | battle won |
| 04 | PASS | 22 | 422 | battle won |
| 05 | PASS | 20 | 413 | battle won |
| 06 | PASS | 16 | 416 | battle won |
| 07 | PASS | 25 | 477 | battle won |
| 08 | PASS | 18 | 518 | battle won |
| 09 | PASS | 24 | 525 | battle won |
| 10 | PASS | 22 | 722 | battle won |
| 11 | PASS | 15 | 472 | battle won |
| 12 | PASS | 23 | 582 | battle won |
| 13 | PASS | 25 | 787 | battle won |
| 14 | PASS | 22 | 843 | battle won |
| 15 | PASS | 7 | 381 | battle won |
| 16 | PASS | 14 | 627 | battle won |
| 17 | PASS | 20 | 681 | battle won |
| 18 | PASS | 10 | 346 | battle won |
| 19 | PASS | 11 | 555 | battle won |
| 20 | PASS | 21 | 512 | battle won |
| 21 | PASS | 14 | 302 | battle won |
| 22 | PASS | 20 | 533 | battle won |
| 23 | PASS | 24 | 623 | battle won |
| 24 | PASS | 28 | 812 | battle won |
| 25 | END | - | 69 | ended without RESET (expected for story-arc end) |
| 26 | END | - | 240 | ended without RESET (expected for story-arc end) |
| 27 | PASS | 10 | 380 | battle won |
| 28 | PASS | 25 | 627 | battle won |
| 29 | PASS | 9 | 312 | battle won |
| 30 | PASS | 1 | 57 | battle won |
| 31 | PASS | 1 | 27 | battle won |
| 32 | PASS | 1 | 33 | battle won |
| 33 | PASS | 2 | 64 | battle won |
| 34 | PASS | 1 | 32 | battle won |
| 35 | PASS | 1 | 31 | battle won |
| 36 | PASS | 1 | 31 | battle won |
| 37 | PASS | 2 | 67 | battle won |
| 38 | PASS | 1 | 48 | battle won |
| 39 | PASS | 2 | 77 | battle won |
| 40 | PASS | 1 | 42 | battle won |
| 41 | PASS | 1 | 28 | battle won |
| 42 | PASS | 2 | 62 | battle won |
| 43 | PASS | 2 | 59 | battle won |
| 44 | PASS | 2 | 74 | battle won |
| 45 | PASS | 2 | 56 | battle won |
| 46 | PASS | 3 | 109 | battle won |
| 47 | PASS | 2 | 60 | battle won |
| 48 | PASS | 1 | 51 | battle won |
| 49 | PASS | 3 | 121 | battle won |
| 50 | END | - | 56 | ended without RESET (expected for story-arc end) |

## Non-PASS events

### event 25: END

- exit code: 0, runner kill: no, duration: 69 s
- full log: `out/campaign/ev25.log`

Log tail (last 15 lines):

```
audio: MIDI MIDI/BGM20_GS.MID
unit id=1 race=0 at (22,19) CHAR_00V anim=SET
unit id=2 race=2 at (22,20) CHAR_02V anim=SET
unit id=4 race=6 at (22,18) CHAR_06V anim=SET
unit id=6 race=10 at (22,21) CHAR_10V anim=SET
unit id=5 race=8 at (22,17) CHAR_08V anim=SET
unit id=3 race=4 at (23,18) CHAR_04V anim=SET
unit id=8 race=14 at (23,20) CHAR_14V anim=SET
unit id=9 race=16 at (23,21) CHAR_16V anim=SET
unit id=7 race=13 at (23,17) CHAR_13V anim=SET
unit id=26 race=71 at (16,17) CHAR_71A anim=STAND
unit id=27 race=72 at (16,21) CHAR_72A anim=STAND
unit id=25 race=66 at (17,19) CHAR_66A anim=STAND
save slot 30: ok
event 25 finished: END (68306 ms)
```

### event 26: END

- exit code: 0, runner kill: no, duration: 240 s
- full log: `out/campaign/ev26.log`

Log tail (last 15 lines):

```
unit id=8 race=14 at (30,17) CHAR_14V anim=SET
unit id=9 race=16 at (30,19) CHAR_16V anim=SET
unit id=7 race=13 at (13,14) CHAR_13V anim=SET
audio: MIDI MIDI/BGM14_GS.MID
audio: MIDI MIDI/BGM21_GS.MID
unit id=1 race=0 at (13,20) CHAR_00V anim=SET
unit id=2 race=2 at (15,21) CHAR_02V anim=SET
unit id=4 race=6 at (19,22) CHAR_06V anim=SET
unit id=6 race=10 at (17,21) CHAR_10V anim=SET
unit id=5 race=8 at (22,22) CHAR_08V anim=SET
unit id=3 race=4 at (18,23) CHAR_04V anim=SET
unit id=8 race=14 at (17,20) CHAR_14V anim=SET
unit id=9 race=16 at (18,19) CHAR_16V anim=SET
audio: MIDI MIDI/BGM22_GS.MID
event 26 finished: END (239401 ms)
```

### event 50: END

- exit code: 0, runner kill: no, duration: 56 s
- full log: `out/campaign/ev50.log`

Log tail (last 15 lines):

```
unit id=2 race=2 at (28,24) CHAR_02V anim=SET
unit id=4 race=6 at (28,22) CHAR_06V anim=SET
unit id=6 race=10 at (28,25) CHAR_10V anim=SET
unit id=5 race=8 at (28,21) CHAR_08V anim=SET
unit id=3 race=4 at (29,23) CHAR_04V anim=SET
unit id=8 race=14 at (29,24) CHAR_14V anim=SET
unit id=9 race=16 at (29,25) CHAR_16V anim=SET
unit id=7 race=15 at (29,22) CHAR_15V anim=SET
unit id=10 race=46 at (21,29) CHAR_46A anim=STAND
unit id=10 race=46 at (21,19) CHAR_46A anim=STAND
unit id=10 race=65 at (18,26) CHAR_65A anim=STAND
unit id=10 race=65 at (19,21) CHAR_65A anim=STAND
unit id=12 race=67 at (18,23) CHAR_67V anim=SET
save slot 30: ok
event 50 finished: END (55709 ms)
```


## Turbo regression, 2026-11-30

All 50 FS1 events started directly, `--turbo --max-ms 1800000` (30 virtual minutes each, chained into later events), 8 in parallel, 18 min wall time, at 8f37a2c: **329 battles won, 0 lost, 0 crashes, 0 stalemates.** Events 25, 26 and 50 are arc ends (END without a battle). The first run of this soak found a FARLAND_DEBUG-only crash in event 42 (an unbounded pattern index in the level-up debug print) and an event 5 loss caused by a harness revive meant for FS2; both are fixed in 8f37a2c.
