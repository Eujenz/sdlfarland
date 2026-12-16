# Backlog: known differences below the player-visible line

One line per item: what differs, where it was seen, why it is not fixed (see the stop rule in `AGENTS.md`). Items move out of here only if a player reports them.

| Item | Seen in | Reason left |
|---|---|---|
| FS1 37 (vulture) reaches its target 0.7 s earlier than in the recording, picture and sound together | sound probe 2026-12-13, t1 s37-e | the DOSBox guest draws each flight step late (58 ms instead of 50) |
| FS2 9 (EFLITA) effect entries start about 0.4 - 0.7 s later than in two recordings | sound probe 2026-12-13, l2 c9 | random start delays, the effect window is within the measured range |
| FS2 78 (missile) shows all launch sprites at once; the original shows a pair at each of the pose patterns 4 / 7 / 11 | `0x4283b8` | enemy robot only; the three launch sounds are right |
| FS2 script gold rewards (`fs2.c` cases 9 and 44) add without the 999999 clamp of AddGold `0x4369cd` | item audit 2026-12-17 | the cap is out of reach in a playthrough |
| The shop's 誰要買 list: the exe writes the item to unit slot = list row (FS1 `0x40f63b`, FS2 `0x416be6`), the port to the unit shown on that row | item audit 2026-12-17 | differs only while the party has an empty slot before a member; the port gives the item to the unit the player picked |
