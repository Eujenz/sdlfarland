# V36：劇情分支路徑與執行環境差異（2026-12-09）

沒有任何原版資料被提交：原版追蹤、存檔、截圖都在 git 忽略的工作資料夾；沒有寫入 `gamedata/`、`extracted/`、`Win95 on DOSBox`、`private/`、`manual_verify/`。

## A. 劇情分支

### A1. 分支點清單

腳本的條件跳躍只有 `27 IF_EQ_GOTO` / `28 IF_LT_GOTO`（比較旗標由 `2C VAR_CMP` 或 SYS 設定）。全部 71 個事件檔掃過一遍：

- **一代**：條件跳躍幾乎都是戰鬥中的回合計數（`battleNN: VAR_ADD a 1; VAR_CMP a k; IF_*_GOTO battleNNa; END_24`），另一側只是回到戰鬥，沒有內容；EVENT07 `after14` 是「撐過 5 回合」與「擊倒 14 號」兩條路進同一段 `after14a`；EVENT26 `restart` 只在續玩時用；EVENT99 `begin` 是特別關卡 902/912/916 的選關（`a` = 0/1/2）。一代沒有玩家選項（`PARTY_SELECT` 是商店）。
- **二代**：玩家選項全在 `SYS 8`（是／否確認框）與城鎮地點；再訪分支由 `FS2_3A` 測 `Flag` 位元（`weapon2`、`*_search2` 等）；`SYS 37` 給物品失敗（隨身 4 格已滿）走 `no_thank_you`。

自動遊玩原本對每個確認框都答「是」、城鎮地點照固定規則點，所以「否」與再訪分支從沒跑過。

### A2. 測試開關（兩邊同一套）

| port | 原版驅動（`tools/origtrace/run_orig.py`） | 作用 |
|---|---|---|
| `FS2_TEST_ANSWER_NO=ev:pc,...`（`first` = 每個框） | `ORIG_ANSWER_NO` | 指定的確認框第一次出現時答「否」 |
| `FS2_TEST_PICKS=label,...` | `ORIG_HUB_PICKS` | 城鎮先依序點這些地點 |

存檔改值：`VB_14`（第 10 話戰鬥開始）副本把 1 號角色隨身 4 格填滿，並把 `Flag[3]` 設成 1 / 4，分別走 `john_grow` / `john_vain` 再到 `no_thank_you`。

`tools/regress.py` 新增 `fs2no_01/02/03/13`：同一事件再跑一次、每個確認框第一次答「否」，確保這些路線不會卡住。

### A3. port 走通的分支

| 段 | 起點 | 分支 |
|---|---|---|
| n1 | 第 1 話城鎮 | `welcome` 10355、`goodnight` 428 答否 |
| n1g | 第 1 話（`Flag2=3`） | `goodnight` 428 答否 |
| n2 / n2g | 第 2 話 | `morning` 5374、`goodnight` 12393 答否 |
| n3r | 第 3 話 | `request` 4204 答否 |
| n3peep | 第 3 話戰鬥 | `complete` 10365 偷看答否 |
| n13 | 第 13 話 | `departure` 6000 答否 |
| r2 / r4 / r9 / r15 | 第 2/4/9/15 話城鎮 | 各地點再訪（`*_search2`、`weapon2` 等） |
| g10G / g10V | 第 10 話戰鬥 | 給物品失敗 `no_thank_you` |

### A4. 對原版

每段從同一份存檔起跑，原版在 DOSBox 下由 `tools/origtrace/v21seg.py`（`--no-port` 時用已有的 port 追蹤）驅動，`diff.py --turn-norm` 比對。

| 段 | 原版走的標籤 | 劇情頁 原版／port | 結論 |
|---|---|---|---|
| n1 | `welcome → no → next` | 112 / 112 | 相同 |
| n1g | `goodnight →（否）night … goodnight → rest_in_peace` | 相同內容 | 相同；原版多繞一圈是驅動程式在預設鈕「否」上按 Enter |
| n2 | `morning → no → next` | 198 / 198 | 相同 |
| n2g | `goodnight →（否）night → … rest_in_peace` | 城鎮 3 段相同 | 相同 |
| n3r | `request → no → next` | 67 / 67 | 相同 |
| n3peep | `complete → sala_call → sala_attack → duel` | 25 / 25 | 相同 |
| n13 | `departure →（否）night … departure → yes` | 13 / 13 | 相同 |
| r2 | 全部 `*_search2` | 123 / 123 | 相同 |
| r4 | `weapon2`、`store2`、`harbor2`、`church2` | 頁文相同 | 相同 |
| r9 / r15 | `weapon2`、`store2` | 頁文相同 | 相同 |
| g10G / g10V | `john_grow` / `john_vain → no_thank_you → gohome` | 相同 | 相同，訊息文字見下 |

其餘差異都不在分支本身：金錢與角色數值（原版盲答商店框沒買東西）、城鎮點選順序、計時（驅動程式速度）、已知的單位配對假差（14 / 14#2）與頁面合併記錄差。

**修正**：給物品失敗的訊息 `0x45e5a8`「無法再持有%s」，原版填入的是**角色名**（`0x41425d`：`0x43e957(unit)`，與成功訊息「%s獲得%s」第一個參數同一函式），port 原本填物品名；已改成角色名（`src/fs2.c` `sys_give_item`）。

**不是差異**：原版追蹤裡每個 `SYS 8` 確認框開著時 BGM 編號讀成 0、關掉後回到原值。要回到原值原版必須再呼叫 PlayBGM（`0x41d206`）並傳入舊編號，而會這樣做的只有腳本 BGM 指令、音樂室取消、讀檔，當時都沒執行；判定為讀取工具在對話框期間讀到 0（該頁可能暫時換出）。

驅動程式修正（`run_orig.py`）：`ORIG_ANSWER_NO` 的「否」在讀到 `SYS 8` 但框還沒開時送出會遺失，現在要等腳本離開該框的範圍才算答過，框停在下一條 `IF_EQ` 時再補按；`ORIG_WIN_MSG=1` 讓戰後劇情中的訊息框（mode 7）按 Enter 繼續，而不是當成劇情結束。

一代：條件跳躍另一側都只是回到戰鬥（`END_24`），沒有要比的內容；EVENT07 兩條路進同一段 `after14a`。

### A5. 一代隱藏篇與 EVENT99 特別關卡

**隱藏篇（第 26 - 50 話）**：流傳的「隱藏關卡」密技（遊戲資料夾外的 `遊戲密技.txt`）是「看完第一個結局後存檔，再讀這個進度」。觸發條件查證如下：

- 第一個結局在 EVENT26 `begin`：工作人員名單之後 `VARS_CLEAR`（`a` = 0），最後 `SYS 47` = 存檔框（`0x41107c` -> `0x43c409(-1)`），存完顯示「遊戲結束」並關閉程式。這時存的進度是第 26 話、回合 0、9 名我方角色（存檔清單顯示第 26 話的名稱）。
- 讀檔 = 跑 EVENT26 `restart`：`VAR_CMP a 1; IF_LT_GOTO start` -> `start`（檔頭只有一個 `start`，pc 2464）：第 26 話「與友重逢」劇情（地圖 62），之後第 26 關戰鬥（地圖 2）。
- 實測：port 不用自動遊玩，從 EVENT26 `begin` 播完結局、在 `SYS 47` 的存檔框真的存一格，讀回後走 `start`；同一個存檔交給原版（DOSBox）讀，也走 `start` -> 地圖 62 -> 地圖 2。劇情 69 頁對 69 頁、文字相同，進戰鬥時我方 9 人的等級、HP、MP（補滿 HP、MP 一半）相同。
- **修正**：`start` 開頭的 `SYS 50`（單位 7 種族改成 15）在 `LOAD_MAP 62` 之前執行。原版的角色表不依附地圖；port 的 `unit_of` 在還沒有地圖時回傳空，於是讀檔後這一步沒作用，梨安在劇情與第 26 關都還是種族 13（立繪、能力不同）。改為直接查角色表（`src/game.c` SYS 50）。
- 不是差異：原版旁白頁 UI 顏色 65% 是 `FADE_OUT 8` 淡出途中的取樣（port 的一代淡出用整體亮度，不寫調色盤）；進戰鬥時地圖暗到 60% 是開場標題卡（port 用覆蓋層畫）；雜兵（id 10）能力值本來就是亂數。

**EVENT99 `begin`（特別關卡 902 / 912 / 916）在發行版無法進入**：exe 裡跑 99 號事件的只有 `0x403197` 的 `RunEvent(99, "GAMEOVER")`；`begin` 一律用目前話數（`[0x45cf8c]`），這個值只會被設成 0（`SYS 30`）、1（新遊戲）、讀檔的話數、或「目前 + 1」，不會是 99；選關對話框 124 從沒被開啟；登錄值 `main\ForcedStage`（`0x40e5ed`）只會重跑目前這話的 `begin`。`signboard` / `init` 兩個標籤 exe 裡沒有任何引用。port 同樣只能用測試參數 `--event 99` 進入，兩邊一致，不需要改。

## B. 環境差異

### B1. 字型

- 找不到任何中文字型時原本照常開遊戲、所有文字空白。現在另跳出提示框（英文，因為這時系統未必能顯示中文），說明要安裝的字型或 `farland.cfg` 的 `font=`。
- 備援字型加上：Windows 簡中／日文系統常見的 `msyh.ttc`、`simsun.ttc`、`meiryo.ttc`；Linux 的 Noto Sans CJK（`google-noto-cjk` 路徑）、文泉驛正黑、Droid Sans Fallback；macOS 的 Hiragino Sans GB、Arial Unicode。以微軟雅黑實測 Big5 台詞可正常顯示（字形是簡體字形，字本身正確）。

### B2. 縮放與 DPI

- `window_scale 2`（1280×960）在 1366×768 筆電或 150 % 縮放的 1080p 螢幕放不下，標題列或下緣在螢幕外。現在開窗與切換倍率時取「可用桌面（扣工作列）放得下的最大倍率」，並記錄一行說明。
- 程式未宣告 DPI 感知，高 DPI 下由 Windows 放大（略糊）；保持不變（宣告後 1 倍視窗在 4K 會很小，屬於另外的取捨）。

### B3. 螢幕更新率

`--vclock` 新增 `FARLAND_VCLOCK_HZ`（預設 60），用原版資料庫比對 30 / 60 / 144 Hz：

- 一代法術 35 的水波每幀只推進一步，30 Hz 時慢 1.25 s。改成依經過時間補足步數（`src/battle.c`），30 / 60 / 144 Hz 都落在原版範圍內，60 Hz 結果不變。
- 144 Hz：除兩項（−62、−60 ms，逐幀相位差，原版同樣受 vsync 約束）外全部在範圍內。30 Hz 修正後最大 +0.13 s。
- 劇情頁 60 vs 144 Hz 每頁差 ±34 ms 以內。

### B4. 沒有音效裝置／MIDI／CD

- 原本 `SDL_Init` 一起開音效子系統，沒有音效驅動時遊戲**無法啟動**。現在音效另外初始化，失敗時改用靜音混音器（照真實時鐘推進），所有等待語音／音效的長度不變。
- 沒有 MIDI 輸出裝置時 BGM 靜音但照樣計曲長（讀 `BGMnn.MID` 算長度），依曲長結束的流程不受影響。
- `SDL_AUDIODRIVER=none`：靜音執行、BGM 計時正常；`dummy`：仍會開 GS Wavetable 合成器。
- CD-DA 的偵測與退回（找不到可讀的 `.cue` → MIDI → 關閉，`docs/engine/system-ui.md` 2.3）未變。

### B5. 其他資料版本

`FS.EXE` 內的字串（訊息格式、名稱表）只有在確認是已發行版本（時間戳與 `.text` 大小都符合，FS1 `0x3ae552f6`/`0x49d80`、FS2 `0x3ae55a40`/`0x5a3c2`）才從 exe 讀；否則記錄一行並改用 port 內建的同一份文字。實測：把一代的 `FS.EXE` 放進二代資料夾，城鎮與對話正常。游標等資源不受影響。

### B6. 路徑

資料夾與存檔資料夾都放在含空白與中文的路徑（`測試 資料夾`、`存檔`）：讀資料、戰鬥、寫存檔、讀檔續玩都正常；不存在的存檔欄位只回報 `cannot load save slot`。

## C. 其他修正

- 二代結局（event17 `comp_sornvice`）之後原本回到第 17 話城鎮，可以重打最後一戰。原版 `SYS 20` 把章節設成 0，每幀檢查 `0x422926` 看到 0 就開讀檔框（取消即離開），也就是回到標題。port 的 `SYS 20` 現在設 `game_over`，下一個 END 回標題（`docs/engine/fs2.md` SYS 20 列）。
