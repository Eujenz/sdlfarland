# Farland Saga engine reimplementation

開源重製《神奇傳說》(Farland Saga, TGL 2001) 1、2 代的遊戲引擎，做法參照 [sdlpal](https://github.com/sdlpal/sdlpal)：
本專案只包含引擎程式碼，**不含任何遊戲資料**；玩家需自備原版遊戲檔案（原版 SZDD 壓縮檔可直接讀取）。

- 語言：C99 + SDL2（SDL2_ttf 繪製中文）
- 平台：Windows（MSYS2 UCRT64）；程式碼保持可攜，Linux/macOS 建置待驗證

## 目前可玩內容（1 代）

- 標題 → 讀取／重新開始；第 1～50 話劇情（含隱藏篇）可逐章播放
- 劇情：對話框、頭像、名字、語音、BGM（MIDI 或原版 CD 音軌）、單位行走、鏡頭、淡入淡出、劇情動畫（開場字幕、過場、結局、工作人員名單）
- 戰鬥：我方/敵方回合、移動範圍、攻擊/魔法/道具、傷害與命中公式、狀態異常、經驗值升級、敵方 AI（逐段轉寫自原版）、戰鬥劇情鉤子、勝敗判定
- 系統：商店、角色一覽／裝備、存讀檔（相容原版 SAVE 格式）、自動存檔、選項（F11）

## 建置（Windows / MSYS2 UCRT64）

```
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,pkgconf}
cmake -S . -B build -G Ninja
cmake --build build
```

發佈版：`powershell -File tools/package.ps1`（輸出到 `dist/farland/`，含所需 DLL）。

## 執行

```
farland.exe <原版安裝資料夾，例如 TGL/FS> [--cd FS_Music.CUE] [--fs2]
```

設定檔 `farland.cfg`（與執行檔同資料夾）可指定 `game_dir`、`cd_image`、音量、全螢幕等；未指定時自動偵測。

### 操作

| 場合 | 按鍵 |
|---|---|
| 劇情 | 任意鍵/滑鼠：下一頁；按住 Ctrl：快轉 |
| 戰鬥 | 方向鍵/滑鼠移動游標，Enter/Z 決定，Esc/X/右鍵 取消，Tab/F8 下一個角色，E/F10 回合結束 |
| 系統 | F1 讀取、F5 儲存、F2 角色一覽、F11 選項、F4 全螢幕、F12 結束 |

### 測試用參數

```
--event N [--label begin]   直接播放某話劇情
--play                      劇情→戰鬥→結束劇情→下一話 連續進行
--autoplay --autobattle     自動翻頁、自動代打（測試用）
--load N                    讀取存檔槽
--stage N                   地圖瀏覽器
--shots DIR MS --max-ms MS  定時截圖、時間上限
--decode-all 1|2            解碼全部劇情檔（驗證）
```

## 結構

- `src/` 引擎（`res` 資源/SZDD、`video`、`map` FM2、`apd` 動畫、`field` 場景與單位、`script`/`game` 劇情直譯、`battle`/`rules`/`ai` 戰鬥、`ui`/`options` 系統畫面、`scenes`/`credits` 劇情動畫、`save`、`audio`、`text`、`fs2`）
- `docs/` 原版格式與執行檔逆向文件（`formats/`、`engine-exe.md`、`script-semantics.md`、`battle.md`、`system-ui.md`、`scenes.md`、`fs2.md`）
- `tools/` 分析與測試工具（Python）、`tests/` 各模組獨立測試
