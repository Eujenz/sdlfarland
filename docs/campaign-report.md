# Campaign report (FS1 events 1-50, `--campaign`)

Binary `build_soak/farland.exe`; per event: `farland.exe out/camp_fs_N --event N --autoplay --autobattle --max-ms 1400000` with `FARLAND_DEBUG=1`; runner timeout 1500 s; 4 in parallel. PASS = `event N complete -> event N+1 begin` seen (engine killed there).

Counts: END=3, PASS=45, STALEMATE=2 (total 50)

| N | result | battle turns | duration (s) | notes |
|---|---|---|---|---|
| 01 | PASS | 12 | 272 | battle won |
| 02 | PASS | 22 | 666 | battle won |
| 03 | PASS | 14 | 463 | battle won |
| 04 | PASS | 21 | 415 | battle won |
| 05 | PASS | 23 | 445 | battle won |
| 06 | PASS | 16 | 416 | battle won |
| 07 | PASS | 25 | 474 | battle won |
| 08 | PASS | 18 | 518 | battle won |
| 09 | STALEMATE | 60 | 641 | battle lost |
| 10 | PASS | 29 | 721 | battle won |
| 11 | PASS | 15 | 472 | battle won |
| 12 | PASS | 23 | 597 | battle won |
| 13 | PASS | 49 | 1098 | battle won |
| 14 | STALEMATE | 60 | 1079 | battle lost |
| 15 | PASS | 7 | 381 | battle won |
| 16 | PASS | 14 | 622 | battle won |
| 17 | PASS | 22 | 697 | battle won |
| 18 | PASS | 17 | 363 | battle won |
| 19 | PASS | 11 | 544 | battle won |
| 20 | PASS | 32 | 585 | battle won |
| 21 | PASS | 14 | 298 | battle won |
| 22 | PASS | 24 | 578 | battle won |
| 23 | PASS | 26 | 649 | battle won |
| 24 | PASS | 36 | 1037 | battle won |
| 25 | END | - | 69 | ended without RESET (expected for story-arc end) |
| 26 | END | - | 239 | ended without RESET (expected for story-arc end) |
| 27 | PASS | 10 | 347 | battle won |
| 28 | PASS | 32 | 623 | battle won |
| 29 | PASS | 9 | 298 | battle won |
| 30 | PASS | 1 | 53 | battle won |
| 31 | PASS | 1 | 23 | battle won |
| 32 | PASS | 1 | 25 | battle won |
| 33 | PASS | 2 | 43 | battle won |
| 34 | PASS | 1 | 26 | battle won |
| 35 | PASS | 1 | 25 | battle won |
| 36 | PASS | 1 | 30 | battle won |
| 37 | PASS | 2 | 49 | battle won |
| 38 | PASS | 1 | 36 | battle won |
| 39 | PASS | 2 | 67 | battle won |
| 40 | PASS | 1 | 34 | battle won |
| 41 | PASS | 1 | 20 | battle won |
| 42 | PASS | 2 | 48 | battle won |
| 43 | PASS | 2 | 47 | battle won |
| 44 | PASS | 2 | 63 | battle won |
| 45 | PASS | 2 | 44 | battle won |
| 46 | PASS | 3 | 89 | battle won |
| 47 | PASS | 2 | 49 | battle won |
| 48 | PASS | 1 | 36 | battle won |
| 49 | PASS | 3 | 103 | battle won |
| 50 | END | - | 56 | ended without RESET (expected for story-arc end) |

## Non-PASS events

### event 09: STALEMATE

- exit code: 0, runner kill: no, duration: 641 s
- full log: `out/campaign/ev09.log`
- remaining units at stalemate:

```
  slot 18 id 10 race 19 mode 3 state 0 hp 59 at (11,32) hidden 0
  slot 22 id 10 race 36 mode 2 state 0 hp 103 at (19,22) hidden 0
  slot 23 id 10 race 36 mode 2 state 0 hp 103 at (15,27) hidden 0
  slot 25 id 10 race 48 mode 2 state 0 hp 99 at (16,22) hidden 0
  slot 26 id 10 race 48 mode 3 state 0 hp 104 at (17,32) hidden 0
  slot 27 id 10 race 48 mode 3 state 0 hp 98 at (13,32) hidden 0
  slot 28 id 15 race 55 mode 2 state 0 hp 154 at (7,28) hidden 0
  party id 1 hp 66 state 0 at (22,15)
  party id 2 hp 57 state 0 at (18,35)
  party id 4 hp 74 state 0 at (16,13)
  party id 6 hp 75 state 0 at (21,37)
  party id 5 hp 63 state 0 at (23,33)
  party id 3 hp 48 state 0 at (24,32)
  party id 8 hp 52 state 0 at (19,13)
  party id 9 hp 60 state 0 at (18,38)
```

Log tail (last 15 lines):

```
  slot 25 id 10 race 48 mode 2 state 0 hp 99 at (16,22) hidden 0
  slot 26 id 10 race 48 mode 3 state 0 hp 104 at (17,32) hidden 0
  slot 27 id 10 race 48 mode 3 state 0 hp 98 at (13,32) hidden 0
  slot 28 id 15 race 55 mode 2 state 0 hp 154 at (7,28) hidden 0
  party id 1 hp 66 state 0 at (22,15)
  party id 2 hp 57 state 0 at (18,35)
  party id 4 hp 74 state 0 at (16,13)
  party id 6 hp 75 state 0 at (21,37)
  party id 5 hp 63 state 0 at (23,33)
  party id 3 hp 48 state 0 at (24,32)
  party id 8 hp 52 state 0 at (19,13)
  party id 9 hp 60 state 0 at (18,38)
battle lost after 61 turns
audio: MIDI MIDI/BGM14_GS.MID
event 9 finished: END (640895 ms)
```

### event 14: STALEMATE

- exit code: 0, runner kill: no, duration: 1079 s
- full log: `out/campaign/ev14.log`
- remaining units at stalemate:

```
  slot 23 id 10 race 48 mode 2 state 0 hp 137 at (10,20) hidden 0
  slot 24 id 10 race 40 mode 2 state 0 hp 152 at (5,19) hidden 0
  party id 1 hp 86 state 0 at (18,16)
  party id 2 hp 70 state 0 at (15,21)
  party id 4 hp 94 state 0 at (14,16)
  party id 6 hp 93 state 0 at (20,21)
  party id 5 hp 83 state 0 at (19,22)
  party id 3 hp 63 state 0 at (17,15)
  party id 8 hp 72 state 0 at (16,15)
  party id 9 hp 76 state 0 at (17,16)
  party id 7 hp 67 state 0 at (18,17)
```

Log tail (last 15 lines):

```
autobattle: stalemate after 60 turns; remaining enemy-side units:
  slot 23 id 10 race 48 mode 2 state 0 hp 137 at (10,20) hidden 0
  slot 24 id 10 race 40 mode 2 state 0 hp 152 at (5,19) hidden 0
  party id 1 hp 86 state 0 at (18,16)
  party id 2 hp 70 state 0 at (15,21)
  party id 4 hp 94 state 0 at (14,16)
  party id 6 hp 93 state 0 at (20,21)
  party id 5 hp 83 state 0 at (19,22)
  party id 3 hp 63 state 0 at (17,15)
  party id 8 hp 72 state 0 at (16,15)
  party id 9 hp 76 state 0 at (17,16)
  party id 7 hp 67 state 0 at (18,17)
battle lost after 61 turns
audio: MIDI MIDI/BGM14_GS.MID
event 14 finished: END (1078354 ms)
```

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
event 25 finished: END (68241 ms)
```

### event 26: END

- exit code: 0, runner kill: no, duration: 239 s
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
event 26 finished: END (238642 ms)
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
event 50 finished: END (55675 ms)
```

