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
