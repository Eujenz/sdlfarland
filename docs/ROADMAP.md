# 移植路線圖

目標：仿 sdlpal，用 C99 + SDL2 重寫《神奇傳說》1、2 代引擎；玩家自備原版資料（原版 SZDD 壓縮檔可直接讀）。

## 目前狀態（2026-12-02）

| 部分 | 狀態 |
|---|---|
| 資源格式（SZDD、BMP、WAV、MIDI、FM2、APD、EVENT、STAGE、資料表） | 完成 |
| 1 代劇情、戰鬥、系統（商店、角色一覽、存讀檔、標題、選項） | 完成；50 話全數驗證（`campaign-report.md`） |
| 1 代戰鬥特效 | 完成；法術 29 變色、35 波紋照原版；法術 30 的 10 ms 震動不可見，未做 |
| 2 代劇情、城鎮、存讀檔與商店對話框、職員名單、右鍵選單與快捷鍵 | 完成；18 話全數驗證（`fs2-verify-report.md`） |
| 2 代劇本 SYS 子指令 | 完成；調色盤依原版索引範圍漸變 |
| 音樂 | Windows：winmm（MIDI、CD）；其他平台：SDL2_mixer |
| 打包 | `win32/package.ps1` → `dist/farland/` 與 `dist/farland-win64-<日期>.zip`（Windows，只含引擎與必要 DLL，不含遊戲資料）；解壓後在不含 MSYS2 的 PATH 下實測可啟動 FS1／FS2 |
| 自動回歸 | `tools/regress.py --full`：1 代 50 話＋2 代 18 話共 68 個起始事件 68/68 通過，約 30 秒（原 66 分鐘）；系統畫面流程測試（`tools/uiflow`）177 通過／0 失敗 |
| 原版交叉驗證 | V1–V12 已執行（結果見下表與 `docs/verify/`）；擁有者回報的 2 代存檔欄位 2 錯誤已修（`docs/verify/v12-owner-slot2.md`）；剩餘差異列於下方「剩餘工作」 |
| 測試工具 | 規則測試（3555 項）、`--autoplay --autobattle`、`--turbo` 加速（固定 16 ms 步進，結果與即時一致） |
| 程式碼規模 | 追蹤的文字檔 42,964 行（原 60,767）：src 25,315、tools 10,734、tests 791、docs 5,925 |

## 里程碑

- **M0 骨架**（完成）— SDL2 視窗、640×480 8-bit 畫面、SZDD 載入。
- **M1 地圖瀏覽器**（完成）— FM2 繪製、STAGE 單位、APD 動畫。
- **M2 劇情播放**（完成）— 事件直譯器、Big5 文字、語音、BGM。
- **M3 戰鬥**（完成）— 移動、攻擊/魔法、公式、AI、勝敗條件。
- **M4 系統**（完成）— 選單、道具、裝備、商店、存讀檔、標題、片頭片尾。
- **M5 完整度**（進行中）— 隱藏篇（26–50 話，完成）、2 代支援（完成）、設定檔、全螢幕（完成）、Linux/macOS（程式已可攜，未實機驗證）。
- **M6 發行**（進行中）— Windows 發行包與玩家說明（README、LICENSE-NOTE、farland.cfg.example）已完成；跨平台 CI 與實機遊玩回饋修正待做。

## 剩餘工作

1. **擁有者人工驗證**：`manual_verify/驗證清單_最終.md`（7 項，只剩外觀與手感），原版與重構版並排比對；回報的差異再修正。
2. **Linux/macOS 與 CI（依擁有者指示留到最後）**：CI 設定暫放 `tools/ci/build.yml.disabled`；程式碼已可攜但沒有實機建置驗證，SDL2_mixer 是否真的出聲未實聽。
3. **公開前**：改寫整個 git 歷史（作者 email、已移出的原版截圖與存檔、舊本機路徑），之後才把 repo 設為公開。
4. 未比對：浮空狀態對移動的影響；地圖捲動到一半時影子棋盤格的對齊（奇數視角）；WAVE 循環音效尚未實機聽過。
5. 已完成：法術與道具效果長度對原版（`docs/verify/v19-effect-windows.md`）。86 個原版量測值高於 0.7 s 下限的步驟中，74 個在 0.2 s 內、80 個在 0.4 s 內。FS2 19 的順序、範圍法術逐目標、FS1 35 與 FS2 道具過短皆已修。剩餘小差距（v19 第 4 節，均已記錄）：
   - FS1 c61 +4.0 s（可能依 DOSBox 環境而異）
   - FS1 c89 −1.8 s、FS2 c83 −3.5 s（僅怪物用的法術）
   - FS2 c53 −1.1 s（多階段處理器，部分實作）
   - FS2 s77 −1.7 s、c78 −0.4 s（自有序列，未寫成腳本）
   - FS2 s40／s71／s76／c39／c26 −0.4 至 −0.65 s，原因未明
   - FS1 c19／c31／c38／c47 淡出尾段 −0.2 至 −0.33 s
6. 已知且不處理：法術 30 的 10 ms 震動不可見；2 代第 33 號名單星星位置（原版亂數種子未知）；自動戰鬥（測試工具）不購物，少數戰鬥打不贏屬測試工具弱點，原版可贏（`docs/verify/v2-scripted-defeats.md`、`fs2-losses.md`）。

## 原版交叉驗證清單（2026-12-01 起）

原版可在隱藏桌面的 DOSBox 執行、以鍵盤操作，並直接讀取其記憶體中的遊戲狀態（`docs/system-ui.md` 第 11 節；狀態軌跡工具 `tools/origtrace` 建置中）。以下項目至今只依 FS.EXE 逆向或擁有者截圖實作，尚未與執行中的原版比對：

| # | 項目 | 方法 | 狀態 |
|---|---|---|---|
| V1 | 1、2 代每一幕：人物登場、位置、方向、動畫、頭像、BGM | 狀態軌跡比對 | 1 代第 1–25 話已比對：`docs/verify/v1-fs1-01-25.md`（2 代、第 26 話起未做） |
| V2 | 劇情殺推測：2 代第 3 話單人戰、第 16 話劇情戰（輸了是否照常接劇情） | 原版載入該戰、讓它輸、記錄後續 | 完成（`docs/verify/v2-scripted-defeats.md`）：輸了一律是 Game Over 後回標題，沒有接續劇情；2 代第 2 話 `beat01/02 -> gameover` 是 Game Over 前的過場，已補上 FS2 的 beat/after/assist 鉤子；第 3 話單人戰原版可贏（買 1800 金幣的劍），自動戰鬥打不贏是測試工具弱點 |
| V3 | 戰鬥動作與招式：攻擊/魔法動畫序列（含 1 代帶跳躍的招式）、法術 29/35 變色波紋、受擊、死亡 | 軌跡（動畫名、圖樣、調色盤） | 大致完成（`docs/verify/v3-v5-battle.md` 7）：原版法術/道具改用注入 WM_COMMAND 驅動（`docs/state-trace.md` 11）；1 代 11 個法術（含 29、35）、道具、2 代法術 4/道具/升級的傷害、目標、經驗、升級逐項吻合，修了 23/24 不傷害、直線法術 60/62、受擊姿勢 MIDDLE_DAMAGE；V18（`docs/verify/v18-fs1-anim-equip.md`）：1 代高低差步（JUMP1/JUMP2|DOWN2/DOWN1，0.58 s）、29/35 調色盤（原版 guest 調色盤緩衝逐 tick）已對照並修正（跳躍步、29 落地前全黑、旋轉 10 ms 且持續 4 s、35 尾段 3.2 ms），1 代裝備當道具 34 步全吻合（補施法姿勢）；2 代多數法術的目標選擇在原版驅動不了；V18b（`docs/verify/v18-fs1-anim-equip.md` 5）：施法後的等待改成貼合原版（全是狀態結果的法術少 0.74 s 的數字顯示，1 / 2 代各 5.77 / 5.75 s 對 6.0-6.5 s）、29 的天使降落 1.47 s、法術音效閘門已接上（12 / 58 實測）；V19（`docs/verify/v19-effect-windows.md`）：全部可施放法術與道具的效果長度已對照修正，86 步中 74 步差距在 0.2 s 內 |
| V4 | 敵方 AI：相同局面下的移動與目標 | 軌跡 | 部分完成（`docs/verify/v3-v5-battle.md` 8）：1 代 4 場、2 代 4 場的敵方移動逐回合比對，起始數回合每格位置與朝向完全一致，之後因亂數分歧；修了「移動後的敵人轉向最近敵人」 |
| V5 | 傷害、命中、經驗值、升級數值 | 軌跡（HP/EXP 變化） | 待工具 |
| V6 | 劇本特效：SYS 16/17 精確像素位置、SYS 40 每格特效、SPR_OFFSET、調色盤漸變、天氣與閃電顏色 | 軌跡 + 調色盤 + 自動像素比對 | 已修 SPR_OFFSET、SYS 16/17、SYS 40 星空（含繪製順序，原版實測）；EVENT02 小鳥、SYS 16/17 座標原版實測一致；調色盤分類漸變原版 FS2 軌跡逐類比對一致（tools/palcmp.py）；天氣僅比對程式碼（docs/verify/v6-v11.md）；FS2 片尾 n31 / n33（時間、星空、光暈調色盤）與 FS2「隔物可見」已在原版實測並修正（docs/verify/v14-staffroll-seethrough.md） |
| V7 | 戰鬥 UI：法術確認選單、敵方詳細視窗、已行動單位選單標題變灰、F8 選單位置（原版在滑鼠處） | 鍵盤驅動 + 自動像素比對 | F8 選單已改在指標處；F10 確認框一致；已行動標題變灰需滑鼠，未驗；HUD 側邊（依游標格螢幕 x）與 FS2「隔物可見」選項（含 Shift）已做；道具圖示已加 |
| V8 | 角色一覽的裝備／特技／道具頁、商店、存讀檔清單、選項、標題、BGM 清單、Shift 選關 | 鍵盤驅動 + 自動像素比對 | 已對照並修文字／排版（存讀檔、角色一覽三頁）；選項與清單為移植版自有外觀；商店、BGM 清單、Shift 選關無法由鍵盤到達 |
| V9 | 2 代城鎮畫面、右鍵選單與快捷鍵 | 鍵盤驅動 + 軌跡 | 城鎮畫面像素一致（0.04）；F1/F2/F5/F11 已對；人物一覽標題與「移動」變灰已修；右鍵選單需滑鼠，未驗 |
| V10 | 片頭、片尾、工作人員名單、劇情動畫時間軸 | 軌跡（時間）+ 抽樣像素比對 | 完成（`docs/verify/v17-credits-voice.md`）：2 代片頭 174.4 s = CD 音軌長度；2 代 STAFF_ROLL 23-33 全部用場景引擎計時器（300 Hz 輪詢）逐幕量過，與移植版差 <= 10 ms，片尾 n32 為 200001 ms（原版 33054 ms 才開始捲動，移植版原為 33000，已修）；1 代 STAFF_ROLL 1-10（含 EVENT26 的 5 / 6 / 7 / 9）與 EVENT50 名單 122.1 s 亦一致，n8 差 157 ms 已用「每格 +2.5 ms」模擬（只用在 n8，其餘場景實測沒有這個累積，差 3 ms） |
| V11 | 音訊時序：BGM 淡出、語音等待、音效觸發點 | 軌跡（BGM 曲目與時間） | 完成（`docs/verify/v17-credits-voice.md`）：兩個執行檔中沒有任何劇本指令等語音（`WAVE` 不阻塞，14 次實測後續指令 293-304 ms 照跑）；唯一等音效的是法術效果的專用音效緩衝（16 個 2 代法術實測，動畫都比音效長 >= 0.8 s；4.96 s 長音效 12 / 19 / 58 已量：效果 5.8-8.2 s 都比音效長，閘門已接上但不會改變這幾個）；`WAVE "*名稱"` 的循環旗標已照原版實作（16 格緩衝表，`WAVE ""` 停掉第 0 格，`*` 的音效一直循環到被停）；CD 後端（MusicDevice 2）的 BGM_FADE 無淡出、BGM_STOP 不等待（原版 28 ms，移植版原為 1.25 s，已修）；語音重疊：原版兩句疊著播，依擁有者決定改回「新語音打斷舊語音」（刻意差異，README 已載明） |

## 分工方式

- Opus：指揮、架構、整合、審查、驗證。
- Sonnet：從 FS.EXE 逐段還原邏輯並實作；每個任務在獨立 worktree，完成後由 Opus 合併。
- Haiku：資料彙整、簡單驗證。
- 安全規則：分析一律讀 `gamedata/` 的原版檔；`extracted/`、`gamedata/` 不可寫；測試只在複本上跑且都有時限。

## 2026-12-02 pass

FS2 enemy-phase camera (end target, battle start, follow), FIELD_UI reload, FS2 ending scene (STAFF_ROLL 32, 200 s), FS1 scene fade-out, save list and shop as Win95 dialogs: `docs/verify/v1-fs2.md` section 8, `v6-v11.md` "Fourth pass". Fifth pass (`v6-v11.md`): FS2 STAFF_ROLL 23 24 26 27 29 30 31 33 (`scenes.md` section 7), STAFF.LST Shift-JIS blanks, FS2 save list / shop captured and fixed (third shop button 人物一覽). Open: the a11 unit-8 state-9 records (not isolated, `v1-fs2.md` section 8), n33 glow / stars measured and rewritten (`v14-staffroll-seethrough.md`), FS2 see-through fixed (layer-0 parts dither too), FS2 spells with a target (`v3-v5-battle.md` 9).
