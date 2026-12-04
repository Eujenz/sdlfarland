# 神奇傳說（Farland Saga）引擎重製版
<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=for-the-badge&logo=gnu&logoColor=white" alt="License: GPL-3.0-or-later"></a>
  <a href="https://github.com/Eujenz/sdlfarland/releases"><img src="https://img.shields.io/badge/release-v0.9.0%20pre--release-orange?style=for-the-badge&logo=github&logoColor=white" alt="Release: v0.9.0 pre-release"></a>
  <img src="https://img.shields.io/badge/language-C99-A8B9CC?style=for-the-badge&logo=c&logoColor=white" alt="Language: C99">
  <img src="https://img.shields.io/badge/library-SDL2%20(sdl2--compat%20on%20SDL3)-1d4f91?style=for-the-badge" alt="Library: SDL2 (sdl2-compat on SDL3)">
  <a href="docs/DEVELOPMENT.md"><img src="https://img.shields.io/badge/build-CMake%20%2B%20Ninja-064F8C?style=for-the-badge&logo=cmake&logoColor=white" alt="Build: CMake + Ninja"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2064--bit%20(tested)-0078D6?style=for-the-badge" alt="Platform: Windows 64-bit (tested)">
  <img src="https://img.shields.io/badge/Linux-%E6%9C%AA%E6%B8%AC%E8%A9%A6-lightgrey?style=for-the-badge&logo=linux&logoColor=white" alt="Linux: untested">
  <img src="https://img.shields.io/badge/macOS-%E6%9C%AA%E6%B8%AC%E8%A9%A6-lightgrey?style=for-the-badge&logo=apple&logoColor=white" alt="macOS: untested">
  <a href="docs/ROADMAP.md"><img src="https://img.shields.io/badge/tests-3632%20rules%20%C2%B7%2068%20regress%20%C2%B7%20478%20UI-brightgreen?style=for-the-badge" alt="Tests: 3632 rules, 68 regress, 478 UI"></a>
</p>

這是一套讓你在新版 Windows 上重玩《神奇傳說》（*Farland Saga*，TGL，2001）第 1 代和第 2 代的免費引擎。
它不附任何遊戲內容，你要用自己手上的原版遊戲檔案來玩。做法參考 [SDLPAL](https://github.com/sdlpal/sdlpal)。

**English summary:** a free, open-source engine (C99 + SDL2, in the spirit of SDLPAL) that lets you play *Farland Saga* 1 and 2 (TGL, 2001) on modern systems.
It contains **no game data**: you need your own copy of the original game. The engine is GPL-3.0-or-later. Windows is tested; Linux and macOS are untested.

-----

## 授權

引擎程式碼以 **GNU 通用公共授權條款第 3 版或更新版本（GPL-3.0-or-later）** 釋出，全文見 [LICENSE](LICENSE)。作者與致謝見 [AUTHORS.md](AUTHORS.md)。

本專案的做法參考 [SDLPAL](https://github.com/sdlpal/sdlpal)，在此致謝。文字顯示用的是你電腦裡的字型，專案不附任何字型。

本專案**不含**原版遊戲的任何程式或資料（圖片、音樂、語音、劇本等），這些不在本授權範圍內。
《神奇傳說》和相關素材的版權屬於 **TGL**。本專案與 TGL 沒有關係，也沒有得到他們的授權或背書。請自備合法取得的原版遊戲。

Engine code: GPL-3.0-or-later (see `LICENSE`). Original game data (Farland Saga 1 and 2, TGL) is not included, is not covered by this license, and players must supply their own legally owned copy.

-----

## 這是什麼

這個引擎直接讀原版的遊戲檔案，不用先解壓縮或轉檔，就能讓老遊戲在新版 Windows 上用視窗或全螢幕玩。
1 代和 2 代都能玩。劇情、戰鬥、敵人的行動、存檔格式，都照原版遊戲的做法重寫，也已經和原版逐項比對過（見下方「已驗證」）。

-----

## 取得遊戲資料

專案本身不含遊戲資料，你需要準備：

1. **原版遊戲的安裝資料夾**：也就是有 `FS.EXE` 和 `DATA` 資料夾的那一個（1、2 代的執行檔都叫 `FS.EXE`）。只有其中一代也可以。
2. （選用）**光碟映像**（`.CUE` / `.BIN`）：有的話可以聽到原版光碟裡的音樂；沒有的話會改播 MIDI 音樂。

-----

## 下載與建置

支援的平台：

  * **Windows 10/11（64 位元）**：已實際測試。
  * **Linux、macOS**：程式碼可以建置，但**還沒有實際測試**，不保證能用。

### Windows（直接下載發行包）

發行包裡有 `farland.exe` 和需要的 DLL，不用另外安裝任何東西。
解壓縮到任一資料夾就好（`farland.exe` 和 DLL 要放在一起），接著看下面的「執行遊戲」。

### Windows（自己建置：MSYS2 UCRT64 + CMake/Ninja）

```shell
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,SDL2_mixer,pkgconf}
cmake -S . -B build -G Ninja
cmake --build build
```

程式碼照 SDL2 的寫法寫，但 MSYS2 的 SDL2 套件其實是 SDL 官方的相容層 sdl2-compat：`SDL2.dll` 只負責轉接，啟動時會載入 `SDL3.dll`，實際工作由 SDL3 處理。所以執行時兩個 DLL 都要在，少了 `SDL3.dll` 會出現「Failed loading SDL3 library」。發行包已經附上兩者。

想自己打包發行包：`powershell -NoProfile -ExecutionPolicy Bypass -File win32\package.ps1`
（需要 `C:\msys64\ucrt64`，成品在 `dist\farland\` 和 `dist\farland-win64-<日期>.zip`）。

### GNU/Linux 與 macOS（未測試）

```shell
# Debian/Ubuntu
sudo apt install cmake ninja-build pkg-config libsdl2-dev libsdl2-ttf-dev libsdl2-mixer-dev
# macOS
brew install cmake ninja pkg-config sdl2 sdl2_ttf sdl2_mixer
cmake -S . -B build -G Ninja && cmake --build build
```

這些步驟是照建置設定推出來的，沒有在這兩個平台上試過。找遊戲檔案時不分大小寫，`DATA/EVENT01.DAT` 和 `data/event01.dat` 都可以。

-----

## 執行遊戲

要讓引擎找到你的遊戲資料，三種方式挑一種：

  * **自動找**：把遊戲資料夾放在 `farland.exe` 旁邊或上一層，資料夾取名 `FS`、`FS2`（或 `TGL\FS`、`TGL\FS2`），然後直接雙擊 `farland.exe`。`FS` 和 `FS2` 可以並排放：雙擊玩 1 代，`farland.exe --fs2` 玩 2 代。光碟映像（CUE/BIN）放在各自的遊戲資料夾裡，或兩代共用一個 `ISO` 資料夾（在遊戲資料夾裡、`ISO` 子資料夾或上一層都會找到），程式依檔名挑對的那一個：2 代挑名稱含 `FS2` 的（例如 `FS2_Music.CUE`），1 代挑不含 `FS2` 的（例如 `FS_Music.CUE`）。
  * **設定檔**：把 [farland.cfg.example](farland.cfg.example) 複製成 `farland.cfg`（和 `farland.exe` 放同一個資料夾），刪掉 `game_dir=` 前面的 `#`，後面填上遊戲資料夾的路徑。
  * **命令列**：`farland.exe "D:\Games\TGL\FS"`。直接指向遊戲資料夾就夠了，程式會看資料夾裡的遊戲資料自動判斷是 1 代還是 2 代（不必再加 `--fs2`；資料夾是 1 代時 `--fs2` 會被忽略）。沒指定資料夾時，`--fs2` 會去找 2 代的資料夾。要聽光碟音樂，加 `--cd "D:\...\FS_Music.CUE"`。命令列的設定比設定檔優先，所以設定檔裡存的是 1 代、這次加了 `--fs2`，就會改找 2 代的資料夾和光碟映像。

遊戲中按 **F11** 可以開選項畫面，調音量、音樂來源、視窗大小、全螢幕等，改完會自動存進 `farland.cfg`。

### 操作方式（和原版一樣）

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

2 代的城鎮畫面，右鍵選單和快捷鍵也一樣。要結束遊戲請按 F12 或 Alt+F4（和原版一樣，Esc 只用來關閉對話框）。

### 存檔

存檔和原版互通：存在遊戲資料夾裡原版放存檔的位置，原版存的檔這裡讀得到，這裡存的檔原版也讀得到。**建議先備份你原本的存檔資料夾。**

### 音樂

Windows 上，MIDI 音樂用系統內建的播放功能，所以音色會因你的電腦音源而不同。光碟音樂則由引擎自己播放。
自己建置時可以用 `-DFARLAND_AUDIO=auto|winmm|mixer|none` 選 MIDI 的播放方式（預設 `auto`：Windows 用 winmm，其他平台用 SDL2_mixer）。
光碟音樂（`--cd *.CUE`）直接讀 BIN 檔，和這個選項無關。

-----

## 設定

設定都寫在 `farland.cfg`（放在 `farland.exe` 同一個資料夾），完整說明見 [farland.cfg.example](farland.cfg.example)。常用的有：

  * `game_dir`、`game`、`cd_image`：遊戲資料夾、玩哪一代、光碟映像。
  * `music`：`cd`（光碟音樂）、`midi`、`off`。
  * `fullscreen`（1/0）、`window_scale`（視窗放大 1～4 倍）。
  * `keep_aspect`：1（預設）保持 4:3，視窗比例不同時留邊；0 拉伸填滿整個視窗。視窗模式下拖曳改變大小時，視窗會自動吸附回 4:3（最大化和全螢幕不受影響）。
  * `scale_filter`：放大方式。`sharp`（預設，先整數倍放大再平滑縮放，像素均勻不糊）、`nearest`（最近點，像素最銳利但可能不均勻）、`linear`（平滑，較模糊）。
  * `border`：4:3 畫面外側留邊的樣子。`blur`（預設，用畫面本身做暗化模糊的背景）、`black`（純黑）。
  * `master_volume` / `bgm_volume` / `voice_volume` / `sfx_volume`（0～100）。
  * `swap_mouse`：左右鍵對調。
  * `font`：遊戲內文字用的字型檔；留空就自動找系統的微軟正黑體或細明體。
  * **`ui_font`：存讀檔、角色一覽、商店這些 Windows 95 風格視窗用的字型。** 預設 `auto`，會用 Windows 內建的 **細明體（`C:\Windows\Fonts\mingliu.ttc` 的 PMingLiU）**，因為原版這些視窗就是這種字，畫面最像原版。電腦沒有細明體時，會改用遊戲字型。填 `off` 就一律用遊戲字型，也可以填其他 TTF/TTC 字型檔的路徑。

-----

## 已驗證

開發時，我們讓原版遊戲（在 DOSBox 裡執行）和這個引擎做同樣的事，再逐項比對結果，包括：1 代第 1～25 話的人物登場與位置、2 代城鎮畫面（像素完全一致）、
戰鬥的傷害／命中／經驗與升級、法術與道具、敵人開頭幾回合的移動、Game Over 流程、劇情特效與調色、片頭片尾與工作人員名單的時間。
自動檢查也都通過：1 代 50 話和 2 代 18 話都能一路打通，系統畫面的操作流程測試 478 項全過。
詳細結果見 `docs/ROADMAP.md` 與 `docs/verify/`。

## 已知差異與限制

  * **平台**：只在 Windows 10/11（64 位元）實測。macOS、Linux 可以建置，但沒有實際試過。
  * **2 代部分需要選目標的法術**：還沒和原版比對完（原版的自動操作碰不到它們）。其他法術和道具的數值都對得上。
  * **敵人的行動**：開頭幾回合和原版一格不差，之後因為亂數不同會慢慢分岔（原版的亂數沒辦法重現）。整體行為一樣，但不保證每一步都相同。
  * **語音重疊**：新語音會打斷正在播放的語音；原版會兩句疊在一起播，這裡刻意不照做。
  * **全畫面顯示（F4）**：和原版一樣可以切換。
  * 選項畫面和部分清單（例如背景音樂清單）是這個引擎自己的樣子，不是原版畫面。2 代的存檔和商店視窗，還沒有和原版逐像素比對。
  * 2 代片尾的部分畫面、法術 30 那 10 毫秒的震動等小細節，還沒做或沒驗證。
  * 還在請人實際玩過來確認的階段，遇到問題請回報，最好附上存檔和你做了什麼。

-----

## 開發與貢獻

  * **回報問題**：請到 [GitHub 倉庫](https://github.com/Eujenz/sdlfarland) 開 Issue，附上存檔和操作步驟，中文或英文都可以。
  * **貢獻程式**：歡迎送 Pull Request。程式碼的授權要能和 GPL-3.0-or-later 相容，請不要提交任何原版遊戲資料。
  * **建置、測試與開發筆記**：見 [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)。提交前可在 MSYS2 UCRT64 執行 `bash tools/check_all.sh`，它會建置並跑一輪不開視窗的檢查。
  * **目錄**：`src/` 引擎原始碼、`tests/` 單元測試、`tools/` 比對與分析工具、`docs/` 格式與驗證文件、`win32/` Windows 打包。
  * **`tools/` 是給開發者的驗證工具**：多數需要原版遊戲資料才能執行，部分還要求原版遊戲正在 DOSBox 中執行，才能逐項比對。一般玩家不需要使用這個目錄。
