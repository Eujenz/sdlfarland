# 神奇傳說（Farland Saga）引擎重製版

**English summary:** an open-source engine reimplementation (C99 + SDL2, sdlpal-style) of *Farland Saga* 1 and 2 (TGL, 2001) for Windows.
It contains **no game data**: you must own the original game and point the engine at its install folder. See the sections below
(in Traditional Chinese) for setup, controls and known limitations. Developer and test notes are in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

---

## 這是什麼

這是《神奇傳說》(Farland Saga) 第 1 代與第 2 代的遊戲引擎重製：用 C99 與 SDL2 重寫，直接讀取原版的遊戲檔案（SZDD 壓縮檔不必先解開），
讓原版遊戲能在新版 Windows 上以視窗或全螢幕執行。劇情、戰鬥公式、敵方 AI、存檔格式都照原版執行檔逆向後實作，並與執行中的原版逐項比對過（見下方「已驗證」）。

**本專案只有引擎，不含任何遊戲資料。** 《神奇傳說》版權屬 TGL 所有；你必須自備合法取得的原版遊戲。

## 你需要準備

1. **原版遊戲的安裝資料夾**：1 代是含 `FS.EXE` 與 `DATA` 資料夾的那個資料夾，2 代是含 `FS2.EXE` 的資料夾。1 代、2 代可只備其一。
2. （選用）**光碟映像**（`.CUE` / `.BIN`）：有的話可播放原版 CD 音軌音樂；沒有就改用 MIDI 音樂。

## 安裝與啟動

1. 解壓縮本發行包到任一資料夾（`farland.exe` 與 DLL 要放在一起）。
2. 讓引擎找到遊戲資料，三種方式擇一：
   - **自動偵測**：把遊戲資料夾放在 `farland.exe` 旁邊或其上一層，資料夾名稱為 `FS`、`FS2`（或 `TGL\FS`、`TGL\FS2`）即可，直接雙擊 `farland.exe`。光碟映像若放在遊戲資料夾內、`ISO` 子資料夾或上一層也會自動找到。
   - **設定檔**：把 `farland.cfg.example` 複製成 `farland.cfg`（與 `farland.exe` 同資料夾），拿掉 `game_dir=` 前面的 `#`，填入遊戲資料夾路徑。
   - **命令列**：`farland.exe "D:\Games\TGL\FS"`；玩 2 代就指向含 `FS2.EXE` 的資料夾（或加 `--fs2`）；要用 CD 音樂加 `--cd "D:\...\FS_Music.CUE"`。命令列參數優先於設定檔。
3. 遊戲中按 **F11** 可開選項畫面（音量、音樂來源、視窗倍率、全螢幕等），設定會寫回 `farland.cfg`。

## 操作方式（與原版相同）

| 場合 | 操作 |
|---|---|
| 劇情 | 滑鼠左/右鍵或任意鍵：下一頁；按住 Ctrl：快轉 |
| 戰鬥 | 左鍵點我方角色進入移動／攻擊模式，再點格子移動、點敵人攻擊；**右鍵彈出選單**（行動、魔法、道具、地圖、角色一覽…），模式中右鍵＝取消；方向鍵移動游標、Enter 決定、Esc＝右鍵 |
| 地圖捲動 | 按住 **Shift** 並拖曳滑鼠移動地圖 |
| F1 | 讀取存檔 |
| F2 | 角色一覽 |
| F3 | 整體地圖 |
| F4 | 全畫面顯示（切換全螢幕／視窗） |
| F5 | 儲存 |
| F8 | 選擇下一個可行動的角色（選單出現在滑鼠處） |
| F10 | 回合結束（會先確認） |
| F11 | 選項 |
| F12 | 結束遊戲 |

2 代城鎮畫面的右鍵選單與快捷鍵同上。劇情中按 Esc 也可離開。

## 常用設定（`farland.cfg`）

完整說明見 `farland.cfg.example`。常用的有：

- `game_dir`、`game`、`cd_image`：遊戲資料夾、哪一代、光碟映像。
- `music`：`cd`（CD 音軌）、`midi`、`off`。
- `fullscreen`（1/0）、`window_scale`（視窗放大 1～4 倍）。
- `master_volume` / `bgm_volume` / `voice_volume` / `sfx_volume`（0～100）。
- `swap_mouse`：左右鍵對調。
- `font`：遊戲內文字用的字型檔；空白＝自動找系統的微軟正黑體或細明體。
- **`ui_font`：系統視窗（存讀檔、角色一覽、商店等 Windows 95 風格對話框）的字型。** 預設 `auto`＝使用 Windows 內建的 **細明體（`C:\Windows\Fonts\mingliu.ttc` 的 PMingLiU）**，因為原版這些視窗用它的內嵌點陣字，用這個字型畫面與原版最接近。若系統沒有細明體會自動改用遊戲字型；`off`＝一律用遊戲字型；也可填其他 TTF/TTC 檔路徑。

引擎**不附帶任何字型**，文字使用你電腦上的系統字型（Windows 內建字型即可）。

## 存檔

存檔格式與原版 `SAVE` 檔相容：寫在遊戲資料夾裡原版的存檔位置，原版存的檔可以讀，引擎存的檔原版也能讀。**建議先備份你的原版存檔資料夾。**

## 已驗證

開發過程中，原版遊戲（在 DOSBox 內執行）與本引擎逐項比對，包括：1 代第 1～25 話的人物登場與位置、2 代城鎮畫面（像素一致）、
戰鬥傷害／命中／經驗與升級、法術與道具、敵方 AI 起始回合的移動、Game Over 流程、劇情特效與調色盤、片頭片尾與工作人員名單時間。
另有自動測試：1 代 50 話與 2 代 18 話全部可打通（68 個起始事件迴歸 68/68 通過）、系統畫面操作流程測試 177 項通過。
詳細結果見 `docs/ROADMAP.md` 與 `docs/verify/`。

## 已知差異與限制

- **平台**：只在 Windows 10/11（64 位元）實測。macOS、Linux 的程式碼可建置，但沒有實機驗證。
- **音樂**：Windows 用系統 MIDI（winmm）與內建 CD 混音器；MIDI 音色取決於你的系統音源。
- **2 代部分有目標選擇的法術**，與原版的逐項比對未完成（原版自動驅動不到它們）；其餘法術與道具數值已吻合。
- **敵方 AI**：起始數回合的移動與原版逐格一致，之後因亂數序列不同而分歧（原版亂數無法重現），整體行為相同但不保證逐步一致。
- **全畫面顯示（F4）**：照原版維持可切換。
- 選項畫面、部分清單（BGM 清單等）是本引擎自有外觀，不是原版畫面；2 代的存檔／商店對話框尚未與原版逐像素比對。
- 2 代片尾部分畫面、法術 30 的 10 ms 震動等微小細節未做或未驗證。
- 尚在人工實玩驗證階段，遇到問題請回報（附上存檔與操作）。

## 授權與資料

引擎程式碼以 **GNU GPL v3 或更新版本（GPL-3.0-or-later）** 授權，全文見 `LICENSE`；發行包內的說明見 `LICENSE-NOTE.txt`。
**原版遊戲資料（《神奇傳說》1 代與 2 代的圖片、音樂、劇本等）不包含在本倉庫或發行包中，也不受本授權涵蓋**；《神奇傳說》與相關素材版權屬 TGL，遊玩者必須自備合法取得的原版檔案。

Engine code: GPL-3.0-or-later (see `LICENSE`). Original game data (Farland Saga 1 and 2, TGL) is not included, is not covered by this license, and players must supply their own legally owned copy.

## 開發者

建置方式、測試參數、自動回歸、無視窗測試等，請看 [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)。
