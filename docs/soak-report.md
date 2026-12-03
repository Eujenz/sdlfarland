# Event soak report

Binary: `build_soak/farland.exe` (historical build dir, no longer in the tree), game dir `out/soak_fs`, command per event: `farland.exe out/soak_fs --event N --autoplay --max-ms 360000` with `FARLAND_TRACE=1`, process timeout 400 s, 4 in parallel.

Counts: ok-battle=48, ok-end=3 (total 51)

Per-event table removed (regenerate with `python tools/soak.py --report-only`). All 51 runs ended as expected: 48 `ok-battle` (last op `1d`, battle start reached; wall 2-359 s, events 31-49 about 2 s each), 3 `ok-end` (events 25, 26, 50: last op `ff`, 56-79 s).

## Failing events

None.

## Screenshots (20 s autoplay, `--shots out/soak/shotNN 5000`)

Screenshot table removed: events 01-30, 50 and 99 produced 3-5 shots each, events 31-49 one each, under `out/soak/shotNN`.
