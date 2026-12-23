# 開發紀錄（封存）

開發期間的路線圖、測試報告與逐回合的原版比對紀錄。內容停在寫下的當時，不再更新；現況以 [上一層的文件](../README.md) 為準。
報告提到的一次性腳本（`tools/origtrace/v*.py` 等）已從目前的原始碼移除，需要時從 tag `v1.1.1` 取得。

報告會引用 `private/verify/` 的檔案：原版畫面截圖、比對用存檔、含遊戲對白的狀態紀錄。它們含有原版遊戲的美術或文字，所以不放進公開的 repo，只留在開發者本機。
報告的數字與結論不靠這些檔案也能看懂；要重現比對，請用自己的原版遊戲照各報告的步驟重做。

## 路線圖與測試報告

- [ROADMAP.md](ROADMAP.md)：移植路線圖與待辦的驗證項目。
- [manual-remaining.md](manual-remaining.md)：手動清單中哪些已自動化、哪些仍需人工確認。
- [campaign-report.md](campaign-report.md)：FS1 事件 1–50 的 `--campaign` 報告。
- [soak-report.md](soak-report.md)：事件 soak 測試報告。
- [fs2-soak-report.md](fs2-soak-report.md)：FS2 事件 0–17 的 soak 測試報告。
- [fs2-verify-report.md](fs2-verify-report.md)：FS2 事件 0–17 的驗證 soak（2026-11-30 重跑）。

## 原版比對紀錄（V1–V37 與稽核）

- [verify/v1-fs1-01-25.md](verify/v1-fs1-01-25.md)：V1，FS1 事件 1–25，原版與移植版比對。
- [verify/v1-fs1-26-50.md](verify/v1-fs1-26-50.md)：V1，FS1 事件 26–50，原版與移植版比對。
- [verify/v1-fs2.md](verify/v1-fs2.md)：V1，FS2 事件 0–17，狀態追蹤比對。
- [verify/v2-scripted-defeats.md](verify/v2-scripted-defeats.md)：V2，腳本式戰敗與無法獲勝的戰鬥。
- [verify/v3-v5-battle.md](verify/v3-v5-battle.md)：V3 / V4 / V5，戰鬥行動、敵方 AI 與數值。
- [verify/v6-v11.md](verify/v6-v11.md)：V6–V11，腳本效果、系統畫面、FS2 城鎮、劇情與音效時機。
- [verify/v12-owner-slot2.md](verify/v12-owner-slot2.md)：V12，FS1 第 2 格存檔的 8 項差異。
- [verify/v13-fs2-targeted-spells.md](verify/v13-fs2-targeted-spells.md)：V13，FS2 指定目標法術。
- [verify/v14-staffroll-seethrough.md](verify/v14-staffroll-seethrough.md)：V14，FS2 工作人員名單場景與透視選項。
- [verify/v15-self-spells-items.md](verify/v15-self-spells-items.md)：V15，自身範圍法術與戰鬥道具。
- [verify/v16-levitate-shadow.md](verify/v16-levitate-shadow.md)：V16，FS2 浮空與陰影。
- [verify/v17-credits-voice.md](verify/v17-credits-voice.md)：V17，工作人員名單與聲音、音樂等待。
- [verify/v18-fs1-anim-equip.md](verify/v18-fs1-anim-equip.md)：V18，FS1 跳躍步驟、法術 29 / 35 調色盤特效、裝備當道具使用。
- [verify/v19-effect-windows.md](verify/v19-effect-windows.md)：V19，法術與道具的效果視窗。
- [verify/v20-fs1-26-50.md](verify/v20-fs1-26-50.md)：V20，FS1 事件 26–50（隱藏章節）。
- [verify/v21-fs2-story.md](verify/v21-fs2-story.md)：V21，FS2 全篇劇情。
- [verify/v22-mouse-ui.md](verify/v22-mouse-ui.md)：V22，滑鼠專用 UI。
- [verify/v23-audio-shadow-odds.md](verify/v23-audio-shadow-odds.md)：V23，WAVE 循環、陰影，以及命中、失誤與致命機率。
- [verify/v24-effect-gaps.md](verify/v24-effect-gaps.md)：V24，關閉 V19 效果視窗的缺口。
- [verify/v25-ui-audio-leftovers.md](verify/v25-ui-audio-leftovers.md)：V25，V22 與 V23 的遺留項目。
- [verify/v26-fs1-victory-flows.md](verify/v26-fs1-victory-flows.md)：V26，FS1 真正勝利流程、事件 50 的 boss 鉤子與 GAMEOVER 路徑。
- [verify/v27-finish.md](verify/v27-finish.md)：V27，收尾：音效遺留項、經驗值音效與尚未實測的原版比對項目。
- [verify/v28-original-measurements.md](verify/v28-original-measurements.md)：V28，實際重跑原版：效果長度（8 次錄製的散佈）、DOSBox 影音擷取（AVI 含音效）、撿寶規則、效果逐幀比對。
- [verify/v29-original-measurements.md](verify/v29-original-measurements.md)：V29，2 代商店（新遊戲 + 改 `begin` 標籤的路徑）逐像素比對、2 代 77 逐幀與長度、效果長度再量測、1 代法術 9 調色盤、經驗值條音訊；撿寶仍未驗證。
- [verify/v30-original-measurements.md](verify/v30-original-measurements.md)：V30，2 代撿寶即時驗證（距離 0、訊息、等鍵、背包 / 隨身格、滿載）、法術 74（缺 BMP，無效果無聲音）與 75、效果長度殘差（1 代 c4 / c89、道具、2 代 s72 / s73 / s75）、1 代商店不變暗。
- [verify/v31-original-measurements.md](verify/v31-original-measurements.md)：V31，用量測農場重量原版：1 代法術 9 閃光與衰減（客體時鐘 + 調色盤輪詢 + AVI 逐幀，已修）、2 代 s73 施法姿勢 / 效果分段（與移植版一致；V30 的 1.93 s 是 AVI 擾動與音訊延遲的假象）；`avi` 會擾動客體時間。
- [verify/v32-restart-and-farm-speed.md](verify/v32-restart-and-farm-speed.md)：V32：2 代呼吸法術 71 - 76 的音效重播（靜態讀 `0x4276fd` + 客體內呼叫計數：三個效果項都重播、第二三次在播放中倒回，移植版已一致）；量測農場提速（第二層快照、固定週期、nosound / 快轉重測、並行數再掃）：整張表 243 s -> 80 - 106 s，沒有達到 100 倍及其下限。
- [verify/v33-db-reconcile-and-effect-windows.md](verify/v33-db-reconcile-and-effect-windows.md)：V33：參考資料庫對帳（視窗隨 `cycles=max` 的主機負載變，4 worker 比 1 worker 長 0 - 60 ms，沒有單一真值；資料庫改為兩種負載合併，每步 15 次）；2 代 78 / 53、1 代 35 / 38 / 9 與道具的結構性原因與修正，`jobs_v28v29.json` 17 步與 V31 / V32 新增步驟全部 within。
- [verify/v34-window-start.md](verify/v34-window-start.md)：V34：參考資料庫的視窗起點是「波形緩衝設定」（提問關閉後 184 - 219 ms，道具 64 - 79 ms），不是移植版量的 STAGE 2：度量不一致、偏移分類而非固定（V33 B6 關閉）；用客體毫秒量出原版的姿勢停頓（所有有姿勢的法術 143 / 120 ms）、效果時鐘（每法術 397 - 2850 ms）、波形結束到釋放，移植版改為 BUFSET 起算並換掉補償常數，全部步驟 within。
- [verify/v35-per-phase-and-coverage.md](verify/v35-per-phase-and-coverage.md)：V35：V34 未完成項逐階段（FS1 重播函式探針：原版 capture 起點會混入波形自身的重複，c4 實為 12 次重啟、c47 / 2 代 c19 / c83 只有一次、s77 沒有波形）；每個有效果的法術與道具（兩代共 153 項，量到 143、全部 within，不可量 10 項與原因）、FS1 有目標法術新佈局 `t1`；快轉再試的排除表（c63 沒有波形也氣球 240 倍）。
- [verify/v36-branches-and-environment.md](verify/v36-branches-and-environment.md)：V36：二代所有「否」答案、城鎮再訪、第 10 話給物品失敗都和原版從同一存檔比對（結局後回標題、給物品失敗訊息改填角色名）；一代隱藏篇（結局後存檔再讀檔進第 26 話）對原版（SYS 50 在讀檔後沒作用，已修）；EVENT99 特別關卡在發行版無法進入；環境差異：沒有音效裝置、MIDI、中文字型、小螢幕、30 / 144 Hz、其他版本 exe、中文路徑。
- [verify/v37-batch-display-list.md](verify/v37-batch-display-list.md)：V37：一代 47 個戰鬥步驟的繪圖紀錄批次比對（原版每步 0.86 s、移植版 0.4 s）；修正狀態文字跳字、施法者在法術結束時站回、數字期間單位暫停、凍結姿勢、一代第 3 類施法動作不退回；狀態命中只能統計比對的原因。
- [verify/coverage-audit-2026-12-10.md](verify/coverage-audit-2026-12-10.md)：驗證覆蓋稽核：三層驗證（狀態、畫面、輸入）實際檢查什麼、哪些繪圖路徑沒有檢查（G1-G8），以及原版本身可疑之處。
- [verify/skills-2026-12-14.md](verify/skills-2026-12-14.md)：兩代技能逐招查核（範圍、目標、傷害與效果、動作、畫面、音效）。
- [verify/coverage-gaps-2026-12-10.md](verify/coverage-gaps-2026-12-10.md)：G8 / G5 / G3 補洞：繪圖煙霧檢查、字形稽核（含易混字對照表）、UI 原子幾何（對原版截圖）、修掉的子選單箭頭、留給擁有者決定的差異與缺少的截圖。
- [verify/fs2-losses.md](verify/fs2-losses.md)：FS2 自動戰鬥在第 3 輪後的敗北紀錄與逐項判定。
