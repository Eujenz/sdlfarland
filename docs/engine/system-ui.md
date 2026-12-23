# System UI of FS.EXE: title, menu bar, dialogs, shops, credits

Reverse-engineered from FS1 `FS.EXE` (addresses are FS1 unless marked FS2) with `tools/re/` and a dialog/menu
dumper (the `.rc` data is in the PE resources, see section 1). Confidence tags: **[H]** read from code or data,
**[M]** inferred from code shape, **[L]** guess. Resource ids are decimal (hex in brackets where the code uses hex).
Long Big5 strings are referenced by resource id or address, not copied; `src/ui_strings.h` already holds the
big tables (stage titles `0x44e48c`, victory conditions `0x44e56c`).

Key corrections to earlier notes:

- **Op `0x31` "PARTY_SELECT" is the SHOP.** It opens dialog 150 "物品目錄" (item catalogue) with the int list as ITEM
  indices. There is no unit-selection dialog behind it; the unit chooser is the sub-dialog 152 "who buys" (5.2).
- **FS1 has no title menu.** `TITLE.BMP` is a logo; the save-slot dialog (143) pops up over it and its
  "重新開始" button is New Game (2.2).
- The hub labels `guild inn weapon store church outfield goodnight ...` exist only in **FS2** `event00..17`
  (FS1 EVENT03 has `begin battle99 beat99 complete restart`; its shop is inline in `begin`). FS2 hubs go through
  the town-map mode (6.2).

## 1. Resources and shared helpers

Menu 103, accelerator 106, dialogs 107 109 117 118 119 121 124 126 143 144 145 147 150-154 156. Fonts in all
dialogs: 新細明體 (size 9-12; 150 uses 華康新儷中黑). Controls are Win32 standard plus owner-draw list boxes
(style 0x...0111 = LBS_OWNERDRAWFIXED); the engine paints rows itself (item name, price, HP bars ...) from its
own bitmaps, so a port draws rows itself. Dialog units are 1/4 char-width x 1/8 char-height; a port can scale by
about 1.5 px/unit for 12 px text.

| id | hex | title / purpose | proc | opened by |
|---|---|---|---|---|
| 107 | `0x6b` | 角色一覽 unit roster, modeless | `0x43addb` | menu 40010 (F2), `0x416151` |
| 109 | `0x6d` | 環境設定 in-game options | `0x415bbf` | menu 40012 (F11) |
| 117 | `0x75` | unit status panel (modeless child, no caption) | `0x43898e` | roster, right click |
| 118 | `0x76` | consumable inventory / sell panel | `0x43a58a` | roster tab 道具 |
| 119 | `0x77` | equipment + pack panel | `0x4393fa` | roster tab 裝備 |
| 121 | `0x79` | magic/ability list panel | | roster tabs 特技/能力 |
| 124 | `0x7c` | 選擇關卡 stage select | | **never opened (dead)** |
| 126 | `0x7e` | 確認 yes/no box (是 = 6, 否 = 7) | `0x43df4a` | helper `0x43df26`(text) |
| 143 | `0x8f` | 選擇進度 save/load slots | `0x43bbd9` | SaveGame/LoadGame, see `docs/formats/save.md` |
| 144/145 | `0x90`/`0x91` | unit detail (id 10 or >= 30 -> 144, else 145) | `0x43c7cf` | `0x43c777` |
| 147 | `0x93` | 選擇音源 | | dead (replaced by 109/156) |
| 150 | `0x96` | 物品目錄 shop | `0x40e862` | op `0x31` |
| 151 | `0x97` | 請問要買幾個呢？ quantity | `0x40f787` | shop buy (consumable) |
| 152 | `0x98` | 請問是誰要買呢？ who buys | `0x40ef23` | shop buy (equipment) |
| 153 | `0x99` | 請問要賣幾個呢？ sell quantity | `0x43ab79` | dialog 118 |
| 154 | `0x9a` | 偵錯情報 debug log | `0x43cfcc` | debug only |
| 156 | `0x9c` | 神奇傳說的環境設定 launch settings | `0x4217e1` | startup |

Helpers: `0x43df26(text)` = modal yes/no (dialog 126) returning 6/7; `0x43e614(kind, text)` = modal info message
(kind 0/4); `0x43dc46(kind, name)` builds a path (docs/engine/engine-exe.md 1.2); `0x409df0` plays a WAVE.
Sound effects used by UI: `register` (cash register, every purchase and sale), `meter`, `find`, `levelup`.

## 2. Startup and title flow

### 2.1 Launch settings (dialog 156) [H]

Shown once before the window exists (WinMain `0x421bbe`). Controls: 全畫面顯示 ON/OFF (1092/1093), 使用音源
MIDI / CD-DA (1090/1091), 效果音 ON/OFF (1094/1095), static 1096 (a hint line), 確定 / 取消. 取消 exits the
program. Results go to the registry (`FullScreenMode`, `MusicDevice`, `SilenceEffect`). The port draws it on its
game screen (`src/launch.c`) when started without arguments (or with `--launch`); results go to `farland.cfg`. The
效果音 hint is read from the user's FS.EXE (FS1 0x44de58, FS2 0x45f398; 全畫面 0x44dde4 / 0x45f328 and 音源
0x44de1c / 0x45f360 are replaced by the port's own wording, owner 2026-12-04: F4 / F11, and where the CUE / BIN go); it
wraps at the box width; a music source the port did not find is greyed out (`config_music_ok`). FS2's Direct-X row
(硬碟機 / 模擬, 1097/1098) is left out: the port has no DirectDraw mode.

### 2.2 Title screen [H]

1. `bmp\title.bmp` (`640x480`, the "FARLAND SAGA ファーランド サーガ" logo with angels and shield on a map; palette
   entries `0x20..0xCF` are installed from it) is blitted to the back buffer and presented. Mode word `0x45de6c` := 1.
2. If a stored event number (`0x45cf8c`) is > 0 (registry-restored debug path) `begin` of that event runs (`0x421d25`).
3. Otherwise the field handler `0x41b484` sees event 0 and calls **LoadGame(-1)**, i.e. dialog 143 in load mode
   on top of the title. Its outcomes (`0x43c590`):
   - select a slot + **確定(&D)** (id 1): load the file, restore the scene via label `Restart` (save.md).
     Empty slots cannot be loaded (button disabled in load mode).
   - **取消(&C)** (id 2) -> result -1 -> `DestroyWindow`: **quit**.
   - **重新開始(&I)** (id 3) -> result -2 = **New Game**: clears the 50 unit slots (`0x1838` bytes at `0x463840`),
     **gold := 200**, unloads the map (`0x414a8e`(-1)), event := 1, turn := 0, runs **EVENT01 `begin`**.
     (The inventory array is not cleared here; `0x438177` resets state; EVENT01 `16 1 6` then grants items.)
   A load failure raises the yes/no retry box 126.
4. Menu 系統 > 讀取 (F1, command 40028) calls LoadGame(-1) at any time the UI is idle, and 儲存 (F5, 40029) calls
   SaveGame(-1); on success it plays `find` and shows the message string `0x44d7c4` ("已經儲存了") with `0x43e614(4, ..)`:
   after the list has closed, 4 s or until a key / mouse press. FS2 battle `0x41ed0e` the same, FS2 town `0x43d79e` "已儲存" (`0x46014c`).
   The save after FS1's ending (`0x4110b5`) has neither sound nor message.
5. After a battle defeat `complete`/`GAMEOVER` goes to EVENT99 `gameover` (picture `gameover`, then the title flow
   again). Script `PICTURE "title" n` re-shows the logo (op `0x20` `title 1` = 128 ms fade).
No "options" or "quit" item exists on the title itself: options = F11 (dialog 109), quit = 取消 / Alt+F4.

### 2.3 In-game options (dialog 109, F11) [H]

Checkboxes (registry names in `engine-exe.md` 1.2): 將左鍵改為右鍵 `ExchangeButton`, 不執行縮放處理 `DisableZoom`,
不執行色彩效果 `DisablePaletteAnime`, 不執行特殊效果 `DisableEffectAnime`, group 不執行戰鬥效果: 我方
`DisableBattleFriend` / 敵人 `DisableBattleEnemy`; group 選擇音源: MIDI (1090) / CD-DA (1091). OK stores, cancel keeps.
Port (`src/options.c`): the same grey dialog, the original's controls at the template's positions (compared with the live
captures of both games); the port's own rows (quick save, EXP x2, FS1 hero name, sound, screen) are in group boxes of the same
style below and in a second column, the music group has a third radio (off), and the buttons move below them. The port offers only the sources it found (its own
rule: dialog 156's `0x4217e1` GetDriveTypeA check enables control 1071, which that dialog does not have, so the original
never greys a choice): CD-DA
needs a detected `.cue` that `cue_parse` (`src/cue.c`) can read and whose data file exists, MIDI a `midi` folder in the
game folder (`config_music_ok`); a saved source that is missing falls back to MIDI, then CD-DA, then off. `cue_parse`
accepts a UTF-8 BOM, unquoted FILE names, a folder in the FILE name, one data file per track, a renamed image
(`<cue name>.bin` or the only `.bin` next to the CUE) and UTF-8 (non-ASCII) paths; before 2026-12-05 such CUEs left
CD-DA selectable while the BGM silently played MIDI. A CD track start is logged as `audio: CD track N`.

## 3. Menu bar and accelerators (menu 103, accelerator 106)

Handler: main window WM_COMMAND `0x41785x`; most commands are ignored unless the UI-state word `0x45cfdc` == 0 (idle
player phase, not mid-animation).

| menu item | cmd | key | behaviour |
|---|---|---|---|
| 地圖 > 角色一覽 | 40010 | F2 | opens roster dialog 107 (modeless), `0x416151` (`0x4161f4` when fullscreen) |
| 地圖 > 整體地圖 | 40030 | F3 | toggles whole-map (satellite) view `0x41418a`/`0x4141a4`; stored as `SatelliteView`. FS1 paint `0x413afa`: a window of the map's aspect (`0x43edab`: width 480·W/H in 100..640, height from the width), backdrop by map (table `0x41415c`: maps 2 15 16 22 29 47 the background picture unscaled, 25 its 640x480 corner stretched and no map, 30..32 a colour + two sprites), the map pages colour keyed and stretched, a 4x4 dot per record except state 10 (colour `0x18` party slots, `0x1a` mode 7 chests, `0x14` others) in a black rim; the cross is the cursor. Checked against the original on FS1 map 2 (all dots equal). FS2 paint `0x41a37a`, same window rule (`0x44709b`): each 640x480 block of the map (background, then the keyed pages) stretched on its own to (x·cw/W, y·ch/H) one row and column larger, so the picture reaches one pixel past the client size; dots as FS1 for records with an id, not state 9 and not mode 7 unless id 8. Maps 26 35..37 42 52 54 57 69 draw their own backdrop first (table `0x41ae42`): 26 its picture on the bottom, 35..37 colour `0x8f` and the 11 still cloud strips, 42 / 57 the first sea frame tiled 340x170, 52 its picture with St52c / St52d, 54 the ground window at (0x180, 0x140) and the rails, 69 the centre of its picture and the sky strips; 26 52 54 69 then leave their picture out of the blocks (table `0x41ae76`). That backdrop starts at the top of the screen, not of the client (measured on maps 37 and 52: y0 higher than the map). Checked against the original on FS2 maps 49, 37 and 52 (all dots equal) |
| 地圖 > 回合結束 | 40009 | F10 | yes/no box "您確定要結束回合嗎？" (`0x44d7d0`); yes -> ends the player phase (enemy phase) |
| 地圖 > 全畫面顯示 | 40003 | F4 | toggles full-screen (WndProc `0x422657`) |
| 地圖 > 過關條件 | 40032 | - | info message with `objective[event_no]` (table `0x44e56c`, e.g. "打倒剛多！") |
| (hidden accel) next unit | 40033 | F8 | selects the next player unit that can still act (slots 0..9, id != 0, state not in {1,3,4,5,8}, and not both moved+acted), centres on it and opens its action popup. None left: message `0x44d7a0` ("沒有可行動的角色") + `meter` sound, then posts 40009 |
| 系統 > 讀取 | 40028 | F1 | LoadGame(-1) (dialog 143) |
| 系統 > 儲存 | 40029 | F5 | SaveGame(-1) |
| 系統 > 環境設定 | 40012 | F11 | dialog 109 |
| 系統 > 結束遊戲 | 40004 | Alt+F4 / F12 | quit |
| Esc | 7 | Esc | closes the front dialog/popup (generic IDNO) |
| 道具 > 販賣 / 販賣 > 真的要賣呢？ / 還是不賣 | 1025 / 40018 / 40019 | - | context popups of the sell panels |
| 魔法1: 施魔法 / 不施魔法; 魔法2: 沒有施魔法的對象 / 不施魔法 | 40024 / 40025 / 40027 | - | context popups after choosing a spell target |
| 偵錯 (debug) 無敵 / 富人 / 強制過關 / 恢復回合 / 地圖情報 | 40022 / 40031 / 40020 / 40026 / 40021 | Ctrl+I, Ctrl+Z | only active when debug word `0x45cfcc` != 0: 富人 = gold 999999, 無敵 = all party level 99, 強制過關 = jump to `complete`; ignore |

The battle popup menus (right click a unit: `<name>的行動`, `<name>的魔法/特技`, ...) are in `docs/engine/battle.md` 10.

## 4. Unit information dialogs

- **Roster 107** (模less, 266x203 du): owner-draw list 1002 (party units, one row each: portrait/name/level/HP),
  tab control 1022 with tabs **能力, 裝備, 特技, 道具**, buttons 移動 (1004: scroll the map to the selected unit, `0x43b993`; the port then also selects it, `battle_select_unit`)
  and 關閉 (1005). Each tab swaps in a child panel: 117 (stats), 119 (equipment), 121 (spell list), 118 (items). [M]
- **Status panel 117** (and 144/145): portrait frame 1011 (face bitmap), name 1008, class/race line 1010, labels
  體力(HP) 魔力(MP) 攻擊力 防禦力 智力 抗魔力 敏捷度 with value cells 1014..1020 formatted `%3d/%3d` for HP/MP and
  `%3d(%c%2d)` (value, buff sign, buff amount = unit `+0x2e..+0x36` base plus `+0x4c..+0x54` temp) for the five
  stats; 屬性 (element affinities) 1029..1031 with colour swatches 1044/1046/1048 (RACE element words); 經驗值
  1032 `%5d`; level 1033 `L%d`. 144 (small, for id 10 / >= 30 monsters) adds 狀態 1034 (state text) and a
  description box 1068 (RACECOM text); 145 (party/named units) has no description but the equipment text in 1068.
- Source records: runtime unit `0x7c` bytes (docs/engine/battle.md section 3), RACE (name, base stats), ITEM names for the
  four equipment slots `+0x14..+0x1a`.

## 5. Shops, inventory, equipment

### 5.1 Op `0x31` (alias PARTY_SELECT, really SHOP) [H]

`31 id1 id2 ... 0`: ints read by `0x40e7db` until a value <= 0 (ids >= 100 use the `0x80` int32 escape). `DialogBoxParam`
res 150, proc `0x40e862`, modal; the script resumes after it closes. Examples: FS1 EVENT03 `begin`
(`1 3 7 10 11 12 20 21 22 40 41 42 60 61 62 100 101 102`), FS2 event00 `show_weapon*`/`show_item*` (the list
grows with script variable #0 = chapter: `VAR_CMP 0 n / IF_LT_GOTO` chains, then `31 ...`, `RETURN`).

Dialog 150 layout: header row (`0x44d38c`, "名稱 ... 價格"), owner-draw list 1082 of **10 rows max** (the list is padded
with empty rows up to 10; each row = ITEM name + price `%6d` = ITEM `+0x14`), prompt text 1077 (item description from
ITEMCOM for the selected row, otherwise a prompt), 持有金 label + gold 1080 (`SetDlgItemInt(gold)`), buttons
**購買(&B)** (id 2; **disabled when price > gold**) and **走出商店(&R)** (id 1078). Double-clicking a row = 購買.
走出商店 asks the yes/no box "您確定要走出商店嗎？" (`0x44d3b4`) and ends the dialog on yes.

### 5.2 Buying [H]

- Item class (ITEM word `+0x2e`): 0 weapon, 1 armour, 2 accessory (the three "equipment" classes), 3 = consumable/other.
- Class != 3 -> dialog **152 "請問是誰要買呢？"**: a list (1099) of the party members (unit slots 0..8 with id != 0);
  the rows are unit slots 0, 1, .. up to the first slot without a unit (FS1 `0x40ef72`, FS2 `0x4164ee`; row i buys for slot i);
  a row is enabled only if the unit has a free **pack slot** (4 u16 at unit `+0x1c`, `+0x1e`, `+0x20`, `+0x22`). The right
  box (1100) shows 現在的持有品: weapon / armour / accessories / pack items joined with line breaks. **買了！**
  (OK): play `register`, `AddItem(unit, item, 1)`, gold -= price.
- Class == 3 -> dialog **151 "請問要買幾個呢？"**: numeric edit 1073 (qty), 持有金 1076, 金額 1077 = qty x price (updates on
  EN_CHANGE); 買了！ is disabled when total > gold. OK: `register`, `AddItem(NULL, item, qty)`, gold -= qty x price.
- `AddItem(unit, item, n)` (`0x436a43`): class 0-2: needs the unit, writes the item into its first free pack slot,
  returns 0 (fails, nothing charged) if all four are used. Class >= 3: finds the stack with that item (80 entries of
  `{i16 item, i16 count}` at `0x462c98`, item 0 = free) else the first free entry; fails if none or if
  `count + n > 99` (FS2 `0x43e6a1`: 9999), adding nothing then (a chest stays, FS2's give says it does not fit). Equipment
  takes one copy whatever `n` is. `RemoveItem(item, n)` (`0x436b89`, FS2 `0x43e7ea`) subtracts and frees the entry at <= 0
  (ignores equipment classes), but keeps the add-side test: it does nothing when `count + n > 99` (FS2 9999).
  Script op `0x16` `item count` uses the same function (equipment goes to unit slot 1's pack).
- **Deliberate port difference**: the buy dialog stops at the cap minus what is owned (the exe charges for what AddItem refuses,
  `0x40f9d6`). The RemoveItem quirk is kept, with the FS1 cheats it makes: an item used in battle (`0x4170f3`) is not used up at a
  full stack (道具無限), a sale pays even when RemoveItem refused (`0x43ada4`, 金錢無限); New Game (`0x43c5d5`, FS2 `0x44462b`, also
  from F1) leaves the item stock as it is (傳送道具).
- Gold: `AddGold(delta)` `0x4369cd` clamps to 0..999999 and returns the total; `AddGold(0)` reads it.

### 5.3 Selling and equipping [H]

- **Consumables**: panel 118 (tab 道具; header `0x44ee48` "名稱 ... 件數"): list of the 80-entry inventory (name + `%2d`),
  prompt "連續按兩下滑鼠鈕即可販賣", 販賣(&S) button (1089), gold 1085. Selecting a row and 販賣 / double-click opens
  dialog **153** (qty edit 1086, 持有金 1087, 金額 1088): proceeds = **qty x ITEM `+0x14` (full price, no halving)**
  [H: code at `0x43acc4` multiplies, no shift]. OK: `register`, `RemoveItem(item, qty)`, gold += proceeds (clamped).
- **Equipment panel 119** (武器 combo 1035, 防具 1036, 裝備1 1037, 裝備2 1034 = the four unit slots `+0x14..+0x1a`, and a
  持有物 list 1032 = the four pack slots). Double-click / right-click an entry opens a popup:
  - pack item: **裝備(&E)** (cmd 40016) enabled only if `ITEM.mask(+0x36) == 0 || (mask >> (unit_id-1)) & 1`
    (a bit per unit id 1..9; 0 = anyone, matches the descriptions 所有的人都可以裝備 / 只適於女性; FS2 `0x441ebf` maps id 23 on `0x80`
    and id 11 on `0x100`, then its own bit 10); disabled text
    此項無法裝備. Equipping swaps with the slot of the item's class (weapon -> `+0x14`, armour -> `+0x16`, accessory ->
    `+0x18` when it is free, else `+0x1a`, swapping out what is there; FS1 `0x439822`, FS2 `0x4415a3`). **用%d販賣(&S)** (40017; second entry in the original, last in the port) opens the confirmation popup (menu 103 sub-menu 2: FS1 真的要賣呢？ /
    還是不賣, FS2 確定要販賣嗎 / 還是放棄好了; FS1 `0x4398f6`, FS2 `0x441677`); only its first entry (40018) sells, for **ITEM price / 2**, and plays `register`.
    **交給%s**: one entry per other party member in the same popup (command = unit id), greyed as "%s的持有物已滿" (FS2 %s持有太多物品) without
    a free pack slot. Every party slot 0..9 with an id is a candidate (FS2 too lists hidden, state 9, members the roster leaves out). Only units with |dx| + |dy| <= 4 are listed: FS1 always (`0x439c40`), FS2 only when the mode word `0x47020c` is 1 (battle map, `0x441970`).
  - equipped slot: the same popup (sell and give work on the slot pointer `0x462c94`), only the first entry differs (FS1 `0x439a75`, FS2 `0x4417f6`):
    **解開(&R)** (40015) unequips into the pack; if the pack is full the entry is disabled with
    因持有物已滿所以解不開.
  - Every refresh of the page (FS1 `0x439f27`, FS2 `0x441c99`: page opened, another unit picked, after each command) first moves the
    shown unit's pack items up over empty words, so the 持有物 list never has a gap and the next item given lands right after the last.
- Hover/selection descriptions come from ITEMCOM.DAT; the stat deltas appear in the bottom text 1026.

### 5.4 Inn, church, guild, saving

- **FS1**: no inn/church screens. Healing is automatic: op `0x1D` PLAYER_PHASE sets HP := max, MP := max/2 for every
  unit at each stage start (script-semantics 9.2). Saving = F5 / autosave (slot 30 in PLAYER_PHASE, slot 31 each
  player phase, `0x41b5a1`). Shop scenes are linear `begin` scripts (EVENT03 etc. with `SYS 13 U` = clerk animation:
  plays `sale1` if the local date is before 1996-11-05 22:00 (`0x44d330`), else `sale2`).
- **FS2** (hub, 6.2): `inn` = a scene, `goodnight` = `SYS 8 "+<text>"` yes/no (dialog 126; result in the compare flag)
  then `rest_in_peace` fades out and runs `FS2_3C 2 begin` (next story event, day advances); `church` / `guild` /
  `weapon` / `store` are small scenes that end with `GOTO town` (or `weapon_buy` / `store_buy` = `31` shop + `RETURN`).
  Script variable #2 tracks the story phase (event01 compares it with 1/2/3 for welcome / work / closed), and `town`
  branches on variable #1 (set by `SYS 52`) to the `day` / `night` / `dark` pictures `Town00 / Town10 / Town20`.
No separate "church revive" or "inn price" UI exists.

## 6. Town hub (FS2)

### 6.1 Ops involved

`PICTURE "TownNN" fade` (FS2 `0x43d071` loads `bmp\Town%02d.bmp`), `OP36` (`0x36`), `FS2_3C ev "label"`, `SYS 4 n 0/1`
(enable location n), `SYS 52 n`, `SYS 1` (time-of-day), `SYS 8 "+text"`.

- `FS2_3C a "label"` (handler `0x412dd2` -> `0x410460`): jump to **EVENT a, label** (`FS2_3C 0 "town"`, `2 "begin"`).
- `OP36` (handler `0x412aa4`): frees the script buffer and enters **town-map mode** (word `0x47020c` := 9, cursor
  handling, `0x43cf45(1)`); the script resumes only through a location click.

### 6.2 Town map mode (FS2 `0x43cff8..0x43d900`) [M]

The `Town%02d` picture is the background; 16 hotspots (struct stride `0x28` at `0x45fda0`: RECT + enabled flag +
label ptr) are hit-tested with `PtInRect` on mouse move; the cursor becomes a hand (cursor `0xa1`) over an enabled
spot, the location name is shown; a click posts WM_COMMAND(index) which sets mode 1 and runs `EVENT[current] label`
of that location. `SYS 4 n 1` enables location n. Location table (label, display name), FS2 string table
`0x460024`, index = n:

0 outfield 往郊外, 1 inn 旅館, 2 guild 公會, 3 weapon 武器店, 4 store 雜貨店, 5 church 教堂, 6 cemetery 墓地,
7 harbor 港口, 8 cafe 咖啡「Love&&Peace」, 9 macdogal 馬克多卡路的家, 10 smith 打鐵舖, 11 depot 倉庫, 12 lighthouse
燈台, 13 farm 農田, 14 backdoor 後門. Event scripts define whichever labels they support (`event00` defines the
generic shops; other events override `guild`, `inn`, `weapon`, ... for the story).
Town-map WM_COMMANDs seen at `0x43d6xx`: whole-map toggle, full-screen, a `find` hint (wave `find` + message `0x46014c`), Esc.

## 7. Menu-less crawl screens: OPENING.TXT, ENDING.TXT, STAFFLST.TXT, FS2 STAFF.LST

### 7.1 Op `0x34` STAFF_ROLL n (handler `0x40e4cf`) [H]

Calls `0x445fd7(n)` and switches the game mode word to **8** (credits handler `0x442fbb`). n in 0..11 selects
`(group g, sub s)` from the word table at `0x44f6d8`:

| n | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| (g,s) | 0,0 | 1,0 | 1,1 | 2,1 | 2,2 | 3,0 | 3,1 | 3,2 | 4,0 | 5,0 | 6,0 | 7,0 |

Handlers by group (`0x443787` g1, `0x444211` g2, `0x444745` g3, `0x444c9c` g4, `0x444f7a` g5, `0x44508b` g6, `0x445e03` g7;
g0 = `0x44338c`). Used by FS1 scripts: EVENT14 (n=8,1,2), EVENT15 (3,4), EVENT18 (10), EVENT26 (5,6,7,9), EVENT50 (11);
FS2 event00 `begin` uses n=0. Each is a **hard-coded timeline** (millisecond keyframes tested with `0x44390a`(ms),
4 picture layers + 1 text layer, layer motions `0x43fb36`, fades `0x43f583`, BGM/WAVE) over the pictures named in
**GRPLIST.DAT**. The mode ends (script continues, mode 4) when the handler returns 0; a click does not skip it
(the cursor is set to the hourglass `0x7f81`).

- g0 (n=0): **opening crawl**: `OPENING.TXT`, background `V_OP0_01`, switched to `V_OP0_02` at the "/M" mark.
- g1 (n=1,2) / g2 (n=3,4) / g3 (n=5,6,7) / g4 (n=8): story visual sequences (`V_010_*`/`V_011_*`, `V_02x_*`, `V_03x_*`,
  `V_040_*`; a `_BG` picture plus numbered overlays `_0A`.. shown in order).
- g5 (n=9): ending pictures `V_ED0_*`, `V_ED1_*`, `V_ED2..6_BG`, `TGLLOGO` (end card).
- g6 (n=10): picture `V_050_BG` (`640x728`, slowly scrolled) + **ENDING.TXT** crawl (Chinese staff list), then the
  final picture `v_16_ff`.
- g7 (n=11): **STAFFLST.TXT** crawl, then the end.

### 7.2 GRPLIST.DAT (`0x4430b9`, `0x1E`-byte records, 165 in FS1) [H]

`u16 group g, u16 sub s, u16 id (picture number used by the timeline code), char name[16] (BMP name, no ext) @+6,
u16 loaded-flag @+0x16, u16 pal_start @+0x18 (hardware palette slot, 16 or 128, else 0), u16 ?, u16 pal_count
(0x70)`. `NO_ENTRY` is the sentinel (g=7). Pictures can be taller than the screen (`V_OP0_01` `640x520`, `V_050_BG`
`640x728`) and are moved by layer motions. A 32-bit port ignores the palette fields.

### 7.3 Text markup (FS1: OPENING.TXT, ENDING.TXT, STAFFLST.TXT) [H]

Files are SZDD (res_load unpacks). Text is Big5 with Japanese Shift-JIS runs; `text.c` handles both. Parser `0x44173e`
(`/` markup only recognised **before the first visible byte of a line**, line = up to CR LF):

| markup | effect |
|---|---|
| `/L` or `/l` (kept in the line text, consumed by the draw routine `0x440a1d`) | that line's font size x 1.2 (24 -> 28) |
| `/S` or `/s` | size x 0.8 (24 -> 19) |
| `/M` `/m` | **mark**: remembers the scroll position of this line (list `0x4634c4`); the sequence changes the background picture when the scroll reaches it |
| `/I` `/i` | line flag 4: toggles the italic of the base style |
| `/G` `/g` | line flag 2: use the Gothic face instead of Mincho |

Markups chain (`/I/L...`). Wrap: a line with `maxbytes` visible bytes is flushed before the next byte is looked at
(so an exactly full line followed by CR LF yields an extra empty line), DBCS lead bytes count 2. TAB = 1 byte.

Style per file (`0x4408e6`(size,maxbytes,spacing,style) / `0x44089c`(x0,y0)):

| file | size px | max bytes/line | extra spacing | face style | x0 | scroll time |
|---|---|---|---|---|---|---|
| OPENING.TXT | 24 | 44 | 8 (pitch 32) | 3 = MS Mincho bold italic | 64 | 120000 ms |
| ENDING.TXT | 24 | 50 | 4 (pitch 28) | 4 = MS Mincho bold | 24 | 67000 ms (`0x105b8`) |
| STAFFLST.TXT | 24 | 50 | 4 (pitch 28) | 3 | 128 | 120000 ms |

Colours: palette entry 244 = (253,253,253) text, 245 = (5,6,6) shadow; faces 0-2 MS Gothic, 3-4 MS Mincho (strings at
`0x44f38c`). Weight 700 (bold) always.
Scroll (`0x4426a6`): the lines are rendered into `640x480` page bitmaps of `lpp = ceil(480/pitch) - 1` lines;
`pos = distance * clamp(elapsed / duration)` with `distance = nlines*pitch + page_height`; a line with index i is at
screen y = 480 - pos + i*pitch (text enters from below, linear speed, ends when `elapsed >= duration`).
Result: opening 14 px/s, ending 53 px/s, staff list 30 px/s.

### 7.4 FS2 STAFF.LST (rich markup, FS2 exe `0x4553a5`, duration `0x23668` = 144000 ms) [M]

Directive lines `/NAME/` or `/NAME:n/`, several per line: `MINCHO` `GOTIC` (face), `BOLD`, `SIZE:n`, `LINESPACE:n`,
`FONTCOL:n` (palette 243 = white), `DECOCOL:n` (244 = black outline), `POSX:n` `POSY:n`, `SPACESIZE:n`, `/SPACE/` (blank gap
of SPACESIZE), lines starting `//` are comments. Plain lines are drawn with the current style. FS2 reuses the FS1
text for OPENING.TXT and STAFFLST.TXT.

### 7.5 Port implementation

`src/credits.c` (`credits_load/draw/free`, `credits_marks` for the "/M" times, `credits_duration`) renders all four
formats; see its header. Backgrounds, BGM and the g1..g5 picture timelines are NOT part
of it (hard-coded sequences, a port needs its own scripts using GRPLIST names).

## 8. Game state needed by these screens

- `gold` (i32, 0..999999) - already in `Game`; start value 200.
- `inv[80] {i16 item, i16 count}` - exists; semantics above (one stack per item, cap 99, equipment never stacked).
- Per party unit: four equipment words (`+0x14..+0x1a`) and **four pack words (`+0x1c`,`+0x1e`,`+0x20`,`+0x22`)** (enemy loot
  shares `+0x1c`/`+0x1e`); unit id for the equip mask bit; moved/acted flags and state for F8 "next unit".
- Event/stage number (`event_no`), turn counter, 25 script variables (save.md), and for FS2 the town-location
  enable bitmask (`SYS 4`), day phase variable, and a "current time" picture variant.
- Strings: stage titles `0x44e48c` (save dialog), objective texts `0x44e56c` (過關條件), ITEM/ITEMCOM descriptions.
- Settings: swap mouse buttons, no zoom, no palette fx, no special fx, skip friendly/enemy battle animation, music
  device, fullscreen, SFX on/off, whole-map view flag.

## 9. Open points

- Exact owner-draw row layout of the lists (columns/colours) and the sub-dialog button gating beyond what is stated.
- g1..g5 timelines (per-keyframe times and picture order); only their structure and picture sets are documented.
- `SYS 20` in FS2 `gameover` (returns to the title) and the FS2 SYS table are not traced.
- The roster dialog's per-tab content and the exact equip-swap rules were read from the popup code, not every branch.

## 10. Battle HUD and controls (FS1 `FS.EXE`, main window procedure `0x41622e`; ported in `src/bui.c`, `src/battle.c`)

Checked against the owner's nine screenshots of the original and live captures of the original under DOSBox
(section 11). UI state word `0x45cfdc`: 0 idle, 1 move/attack mode, 2 facing, 3 spell target, 4 item target, 5/6 busy.
Mouse messages go through one switch: `0x201` left down `0x41698a`, `0x204` right down `0x416796` (the swap-buttons option maps
the two before the switch), `0x200` motion `0x4172f6`; keys: arrows move the tile cursor (up = 3 north, left = 2 west,
right = 1 east, down = 0 south), Enter (Space = Enter) = left click on the cursor tile, **Esc = right click**, F-keys are
the menu accelerators.

- **Left click in state 0**: own unit (team 0, not state 7) that has not moved and is not in D -> command `0x66` at once
  (no menu); moved or disabled -> `0x66` only if it can still attack (`0x402066`), else its popup. Hostile unit (mode
  not 0 and not 7, found by `0x4374eb(5, x, y)`) -> unit detail dialog `0x43c777(unit)` (10.1). An empty tile, a chest
  or no tile at all starts the map drag (10.2).
- **Command `0x66` (`0x417f1f`)** = move/attack mode (state 1): nothing if moved and acted; range overlay; hint box text
  = `移動目的地` (only while `moved` = `+0x5c` is 0) + `或` / `欲攻擊的對象` (only if a target is reachable, `或` only when
  both) + `請按左鍵`. Left click in state 1: an enemy mark -> walk + attack; an empty reachable tile -> the unit is moved
  **virtually** (x,y only, `moved` untouched, no walk), the overlay shrinks to the own tile + the targets from there
  (`0x67`; hint unchanged), or when nothing can be attacked from there / the own tile is clicked -> the facing choice
  (`0x68`). The walk runs when the action is committed (`0x69`).
  The test (`0x416c96..0x416d49`) is: `0x40131d(x,y) >= 0` (a marked tile), then the unit on it (`0x4374eb(5,x,y)`) is attacked only when
  `0x4373f6(sel, it)` calls it hostile, which is never true for a mode 7 object (chest / gold bag, also team 1); otherwise the unit is moved there.
  So the tile of a dropped item is walked onto like an empty one (the move flood `0x4372e3` also ignores mode 7), and standing on it takes the
  loot after the action (`0x418d84`, `獲得%s` / `獲得%dGold`). The port refused every tile with a unit on it, chests included (fixed;
  uiflow flow `loot_pickup`).
- **State 2 (facing)**: hint `請指定方向` (frame fixed 11 cells), four arrows `TURN_SOUTH/EAST/WEST/NORTH` drawn at the
  unit's screen point - `0x30` (the one under the mouse is `S.TURN_*`); direction = quadrant of the mouse relative to that
  point (below right = 1, below left = 0, above right = 3, above left = 2); the unit turns live; a click commits (sets
  facing, `moved`, runs `0x69`); no direction chosen = click ignored.
- **Right click**: state 0 popup (below); state 1 -> if the unit was moved virtually put it back and re-enter `0x66`, else
  back to state 0; state 2 -> restore position and facing, re-enter `0x66`; states 3/4 -> state 0.
- **Popup (`0x4186b0`)** = a Windows `TrackPopupMenu` of sub-menu 0 of menu 103 at the mouse position, with items
  inserted in front when the unit under the mouse is the player's (team 0, state != 7): `<name>的行動<TAB>(HP:c/m)` (cmd
  `0x66`; grey if `moved` or state in {1,3,4,5,8}), `<name>的魔法/特技<TAB>(MP:c/m)` + sub-menu `<spell><TAB>MP:<cost>` (cmd
  5000 + id, grey when MP < cost; the parent is grey when acted, state in D or 6; omitted without spells), `使用道具(&U)` +
  sub-menu `<item><TAB>%3d個` (cmd 6000 + item; grey when acted or in D), a separator, then the `地圖` menu: 角色一覽(&L) F2,
  整體地圖(V) F3 (no accelerator letter in the resource), 回合結束(&T) F10, 全畫面顯示(&F) F4 (checked / greyed from the display
  mode), 過關條件(&C), separator, 系統(&S) > 讀取(&L) F1, 儲存(&S) F5, separator, 環境設定(&E) F11, 結束遊戲(&Q) ALT+F4.
  Geometry (px): rows 18, separators 9, text at +22, accelerator column after the widest label, 3-px border, highlight
  dark blue.
- **F8 / Tab** (`0x417954`): next unit (slot after the last one used, wrapping) that is not in D and not (moved and acted):
  scroll to it and show its popup; none -> message `沒有可行動的角色` + `meter`, then the end-turn question.
  **F10**: `您確定要結束回合嗎？` (dialog 126 with the `BMP/WHAT.BMP` mascot, 是(&Y) / 否(&N)). **F3**: whole-map view
  (letterboxed map scaled to the screen width, blue dot per own unit, red per enemy, cross at the view centre; any key or
  click leaves it). **過關條件** shows `objective[event]` (`0x44e56c`) in the centred message frame.
- **Hint box** = `DrawFrame(0, 0, len/2 + 1, 1)` + 16 px text at (16, 20); **unit panel** (`0x436d31`) = frame 16 x 4 cells at
  (-2, 378) for the player's side, (350, 378) otherwise, shown for the unit under the tile cursor in states 0/1/3: the
  unit's `F.STAND` pose, name (party: face-name table `0x44e65c` by unit id, else RACE name), state word (正常 絕息 毒氣 昏睡
  石化 冷凍 沉默 出神 痲痺), `HP` + bar (1 px per HP: green = HP, red = lost), `MP` + bar (2 px per MP + 2); the bar
  gradients are original art (rows measured from the screenshots).
- **EXP dialog** (`0x403d9e`): frame 19 x 4 cells at (160, 300), `獲得%3d 點的經驗值` at (+16, +20), 300-px meter at (+20, +64)
  filling from the old to the new percent over the meter time (`0x403226`), a second line `等級提升到%d！` on a level up.
- `BMP/WALL.BMP` (320 x 256, colour key index 5) is the dialog art sheet: list background (0,0,320,80), selected row
  (0,80), bar frames (0,160,154,16) / (160,192,154,16), 16 px element icons from y = 208 (fire ice wind earth light dark).
  The roster (dialog 107) is a plain Win95 window: caption 角色一覽, list rows 80 px (portrait, name, state, HP/MP tracks),
  tabs 能力 裝備 特技 道具, face 240 x 192 in a sunken frame, stat block `%3d/%3d`, `%3d(%c%2d)` (value, equipment part),
  經驗值 box, 屬性 box with element icons, buttons 移動(&M) / 關閉(&C).

### 10.1 Spell cast confirmation (state 3, left click handler `0x416de8`) [H]

A spell around the caster or on the whole map (shapes 3 / 4) has no tile to choose: the confirmation opens at once on the caster's own tile (`0x4183a0`, FS2
`0x41f5f8`). For the others the overlay marks the castable tiles, lines in all four directions (state 3, hint `請指定施魔法的地點`). A left click on a
marked tile (`0x40131d >= 0`; an unmarked tile or Shift pans the map instead, 10.2):

1. the caster turns to the tile and the spell's target list is built (`0x401440`, dir by `0x43738d`; the old facing word
   is saved in `0x45be10`), the view is centred on the tile (`0x4154c8` + `0x415395`), the overlay is replaced by the tiles of the effect, always in the
   red `ENEMY` pattern (nothing for shape 4);
2. hint box `DrawFrame(0, 0, 14, 1)` (fixed 14 cells) with `您確定要在這裡施魔法嗎？` (`0x44d72c`) at (16, 20);
3. `0x418c08(index)` loads menu 103 and runs `TrackPopupMenu(sub-menu index, TPM_RIGHTBUTTON | TPM_RETURNCMD, mouse)`
   **in a loop until it returns a command** (Esc or a click outside only reopens it: the popup cannot be dismissed).
   Index 4 `魔法1` = `施魔法(&C)` (40024) / `不施魔法(&A)` (40025) when the target list is not empty, index 5 `魔法2` =
   `沒有施魔法的對象` (40027, greyed) / `不施魔法(&A)` otherwise (`neg/sbb/add 5` on the count);
4. 40024: the MP cost (`MAGIC+0x16`, absolute value) is subtracted from unit `+0x2a` and command `0x69` runs the cast
   (the same path as every other action); anything else: state 0, overlays cleared (`0x4012f7`, `0x414288`), the saved
   facing word is put back (unit +6), the unit stays selectable.

Items (state 4, handler `0x417000`) have no confirmation: a click on a marked tile executes at once. Port: `cast_confirm()`
in `battle.c` (popup built with `w95_popup_*`, minimum width 0, letter keys C / A choose; the popup cannot be closed).
Not verified live: the owner's save has no unit that knows a spell, so the original could not be driven into this popup.

### 10.2 Map scrolling [H]

There is **no screen-edge scrolling and no scroll timer** (the window procedure has no WM_TIMER and the only
`GetCursorPos` callers are the click / motion code, popups and dialogs). The original scrolls in exactly three ways:

- **Drag** (left button, `0x4171b6` / `0x4172f6` / `0x417271`): in the idle state, the move / attack mode and the spell target
  mode (states 0, 1, 3 - not facing, not the item target mode) a left click that does not act starts a drag: Shift held,
  no tile under the pointer, in state 0 an empty tile or a chest, in states 1 / 3 an unmarked tile. Cursor 105 (hand),
  `SetCapture`, the view centre (`0x45cff0/4`, scroll + (320, 240)) moves by the mouse delta each motion event
  (`0x415395(cx + dx, cy + dy)`, clamped to the map), the tile cursor / panel are not updated while dragging, button up
  = `ReleaseCapture`. Port: `want_pan()`, `battle_motion()`, `battle_mouse_up()`.
- **Keyboard**: the four arrow keys (virtual keys `0x25..0x28` only; no PgUp / Home) step the tile cursor from the last
  tile (`0x45d008/c`, set by the mouse or by F8; arrows and Enter do nothing before the first mouse move) in that
  direction with `0x4371ff`, **skipping** tiles that cannot be selected (no cell, cell byte +3 != 0) and, outside the idle
  state, tiles without an overlay mark, and stay put at the map edge; when the new tile's screen point (`0x415528`) leaves
  x `0x20..0x25f` / y `0x20..0x1bf` the view is centred on it. Port: `key_step()`.
- **Jumps**: F8 / a clicked or chosen unit centres on it, the whole-map view (F3) centres on a click, the roster's 移動
  button, the spell target click (10.1).

### 10.3 Mouse cursors [H]

FS.EXE has six cursor resources (group ids 102 105 132 141 148 149; the FS2 exe adds 161), 32 x 32, 1 bit, AND / XOR
masks, all black and white; the port builds them from the exe at run time (`exe_resource` in `exe.c`, `src/cursors.c`).
The window class has no cursor (`hCursor = 0` in WinMain `0x421fb1`): every state sets its own with `SetCursor`.

| id | shape (hot spot) | used |
|---|---|---|
| 102 (`0x66`) | arrow (0, 0) | battle map: the normal pointer (`0x417393`); restored after the F3 view (`0x43e8ce`) and the staff / message waits (`0x43e7a7`) |
| 105 (`0x69`) | open hand (16, 16) | battle map while Shift is held (GetAsyncKeyState `0x10` in the motion handler `0x417363`) or a drag runs |
| 132 / 141 (`0x84`, `0x8d`) | down arrow over a bar, the second frame 10 px lower (10, 12) | script `HOURGLASS` and the timed message wait: swapped every 600 ms by the timer `0x41165b` (index `0x4542f0` / `0x463468`, ids tables `0x44d340` / `0x44f080`) while the window is active and the pointer inside |
| 148 / 149 (`0x94` + PtInRect) | X (16, 16) / crosshair, inverted pixels (16, 16) | whole-map view (proc `0x43e820`): 149 inside the map rectangle (`0x463470`), 148 outside |
| 161 (`0xa1`, FS2) | pointing hand (11, 2) | FS2 town map, over an enabled place (`0x43d5da`); the rest of the time 102 |

There is **no hand over targets**: the glove the port showed over attackable tiles was invented. Script mode, the title and
loading use the system cursor `0x7f81` (set in the script window procedure `0x40c356` and by the load helper `0x445ed0`): under
Win95 it is the arrow with a small hourglass (visible in the live captures of the title), SDL's `WAITARROW`. Windows' own
dialogs and menus (roster, shops, save list, options, popups) show the plain system arrow.
Modal boxes over another state follow the same split (owner report 2026-12-18, the 結束遊戲 box over a script click wait kept the
wait arrow): the Windows boxes (the 結束遊戲 question from any state, FS2 confirm 126 / 163 and EXP split 162, the end-turn question)
show the system arrow; the game-drawn message waits (FS1 `0x43e614`, FS2 `0x44690e`: the battle objective `0x417ce6` / `0x41ed0e`,
"no unit" `0x4179f4` / `0x41ebb7`, the loot / found messages, FS2 script messages) run timer `0x64` and swap 132 / 141. Port: `update_cursor()` in
`main.c` picks the cursor every frame (`battle_cursor()` on the battle map); `FARLAND_CURSOR=1` logs the changes (the
pointer is not part of the offscreen frame). The live DOSBox captures do contain the guest pointer: the arrow of the
battle map (cursor 102) matches the exe resource pixel for pixel (`out\dosref\compare\cursors_exe_vs_original.png`).

Verified (owner question, V9): with `FARLAND_CURSOR=1` a scripted drag on empty ground logs `cursor 105 built` (the exe's open hand,
not an SDL system cursor), the idle map `102`, the open popup / dialogs / roster `0` (system arrow), Shift held `105`; the only SDL system
cursor in use is `WAITARROW` for the script / title / loading state, as in the original (`0x7f81`).

### 10.4 Unit detail dialog (left click on a hostile unit, `0x43c777`, procedure `0x43c7cf`) [H layout, M details]

`DialogBoxParam` of resource **144** for generic units (unit id 10) and ids >= 30, **145** for named units (id < 30); modal,
`DS_MODALFRAME | DS_CENTER`, font 新細明體 11, caption `%s的身份` (`0x44efa4`) with the unit's name (face-name table
`0x44e65c` by id, else the RACE name: `0x436c5a`). On open the pointer is warped onto the 關閉(&C) button (id 1064, the
default button; the button's command `0x428` calls EndDialog and puts the pointer back), Esc / Enter / the button close it. The stat fields are
filled by `0x438a1b` exactly as the roster's status page (117): name 1008 (145 only), race name 1010, `%3d/%3d` HP 1014 and MP
1015, five stats `%3d(%c%2d)` 1016..1020, level `L%d` 1033, state text 1034 (`0x44e638`), elements 1029..1031 with the
swatches 1044 / 1046 / 1048, EXP `%5d` 1032 (not on 144). Layout (dialog units; 2 x 1.875 px per unit, frame 3, caption 19; a group box draws its
frame 7 px below the top of the control; 1011 and 1068 of dialog 145 have a 1 px sunken edge inside the control):

- **144**, 131 x 151: group box (2,0,127,60) holding the sprite box 1063 (5,7,35,50), race name 1010 (42,8), level 1033
  (102,8), RACECOM text 1068 (42,21,85,33; `RACECOM.DAT[race + 1]`, same offset table as ITEMCOM); group box (2,58,91,76)
  with the seven labels (6, 64 + 10k) and values (50, 64 + 10k); 狀態 box (98,58,31,29) with label (106,66) and state
  text (102,76,23, centred); 屬性 box (98,85,31,49) with label (106,93) and the element rows (102 / 112, 104 + 10k);
  關閉 (41,136,44,14). The sprite box is owner drawn (WM_DRAWITEM `0x427`): filled with the 3D face colour, the unit's
  stand pose (state forced to 0) drawn with its feet at (w / 2, h - 16).
- **145**, 210 x 130: portrait 1011 (2,4,121,95) with the face bitmap `FACE%02dA.BMP` (drawn by `0x43879b`; item `0x3f3`), RACECOM
  text 1068 (2,100,121,27); labels (128, 6..66 step 10) with values (172, ...); group box (124,0,84,77); name 1008
  (159,80) and race 1010 (159,90); state 1034 (180,100, right aligned); level 1033 (161,101); 屬性 label (132,82) with the
  rows (128 / 138, 93 + 10k); 關閉 (161,114,44,14).

Port: `ui_unit_open()` (`ui.c`, screen kind `K_UNIT`, opened with `game_open_unit_info()`), the battle stays visible around the
window. Compared with live captures of both dialogs in both games (2026-12-14): frames, texts, icons and the button lie on the same
pixels; the port centres the window on the 480 px screen, the windowed original on the work area above the taskbar (14 px higher).
FS2: font 細明體 (fixed pitch) and, in 145, no name field, race (159,82), level (161,98), state (180,97).

Not ported / known differences: the debug menu, and the fullscreen item (the original's is greyed under a windowed Win95; the
port toggles). The F8 popup of the original opens at the **pointer** (GetCursorPos, seen live), the port's at the unit (V7: now at the pointer too). The roster's
裝備 / 特技 / 道具 pages keep the port's own layout inside the original window frame (not captured from the original). The port
shows the turn banner (docs/archive/verify/v12-owner-slot2.md item 2): `0x43e614` "第 N 回合" for 4 s at every player phase after an enemy phase; FS1's op `0x1D` shows the stage title card (`0x40f9fa`: `Stage N` and the stage name) over the map dimmed to 60 % and waits for a click (no message frame). Enemy phases have no banner.

### 10.5 UI font (MingLiU bitmaps) and text layout [H, measured on the live captures]

The Win95 chrome of the original (popups, the confirm dialog, the roster, the 身份 dialogs) is drawn by GDI with the Chinese
system fonts at small pixel sizes, where MingLiU / PMingLiU use their **embedded bitmap strikes** (11 12 13 15 16 20 px;
no strike at 14 and 17..19). Sizes measured on the captures (`out\dosref\compare`): menus (popups) **12 px**, dialog
captions **12 px**, not bold (roster and save list, both games), dialog text of the 11 pt 新細明體 templates
**15 px**, small static labels (equipment slots, 持有物, 持有金) 12 px. The "HP" / "MP" labels of the roster rows and the item
counts are a bold sans face (not MingLiU).

Port: `text.c` has a second face, `TextStyle.ui = 1`, opened from `C:/Windows/Fonts/mingliu.ttc` (face 1 = PMingLiU) with
normal hinting so FreeType takes the embedded strike when the size has one; glyphs the face lacks fall back to the game
font. `farland.cfg` key `ui_font`: empty or `auto` = the Windows file above, `off` = the game font everywhere, or a TTF / TTC
path. No Windows font is bundled; on other platforms (or when the file is missing) the UI falls back to the game font and
the layout is only approximately right. Used by `w95_text` (12 px), the window caption (12 px), `ui.c`'s `tstyle()` for
the Windows-style dialogs (`g_plain`, 15 px), `T12` (12 px labels) and nothing of the game-styled panels (shop, save list).
The 15 px size matters for the wrapping of the racial description (below): **the original does no wrapping of its own**.
`RACECOM.DAT` / `ITEMCOM.DAT` / `MAGICCOM.DAT` strings already contain the line breaks (`
`) that fit the static control at
15 px (11 full-width chars = 165 px in the 170 px wide control 1068); the port's old 16 px glyphs made the 11th character
overflow, which wrapped "…獨自 / 的 / 力量…". With 15 px the stored lines are reproduced verbatim (`text_wrap` still wraps
longer lines at the control width).
Intentional difference (README): the ITEMCOM / MAGICCOM boxes of the roster and the shops and the RACECOM box of dialog 145 join the stored line
breaks (`text_flow_desc`, checked by `desc_fit_test`); only the small dialog 144 keeps them.

Measured offsets (original, 640 x 480): popup text at box x + 24, first row at box y + 5, width = 24 + text + 8 + accelerator +
23 (the F8 popup is 180 x 168); roster stat rows y = 270 + 18.83 k, labels x 342, values right at 475, name row text at
(342, 244); confirm dialog message at (DLG.x + 87, DLG.y + 34).

### 10.6 Popup commands and pointer warps

The popup commands are the menu resource ids (40009 end turn, 40010 roster, 40003 full screen, 40004 quit, 40012 options,
40028 load, 40029 save, 40030 map, 40032 objective); the unit's magic / item entries are `CMD_MAGIC + id` (5000..) and
`CMD_ITEM + id` (6000..). The first port version tested `id >= CMD_ITEM`, which swallowed every 4xxxx command, so each item
(even with the mouse) just opened the item-target prompt; fixed to the ranges 5000..6999. Mouse: motion highlights the row
(Win95 navy bar) and opens the submenu under it, a click runs the item; the keyboard path is unchanged.

`SetCursorPos` call sites of FS.EXE (IAT `0x44b28c`): `0x43c963` (unit dialog WM_INITDIALOG: after saving GetCursorPos into
`0x45f8b8`, the pointer goes to the centre of the close button, control `0x428`) and `0x43cd19` (the button's command: pointer back
to the saved position, then EndDialog); `0x40e5bb`, `0x4186a6` and `0x43f1dc` call GetCursorPos and SetCursorPos with the same
point (a no-op that only refreshes the cursor shape), so no warp. Port: `video_warp_mouse()` / `video_mouse_pos()` convert
through the renderer's logical size, so window scaling and fullscreen letterboxing are respected; Esc closes the dialog without
restoring the pointer (the exe handles only the button command).

## 11. Reference driver workflow (live original under DOSBox)

`tools/refdrive.ps1` drives the original game (Win95 in DOSBox-Daum on a hidden desktop `farref`, nothing is shown on the
user's screen). Set `FARREF_DIR` to the folder with `DOSBox-Daum.exe`, `ref.conf`, `c.img` (default: next to the script).
`start` boots (about 60 s, wait for the desktop before sending keys), `keys "C+ESC WAIT500 ESC WAIT300 A+M WAIT500 HOME DOWN DOWN ENTER"`
launches FS1, then after about 8 s `ENTER` (launcher dialog), after about 20 s `END UP A+D` loads the save in slot 31 (plain
Enter on the save list quits the game). `keys "C+F5"` writes an exact 640 x 480 frame to `capture\boot_NNN.png`. Tokens: `C+ A+ S+`
modifiers, `F1..F12`, `WAIT<ms>`, numpad `N0..N9`, `FOCUS`, mouse `MV:x,y LC RC LD LU RD RU MR:dx,dy`.

**The mouse does not reach the guest.** Posted `WM_MOUSEMOVE` / button messages are ignored by this DOSBox build (SDL 1.2
windib takes the relative motion from the real cursor, which cannot be moved without disturbing the user, and the PS/2
mouse needs a captured pointer); `refdrive.ps1 activate` (a helper process inside the hidden desktop that activates the
DOSBox window) makes clicks arrive but not motion. Win95 MouseKeys is not installed. Keyboard-reachable states were
captured live (F2 roster, F10 confirm, F3 whole map, F8 popup); the mouse-only states (range overlay, facing, EXP, popup on a
unit) were compared with the owner's screenshots.

**Two instances must not share a folder**: `pid.txt`, `c.img` and the `captures=` path in `ref.conf` are per folder, and a second
`start` against the same folder overwrote `pid.txt` (the first agent's keys then went into the other's window) and put two
VMs on one disk image (ScanDisk on the next boot). A second driver works from a copy: `out\dosref_b` with its own
`DOSBox-Daum.exe`, `c.img` (800 MB), `ref.conf` (the `imgmount c` path and `captures=` edited) and `FARREF_DIR` set to it.
Live captures show the guest pointer (arrow = cursor 102 on the battle map, arrow + hourglass in the title). In battle the
keyboard tile cursor needs a first tile (`0x45d008 != 0`): after a load the arrow keys and Enter are ignored until F8 has
selected a unit (its popup opens at the pointer, Esc closes it).

Port side: `farland <dir> --load N --input FILE --shots DIR 100000 --max-ms MS` with `SDL_VIDEODRIVER=offscreen` replays a
timed script (`<ms> move X Y | click L|R X Y | down/up L|R X Y | key NAME | keydown NAME | keyup NAME | shot NAME | quit`, ms from the
start of the run loop; key names are SDL's with `_` for a space, e.g. `Left_Shift`; `FARLAND_TEST_SPELL=<id>` gives every party
unit that spell so the cast popup can be captured; `FARLAND_TEST_UNITINFO=<slot>` opens the unit detail dialog of that unit at the start) and writes `NAME.bmp` into DIR; `FARLAND_UNITS=1` prints every unit's tile and screen position at the start of a
player phase. The saves are the original format: copy the game data to a scratch folder and drop the owner's `Save30.dat`
there as `SAVE/SAVE30.DAT` (slot 31 of the dialog = `--load 30`).
