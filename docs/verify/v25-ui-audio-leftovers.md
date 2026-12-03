# V25: leftovers of V22 (mouse UI) and V23 (WAVE release) (2026-12-03)

Original = Win95 in DOSBox on a hidden desktop (`tools/origtrace`, private instances 200 / 201, no real mouse touched). Port = `build3/farland.exe`.

Frames are compared after the DOSBox 6-bit DAC (`(v * 63 / 255) * 4`, tolerance 4 per channel). No original frame, trace or save is committed.

## 1. Mouse inside modal dialogs (`tools/origtrace/v25lib.py`, `v25modal.py`)

**Entry point found: a thread timer with a callback.** `SetTimer(NULL, id, 40 ms, TimerProc)` (imported by both exes) is dispatched by `DispatchMessage` in *any* message loop of the thread, including the loops inside `DialogBoxParam` and `TrackPopupMenu`.

TimerProc lives in the zero padding after `.text`. It checks an "armed" word, then does what the V22 stub does (`SetCursorPos`, `PostMessageA`), but to `GetActiveWindow()` (the dialog / popup owner) or `GetFocus()` (the focused control).

Rules learnt the hard way:

- **Variables must be in the writable `.data` / `.bss` tail** (FS1 `0x46dd60`, FS2 `0x481ce0`): a store into the `.text` padding faults and kills the game (first attempt).
- The timer is installed without any key press. The slots of the main-loop mode dispatch (`jmp [mode*4 + 0x421eb5]`, FS1) are *data*; they are pointed at `call install; jmp original`. The install routine runs on the first spin of the main loop (script scene or battle) and sets the timer once.
  - It must happen **before** the dialog opens: the shop is entered from the scene, and leaving it ends the script and the game exits, so there is no second chance.
- Guest memory "reads as zeros" in modal loops because the page directory located by content is stale / absent. The exe image page table alone is enough: `guestmem.py` now translates `0x400000..0x7fffff` through the page table directly (`pt_first`, used by `TOrig`).
- The timer keeps ticking in the shop (131 -> 148 per second) and in an open popup (450 -> 1494 over a few seconds). Messages are delivered there.

**Shop (FS1 dialog 150, `DialogBoxParam` proc `0x40e862`)**, live and from the proc's disassembly:

| input | original | port before | fix |
|---|---|---|---|
| `LBN_DBLCLK` of the list (id 1082) = WM_COMMAND `(2 << 16) \| 1082` | the proc posts WM_COMMAND id 2 = the buy button: the quantity dialog 請問要買幾個呢？ opened live (an unaffordable row does nothing) | double click buys (unaffordable: a message) | same behaviour, unchanged |
| hover (WM_MOUSEMOVE) | no case in the proc (it handles WM_INITDIALOG, WM_DRAWITEM, WM_MEASUREITEM, WM_COMMAND only); live: posted moves and right clicks left the dialog unchanged | the row under the pointer became selected | **removed** |
| right click | ignored (live: no confirmation dialog appeared) | opened the leave confirmation | **removed** |
| mouse wheel | no WM_MOUSEWHEEL handler in either exe (the string / constant is absent; Win95 does not generate it) | scrolls the selection | kept as a harmless convenience (deliberate deviation) |

**Save / load list (FS1 dialog 143, proc `0x43bbd9`)**: WM_COMMAND handles ids 1 / 2 / 3 and the list id `0x424` with `LBN_DBLCLK`, and posts WM_COMMAND(1) = OK when the OK button is enabled. Nothing for hover, wheel or right click.

The BGM list (FS2 dialog 160, list style `0x50a10103` = plain `LBS_NOTIFY` list box) and the episode chooser (dialog 124) are the same kind of plain list-box dialogs.

Port: double click = OK stays. **Right click closed the save / BGM / chooser lists -> removed** (`slots_event`, `list_event` in `src/ui.c`). Not run live: the load dialog cannot be reached once the timer is installed without a longer menu drive. The evidence is the proc disassembly.

## 2. Battle popup variants: dismissal found

`WM_CANCELMODE` posted by the timer proc to the active window closes the battle popup opened by a synthetic right click (it runs inside the menu loop). The F8 popup also closes with a real `Esc`. So all variants come from **one boot** (instance 201, FS1 kit save 01, units 雷龍 moved / 拉魯福 moved + acted / 布萊伊 fresh):

| variant | where | box original = port | pixel diff after the fixes |
|---|---|---|---|
| left click on the moved + acted unit (greyed 的行動 / 的魔法) | (416, 340) | (416,312) 180 x 168 (pushed up to fit the screen) | 4.2 % |
| right click on the fresh unit | (448, 308) | (448,308) 180 x 168 | 4.0 % |
| F8 at the pointer | (320, 240) | (320,240) 180 x 168 | 4.0 % |

Found and fixed (`src/bui.c`): **both separator grooves were 1 px too low** (shadow line at row +3 of the 9 px separator, white at +4; the port had +4 / +5). That is 3 rows of 174 pixels in every popup, which brought the diff from 7.5 % to 4.0 %.

The rest is glyph hinting and the greyed / ticked 全畫面顯示 row (deliberate, V22 section 2).

## 3. Small V22 details

- **Quantity dialog edit box**: the original draws the edit box and the up / down control as **one sunken frame** (72 x 23): 51 px white edit area, then a 17 px column with two raised 17 x 9 buttons. The arrows are a 1 px / 3 px triangle (up) and 3 px / 1 px (down). The port had a 58 px edit box beside two 13 x 11 buttons, and **both arrows pointing down**. Rebuilt; the region is now pixel-equal at tolerance 4 (`qty_draw`, `qty_rect`).
- **White strip under the shop header**: the last 6 rows (y 60..65) of the FS1 header are plain white. The header (static of 208 DU = 416 px) is 2 px wider than the 414 px client, so its right frame edge is cut off. Both done (`shop_draw`); rows 59..68 and the right edge now equal the original. (FS2 not measured: left as it was.)
- **Unit panel** (`bui_unit_panel`): the right-hand panel starts at x 348, not 352 (name ink 438, state 582 measured on the F8 capture: 348 + 90 / 234). The frame origin is (348 / 0, 376) (white corner pixel at +4). The stand sprite was 3 px right and 3 px high, matched against the original: overall diff of the sprite window 3285 -> 1635 of 5304. The dithered panel background of the original makes a tighter number impossible.
  - **The pose itself is not animated in the original**: eight frames over 3 s were identical, and the port also draws the first F.STAND frame. So "animation phase" was a wrong guess.
- **Bold shop numerals**: not changed (glyph rendering / hinting: the original's digits are heavier than one draw and lighter than the two-draw emulation).

Fixed afterwards (`next_unit`, `battle_draw`, `Battle.hud_unit`; uiflow cell `POP-f8-cursor-stays`): the original keeps the cursor tile when F8 opens the popup. The cursor tile (27,18) stayed, while the unit stood at (31,18). It shows that unit's panel on the side given by the *cursor tile* (right, x <= 320), and keeps it after Esc. The port used to move the cursor to the unit (panel on the left, gone after Esc).

Now F8 leaves the cursor tile alone. The panel shows the F8 unit on the cursor tile's side and stays until the cursor tile changes or the state leaves the player phase (the exe's exact clearing rule was not traced).

## 4. One-shot WAVE release (`src/audio.c audio_script_wave`, `src/game.c`)

The slot table moved from `game.c` into `audio.c` (`audio_script_wave(name, now_ms)`, `audio_wave_len_ms`).

A finished one-shot now keeps its slot until the first 1 s timer tick at or after the end of the sample (`start + ceil(len / 1 s) * 1 s`, the exe's `SetTimer` at the Play call + `0x40e158`). So a `run` (1.50 s) started at t = 0 holds slot 0 until t = 2.0 s. Another one-shot started at 1.7 s takes slot 1, and one started at 2.1 s takes slot 0. This is the live pattern of V23 (`run` freed 2.09 s after its start).

`tests/wave_loop_test.c` has 7 new checks (19 / 19 with the FS2 WAVE data). `tools/check_all.sh` builds and runs it when `gamedata/FS2/WAVE` exists, else prints `wave_test=SKIP`.

## 5. uiflow PATH trap

`tools/uiflow/run_all.py` checks for Pillow first. If it is missing, it looks for another interpreter on PATH (and the `py` launcher) that has it, and re-runs itself there. Otherwise it stops with a one-line message.

`harness.py ucrt_path()` puts the MSYS2 UCRT64 `bin` directory first in PATH for `farland.exe`. It takes the directory from `UCRT64_BIN`, `MSYS2_ROOT\ucrt64\bin`, or the directory of a `gcc` found on PATH: no personal path, and no change when none exists.

## 6. Still open

- Bold shop numerals (hinting), FS2 shop header strip / quantity dialog (not measured), left panel frame (only the right panel and the shared text offsets were measured).
- Save / BGM list dialogs were checked statically, not live.

## Gates

- `bash tools/check_all.sh`: PASS (build, rules_test, ai_test, wave_test 19 / 19, regress smoke).
- `python tools/regress.py --full --exe build3/farland.exe`: 68 runs, 0 not-ok.
- `python tools/uiflow/run_all.py` (started with the MSYS2 python first in PATH: it re-ran itself under the Pillow python): 478 check cells passed (after the F8 fix), 0 failed.
- Instances 200 / 201 and their scratch copies were removed.
