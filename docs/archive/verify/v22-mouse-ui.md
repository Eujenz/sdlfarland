# V22: mouse-only UI against the live original (2026-12-03)

Scope: the parts of the UI that the original only reaches by mouse or by a hidden start condition (ROADMAP V7, V8, V9). They were compared with the running original in DOSBox (instances 170-175, hidden desktops, nothing touched on the owner's screen) and fixed in the port.

Frames are 640 x 480 DOSBox captures (`C+F5`). Port frames are `--shots` / uiflow shots put through the DOSBox 6-bit DAC (`(v * 63 / 255) * 4`, tolerance 4 per channel), because the Win95 UI greys 192 / 128 / 252 only survive as 188 / 124 / 252 through that formula. No original frame or trace is committed.

## 1. How the mouse reaches the guest (new, `tools/origtrace/v22lib.py`)

Host mouse messages never reach the Win95 guest (docs/engine/system-ui.md 11). The guest's own window procedures can, however, be handed messages from inside:

- Both window procedures read the pointer with **`GetCursorPos`**, not from `lParam` (FS2 `0x41d447` field / battle, `0x43d3df` town). A synthetic click therefore needs two things:
  - the guest cursor position (`SetCursorPos`, imported by FS.EXE: FS1 `0x44b28c`, FS2 `0x45c298`);
  - the message (`PostMessageA`: FS1 `0x44b174`, FS2 `0x45c284`).
- A code cave in the zero padding after `.text` holds a stub `SetCursorPos(x, y); PostMessageA(hwnd, msg, wParam, lParam)` fed from guest words (`MV` = cave + 0xe0). It is entered by a real `END` key:
  - battle = the existing key-table slot (v3lib);
  - town (mode 9) = the entry of the mode jump table of the main window procedure `0x42a25c` (`0x42a7d2`, was `0x42a35b`), which the stub filters (WM_KEYDOWN + VK_END) and then falls through to the original target.
- Everything patched is **data** (jump-table slots, padding). Patching code that has already run leaves stale DOSBox translations (a `jmp` patched at `0x43d43e` was never executed).
- `MOrig.mouse(move|ld|lu|rd|ru|lclick|rclick, x, y)`. Popups are then driven with real host keys (Up / Down / Right / letters).

Limits found:

- Guest memory reads as zeros while a popup / dialog runs its modal loop, so the stub cannot be re-armed then.
- The battle popup opened from a synthetic right click does **not** close on Esc / F10 / Alt (the town popup does). Each battle popup state therefore costs one instance boot (92 s).
- The popup appears at the guest cursor, so the compare uses the same coordinates on both sides.

Other helpers: `v22drv.py` (capture + keys), `v22cmp.py` / `v22reg.py` (DAC'd pixel compare, region shift search), `v22boot.py` (instance with injected saves / EVENT files, or an FS2 start with Shift held and a patched **copy** of FS.EXE in the guest for CompleteFlag, see 5).

## 2. V9: FS2 town right-click menu

Original: SAVE00 (day 3 town), right click at (200, 150): main popup, 移動 list, 系統 list, hover states (all captured). Port: same click, same keys.

| diff found | fix (`src/bui.c`, shared with the battle popup) |
|---|---|
| item text 1 px too high, accelerator underline 2 px too low (underline sits on the last ink row) | text at row + 3, underline at text + 11 |
| outer top / left bevel line was 0xDF, the 256-colour screen shows the face grey there | outer top / left drawn in the face colour |
| main box 1 px too wide with an accelerator column, sub-menu box 1 px too narrow without one (166 / 84 / 158 measured) | width = 24 + text + 8 + accel + 22, or 24 + text + 24 without an accelerator column |
| sub-menu overlapped its parent by 5 px (measured 6) | x = parent right - 6 |
| check mark (全畫面顯示) a different, thin shape without the white emboss | the original's check bitmap dumped pixel by pixel, white copy +1 / +1 when greyed |

After the fixes the main popup differs from the original in 2 % of the region (glyph hinting of "(" and the pointer arrow).

**全畫面顯示 is greyed in the original.** `0x429876` stores `GetDeviceCaps(BITSPIXEL) != 8` in `[0x480bcc]`, and `0x41d5dd` / `0x43d4f5` grey the item with it. So on any 16 / 32 bpp desktop (DOSBox's Win95 and nearly every real one) the item and its F4 accelerator are dead. The check is `[0x480bc0]` (the window is full screen).

The port keeps the item working (F4 toggles SDL full screen). It is checked while full screen. This is left as a deliberate deviation.

## 3. V7: battle popup titles

Original FS1 kit save SAVE01, right click on the three party units (one boot each):

| unit | state | 的行動 title | 的魔法 / 使用道具 | port |
|---|---|---|---|---|
| 雷龍 | moved, not acted | grey | enabled (item sub-menu) | same |
| 拉魯福 | moved + acted | grey | grey | same |
| 布萊伊 | fresh | enabled | enabled; 使用道具 opens a sub-menu **to the left** (藥草 6 / 興奮劑 2) | same |

The port already greyed the title for a moved or acted unit (the roster row "已行動單位選單標題變灰" was only unverified). After the shared popup fixes, the three popups match the captures pixel for pixel apart from glyph hinting. **V7 is closed.** Existing uiflow cells `CLK-acted-greys` and `POPG-*` cover the behaviour.

Found along the way (battle unit panel, `bui_unit_panel`):

- name / state text were 4 / 3 px off;
- the "HP" / "MP" labels were the thin 16 px game font where the original uses a bold 13 px sans;
- the HP bar started 3 px early and 2 px low;
- **the MP bar was 2 px per point + 2 where the original draws 1 px per MP point**. Measured on three units: 10 / 8 / 12 px for MP 10 / 8 / 12, starting at x 112.

All fixed, bars now equal to the pixel.

## 4. V8: shop

The shop **is** reachable by keyboard. EVENT03 was re-pointed and kit SAVE07 injected: Enter on a row opens 請問要買幾個呢？, Enter buys, Esc cancels, Alt+R asks before leaving, and Down + Enter on a weapon opens 請問是誰要買呢？ with Down selecting a person. So the earlier "not reachable" note was wrong for the keyboard.

The port flow with the same keys gives the same dialogs. Diffs fixed (`src/ui.c`, FS1 geometry):

- the half visible 13th list row was **not clipped** (`text_draw` ignored the SDL clip rectangle, so the price and name of the next item spilled over the description box): `blit_mask` in `src/text.c` now honours `SDL_GetClipRect`;
- prices are centred on x 404 (measured: "30" and "300" share the centre), not right aligned, and sit 3 px higher;
- description text is 16 px on a 16 px pitch (was 15 px on 18): rows now match the original to the pixel;
- 持有金 label 16 px (1 px low), amount 2 px high / 1 px left, button labels 2 px low (`push95` centred a 15 px label like a 12 px one).

Not fixed: glyph rendering (the original's bold digits are heavier: 69 ink pixels against 75 / 44 for double / single draw), quantity dialog edit box width, the white strip under the header box, and `購買(B)` bold "(B)".

## 5. V8: BGM list and Shift episode chooser

- **BGM list**: the right-click item `BGM(B)` appears only with the registry `CompleteFlag`. The dialog itself was opened with `WM_COMMAND 0x6b` through the stub (the item needs no flag).
  - The original is the Win95 dialog 0xa0: window 214 x 313 at (213, 69), caption `選擇ＢＧＭ` (full width letters), with a close box, white list box (15 rows of 16 px, selection on the current BGM), 18 px scroll bar, `確定` (default, keyboard focus, dotted rectangle) / `取消`.
  - The port had a dark game-skinned panel. It was rebuilt as the same dialog (`list_draw` in `src/ui.c`; geometry from the dialog template: 104 x 144 units at 2.0 x 2.0, list (0,0,104,122), buttons (8,126) / (56,126) 40 x 14).
- **Episode chooser** (dialog 0x7c, Shift at start): reached by booting the guest with a **patched copy** of FS2's `FS.EXE` (`je` after the CompleteFlag registry read at `0x4298e5` -> nops). The copy is placed in the guest's `c:\tgl\fs2` before boot by the instance's autoexec, and the files under gamedata are not written. Shift is held from the launcher's OK.
  - Window 302 x 318 at (169, 67) (148 x 156 units, 2.0 x 1.875), caption `選擇關卡` with close box, group box `請選擇遊戲部分`, list (8,12,132,114) 14 rows of 15 px.
  - Buttons **`遊戲開始(S)` / `讀取(L)`** (not 確定 / 取消). `L` = the cancel path (on to the load list).
  - Rebuilt the same way, S / L added as keys.
- The original chooser opens over the bare Win95 desktop (the game window does not exist yet). The port keeps the title picture behind it.
- Port test aid: `FARLAND_TEST_COMPLETE=1` makes `save_complete_flag(0)` true without a `SAVE/COMPLETE.FLG` in the data dir. The flag lives under the data dir, which the tests must not write.

## 6. uiflow cells added

- `town_lists` (`manual_town.py`): `LIST-bgm-item / -open / -caption / -window / -listbox / -selection / -down / -esc` (colour probes at the measured pixels of the original's BGM dialog).
- `town_hub` (`TOWN-menu-width`): popup widths 166 / 84 / 158 and the 6 px sub-menu overlap of the original.
- `shop_fs1` (`SHOP-price-aligned`): now asserts the centred price column (centre x 404).

## 7. Still open

- Mouse-only behaviours **inside modal dialogs** (double click on a shop row, hover cursors in the lists, mouse wheel): the stub is entered through the main window procedure, which is not running while a dialog's own modal loop runs. Only the keyboard path of the original was compared there. The port's mouse handling of these dialogs stays on the exe analysis and the uiflow cells.
- Battle popup state closing on Esc (cannot be dismissed in the guest after a synthetic right click), so the F8 / left click popup variants were not re-captured.
- Remaining pixel differences: text glyph hinting, the shop's bold numerals, the stand sprite pose in the unit panel (animation phase), water animation behind frames.
- The Shift chooser background (Win95 desktop in the original).
