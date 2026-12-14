# 神奇傳說（Farland Saga）引擎重製版

**繁體中文** | [English](README.en.md) | [日本語](README.ja.md)

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=flat&logo=gnu&logoColor=white" alt="License: GPL-3.0-or-later"></a>
  <a href="https://github.com/Eujenz/sdlfarland/releases"><img src="https://img.shields.io/github/v/release/Eujenz/sdlfarland?style=flat&logo=github&logoColor=white" alt="Latest release"></a>
  <img src="https://img.shields.io/badge/language-C99-A8B9CC?style=flat&logo=c&logoColor=white" alt="Language: C99">
  <img src="https://img.shields.io/badge/library-SDL2%20(sdl2--compat%20on%20SDL3)-1d4f91?style=flat" alt="Library: SDL2 (sdl2-compat on SDL3)">
  <a href="docs/DEVELOPMENT.md"><img src="https://img.shields.io/badge/build-CMake%20%2B%20Ninja-064F8C?style=flat&logo=cmake&logoColor=white" alt="Build: CMake + Ninja"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2064--bit%20(tested)-0078D6?style=flat" alt="Platform: Windows 64-bit (tested)">
  <img src="https://img.shields.io/badge/Linux%20%C2%B7%20macOS-%E5%8F%AF%E7%B7%A8%E8%AD%AF-blue?style=flat&logo=linux&logoColor=white" alt="Linux, macOS: builds (CI), not play-tested">
  <a href="docs/ROADMAP.md"><img src="https://img.shields.io/badge/tests-3632%20rules%20%C2%B7%2072%20regress%20%C2%B7%20531%20UI-brightgreen?style=flat" alt="Tests: 3632 rules, 72 regress, 531 UI"></a>
</p>

讓《神奇傳說》（*Farland Saga*，TGL，2001）1、2 代在新版 Windows 上重玩的免費引擎，做法參考 [SDLPAL](https://github.com/sdlpal/sdlpal)。
它直接讀原版遊戲檔案，不用轉檔；劇情、戰鬥、敵人行動、存檔格式都照原版重寫，並與原版逐項比對過。
**不附任何遊戲內容**，請用自己的原版遊戲（以繁體中文版開發與驗證，日文版未測試）。

## 授權

引擎程式碼採用 **GPL-3.0-or-later**（[LICENSE](LICENSE)），作者與致謝見 [AUTHORS.md](AUTHORS.md)。專案不附字型，文字用你電腦裡的字型顯示。
本專案**不含**原版遊戲的任何程式或資料（圖片、音樂、語音、劇本等），它們不在本授權範圍內。
《神奇傳說》版權屬 **TGL**；本專案與 TGL 無關，也未獲其授權或背書。請自備合法取得的原版遊戲。

## 需要準備

1. **原版遊戲的安裝資料夾**：有 `FS.EXE` 和 `DATA` 的那一個（兩代的執行檔都叫 `FS.EXE`），只有一代也可以。
2. （選用）**音樂光碟映像** `.CUE` / `.BIN`：聽原版光碟音樂用，沒有就播 MIDI。

## 下載與安裝

- **Windows 10/11 64 位元（已測試）**：到 [Releases](https://github.com/Eujenz/sdlfarland/releases) 下載壓縮檔，把裡面全部檔案放進原版遊戲資料夾（和 `FS.EXE` 同一層），雙擊 `farland.exe`。不用安裝其他東西。
- **自己建置**（MSYS2 UCRT64）：

  ```shell
  pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,SDL2_mixer,pkgconf}
  cmake -S . -B build -G Ninja && cmake --build build
  ```

- **更新紀錄**：各版改了什麼見 [CHANGELOG.md](CHANGELOG.md)。
- **Linux、macOS**：可以建置但**未測試**，步驟見 [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)。

## 執行

`farland.exe` 依所在的資料夾決定玩 1 代或 2 代。也可以：

- 把遊戲資料夾命名為 `FS`、`FS2`，放在 `farland.exe` 旁邊或上一層（`--fs2` 玩 2 代）；
- 在 `farland.cfg` 填 `game_dir=`（範例見 [farland.cfg.example](farland.cfg.example)）；
- 用命令列指定：`farland.exe "D:\Games\TGL\FS"`。

光碟映像放在遊戲資料夾或 `ISO` 子資料夾，檔名含 `FS2` 的給 2 代用，其餘給 1 代；也可以用 `--cd 檔案.CUE` 指定。
雙擊啟動時先出現和原版相同的環境設定（全畫面、音源、效果音），按「取消」結束。遊戲中按 **F11** 開選項，設定自動存進 `farland.cfg`。

**存檔與原版互通**，放在原版存檔的位置，雙方都能讀。**建議先備份原本的存檔資料夾。**

### 操作（同原版）

| 按鍵 | 功能 |
|---|---|
| 劇情中左／右鍵或任意鍵 | 下一頁（按住 Ctrl 快轉） |
| 戰鬥中左鍵 | 點我方角色後，點格子移動、點敵人攻擊 |
| 右鍵 | 選單（行動、魔法、道具、地圖、角色一覽等）；模式中為取消 |
| Shift + 拖曳 | 捲動地圖 |
| 方向鍵、Enter、Esc | 移動游標、決定、等同右鍵 |
| F1 / F5 | 讀檔 / 存檔 |
| F2 / F3 | 角色一覽 / 整體地圖 |
| F4 | 切換全螢幕 |
| F8 | 選下一個可行動的角色 |
| F10 | 回合結束 |
| F11 | 選項 |
| F12、Alt+F4 | 結束遊戲（Esc 只關對話框） |

### 本引擎額外功能（原版沒有，預設關閉）

在 F11 選項裡打開，或寫進 `farland.cfg`：

- 快速存讀檔（`quick_save=1`）：戰鬥我方回合與 2 代城鎮中，F6 存檔、F9 讀檔，存在 `SAVE/QUICK.DAT`。這個檔不會出現在存讀檔清單，原版也讀不到。
- 戰鬥經驗值 2 倍（`exp_double=1`）。
- 1 代主角名字改為「里昂」（`hero_leon=1`）：畫面上的「雷龍」都顯示成「里昂」，遊戲資料與存檔不變。

## 設定

常用的 `farland.cfg` 項目（完整說明見 [farland.cfg.example](farland.cfg.example)）：

- `music`：`cd`、`midi`、`off`。MIDI 用系統音源播放，音色因電腦而異。
- `fullscreen`、`window_scale`（1～4）、`keep_aspect`（保持 4:3）。
- `scale_filter`：`sharp`（預設）、`nearest`、`linear`；`border`：`blur`（預設）、`black`。
- `master_volume`、`bgm_volume`、`voice_volume`、`sfx_volume`（0～100）；`swap_mouse`：左右鍵對調。
- `font`、`ui_font`：遊戲文字與 Windows 95 風格視窗的字型，預設自動找系統的正黑體、細明體。
- 看不到文字（啟動時提示找不到中文字型）：安裝繁體中文字型（Windows 的「繁體中文補充字型」），或在 `font=` 指定一個含中文字的 TTF/TTC 檔。
- 電腦沒有音效裝置（或裝置無法開啟）時，遊戲照常執行，只是沒有聲音。

## 已驗證

讓原版（在 DOSBox 執行）和本引擎做同樣的事，逐項比對：登場人物與位置、2 代城鎮畫面（逐像素一致）、傷害／命中／經驗與升級、法術與道具、敵人開頭幾回合的移動、Game Over、劇情特效、對話文字的排版與位置（大小字混排、行距，與原版擷圖逐點量測）、整體地圖（F3）的單位位置與背景、片頭片尾與工作人員名單的時間與畫面。
自動測試：1 代 50 話、2 代 18 話都能打通，介面流程 531 項全過。詳見 [docs/ROADMAP.md](docs/ROADMAP.md) 與 `docs/verify/`。

## 已知差異

- 只在 Windows 10/11 實測。
- 2 代部分需選目標的法術尚未與原版比對完；其他法術與道具數值一致。
- 敵人行動前幾回合與原版相同，之後因亂數不同會分岔。
- 戰鬥中，角色一覽的「移動」（或在左側角色上連點兩下）把地圖移到該角色後，會直接選取並顯示移動範圍；原版只移動地圖。
- 角色一覽的裝備選單把「用○○販賣」排在最後一項，避免誤點；原版排在第二項。
- 新語音會打斷正在播的語音（原版會重疊，刻意不照做）。
- 名角與魔王的身份視窗（大視窗）裡，種族說明文字改成接合原本的硬換行、用滿頭像下方的寬度，最多顯示 3 行；原版約每 10 個字就換行、只顯示約 3 行，後面的字被截掉。刻意不照做，讓說明看得完整。
- 道具、裝備與特技的說明框（隊伍名冊各頁與商店）裡，說明文字改成接合原本的硬換行、用滿框寬再換行；「○○可以裝備。」與「攻擊力＋N點」仍各自一行。原版照資料裡寫死的換行顯示，每行約 10～18 個字，右邊常留空。刻意不照做，讓說明框填滿。
- 道具與裝備的說明框（隊伍名冊的「裝備」「道具」頁與商店）裡，文字與框線之間留出空隙（上方至少 3 px、左邊 4 px）；原版的字緊貼框線，上方只隔 1 px、左邊只隔 2 px。名冊頁的說明框因此比原版高 2 px。刻意不照做，字才不會貼著框。
- 說明文字裡的全形加號「＋」（例如「防禦力＋20點」）在 12、13 px 的細明體點陣字型裡畫得和「十」一模一樣，改成上下左右對稱、橫豎等長、中心對齊數字中線的加號；字寬與換行不變。14 px 以上、遊戲字型和其他所有字元都不受影響。刻意不照做，才分得出「＋」和「十」。
- 一般敵人的身份視窗（小視窗）裡，種族說明若硬換行後緊接著「。」「，」「、」，原版會讓下一行以標點開頭；這裡把標點移到上一行行尾，換行位置不變，且不會讓上一行超過框寬（超過時維持原樣）。刻意不照做，行首才不會是標點。
- 1 代隱藏篇（第 50 話）結尾的工作人員名單會顯示出來。原版因程式錯誤（圖層順序漏設，黑色底層蓋在文字上）只有黑畫面與音樂，刻意不照做。
- 存檔與讀檔清單的日期欄顯示完整的「12/ 2  1:08」（日期加時間）。原版把日期畫在該列第 0x160 位元組處（x 470），時間被捲軸切掉，只看得到「12/ 2」。刻意不照做，存檔時間才看得完整。
- 1 代流傳的密技中，「傳送道具」「道具無限」「金錢無限」靠的是原版的程式錯誤，在本引擎無效：讀檔視窗的「重新開始」不會清空道具；扣道具時誤用了加道具的上限檢查，數量 99（或持有數加上要扣的數量超過 99）時不會減少，賣出也照樣給錢。本引擎刻意不照做。「秘密寶箱」與「隱藏關卡」是正常的遊戲內容，照常可用。
  - 取捨：本專案照原版重現遊戲內容與規則，但不重現原版的程式錯誤（和上一條隱藏篇名單的處理相同）。這三個密技不是設計好的功能，要保留就得故意把扣道具、重新開始寫錯，而且這些錯誤在一般遊玩中也會出現（例如道具到 99 個用了不會減少）。想輕鬆一點的玩家，可以在 F11 選項開啟「戰鬥經驗值 2 倍」和快速存讀檔。
- F11 選項視窗照原版的樣式，但多了本引擎自己的項目，所以比原版大；部分清單是本引擎自己的樣子；2 代存讀檔視窗未逐像素比對（2 代商店已與原版逐像素比對）。

遇到問題請回報，最好附上存檔和操作步驟。

## 開發與貢獻

- **回報問題**：到 [GitHub](https://github.com/Eujenz/sdlfarland) 開 Issue，中文或英文都可以。
- **貢獻程式**：歡迎 Pull Request，授權須相容 GPL-3.0-or-later，**請勿提交任何原版遊戲資料**。
- **建置、測試、目錄說明**：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)。提交前在 MSYS2 UCRT64 執行 `bash tools/check_all.sh`。`tools/` 是開發者的比對工具，玩家不需要。
- **翻譯 README**：見 [docs/TRANSLATING.md](docs/TRANSLATING.md)。
