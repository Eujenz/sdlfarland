# 文件索引

本目錄收錄神奇傳說（Farland Saga）移植專案的設計筆記、資料格式、手動驗證清單、測試報告與驗證紀錄。
玩家與建置說明請見根目錄的 [README.md](../README.md)。

## 開發與路線

- [agent-map.md](agent-map.md)：給代理人的地圖（子系統對應原始碼與文件、驗證工具與指令、原版證據取得方式、原版位址出處、擁有者規則）；探索前先讀。
- [DEVELOPMENT.md](DEVELOPMENT.md)：給開發者與測試者的說明。
- [ROADMAP.md](ROADMAP.md)：移植路線圖與待辦的驗證項目。
- [ui-flows.md](ui-flows.md)：UI 流程測試套件（`tools/uiflow`）與逐幀不變量。
- [state-trace.md](state-trace.md)：以狀態追蹤比對原版與移植版的方法（`tools/origtrace`、`farland --trace`）。
- [display-list.md](display-list.md)：以繪製清單（精靈、文字、頭像、音效、BGM、淡入淡出）比對原版與移植版的試行（`tools/dlcap`、`farland --dl`）。

## 設計與原版逆向

- [engine-exe.md](engine-exe.md)：從 `FS.EXE` 還原的引擎結構（TGL 2001）。
- [battle.md](battle.md)：FS1 戰鬥系統（從 `FS.EXE` 還原，里程碑 3 實作依據）。
- [battle-fx.md](battle-fx.md)：FS1 戰鬥特效與彈出文字的資料調查。
- [audio.md](audio.md)：音樂、音效、腳步聲的稽核（原版執行檔每個放音點、動畫腳本裡的 `(n)` 音效事件、MIDI 兩檔流程、與移植版對照）。
- [system-ui.md](system-ui.md)：`FS.EXE` 的系統 UI：標題畫面、選單列、對話框、商店、片尾。
- [script-semantics.md](script-semantics.md)：事件腳本的執行語意（`EVENTnn.DAT`）。
- [scenes.md](scenes.md)：劇情圖片序列（腳本 op `0x34` STAFF_ROLL）。
- [fs2.md](fs2.md)：FS2 執行期：SYS 表、FS2 指令與城鎮樞紐。
- [defeat-occupancy.md](defeat-occupancy.md)：陣亡單位的狀態、佔位與移除（FS1 與 FS2 比較）。

## 資料格式（formats/）

- [formats/assets.md](formats/assets.md)：FS 與 FS2 的資產清單。
- [formats/tables.md](formats/tables.md)：FS 與 FS2 的記錄式資料表。
- [TRANSLATING.md](TRANSLATING.md)：README 多語系版本的翻譯與同步指引。
- [data-tables.md](data-tables.md)：1、2 代對照表（角色編號、異常狀態、技能、道具裝備、種族），由 `tools/data_tables.py` 產生。
- [formats/map.md](formats/map.md)：FM2 地圖格式（`MAP\STAGExx.MAP`）。
- [formats/map-palette.md](formats/map-palette.md)：地圖調色盤模型（FS1 與 FS2）。
- [formats/stage.md](formats/stage.md)：`STAGEnnn.DAT` 單位配置格式。
- [formats/event.md](formats/event.md)：`EVENT*.DAT` 事件腳本格式。
- [formats/apd.md](formats/apd.md)：APD 動畫格式（`SPRITE\*.APD`）。
- [formats/save.md](formats/save.md)：存檔格式（FS1 版 `FS.EXE`）。

## 手動驗證

- [manual-kit.md](manual-kit.md)：手動驗證工具包（滑鼠專用場景，原版與移植版並排）。
- [manual-checklist-next.md](manual-checklist-next.md)：下一版驗證清單（只剩 7 項需要人眼確認）。
- [verify-environment.md](verify-environment.md)：原版對照工具需要的私有檔案、DOSBox 環境與確認方式。
- [backlog.md](backlog.md)：玩家察覺不到、因此不修的已知差異（一行一項）。
- [manual-remaining.md](manual-remaining.md)：手動清單中哪些已自動化、哪些仍需人工確認。

## 測試報告

- [campaign-report.md](campaign-report.md)：FS1 事件 1–50 的 `--campaign` 報告。
- [soak-report.md](soak-report.md)：事件 soak 測試報告。
- [fs2-soak-report.md](fs2-soak-report.md)：FS2 事件 0–17 的 soak 測試報告。
- [fs2-verify-report.md](fs2-verify-report.md)：FS2 事件 0–17 的驗證 soak（2026-11-30 重跑）。

## 驗證紀錄（verify/）

逐項比對紀錄與證據說明見 [verify/README.md](verify/README.md)。V1–V37 各回合報告已封存到 `archive/verify/`：除非任務指名，否則不必讀。

- [verify/captures.md](verify/captures.md)：原版擷取畫面清單（依畫面分類、缺漏、重複與垃圾檔），擷取前先看並執行 `tools/capture_index.py`。
- [archive/verify/v1-fs1-01-25.md](archive/verify/v1-fs1-01-25.md)：V1，FS1 事件 1–25，原版與移植版比對。
- [archive/verify/v1-fs1-26-50.md](archive/verify/v1-fs1-26-50.md)：V1，FS1 事件 26–50，原版與移植版比對。
- [archive/verify/v1-fs2.md](archive/verify/v1-fs2.md)：V1，FS2 事件 0–17，狀態追蹤比對。
- [archive/verify/v2-scripted-defeats.md](archive/verify/v2-scripted-defeats.md)：V2，腳本式戰敗與無法獲勝的戰鬥。
- [archive/verify/v3-v5-battle.md](archive/verify/v3-v5-battle.md)：V3 / V4 / V5，戰鬥行動、敵方 AI 與數值。
- [archive/verify/v6-v11.md](archive/verify/v6-v11.md)：V6–V11，腳本效果、系統畫面、FS2 城鎮、劇情與音效時機。
- [verify/occlusion.md](verify/occlusion.md)：單位被樹冠等高物件遮擋的繪製順序，EVENT06 分身只剩頭的 bug（SYS 16/17 不應改 tile 記錄）與全圖掃描。
- [archive/verify/v12-owner-slot2.md](archive/verify/v12-owner-slot2.md)：V12，FS1 第 2 格存檔的 8 項差異。
- [archive/verify/v13-fs2-targeted-spells.md](archive/verify/v13-fs2-targeted-spells.md)：V13，FS2 指定目標法術。
- [archive/verify/v14-staffroll-seethrough.md](archive/verify/v14-staffroll-seethrough.md)：V14，FS2 工作人員名單場景與透視選項。
- [archive/verify/v15-self-spells-items.md](archive/verify/v15-self-spells-items.md)：V15，自身範圍法術與戰鬥道具。
- [archive/verify/v16-levitate-shadow.md](archive/verify/v16-levitate-shadow.md)：V16，FS2 浮空與陰影。
- [archive/verify/v17-credits-voice.md](archive/verify/v17-credits-voice.md)：V17，工作人員名單與聲音、音樂等待。
- [archive/verify/v18-fs1-anim-equip.md](archive/verify/v18-fs1-anim-equip.md)：V18，FS1 跳躍步驟、法術 29 / 35 調色盤特效、裝備當道具使用。
- [archive/verify/v19-effect-windows.md](archive/verify/v19-effect-windows.md)：V19，法術與道具的效果視窗。
- [archive/verify/v20-fs1-26-50.md](archive/verify/v20-fs1-26-50.md)：V20，FS1 事件 26–50（隱藏章節）。
- [archive/verify/v21-fs2-story.md](archive/verify/v21-fs2-story.md)：V21，FS2 全篇劇情。
- [archive/verify/v22-mouse-ui.md](archive/verify/v22-mouse-ui.md)：V22，滑鼠專用 UI。
- [archive/verify/v23-audio-shadow-odds.md](archive/verify/v23-audio-shadow-odds.md)：V23，WAVE 循環、陰影，以及命中、失誤與致命機率。
- [archive/verify/v24-effect-gaps.md](archive/verify/v24-effect-gaps.md)：V24，關閉 V19 效果視窗的缺口。
- [archive/verify/v25-ui-audio-leftovers.md](archive/verify/v25-ui-audio-leftovers.md)：V25，V22 與 V23 的遺留項目。
- [archive/verify/v26-fs1-victory-flows.md](archive/verify/v26-fs1-victory-flows.md)：V26，FS1 真正勝利流程、事件 50 的 boss 鉤子與 GAMEOVER 路徑。
- [archive/verify/v27-finish.md](archive/verify/v27-finish.md)：V27，收尾：音效遺留項、經驗值音效與尚未實測的原版比對項目。
- [archive/verify/v28-original-measurements.md](archive/verify/v28-original-measurements.md)：V28，實際重跑原版：效果長度（8 次錄製的散佈）、DOSBox 影音擷取（AVI 含音效）、撿寶規則、效果逐幀比對。
- [archive/verify/v29-original-measurements.md](archive/verify/v29-original-measurements.md)：V29，2 代商店（新遊戲 + 改 `begin` 標籤的路徑）逐像素比對、2 代 77 逐幀與長度、效果長度再量測、1 代法術 9 調色盤、經驗值條音訊；撿寶仍未驗證。
- [archive/verify/v30-original-measurements.md](archive/verify/v30-original-measurements.md)：V30，2 代撿寶即時驗證（距離 0、訊息、等鍵、背包 / 隨身格、滿載）、法術 74（缺 BMP，無效果無聲音）與 75、效果長度殘差（1 代 c4 / c89、道具、2 代 s72 / s73 / s75）、1 代商店不變暗。
- [archive/verify/v31-original-measurements.md](archive/verify/v31-original-measurements.md)：V31，用量測農場重量原版：1 代法術 9 閃光與衰減（客體時鐘 + 調色盤輪詢 + AVI 逐幀，已修）、2 代 s73 施法姿勢 / 效果分段（與移植版一致；V30 的 1.93 s 是 AVI 擾動與音訊延遲的假象）；`avi` 會擾動客體時間。
- [archive/verify/v32-restart-and-farm-speed.md](archive/verify/v32-restart-and-farm-speed.md)：V32：2 代呼吸法術 71 - 76 的音效重播（靜態讀 `0x4276fd` + 客體內呼叫計數：三個效果項都重播、第二三次在播放中倒回，移植版已一致）；量測農場提速（第二層快照、固定週期、nosound / 快轉重測、並行數再掃）：整張表 243 s -> 80 - 106 s，沒有達到 100 倍及其下限。
- [verify/vclock.md](verify/vclock.md)：虛擬時鐘驗證模式（`--vclock`）：移植版對原版資料庫整張 V28 / V29 表 0.9 秒（舊流程約 34 分鐘），視窗與即時 9 次比對、FXTRACE 一致。
- [archive/verify/v33-db-reconcile-and-effect-windows.md](archive/verify/v33-db-reconcile-and-effect-windows.md)：V33：參考資料庫對帳（視窗隨 `cycles=max` 的主機負載變，4 worker 比 1 worker 長 0 - 60 ms，沒有單一真值；資料庫改為兩種負載合併，每步 15 次）；2 代 78 / 53、1 代 35 / 38 / 9 與道具的結構性原因與修正，`jobs_v28v29.json` 17 步與 V31 / V32 新增步驟全部 within。
- [archive/verify/v34-window-start.md](archive/verify/v34-window-start.md)：V34：參考資料庫的視窗起點是「波形緩衝設定」（提問關閉後 184 - 219 ms，道具 64 - 79 ms），不是移植版量的 STAGE 2：度量不一致、偏移分類而非固定（V33 B6 關閉）；用客體毫秒量出原版的姿勢停頓（所有有姿勢的法術 143 / 120 ms）、效果時鐘（每法術 397 - 2850 ms）、波形結束到釋放，移植版改為 BUFSET 起算並換掉補償常數，全部步驟 within。
- [archive/verify/v35-per-phase-and-coverage.md](archive/verify/v35-per-phase-and-coverage.md)：V35：V34 未完成項逐階段（FS1 重播函式探針：原版 capture 起點會混入波形自身的重複，c4 實為 12 次重啟、c47 / 2 代 c19 / c83 只有一次、s77 沒有波形）；每個有效果的法術與道具（兩代共 153 項，量到 143、全部 within，不可量 10 項與原因）、FS1 有目標法術新佈局 `t1`；快轉再試的排除表（c63 沒有波形也氣球 240 倍）。
- [archive/verify/v36-branches-and-environment.md](archive/verify/v36-branches-and-environment.md)：V36：二代所有「否」答案、城鎮再訪、第 10 話給物品失敗都和原版從同一存檔比對（結局後回標題、給物品失敗訊息改填角色名）；一代隱藏篇（結局後存檔再讀檔進第 26 話）對原版（SYS 50 在讀檔後沒作用，已修）；EVENT99 特別關卡在發行版無法進入；環境差異：沒有音效裝置、MIDI、中文字型、小螢幕、30 / 144 Hz、其他版本 exe、中文路徑。
- [archive/verify/v37-batch-display-list.md](archive/verify/v37-batch-display-list.md)：V37：一代 47 個戰鬥步驟的繪圖紀錄批次比對（原版每步 0.86 s、移植版 0.4 s）；修正狀態文字跳字、施法者在法術結束時站回、數字期間單位暫停、凍結姿勢、一代第 3 類施法動作不退回；狀態命中只能統計比對的原因。
- [verify/coverage-audit-2026-12-10.md](verify/coverage-audit-2026-12-10.md)：驗證覆蓋稽核：三層驗證（狀態、畫面、輸入）實際檢查什麼、哪些繪圖路徑沒有檢查（G1-G8），以及原版本身可疑之處。
- [verify/skills-2026-12-14.md](verify/skills-2026-12-14.md)：兩代技能逐招查核（範圍、目標、傷害與效果、動作、畫面、音效）。
- [verify/coverage-gaps-2026-12-10.md](verify/coverage-gaps-2026-12-10.md)：G8 / G5 / G3 補洞：繪圖煙霧檢查、字形稽核（含易混字對照表）、UI 原子幾何（對原版截圖）、修掉的子選單箭頭、留給擁有者決定的差異與缺少的截圖。
- [verify/origfarm.md](verify/origfarm.md)：原版量測農場（`tools/origfarm`）：存檔快照取代開機、並行實例、客體時間量測、宣告式工作檔、原版參考資料庫與免模擬器比對；各槓桿實測加速倍率與限制。
- [verify/fs2-losses.md](verify/fs2-losses.md)：FS2 自動戰鬥在第 3 輪後的敗北紀錄與逐項判定。
