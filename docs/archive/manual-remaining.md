# Manual checklist (manual_verify/驗證清單_精簡.md): what is automated now, what still needs a human

`manual_verify` itself is not edited. This is the per-item disposition of the owner's 34 numbered items + 8 re-checks (R-1 .. R-8) = 42, after the second automation round (2026-12-02). The first round (docs/testing/ui-flows.md) had already removed 18 of the original 52.

Legend: **A** = automated, a check in `tools/uiflow` fails when it breaks; **A+o** = automated and the expected value comes from the ORIGINAL (the exe's data, a live keyboard capture of the original under DOSBox via `tools/origtrace/uicap.py`, or the original resource dialogs); **H** = left to a human (only how it *looks / feels*, never whether it works). Check ids: prefix of the check, see the flow modules `tools/uiflow/manual_*.py`.

Result: **42 items -> 7 human items** (`docs/testing/manual-checklist-next.md`), a cut of 83 %. Every dropped item's functional part is a check; the human items that remain are pure appearance / feel (the owner's eye on the original and the port side by side).

## New instruments (this round)

- Probe (`trace_probe`, `--ctl`): current mouse cursor id (`p.cid`), pointer position + number of pointer warps (`p.ptr`), map size (`p.world`), rectangle order (`rects[..][5]` = texts drawn before it, so a modal box does not "hold" the texts under it).
- Test hooks (`--ctl`): `dclick` (double click, `clicks = 2`), `cam X Y`; injected mouse events now move the pointer position the UI code reads (`video_virtual_mouse`), so the 身份 window's `SetCursorPos` warp and its restore are observable.
- `Session(data_base=, env_extra=)`: the FS1 shop flow runs on the kit's own data copy `manual_verify/port` (read only: its EVENT03 `restart` label points at the beginning, where the shop is); skipped (not failed) when the kit is absent.

## Disposition per item

### FS1

| item | what | how | by |
|---|---|---|---|
| 1-1 | right-click popup: position, texts, greys | **A+o** | `popup_geometry`: `POPG-corner` (corner at the pointer, pulled back inside the screen: the original capture `state7_popup_menu.png` has its bottom edge at 480), `POPG-unit-entries`, `POPG-hp-text`, `POPG-sub-beside`; pixels `PIX-f8-popup-*` |
| 1-2 | enemy 身份 window: pointer jumps to 關閉 | **A+o** | `identity_button`: `IDB-pointer-warp` (the exe's `SetCursorPos` at WM_INITDIALOG), `IDB-pointer-back`, `IDB-esc-no-warp` |
| 1-3 | drag, Shift-drag: hand cursor, smooth | A (looks: H1) | `cursor_shapes`: cursor ids 102 / 105 / 0 (`CUR-*`), `CUR-drag-follows` (view moves by exactly the pointer delta) |
| 1-4 | F3 whole map: cursor shape, click jump | **A+o** | `cursor_shapes` (`CUR-f3-cross` 149 inside / `CUR-f3-no` 148 outside the map rectangle), `f3_map` (`F3-click-centres`), `F3-letter-stays` / `F3-toggles-off` from a live capture of the original |
| 1-5 | roster 移動 / 關閉 | A | `roster_move` (`RMV-*`: 移動 centres the view on the selected character, acts on release, 關閉 leaves the view) |
| 1-6 | left click on moved / acted unit | A | `click_moved_acted` (`CLK-*`) |
| 1-7 | 身份 window 關閉 button press / release | A (**bug fixed**) | `IDB-press-keeps-open`, `IDB-press-look`, `IDB-release-closes`, `IDB-slide-off` |
| 1-8 | spell without target: confirm menu | A | `cast_confirm`: `CASTC-notarget-*` (沒有施魔法的對象 greyed + 不施魔法, at the pointer, cannot be dismissed) |
| 1-9 | cast animation, palette, EXP dialog, waits | A (look: H2) | `cast_confirm`: `CASTC-duration` (>= 4000 ms, docs/engine/battle-fx.md 7.4), `CASTC-fade`, `CASTC-animates`, `CASTC-palette-restored`, `CASTC-damage-numbers`, `CASTC-exp-time` |
| 1-10 | earthquake: shake + ripple | A (look: H2) | `cast_confirm` (SAVE04): `CASTC-ripple-orange` (RGB 254,127,0), the same timing checks |
| 1-11 | item count and result | A | `item_use`: `ITEMU-count-down`, `ITEMU-hp-up`, `ITEMU-antidote-cures` |
| 1-12 | right click after choosing an item | A | `ITEMU-right-cancels` (idle, no menu, item not used) |
| 1-13 | units spawn facing the lane | A | `dash_attack`: `DASH-facing` |
| 1-14 | walk 3 tiles smoothly | A (feel: H3) | `INV-walk-smooth`, `INV-walk-step-ms`, `DASH-facing-kept` |
| 1-15 | dash attack animation, critical | A (look: H3) | `DASH-flag` (3 straight steps = dash), `DASH-damage-ratio` (dash >= 1.4 x plain) |
| 1-16 | 2 steps / turn: plain attack | A | `DASH-flag` |
| 1-17 | story clicks to the shop | A | `shop_fs1`: `SHOP-reached` |
| 1-18 | shop layout, rows, buy, gold, leave | A (look: H4) | `SHOP-*` (rows 20 px, right-aligned prices, description beside the gold box, who / quantity dialogs, gold maths, double click, leave box); **two bugs fixed** (below) |
| 1-19 | buy weapon + item | A | `SHOP-buy-weapon-gold`, `SHOP-buy-item-gold`, `SHOP-holding-grows` |
| 1-20 | equipment page right-click menu, price / 2 | A+o (ITEM.DAT) | `roster_equip`: `REQ-sell-price` (menu number == price / 2 read from ITEM.DAT), `REQ-menu-*`, `REQ-sold-gold` |
| 1-21 | skills / items pages, sell dialog | A+o (resource dialog 153) | `roster_items`, `roster_skills`: `RIT-sell-buttons` (賣了！ / 不賣 as in the original resource), `RIT-sell-gold` (full price) |
| 1-22 | F3 dots | A | `f3_map`: `F3-dot-positions`, `F3-blue-count`, `F3-red-count`, `F3-cross` |
| 1-23 | scroll limits | A+o (exe clamp 0x415395) | `scroll_limits`: `SCR-limit` (0..W-640, 0..H-480), `SCR-same-stop` (drag == Shift-drag == whole-map click) |
| 1-24 | F8 ten times | A | `f8_order`: `F8-order`, `F8-popup-at-pointer`, `F8-unit-on-screen` |

### FS2

| item | what | how | by |
|---|---|---|---|
| 2-1 | town places: cursor, name balloon, hit area | **A+o** | `town_hub`: hit and label rectangles and names read from the ORIGINAL FS2 FS.EXE (0x45fda0); `TOWN-hover`, `TOWN-hand` (161), `TOWN-balloon`, `TOWN-hit-edge`, `TOWN-disabled` (look of the balloon: H5) |
| 2-2 | town right-click menu | A | `TOWN-menu-*` (items, accelerators, 18 px rows, position, hot row, sub-menus, Esc, outside click, click dispatch to names / roster / load / save, keyboard), `TOWN-system-*`, `TOWN-show-all-on/off`; compared with the menu resource 0x67 sub-menu 6 read from the original FS.EXE; drawn by the same Win95 popup as the battle menu |
| 2-3 | weapon / general store | A | `town_shops`: `TSHOP-*` |
| 2-4 | F2 roster (2 people) | A | `TOWN-roster-count`, `TOWN-roster-closes` |
| 2-5 | roster pages | A | `roster_skills`, `roster_items`, `roster_equip` on FS2 SAVE01 |
| 2-6 | sell / buy + equip | A | `TSHOP-gold-down`, `RIT-sell-*` |
| 2-7 | 移動 menu | A | `TOWN-move-list` (exactly the enabled places) |
| 2-8 | battle opening ops | A | the FS1 flows run on FS2 SAVE02 / 03 as well (`popup_geometry`, `f8_order`, `click_moved_acted`, `f3_map`, `scroll_limits`, `roster_move`, `cursor_shapes`) |
| 2-9 | boss 身份 window | A | `boss_view`: `BOSS-identity`, `BOSS-identity-text` |
| 2-10 | boss look | A+o partly (look: H6) | `BOSS-state`, `BOSS-drawn`, `BOSS-big` (the sprite changes > 1500 px and is >= 60 x 80); a live capture of the original with the same save (uicap, 2026-12-02) lines up with the port's first view at zero shift (static parts differ by 1.5 grey levels on average); the wing animation phase differs, so the figure itself stays with the owner |

### Re-checks

| item | how | by |
|---|---|---|
| R-1 end-turn default button | A+o | `DLG-buttons-vs-original`, `INV-dlg-button` (pixel compare with the original capture) |
| R-2 turn banner | A | `turn_banner`: `BAN-shown`, `BAN-4s` (time left 3.3..4.2 s), `BAN-key-ends`, `BAN-click-ends`, `BAN-turn-up`, `INV-turn-banner` |
| R-3 walk smooth | A | `INV-walk-smooth`, `INV-walk-step-ms` |
| R-4 dead unit pose / not targeted | A (angel sign: H7) | `INV-dead-pose`, `INV-dead-target`, `DEAD-*` |
| R-5 item after move | A | `ITEM-after-move-enabled` |
| R-6 units vanish after load in battle | A | `INV-visible` during `save_load` (F1 in battle) |
| R-7 greys after load | A | `POP-grey-by-state`, `KIT-flags` |
| R-8 roster pose | A for the captured state (H7 for the rest) | `PIX-roster-sprites` |

## What still needs a human (7 items, docs/testing/manual-checklist-next.md)

- H1 real-mouse feel of the drag / hand cursor / F3 cursor and the pointing-hand look
- H2 the two cast animations (MEICIA, QUAKE) as moving pictures
- H3 dash-attack animation and walk feel
- H4 shop / sell-dialog look next to the original
- H5 FS2 town look: the name balloons (the right-click menu is now the same Win95 popup as the battle one, 18-px rows, checked by uiflow)
- H6 boss look
- H7 roster figure pose per state, the angel mark over a dead unit

## Port bugs found and fixed by these checks

| bug | found by | fix |
|---|---|---|
| Every Win95-style button (身份 / roster 關閉 / 移動 / 販賣, shop 購買 / 走出商店, who / quantity dialogs, save / load buttons) acted on the mouse DOWN and was never drawn pressed; a Windows button acts on release inside it and is drawn sunken meanwhile | `IDB-press-*`, `RMV-press-open`, `SHOP-leave-press-open` | `src/ui.c`: buttons register themselves while drawn; the press is taken, drawn sunken, and replayed as a click when released inside the same button |
| Shop 請問是誰要買呢？ dialog: a click on a drawn person row used the geometry of a generic popup (rows of another box); the drawn 買了！ / 不買 buttons did nothing; a click bought at once | `SHOP-who-select-only`, `SHOP-who-no-buy` | `src/ui.c` `who_event`: the rows / buttons of the drawn dialog; click selects, 買了！ buys, 不買 / Esc cancel, double click = buy |
| Shop 您確定要走出商店嗎？ box: the drawn 是(Y) / 否(N) buttons were not clickable, the Y / N keys did nothing | `SHOP-leave-no`, `SHOP-leave-yes` | `src/ui.c` `leave_event` |
| Sell dialog (道具 page) buttons read 販賣 / 不買; the original resource (dialog 153) has FS1 賣了！ / 不賣, FS2 賣了 / 不賣！ | `RIT-sell-buttons` (strings compared with the exe resource) | `src/ui.c`, `src/ui_strings.h`, `tools/gen_ui_strings.py` |
| A number pop reused for a text pop (MISS, status mark `!`) kept the digits of the previous number: `!` / MISS drawn as e.g. "20" | `INV-hp` on `item_use` | `src/battle.c` `add_pop` clears the slot |
| Test helper `reset_idle` never closed a screen / dialog (mode "ui"); it only waited | `scroll_limits` on FS2 | `tools/uiflow/flows.py` |

Not a bug: the whole-map view leaves on F3 / Esc / Enter / click, not on any key (docs/engine/system-ui.md said "any key"): the live original keeps the view on the letter A (`out/ocap` capture, see `F3-letter-stays`).

## Known quirks kept

- The FS2 SAVE01 party carries no equipment, so the equipment-menu checks (`REQ-*`) run on FS1 SAVE08 only.
- The first click after a modal screen closed is sometimes not seen by the battle (`open_popup` retries once).
- The kit's own data copy (`manual_verify/port`) is needed for `shop_fs1`; everything else needs only `gamedata/` and the kit saves.
