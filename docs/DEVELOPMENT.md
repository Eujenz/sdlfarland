# 神奇傳說（Farland Saga）引擎 — 開發與測試說明

給開發者與測試者的資料。玩家請看根目錄的 [README.md](../README.md)。

## 目前可玩內容

- 1 代：標題 → 讀取／重新開始；第 1～50 話劇情（含隱藏篇）、片頭片尾與工作人員名單
- 2 代：片頭、城鎮畫面（右鍵選單與快捷鍵）、第 0～17 話劇情與戰鬥、商店、結局與工作人員名單
- 劇情：對話框、頭像、名字、語音、BGM（MIDI 或原版 CD 音軌）、單位行走、鏡頭、淡入淡出、劇情動畫
- 戰鬥：我方/敵方回合、移動範圍、攻擊/魔法/道具、傷害與命中公式、狀態異常、經驗值升級、敵方 AI、勝敗判定、整體地圖（F3）
- 系統：商店、角色一覽／裝備、存讀檔（相容原版 SAVE 格式）、自動存檔、選項（F11）
- 額外功能（原版沒有，預設關閉）：快速存讀檔（F6／F9）、戰鬥經驗值 2 倍

## 建置（Windows / MSYS2 UCRT64）

```bash
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,SDL2_mixer,pkgconf}
cmake -S . -B build -G Ninja
cmake --build build
```

MSYS2 的 SDL2 套件是 SDL 官方相容層 sdl2-compat：`SDL2.dll` 只負責轉接，啟動時載入 `SDL3.dll` 做實際工作，所以執行時兩個 DLL 都要在（少了 `SDL3.dll` 會出現「Failed loading SDL3 library」）。發行包兩者都附。

### Linux / macOS

```bash
# Debian/Ubuntu
sudo apt install cmake ninja-build pkg-config libsdl2-dev libsdl2-ttf-dev libsdl2-mixer-dev
# macOS
brew install cmake ninja pkg-config sdl2 sdl2_ttf sdl2_mixer
cmake -S . -B build -G Ninja && cmake --build build
```

遊戲資料以不分大小寫的方式查檔（`DATA/EVENT01.DAT` 與 `data/event01.dat` 皆可）。

### 音樂後端（`-DFARLAND_AUDIO=...`）

- `auto`（預設）：Windows 用 winmm MCI，其他平台用 SDL2_mixer。
- `winmm`：僅 Windows，原生 MIDI。
- `mixer`：SDL2_mixer 播放 `MIDI/BGMxx_GS.MID`（Windows 上也可用，需 SDL2_mixer；MIDI 需 FluidSynth 音色庫或 Timidity 設定）。
- `none`：不播 MIDI。

CD 音軌（`--cd *.CUE`）由內建混音器直接讀 BIN，與後端無關。缺少音訊檔或音訊裝置時只記錄訊息，不會中斷遊戲。

版本與作者標記：
- 版本號取自 `git describe`（`cmake/version.cmake`，每次建置更新；不在 git 裡建置時用 `CMakeLists.txt` 的 `project(VERSION)`）。發佈新版時，打標籤前把 `project(VERSION)` 改成新版號。
- `farland.exe --version` 印出版本、版權、授權與原始碼網址；同一行也寫在每次執行的記錄開頭。
- Windows 版的檔案內容（「內容」→「詳細資料」）有同樣的資訊（`win32/farland.rc.in`）。
- `src/`、`tests/` 的每個 C 檔開頭必須有 SPDX 授權行與 `Copyright (C) 2026 Eujenz` 版權行，`tools/lint_repo.py` 會檢查。

## 執行

```text
farland.exe <原版安裝資料夾，例如 TGL/FS> [--cd FS_Music.CUE] [--fs2]
```

設定檔 `farland.cfg`（與執行檔同資料夾）可指定 `game_dir`、`cd_image`、音量、全螢幕等；未指定時自動偵測。

### 操作（原始表格）

| 場合 | 按鍵 |
|---|---|
| 劇情 | 任意鍵/滑鼠：下一頁；按住 Ctrl：快轉 |
| 戰鬥 | 左鍵點我方角色＝移動/攻擊模式，再點格子移動、點敵人攻擊、點自己腳下＝指定方向；右鍵＝選單（行動/魔法/道具/角色一覽…），模式中右鍵＝取消；方向鍵移動游標、Enter 決定、Esc＝右鍵；F8/Tab 下一個角色、F10 回合結束、F3 整體地圖、F2 角色一覽（細節見 docs/engine/system-ui.md 第 10 節） |
| 系統 | F1 讀取、F5 儲存、F2 角色一覽、F11 選項、F4 全螢幕、F12 結束 |

### 測試用參數

```text
--event N [--label begin]   直接播放某話劇情
--play                      劇情→戰鬥→結束劇情→下一話 連續進行
--autoplay --autobattle     自動翻頁、自動代打（測試用）
--load N                    讀取存檔槽
--stage N                   地圖瀏覽器
--shots DIR MS --max-ms MS  定時截圖、時間上限
--decode-all 1|2            解碼全部劇情檔（驗證）
--trace FILE                狀態追蹤（JSONL，與 tools/origtrace 讀原版記憶體的格式相同，見 docs/testing/state-trace.md）
--turbo (或 FARLAND_TURBO=1) 加速測試：固定步進虛擬時鐘
--nodraw (別名 --headless-fast)  soak 專用：不建視窗/渲染器、不繪圖、不 present（遊戲狀態與 trace 完全相同）
--ro-data                   資料目錄唯讀：SAVE 內容複製到每次執行專屬的暫存目錄（FARLAND_SAVE_DIR），所有存/讀檔都在那裡
--max-battles N             打完 N 場戰鬥後結束（smoke 用）
--prof                      結束時印出主迴圈各階段的實際耗時（update / draw / present / audio）
```

#### 自動購物規則（僅 `--autoplay` / `--autobattle`，`src/autoplay_shop.c`）

測試用的玩家像一般玩家一樣買裝備；沒有這兩個參數時行為完全不變。

- 每次劇情遇到商店（op 0x31；FS1 的商店、FS2 城鎮的武器店）：對每位隊員，從該店清單挑「該角色可裝備、ATK＋DEF 比目前裝備更高」的最佳武器／防具（看 ITEM 表），買得起就買並直接裝備（舊裝備放進行囊）。第一輪每人只花「（金錢－預備金）÷想買的人數」，第二輪再用剩下的錢；預備金 100 留給回復道具，沒有武器的角色不留預備金。
- FS2 自動城鎮路線：新的劇情階段（Flag[0] 改變）或金錢比上次購物多 400 以上時，先走「武器店」再去劇情地點。
- FS2 `--event N` 直接開局不經過城鎮，所以戰鬥開始時（`--autobattle`）依當時階段的 `show_weapon` 清單先購物一次。
- 清單裡沒有的裝備不會買：例如 冰劍（item 16）武器店從不販賣（只在寶箱／掉落），所以 FS2 第 3 話第二場（惠魯單獨對 3 敵）靠等級取勝：我方只剩 1 位可行動而敵人≥3 時，目標等級加 +3（敵 2）／+6（敵≥3）（玩家本來就會先練等）。

#### 不開視窗跑測試

自動測試一律加環境變數 `SDL_VIDEODRIVER=offscreen`：不建立視窗（避免螢幕閃爍），戰鬥、`--turbo`、`--shots` 截圖照常運作。

#### Turbo 加速模式（僅測試用）

`--turbo` 讓長時間 soak（一話 FS2 約 30 分鐘）以數倍到十倍速跑完，且不改變遊戲行為：

- `src/clock.c/h`：虛擬時鐘。CMake 以 `-include clock.h` 對所有遊戲原始碼強制引入並 `#define SDL_GetTicks farland_ticks`，呼叫處不需修改。一般模式下 `farland_ticks()` 即真實 `SDL_GetTicks()`；turbo 時主迴圈每圈固定前進 16 ms（接近 60 Hz 的每幀 dt）。`--max-ms`、`--shots` 計的是虛擬時間。
- 不使用 vsync，每 16 圈才實際 present 一次（`video_present`）；遊戲邏輯與繪圖運算照常每圈執行。
- 音訊：turbo 不開裝置（`audio_init_offline`），`audio_update()` 依虛擬時間推進語音/音效/CD 混音位置，因此「語音是否仍在播放」的等待與真實時間等長；MIDI 以靜音模擬，解析 SMF 取得實際曲長，依虛擬時鐘結束或循環（`audio_bgm_playing`）。
- 亂數：RNG 以固定種子起算（與一般模式相同），戰鬥/劇情序列可重現。
- 已知差異：真實時間下每幀 dt 隨機器負載與 vsync（約 16.7 ms）浮動，turbo 固定 16 ms，因此 `--max-ms` 截止點的 pc 可能與即時跑略有不同；事件、戰鬥勝敗順序一致。

#### 一鍵回歸：`tools/regress.py`

```bash
python tools/regress.py --smoke     # 每個起始事件（FS1 1–50、FS2 0–17）打到第一場戰鬥：約 15–20 秒
python tools/regress.py --full      # 完整 soak（FS1 每話 30 分鐘、FS2 60 分鐘虛擬時間）：約 15–35 秒
python tools/regress.py --verify-nodraw [--vfull] --events fs1:1,fs2:0   # 同一事件「繪圖」與「--nodraw」各跑一次，逐幀比對 --trace 與勝敗序列
```

每個起始事件一個 `farland.exe` 行程：`--turbo --nodraw --ro-data --autoplay --autobattle`，直接讀 `extracted/TGL/FS|FS2`（唯讀，不再每次複製 195/292 MB），用滿所有 CPU 核心（`--jobs N` 可改）。
輸出勝／敗／僵局／當機表（每場戰鬥的 W/L＋回合數）、並與 `out/regress/last.json` 上一次的同一層級結果比對（上一份留在 `prev.json`）；跑前跑後會對資料目錄做 size+mtime 指紋比對，有任何變動即失敗。
實測（16 核，2026-12-02）：舊流程（O0、繪圖、每次複製資料、5 並行）全部 68 個起始事件 3983 秒（66 分）；`--full` 18.6 秒（約 210 倍）、`--smoke` 5.2 秒（約 770 倍）。兩者 68 個事件的勝敗序列與每場回合數逐一相同。
`--legacy-copy --exe <舊建置>` 重現舊流程（每次完整複製資料、有繪圖）用來量基準。建議用 Release 建置（`-DCMAKE_BUILD_TYPE=Release`）；O0 與 O2 輸出逐位元相同，nodraw 下 O0 只慢約 25%。

`--nodraw` 的等價性：繪圖階段只留下會改變狀態的部分——`palfx_tick`、`field_draw` 裡的天氣/高亮相位更新（雷閃會設調色盤）、劇情動畫由 `game_update` 推進；其餘（`map_draw`、sprite、UI、`present`）全部略過。`--verify-nodraw` 比對的是每一幀的 trace（單位、座標、調色盤序號/雜湊、血量、對話…），不是只比勝敗。

## 提交前檢查

```bash
bash tools/check_all.sh      # 建置、lint、單元測試、短回歸；需要原版遊戲資料
python tools/lint_repo.py    # 只檢查 repo 本身，不需要遊戲資料
```

GitHub Actions 只在發行標籤、PR 與手動觸發時執行：Linux、macOS 編譯並跑不需遊戲資料的測試，另跑 lint。

## 發佈新版

1. 跑完 `tools/check_all.sh`、`tools/regress.py --full`、`tools/uiflow/run_all.py`、`tools/origfarm/compare.py`、`tools/dlcap/dlregress.py`。
2. 更新 `CHANGELOG.md` 與 `CMakeLists.txt` 的 `project(VERSION)`，提交後打標籤 `vX.Y.Z`。
3. `powershell -File win32/package.ps1`：輸出 `dist/farland/` 與 `dist/farland-win64-<日期>.zip`（只含引擎與所需 DLL，不含遊戲資料）。
4. 壓縮檔改名為 `farland-win64-vX.Y.Z.zip`，附到 GitHub Release。

## 目錄結構

| 目錄 | 內容 |
|---|---|
| `src/` | 引擎：`res` 資源與 SZDD、`video`、`map` FM2 地圖、`apd` 動畫、`field` 場景與單位、`script`／`game` 劇情、`battle`／`rules`／`ai` 戰鬥、`ui`／`options` 系統畫面、`scenes`／`credits` 劇情動畫、`save`、`audio`、`text`、`fs2` 2 代專用 |
| `tests/` | 單元測試；`golden/` 是從原版錄下的比對基準（不含遊戲文字） |
| `tools/` | 測試與分析工具，見 [../tools/README.md](../tools/README.md) |
| `win32/`、`cmake/` | Windows 資源與打包腳本、版本號產生 |
| `docs/` | 文件，索引見 [README.md](README.md) |
