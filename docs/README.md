# 文件索引

玩家請看根目錄的 [README.md](../README.md)。這裡是給開發者的文件。

## 先看這些

- [DEVELOPMENT.md](DEVELOPMENT.md)：建置、執行參數、測試、發佈、目錄結構。
- [known-differences.md](known-differences.md)：與原版的已知差異（[English](known-differences.en.md)、[日本語](known-differences.ja.md)）。
- [TRANSLATING.md](TRANSLATING.md)：README 多語系版本的翻譯與同步指引。
- [agent-map.md](agent-map.md)：子系統、原始碼、文件與驗證工具的對照表，附原版位址出處（AI 代理探索前先讀）。
- [../tools/README.md](../tools/README.md)：`tools/` 各工具的用途。

## 引擎與原版逆向（engine/）

- [engine/engine-exe.md](engine/engine-exe.md)：從 `FS.EXE` 還原的引擎結構（TGL 2001）。
- [engine/battle.md](engine/battle.md)：FS1 戰鬥系統（從 `FS.EXE` 還原）。
- [engine/battle-fx.md](engine/battle-fx.md)：FS1 戰鬥特效與彈出文字的資料調查。
- [engine/audio.md](engine/audio.md)：音樂、音效、腳步聲的稽核（原版執行檔每個放音點、動畫腳本裡的 `(n)` 音效事件、MIDI 兩檔流程、與移植版對照）。
- [engine/system-ui.md](engine/system-ui.md)：`FS.EXE` 的系統 UI：標題畫面、選單列、對話框、商店、片尾。
- [engine/script-semantics.md](engine/script-semantics.md)：事件腳本的執行語意（`EVENTnn.DAT`）。
- [engine/scenes.md](engine/scenes.md)：劇情圖片序列（腳本 op `0x34` STAFF_ROLL）。
- [engine/fs2.md](engine/fs2.md)：FS2 執行期：SYS 表、FS2 指令與城鎮樞紐。
- [engine/defeat-occupancy.md](engine/defeat-occupancy.md)：陣亡單位的狀態、佔位與移除（FS1 與 FS2 比較）。
- [engine/data-tables.md](engine/data-tables.md)：1、2 代對照表（角色編號、異常狀態、技能、道具裝備、種族），由 `tools/data_tables.py` 產生。

## 資料格式（formats/）

- [formats/assets.md](formats/assets.md)：FS 與 FS2 的資產清單。
- [formats/tables.md](formats/tables.md)：FS 與 FS2 的記錄式資料表。
- [formats/map.md](formats/map.md)：FM2 地圖格式（`MAP\STAGExx.MAP`）。
- [formats/map-palette.md](formats/map-palette.md)：地圖調色盤模型（FS1 與 FS2）。
- [formats/stage.md](formats/stage.md)：`STAGEnnn.DAT` 單位配置格式。
- [formats/event.md](formats/event.md)：`EVENT*.DAT` 事件腳本格式。
- [formats/apd.md](formats/apd.md)：APD 動畫格式（`SPRITE\*.APD`）。
- [formats/save.md](formats/save.md)：存檔格式（FS1 版 `FS.EXE`）。

## 測試與原版比對（testing/）

- [testing/ui-flows.md](testing/ui-flows.md)：UI 流程測試套件（`tools/uiflow`）與逐幀不變量。
- [testing/state-trace.md](testing/state-trace.md)：以狀態追蹤比對原版與移植版的方法（`tools/origtrace`、`farland --trace`）。
- [testing/display-list.md](testing/display-list.md)：以繪製清單（精靈、文字、頭像、音效、BGM、淡入淡出）比對原版與移植版的試行（`tools/dlcap`、`farland --dl`）。
- [testing/manual-kit.md](testing/manual-kit.md)：手動驗證工具包（滑鼠專用場景，原版與移植版並排）。
- [testing/manual-checklist-next.md](testing/manual-checklist-next.md)：下一版驗證清單（只剩 7 項需要人眼確認）。
- [testing/verify-environment.md](testing/verify-environment.md)：原版對照工具需要的私有檔案、DOSBox 環境與確認方式。
- [testing/captures.md](testing/captures.md)：原版擷取畫面清單（依畫面分類、缺漏、重複與垃圾檔），擷取前先看並執行 `tools/capture_index.py`。
- [testing/occlusion.md](testing/occlusion.md)：單位被樹冠等高物件遮擋的繪製順序，EVENT06 分身只剩頭的 bug（SYS 16/17 不應改 tile 記錄）與全圖掃描。
- [testing/vclock.md](testing/vclock.md)：虛擬時鐘驗證模式（`--vclock`）：移植版對原版資料庫整張 V28 / V29 表 0.9 秒（舊流程約 34 分鐘），視窗與即時 9 次比對、FXTRACE 一致。
- [testing/origfarm.md](testing/origfarm.md)：原版量測農場（`tools/origfarm`）：存檔快照取代開機、並行實例、客體時間量測、宣告式工作檔、原版參考資料庫與免模擬器比對；各槓桿實測加速倍率與限制。

## 開發紀錄（archive/）

路線圖、測試報告與 V1–V37 比對紀錄已封存，索引見 [archive/README.md](archive/README.md)。
