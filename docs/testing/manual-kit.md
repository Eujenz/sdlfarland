# Manual verification kit (mouse-only scenes, original vs port side by side)

`tools/make_manual_kit.py` builds a folder outside the repo (default `Farland Saga\manual_verify`, it holds game data copies and must never be committed). The owner plays the same scenario saves in the original (DOSBox + Win95 image) and in the port and compares by eye, because the automation (`tools/origtrace`) cannot inject mouse input into the original (`docs/archive/verify/v3-v5-battle.md` section 6).

```bash
python tools/make_manual_kit.py --kit "C:\...\manual_verify" --port-dist dist\farland [--work SCRATCH] [--stage saves]
```

Layout: `saves\fs1|fs2` (original-format saves, row N = `SAVE(N-1).DAT`), `original\` (private copy of the owner's DOSBox folder: exe, `c.img`, `FS1.conf` / `FS2.conf` = the owner's conf with only `[autoexec]` replaced: mount the kit saves, copy ours (SAVE00..31, the unused ones as 0-byte placeholders: the original errors on a missing slot file) into `c:\tgl\fs[2]\save` of the COPIED image, `mount -u e`, `boot -l c`; the CD images are referenced in place in the owner's `Win95 on DOSBox\DOSBox\ISO`), `port\` (farland.exe + DLLs, `FS` / `FS2` data copies, saves inside their `SAVE` folders), four `.bat` launchers and `驗證清單.md` (per slot: what to click, what to compare, where to note differences).

## Save sources and edits

Bytes of the save only, no gameplay code:

- FS1: `private/verify/saves/SAVE<event>.DAT` (port-written battle starts), header turn reset to 0, units edited per scenario (moved / acted flags, MP and spell lists, positions found on the real map grid = `MapGrid` in the script, hostile clones, hp / state, inventory, gold).
- FS2: the port is run headless (`FARLAND_STOP_AT_BATTLE=1` for the battle start of events 1, 4, 7, 10, 16; `FS2_TEST_SAVE=0` + `FS2_TEST_CLICKS=1` + `FS2_TEST_QUIT=1` for the town hub of events 3 and 7), then edited the same way; the title text (+6) is renamed.
- FS1 shop (slot 7): a load runs the event's `restart` label (= battle), the shop is in the story before it, so `EVENT03.DAT` with `restart` re-pointed to `begin` (like `tools/origtrace/mkinject.py`) is put into both sides' data folders.
- Dash (run-up) attack lanes: 5 flat passable tiles in a line (`line_site`), unit facing the lane, enemy on the 5th tile.

Notes: an original save can only resume a battle (or the FS2 hub), never a story point; hence "story points" are the battle starts of the real events. The original conf keeps the owner's display settings (`autolock=true`); the kit does not change Win95 itself.
