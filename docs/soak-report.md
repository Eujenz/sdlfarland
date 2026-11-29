# Event soak report

Binary: `build_soak/farland.exe`, game dir `out/soak_fs`, command per event: `farland.exe out/soak_fs --event N --autoplay --max-ms 360000` with `FARLAND_TRACE=1`, process timeout 400 s, 4 in parallel.

Counts: ok-battle=48, ok-end=3 (total 51)

| event | result | wall (s) | game ms | last op (offset, op, sub, args) |
|---|---|---|---|---|
| 01 | ok-battle | 102 | 102117 | `0b40` op 1d sub 0 args 0 0 0 |
| 02 | ok-battle | 279 | 278261 | `1d98` op 1d sub 0 args 0 0 0 |
| 03 | ok-battle | 354 | 353159 | `2928` op 1d sub 0 args 0 0 0 |
| 04 | ok-battle | 61 | 60487 | `05d0` op 1d sub 0 args 0 0 0 |
| 05 | ok-battle | 163 | 162834 | `1129` op 1d sub 0 args 0 0 0 |
| 06 | ok-battle | 62 | 62129 | `0812` op 1d sub 0 args 0 0 0 |
| 07 | ok-battle | 19 | 18387 | `0202` op 1d sub 0 args 0 0 0 |
| 08 | ok-battle | 36 | 35217 | `0428` op 1d sub 0 args 0 0 0 |
| 09 | ok-battle | 39 | 38910 | `046e` op 1d sub 0 args 0 0 0 |
| 10 | ok-battle | 298 | 298126 | `2403` op 1d sub 0 args 0 0 0 |
| 11 | ok-battle | 132 | 131882 | `0e9e` op 1d sub 0 args 0 0 0 |
| 12 | ok-battle | 11 | 10274 | `0181` op 1d sub 0 args 0 0 0 |
| 13 | ok-battle | 108 | 107984 | `0dfb` op 1d sub 0 args 0 0 0 |
| 14 | ok-battle | 359 | 358853 | `2aa1` op 1d sub 0 args 0 0 0 |
| 15 | ok-battle | 170 | 169479 | `1068` op 1d sub 0 args 0 0 0 |
| 16 | ok-battle | 233 | 232364 | `1a5d` op 1d sub 0 args 0 0 0 |
| 17 | ok-battle | 72 | 71606 | `07b6` op 1d sub 0 args 0 0 0 |
| 18 | ok-battle | 88 | 87877 | `095d` op 1d sub 0 args 0 0 0 |
| 19 | ok-battle | 329 | 328400 | `239d` op 1d sub 0 args 0 0 0 |
| 20 | ok-battle | 15 | 15056 | `0255` op 1d sub 0 args 0 0 0 |
| 21 | ok-battle | 19 | 19154 | `029f` op 1d sub 0 args 0 0 0 |
| 22 | ok-battle | 19 | 18812 | `0295` op 1d sub 0 args 0 0 0 |
| 23 | ok-battle | 105 | 104824 | `0d5e` op 1d sub 0 args 0 0 0 |
| 24 | ok-battle | 82 | 82187 | `0936` op 1d sub 0 args 0 0 0 |
| 25 | ok-end | 69 | 68250 | `075e` op ff sub 0 args 0 0 0 |
| 26 | ok-end | 79 | 79030 | `099e` op ff sub 0 args 0 0 0 |
| 27 | ok-battle | 41 | 40393 | `0592` op 1d sub 0 args 0 0 0 |
| 28 | ok-battle | 46 | 46060 | `043f` op 1d sub 0 args 0 0 0 |
| 29 | ok-battle | 47 | 46568 | `05ed` op 1d sub 0 args 0 0 0 |
| 30 | ok-battle | 11 | 11082 | `0169` op 1d sub 0 args 0 0 0 |
| 31 | ok-battle | 2 | 2051 | `0039` op 1d sub 0 args 0 0 0 |
| 32 | ok-battle | 2 | 2053 | `0036` op 1d sub 0 args 0 0 0 |
| 33 | ok-battle | 2 | 2051 | `0036` op 1d sub 0 args 0 0 0 |
| 34 | ok-battle | 2 | 2050 | `0036` op 1d sub 0 args 0 0 0 |
| 35 | ok-battle | 2 | 2049 | `0036` op 1d sub 0 args 0 0 0 |
| 36 | ok-battle | 2 | 2056 | `0036` op 1d sub 0 args 0 0 0 |
| 37 | ok-battle | 2 | 2048 | `0036` op 1d sub 0 args 0 0 0 |
| 38 | ok-battle | 2 | 2049 | `0036` op 1d sub 0 args 0 0 0 |
| 39 | ok-battle | 2 | 2056 | `0036` op 1d sub 0 args 0 0 0 |
| 40 | ok-battle | 2 | 2056 | `0036` op 1d sub 0 args 0 0 0 |
| 41 | ok-battle | 2 | 2054 | `0036` op 1d sub 0 args 0 0 0 |
| 42 | ok-battle | 2 | 2050 | `0036` op 1d sub 0 args 0 0 0 |
| 43 | ok-battle | 2 | 2055 | `0036` op 1d sub 0 args 0 0 0 |
| 44 | ok-battle | 2 | 2050 | `0036` op 1d sub 0 args 0 0 0 |
| 45 | ok-battle | 2 | 2049 | `0036` op 1d sub 0 args 0 0 0 |
| 46 | ok-battle | 2 | 2051 | `0036` op 1d sub 0 args 0 0 0 |
| 47 | ok-battle | 2 | 2056 | `0036` op 1d sub 0 args 0 0 0 |
| 48 | ok-battle | 2 | 2053 | `0036` op 1d sub 0 args 0 0 0 |
| 49 | ok-battle | 2 | 2051 | `0036` op 1d sub 0 args 0 0 0 |
| 50 | ok-end | 56 | 55534 | `0430` op ff sub 0 args 0 0 0 |
| 99 | ok-battle | 65 | 64530 | `01b5` op 1d sub 0 args 0 0 0 |

## Failing events

None.
## Screenshots (20 s autoplay, `--shots out/soak/shotNN 5000`)

| event | shots | dir |
|---|---|---|
| 01 | 4 | `out/soak/shot01` |
| 02 | 4 | `out/soak/shot02` |
| 03 | 4 | `out/soak/shot03` |
| 04 | 4 | `out/soak/shot04` |
| 05 | 4 | `out/soak/shot05` |
| 06 | 4 | `out/soak/shot06` |
| 07 | 4 | `out/soak/shot07` |
| 08 | 4 | `out/soak/shot08` |
| 09 | 5 | `out/soak/shot09` |
| 10 | 4 | `out/soak/shot10` |
| 11 | 4 | `out/soak/shot11` |
| 12 | 3 | `out/soak/shot12` |
| 13 | 4 | `out/soak/shot13` |
| 14 | 4 | `out/soak/shot14` |
| 15 | 4 | `out/soak/shot15` |
| 16 | 4 | `out/soak/shot16` |
| 17 | 4 | `out/soak/shot17` |
| 18 | 4 | `out/soak/shot18` |
| 19 | 5 | `out/soak/shot19` |
| 20 | 4 | `out/soak/shot20` |
| 21 | 4 | `out/soak/shot21` |
| 22 | 4 | `out/soak/shot22` |
| 23 | 5 | `out/soak/shot23` |
| 24 | 4 | `out/soak/shot24` |
| 25 | 5 | `out/soak/shot25` |
| 26 | 5 | `out/soak/shot26` |
| 27 | 4 | `out/soak/shot27` |
| 28 | 4 | `out/soak/shot28` |
| 29 | 4 | `out/soak/shot29` |
| 30 | 3 | `out/soak/shot30` |
| 31 | 1 | `out/soak/shot31` |
| 32 | 1 | `out/soak/shot32` |
| 33 | 1 | `out/soak/shot33` |
| 34 | 1 | `out/soak/shot34` |
| 35 | 1 | `out/soak/shot35` |
| 36 | 1 | `out/soak/shot36` |
| 37 | 1 | `out/soak/shot37` |
| 38 | 1 | `out/soak/shot38` |
| 39 | 1 | `out/soak/shot39` |
| 40 | 1 | `out/soak/shot40` |
| 41 | 1 | `out/soak/shot41` |
| 42 | 1 | `out/soak/shot42` |
| 43 | 1 | `out/soak/shot43` |
| 44 | 1 | `out/soak/shot44` |
| 45 | 1 | `out/soak/shot45` |
| 46 | 1 | `out/soak/shot46` |
| 47 | 1 | `out/soak/shot47` |
| 48 | 1 | `out/soak/shot48` |
| 49 | 1 | `out/soak/shot49` |
| 50 | 5 | `out/soak/shot50` |
| 99 | 4 | `out/soak/shot99` |

