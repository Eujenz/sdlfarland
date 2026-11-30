# FS2 verification soak (events 0-17)

Build: merged tree incl. town autoplay, AUTOSAVE battle entry, party preload, state 9, generic id 8, town save/menu. Per event: `farland.exe <copy> --fs2 --event N --autoplay --autobattle --max-ms 900000`, timeout 950 s, 4 in parallel.

| N | battles won | battles lost | note |
|---|---|---|---|
| 0 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 1 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 2 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 3 | 1 | 1 | ev3 2nd battle (battle18) lost after 2 turns with party alive - under investigation; reached END |
| 4 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 5 | 3 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 6 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 7 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 8 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 9 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 10 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 11 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 12 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 13 | 2 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 14 | 3 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 15 | 4 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 16 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |
| 17 | 1 | 0 | time limit (FS2 episodes are longer than 15 min) |

No crashes (all rc=0).
