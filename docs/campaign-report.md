# Campaign report (FS1 events 1-50, `--campaign`)

Binary `build_soak/farland.exe`; per event: `farland.exe out/camp_fs_N --event N --autoplay --autobattle --max-ms 1400000` with `FARLAND_DEBUG=1`; runner timeout 1500 s; 3 in parallel. PASS = `event N complete -> event N+1 begin` seen (engine killed there).

Counts: END=3, LOST=2, PASS=42, STALEMATE=3 (total 50)

| N | result | battle turns | duration (s) | notes |
|---|---|---|---|---|
| 01 | PASS | 10 | 223 | battle won |
| 02 | PASS | 23 | 524 | battle won |
| 03 | PASS | 25 | 538 | battle won |
| 04 | LOST | 10 | 231 | battle lost |
| 05 | PASS | 28 | 348 | battle won |
| 06 | PASS | 13 | 252 | battle won |
| 07 | PASS | 31 | 268 | battle won |
| 08 | PASS | 15 | 396 | battle won |
| 09 | PASS | 50 | 346 | battle won |
| 10 | LOST | 12 | 546 | battle lost |
| 11 | PASS | 14 | 342 | battle won |
| 12 | PASS | 20 | 254 | battle won |
| 13 | PASS | 18 | 411 | battle won |
| 14 | PASS | 24 | 712 | battle won |
| 15 | PASS | 6 | 353 | battle won |
| 16 | PASS | 13 | 506 | battle won |
| 17 | PASS | 22 | 476 | battle won |
| 18 | PASS | 18 | 371 | battle won |
| 19 | PASS | 20 | 603 | battle won |
| 20 | PASS | 15 | 454 | battle won |
| 21 | PASS | 15 | 281 | battle won |
| 22 | PASS | 21 | 335 | battle won |
| 23 | PASS | 23 | 426 | battle won |
| 24 | PASS | 34 | 489 | battle won |
| 25 | END | - | 69 | ended without RESET (expected for story-arc end) |
| 26 | END | - | 239 | ended without RESET (expected for story-arc end) |
| 27 | PASS | 29 | 555 | battle won |
| 28 | STALEMATE | 60 | 860 | battle lost |
| 29 | PASS | 8 | 225 | battle won |
| 30 | PASS | 2 | 83 | battle won |
| 31 | PASS | 4 | 96 | battle won |
| 32 | PASS | 2 | 49 | battle won |
| 33 | PASS | 4 | 86 | battle won |
| 34 | PASS | 3 | 59 | battle won |
| 35 | PASS | 3 | 69 | battle won |
| 36 | PASS | 4 | 115 | battle won |
| 37 | PASS | 13 | 244 | battle won |
| 38 | PASS | 4 | 88 | battle won |
| 39 | PASS | 57 | 494 | battle won |
| 40 | PASS | 4 | 87 | battle won |
| 41 | PASS | 3 | 107 | battle won |
| 42 | PASS | 8 | 208 | battle won |
| 43 | PASS | 8 | 153 | battle won |
| 44 | STALEMATE | 60 | 1124 | battle lost |
| 45 | PASS | 4 | 107 | battle won |
| 46 | PASS | 7 | 179 | battle won |
| 47 | PASS | 5 | 156 | battle won |
| 48 | STALEMATE | 60 | 404 | battle lost |
| 49 | PASS | 5 | 116 | battle won |
| 50 | END | - | 56 | ended without RESET (expected for story-arc end) |

## Non-PASS events

### event 04: LOST

- exit code: 0, runner kill: no, duration: 231 s
- full log: `out/campaign/ev04.log`

Log tail (last 15 lines):

```
ai unit 4 (mode 0, 24,5 m0 a0 hp2): dest 21,6 nd 4 action -1 -> 45,64
ai unit 4 (mode 0, 21,6 m1 a0 hp2): dest 21,6 nd 0 action -1 -> 45,64
ai unit 10 (mode 2, 23,20 m0 a0 hp41): dest 23,20 nd 0 action 0 -> 23,19
attack: #56 screen 320,240 unit 10 at (23,20) -> (23,19) facing 3 anim B.ATTACK1 CHAR_21B flip 0 dash 0 hits 2 [200ms tag2] [300ms tag2]
ai unit 10 (mode 2, 23,20 m0 a1 hp41): dest 19,23 nd 7 action -1 -> 0,0
ai unit 10 (mode 2, 20,8 m0 a0 hp14): dest 20,8 nd 0 action 0 -> 21,6
attack: #57 screen 320,64 unit 10 at (20,8) -> (21,6) facing 3 anim B.ATTACK1 CHAR_19B flip 0 dash 0 hits 1 [900ms tag1]
ai unit 10 (mode 2, 20,8 m0 a1 hp14): dest 20,8 nd 0 action -1 -> 0,0
ai unit 10 (mode 4, 16,17 m0 a0 hp38): dest 17,17 nd 1 action -1 -> 0,0
ai unit 10 (mode 4, 17,17 m1 a0 hp38): dest 17,17 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 21,21 m0 a0 hp28): dest 22,19 nd 3 action 0 -> 23,19
attack: #58 screen 416,224 unit 10 at (22,19) -> (23,19) facing 1 anim F.ATTACK1 CHAR_18B flip 1 dash 0 hits 1 [200ms tag1]
battle lost after 10 turns
audio: MIDI MIDI/BGM14_GS.MID
event 4 finished: END (230510 ms)
```

### event 10: LOST

- exit code: 0, runner kill: no, duration: 546 s
- full log: `out/campaign/ev10.log`

Log tail (last 15 lines):

```
ai unit 10 (mode 2, 22,33 m0 a0 hp88): dest 22,33 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 23,43 m0 a0 hp79): dest 23,43 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 24,46 m0 a0 hp80): dest 24,46 nd 0 action -1 -> 0,0
ai unit 99 (mode 2, 22,44 m0 a0 hp103): dest 22,44 nd 0 action -1 -> 0,0
save slot 31: ok
ai unit 1 (mode 0, 41,25 m0 a0 hp3): dest 43,25 nd 2 action 0 -> 43,26
attack: #69 screen 448,272 unit 1 at (43,25) -> (43,26) facing 0 anim F.ATTACK2 CHAR_00B flip 0 dash 0 hits 2 [200ms tag1] [900ms tag1]
ai unit 10 (mode 2, 41,35 m0 a0 hp62): dest 41,35 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 43,32 m0 a0 hp66): dest 43,32 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 38,30 m0 a0 hp3): dest 38,30 nd 0 action -1 -> 0,0
ai unit 10 (mode 2, 43,26 m0 a0 hp1): dest 43,26 nd 0 action 0 -> 43,25
attack: #70 screen 416,288 unit 10 at (43,26) -> (43,25) facing 3 anim B.ATTACK1 CHAR_58B flip 0 dash 0 hits 1 [2600ms tag1]
battle lost after 12 turns
audio: MIDI MIDI/BGM14_GS.MID
event 10 finished: END (545774 ms)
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
event 25 finished: END (68292 ms)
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
event 26 finished: END (238818 ms)
```

### event 28: STALEMATE

- exit code: 0, runner kill: no, duration: 860 s
- full log: `out/campaign/ev28.log`
- remaining units at stalemate:

```
  slot 10 id 10 race 57 mode 4 state 0 hp 165 at (29,20) hidden 0
  slot 11 id 10 race 28 mode 4 state 0 hp 66 at (30,20) hidden 0
  slot 12 id 10 race 46 mode 4 state 0 hp 100 at (25,21) hidden 0
  slot 14 id 10 race 42 mode 4 state 0 hp 162 at (30,22) hidden 0
  slot 15 id 10 race 40 mode 4 state 0 hp 241 at (27,23) hidden 0
  slot 16 id 10 race 57 mode 2 state 0 hp 156 at (20,27) hidden 0
  slot 17 id 10 race 57 mode 2 state 0 hp 170 at (28,28) hidden 0
  slot 18 id 10 race 57 mode 2 state 0 hp 166 at (16,32) hidden 0
  slot 19 id 10 race 28 mode 2 state 0 hp 136 at (20,35) hidden 0
  slot 20 id 10 race 28 mode 2 state 0 hp 137 at (26,32) hidden 0
  slot 21 id 10 race 40 mode 2 state 0 hp 196 at (18,24) hidden 0
  slot 22 id 10 race 40 mode 2 state 0 hp 239 at (23,27) hidden 0
  slot 23 id 10 race 46 mode 2 state 0 hp 172 at (24,36) hidden 0
  party id 1 hp 0 state 1 at (25,20)
  party id 2 hp 0 state 1 at (20,25)
  party id 4 hp 25 state 0 at (18,23)
  party id 6 hp 86 state 0 at (22,21)
  party id 5 hp 0 state 1 at (21,24)
  party id 3 hp 69 state 0 at (20,26)
  party id 8 hp 76 state 0 at (23,20)
  party id 9 hp 80 state 0 at (30,21)
  party id 7 hp 74 state 0 at (26,21)
```

Log tail (last 15 lines):

```
  slot 21 id 10 race 40 mode 2 state 0 hp 196 at (18,24) hidden 0
  slot 22 id 10 race 40 mode 2 state 0 hp 239 at (23,27) hidden 0
  slot 23 id 10 race 46 mode 2 state 0 hp 172 at (24,36) hidden 0
  party id 1 hp 0 state 1 at (25,20)
  party id 2 hp 0 state 1 at (20,25)
  party id 4 hp 25 state 0 at (18,23)
  party id 6 hp 86 state 0 at (22,21)
  party id 5 hp 0 state 1 at (21,24)
  party id 3 hp 69 state 0 at (20,26)
  party id 8 hp 76 state 0 at (23,20)
  party id 9 hp 80 state 0 at (30,21)
  party id 7 hp 74 state 0 at (26,21)
battle lost after 61 turns
audio: MIDI MIDI/BGM14_GS.MID
event 28 finished: END (859457 ms)
```

### event 44: STALEMATE

- exit code: 0, runner kill: no, duration: 1124 s
- full log: `out/campaign/ev44.log`
- remaining units at stalemate:

```
  slot 10 id 10 race 45 mode 2 state 0 hp 2 at (17,26) hidden 0
  slot 11 id 10 race 45 mode 2 state 0 hp 164 at (12,17) hidden 0
  slot 12 id 10 race 45 mode 2 state 0 hp 102 at (12,27) hidden 0
  slot 13 id 10 race 45 mode 2 state 0 hp 41 at (14,17) hidden 0
  party id 1 hp 0 state 1 at (17,25)
  party id 2 hp 36 state 0 at (16,26)
  party id 4 hp 74 state 0 at (12,26)
  party id 6 hp 166 state 0 at (17,23)
  party id 5 hp 17 state 0 at (14,16)
  party id 3 hp 126 state 0 at (13,17)
  party id 8 hp 156 state 0 at (15,21)
  party id 9 hp 0 state 1 at (11,17)
  party id 7 hp 106 state 0 at (14,18)
```

Log tail (last 15 lines):

```
  slot 11 id 10 race 45 mode 2 state 0 hp 164 at (12,17) hidden 0
  slot 12 id 10 race 45 mode 2 state 0 hp 102 at (12,27) hidden 0
  slot 13 id 10 race 45 mode 2 state 0 hp 41 at (14,17) hidden 0
  party id 1 hp 0 state 1 at (17,25)
  party id 2 hp 36 state 0 at (16,26)
  party id 4 hp 74 state 0 at (12,26)
  party id 6 hp 166 state 0 at (17,23)
  party id 5 hp 17 state 0 at (14,16)
  party id 3 hp 126 state 0 at (13,17)
  party id 8 hp 156 state 0 at (15,21)
  party id 9 hp 0 state 1 at (11,17)
  party id 7 hp 106 state 0 at (14,18)
battle lost after 61 turns
audio: MIDI MIDI/BGM14_GS.MID
event 44 finished: END (1123937 ms)
```

### event 48: STALEMATE

- exit code: 0, runner kill: no, duration: 404 s
- full log: `out/campaign/ev48.log`
- remaining units at stalemate:

```
  slot 14 id 10 race 27 mode 2 state 0 hp 115 at (12,19) hidden 0
  slot 17 id 10 race 41 mode 2 state 0 hp 167 at (13,22) hidden 0
  slot 18 id 10 race 28 mode 2 state 0 hp 165 at (11,27) hidden 0
  slot 20 id 10 race 28 mode 2 state 0 hp 176 at (14,17) hidden 0
  slot 21 id 10 race 46 mode 2 state 0 hp 227 at (16,18) hidden 0
  party id 1 hp 0 state 1 at (18,21)
  party id 2 hp 0 state 1 at (15,24)
  party id 4 hp 0 state 1 at (11,16)
  party id 6 hp 179 state 0 at (16,21)
  party id 5 hp 0 state 1 at (11,20)
  party id 3 hp 0 state 1 at (13,16)
  party id 8 hp 167 state 0 at (16,19)
  party id 9 hp 0 state 1 at (13,24)
  party id 7 hp 0 state 1 at (12,18)
```

Log tail (last 15 lines):

```
  slot 18 id 10 race 28 mode 2 state 0 hp 165 at (11,27) hidden 0
  slot 20 id 10 race 28 mode 2 state 0 hp 176 at (14,17) hidden 0
  slot 21 id 10 race 46 mode 2 state 0 hp 227 at (16,18) hidden 0
  party id 1 hp 0 state 1 at (18,21)
  party id 2 hp 0 state 1 at (15,24)
  party id 4 hp 0 state 1 at (11,16)
  party id 6 hp 179 state 0 at (16,21)
  party id 5 hp 0 state 1 at (11,20)
  party id 3 hp 0 state 1 at (13,16)
  party id 8 hp 167 state 0 at (16,19)
  party id 9 hp 0 state 1 at (13,24)
  party id 7 hp 0 state 1 at (12,18)
battle lost after 61 turns
audio: MIDI MIDI/BGM14_GS.MID
event 48 finished: END (403711 ms)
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
event 50 finished: END (55592 ms)
```

