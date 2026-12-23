# Campaign report (FS1 events 1-50, `--campaign`)

Binary `build_soak/farland.exe` (historical build dir, no longer in the tree); per event: `farland.exe out/camp_fs_N --event N --autoplay --autobattle --max-ms 1400000` with `FARLAND_DEBUG=1`; runner timeout 1500 s; 4 in parallel. PASS = `event N complete -> event N+1 begin` seen (engine killed there).

Counts: END=3, PASS=47 (total 50)

Per-event table and END log tails removed (regenerate with `python tools/soak.py --campaign`; `out/campaign/evNN.log` holds the logs).

- PASS (47): events 01-24 and 27-49, battle won in every one; battle turns 1-28 (events 1-29: 7-28 turns, 272-843 s; events 30-49: 1-3 turns, 27-121 s); duration 27-843 s.
- END (3): events 25 (69 s), 26 (240 s) and 50 (56 s) end without RESET and without a battle result line; expected for the story-arc ends (exit code 0, no runner kill).

## Turbo regression, 2026-11-30

All 50 FS1 events started directly, `--turbo --max-ms 1800000` (30 virtual minutes each, chained into later events), 8 in parallel, 18 min wall time, at 8f37a2c: **329 battles won, 0 lost, 0 crashes, 0 stalemates.** Events 25, 26 and 50 are arc ends (END without a battle). The first run of this soak found a FARLAND_DEBUG-only crash in event 42 (an unbounded pattern index in the level-up debug print) and an event 5 loss caused by a harness revive meant for FS2; both are fixed in 8f37a2c.
