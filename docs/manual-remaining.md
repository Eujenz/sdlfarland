# Manual checklist (manual_verify/驗證清單.md): what tools/uiflow covers now, what still needs a human

`manual_verify` itself is not edited; this is the annotation for the next kit.  Legend: **A** = functional part automated (a check
fails when it breaks), **P** = partly (structure / state automated, looks / timing / hover left to the human), **H** = human only.
Check ids: docs/ui-flows.md.  "px" = also compared with an original capture by pixels.

Important for every FS2 row and FS1 rows 2-4, 7, 9 (kit content, not tested here as a port bug): **the saves load with all party
units already moved + acted** (probe `KIT-flags`).  In the port such a unit can neither cast nor use items nor move (popup entries
greyed, F8 says 沒有可行動的角色).  The checklist rows that expect a ready unit (FS1 SAVE03 / SAVE04 caster, FS2 SAVE02 / SAVE05 /
SAVE06, FS2 SAVE03 "1 號已移動未行動") therefore cannot be followed as written; the flows reset the flags with the `set` test hook (`ready_all`).
Either the kit edit of the unit flags did not take effect or the port reads the FS2 / these FS1 flag words differently from the original: worth one look at the original side.

## FS1
| row | item | cover | by |
|---|---|---|---|
| 1 SAVE00 | 1 left-click own unit -> move/attack mode, no menu; right-click backs out | A | `MOVE-select`, `CANCEL-*` |
| | 2 right-click unit -> popup (title, 使用道具, ...), position | P | `POP-open`, items (`POP-dispatch`); position of the F8 / right-click popup px (`PIX-f8-popup-*`) |
| | 3 left-click enemy -> 身份 window; pointer jumps to 關閉 | P | `ID-open`, `ID-close-*`; pointer warp = H |
| | 4 F8 popup position | A | `POP-f8-at-pointer`, `PIX-f8-popup-box` px |
| | 5 drag, Shift + drag (hand cursor) | P | `DRAG-scroll`; hand cursor = H |
| | 6 F3 whole map, click jumps the view, cursor shape | P | `FKEY-F3`, `FKEY-F3-jump`; cursor = H |
| | 7 F2 roster: 4 tabs, 移動 / 關閉 | P | `ROSTER-tabs`, `ROSTER-tab-changes`, `ROSTER-close`, `INV-text-box`, `PIX-roster-*` px; 移動 button = H |
| | 8 F10 end-turn dialog 是 / 否 | A | `DLG-*`, `DLG-buttons-vs-original` px |
| 2 SAVE01 | 1 unit 1 (moved only): title greyed | A | `POP-grey-by-state`, `KIT-flags` |
| | 2 unit 2 (moved + acted): all greyed | A | same |
| | 3 unit 4 ready, as control | A | same |
| | 4 left-click moved unit -> attack mode; acted unit -> menu | P | `CANCEL-*`, `MOVE-select` (ready unit); the moved / acted clicks = H |
| 3 SAVE02 | 1 named enemy 身份 window (145, portrait) | A | `ID-open`, `INV-text-box`, `ID-text-in-window` (look vs original = H) |
| | 2 ordinary enemy window (144) | A | same |
| | 3 Esc / Enter / 關閉 close | P | `ID-close-Escape`, `ID-close-Return`; the 關閉 button click = H |
| 4 SAVE03 | 1 caster: right-click > 魔法 > spell | A* | `CAST-target-mode`, `POP-dispatch` (*needs the units ready, see above) |
| | 2 click enemy tile -> 施魔法 / 不施魔法 popup | A* | `CAST-confirm-popup`, `CAST-confirm-items` |
| | 3 empty tile -> "no target" variant, 不施魔法 | P | `CAST-nocast`; the no-target variant = H |
| | 4 cast animation, palette, EXP dialog, waits | P | `CAST-runs`, `INV-hp`; animation / colours / timing = H |
| 5 SAVE04 | 1 earthquake spell flow, ripple animation | P | same as row 4; ripple = H |
| 6 SAVE05 | 1 item list (8 kinds) | A | `ITEM-use-before-move-target`, `POP-dispatch` |
| | 2 use herb on self / neighbour: runs at once, no confirm | A | `ITEM-use-before-move`, `INV-hp` |
| | 3 antidote; item count decreases | P | `ITEM-use-before-move`; the count text = H |
| | 4 right-click after choosing an item cancels | P | `reset_idle` path (RANGE / TARGET right-click); exact behaviour = H |
| 7 SAVE06 | 1 units already face the lane | H | |
| | 2 walk 3 straight tiles then attack | P | `move_attack` flow (walk + attack by clicks, `INV-walk-*`, `INV-hp`) |
| | 3 dash attack animation, critical x1.8 | H | |
| | 4 2 steps / turn -> plain attack | H | |
| 8 SAVE07 | shop screen (rows, buy, who, amount, owned gold, leave) | H | (a shop flow is a follow-up) |
| 9 SAVE08 | 1 roster tabs for different characters | A | `ROSTER-tab-changes` |
| | 2 equipment right-click menu | H | |
| | 3 skills / items page, sell dialog | H | |
| 10 SAVE09 | 1 F3 dots / click jump | P | `FKEY-F3-jump`; dots = H |
| | 2 drag / Shift-drag to the four corners, scroll limits | P | `DRAG-scroll`; limits = H |
| | 3 F8 ten times: order and popup position | P | `POP-f8-*`; order = H |
| 11 SAVE10 | named enemy 身份 (15) | A | `ID-*` |

## FS2
| row | item | cover | by |
|---|---|---|---|
| 1 SAVE00 town | hotspots, balloons, right-click menu, shops, F2 | H | (town hub not driven) |
| 2 SAVE01 town | roster pages, sell, buy + equip, move menu | H | |
| 3 SAVE02 battle start | same as FS1 row 1 | P | the same flows run on FS2 (`popup_items`, `move_*`, `cancel_undo`, `enemy_identity`, `fkeys_and_map`, `roster`, `endturn_dialog`) |
| 4 SAVE03 moved / acted menu | greys, left-click | A | `KIT-flags` fails on master (unit 1 loads acted), `POP-grey-by-state` |
| 5 SAVE04 named enemy 身份 (id 20) | | A | `ID-*` (FS2 layout look = H) |
| 6 SAVE05 cast confirm | | A* | `cast_spell` (needs the unit ready) |
| 7 SAVE06 use item | | A* | `item_after_move`, `ITEM-use-*` |
| 8 SAVE07 boss 身份 (id 25) | boss drawn, window | P | `ID-open` (boss look = H) |

## Count
Checklist items counted by the numbered "做什麼" lines: FS1 38, FS2 14 = 52.  **A** 18, **P** 19, **H** 15: 37 of 52 (71%) have their functional part
automated, 18 (35%) fully; the remaining human work is looks, timing, cursor shapes, hover / pointer warp, animations, shop and town screens.
To cut it further: a shop flow (FS1 SAVE07), a town-hub flow (FS2 SAVE00 / 01), and an original-side keyboard recording of the walk / banner timing with tools/origtrace.
