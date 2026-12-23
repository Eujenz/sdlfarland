# 驗證工具的執行環境

這份說明列出「原版對照工具」（`tools/origtrace`、`tools/origfarm`、`tools/dlcap`）需要哪些檔案、放在哪裡、怎麼確認環境正常。
一般建置與 `tools/check_all.sh` 不需要原版模擬器，見 `DEVELOPMENT.md`。1.0 之後 `tools/` 凍結：只有閘門本身壞掉或誤報才修改。

## 1. 平台

- 只支援 Windows：原版在隱藏桌面（CreateDesktop）上的 DOSBox 執行，按鍵以 PostMessage 送入，記憶體以 ReadProcessMemory 讀取。真正的鍵盤與滑鼠不會被動到。
- Python 3.12；`origtrace` 只用標準函式庫與 ctypes，`pixdiff.py`、`dlcap` 等另需 numpy、Pillow。
- 移植版用 `build3/farland.exe`（閘門使用的建置目錄），建置方式見 `DEVELOPMENT.md`。

## 2. 私有檔案（不在 repo 內，各自準備）

路徑相對於「資料根目錄」，也就是 checkout 的上一層（`tools/fsroot.py` 會自己找）。

| 檔案 | 用途 | 注意 |
|---|---|---|
| `gamedata/FS/`、`gamedata/FS2/` | 解壓後的原版資料；`FS.EXE` 也是逆向與量測的輸入 | 唯讀。用前確認 `FS.EXE` 開頭是 `MZ`（曾被工具覆寫過一次） |
| `extracted/TGL/FS`、`FS2` | 原版 SZDD 壓縮檔，移植版可直接讀 | 唯讀 |
| `Win95 on DOSBox/DOSBox/DOSBox-Daum.exe` | 原版模擬器 | 唯讀；`origfarm` 會在 `out/origfarm/` 另做一份可存快照的修補版 |
| `Win95 on DOSBox/DOSBox/c.img` | 裝好 1、2 代的 Win95 硬碟映像 | 唯讀；每個實例都複製一份新的使用 |
| `Win95 on DOSBox/DOSBox/ISO/*.cue` | 音樂 CD 映像 | 唯讀 |
| `private/verify/` | 原版截圖、比對用存檔、狀態軌跡 | 含原版美術與文字，不公開（已列入 `.gitignore`） |

`c.img` 若被標記為「未正常關機」（直接關掉 DOSBox 視窗就會這樣），每次全新開機都會停在「Press any key to run ScanDisk」，測試工具送出的按鍵會遺失。2026-12-10 發生過一次，2026-12-12 由擁有者同意後修好：把 FAT16 兩份 FAT 的第 2 個項目由 `7FFF` 改回 `FFFF`（檔案位移 `0x8002`、`0x21002`，其他位元組不變），之後開機約 20 秒進桌面，62 秒的等待即可。擁有者自己開原版玩完後，先在 Win95 裡關機再關視窗，就不會再發生。偶爾會停在 `While initializing device IOS: Windows protection error`：清除標記後仍會偶發，重開即可。`tools/dlcap/dlbattle.py` 的 `boot(150)` 是當時的權宜做法，多等不影響結果。

## 3. 確認環境

```bash
head -c2 ../gamedata/FS2/FS.EXE            # 應印出 MZ
python tools/capture_index.py              # 列出已有的原版擷取；擷取前先看 docs/testing/captures.md
python tools/origfarm/compare.py tools/origfarm/jobs_v28v29.json   # 不開模擬器：移植版對原版參考資料庫（out/origdb/）
```

要重新量測原版時才需要開模擬器：做法與限制見 `state-trace.md` 第 1 節（實例規則）與 `verify/origfarm.md` 第 1 節（快照、並行實例）。最多同時 4 個實例；每次開機到進入遊戲約 90 秒，快照還原則不需要開機。

## 4. 不要做的事

- 不要寫入任何唯讀來源（上表）；工具的輸出一律在 `out/` 底下。
- 不要用滑鼠注入：原版收不到，改用鍵盤（`state-trace.md` 第 11 節）。
- 不要為了玩家察覺不到的差異重新量測原版（`AGENTS.md` 的停止規則）。
