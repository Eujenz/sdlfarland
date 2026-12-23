# tools/：開發者工具

玩家不需要這個目錄。大部分工具要有自己的原版遊戲資料，且只寫入 `out/`。每個檔案開頭有用法說明；指令與耗時見 [../docs/agent-map.md](../docs/agent-map.md)。

## 平常會用到

| 工具 | 用途 |
|---|---|
| `check_all.sh` | 提交前的閘門：建置、lint、全部單元測試、短回歸 |
| `lint_repo.py` | 檢查 repo：不含遊戲資料、連結與索引、README 三語同步、授權標頭（不需遊戲資料） |
| `regress.py` | 從每一話開始自動打的回歸（`--smoke`、`--full`） |
| `uiflow/` | 模擬玩家滑鼠與鍵盤的介面流程測試，入口 `run_all.py` |
| `draw_smoke.py`、`se_probe.py`、`wave_scan.py`、`depth_probe.py`、`input_sweep.sh` | `check_all.sh` 會呼叫的單項檢查 |
| `soak.py` | 逐話長時間執行並產生報告 |

## 原始碼產生器

| 工具 | 產生 |
|---|---|
| `gen_codepage.py` | `src/codepage_tables.h` |
| `gen_ui_strings.py` | `src/ui_strings.h` |
| `data_tables.py` | `docs/engine/data-tables.md` |
| `extract_ui_profiles.py` | `tests/data/ui_atoms.txt` |

## 看原版資料

| 工具 | 用途 |
|---|---|
| `szdd.py`、`dump_apd.py`、`dump_tables.py`、`parse_event.py`、`parse_stage.py`、`render_map.py` | 解壓、列出或畫出原版的檔案格式 |
| `fx_report.py`、`occlusion_sweep.py`、`m1_debug_units.py` | 戰鬥特效、遮擋、單位繪製的資料分析 |
| `re/` | 反組譯 `FS.EXE` 與事件腳本 |

## 與原版比對

需要 DOSBox 環境，見 [../docs/testing/verify-environment.md](../docs/testing/verify-environment.md)。

| 工具 | 用途 | 說明 |
|---|---|---|
| `origtrace/` | 讀原版記憶體，比對遊戲狀態 | [state-trace.md](../docs/testing/state-trace.md) |
| `origfarm/` | 並行量測原版的效果長度與時間 | [origfarm.md](../docs/testing/origfarm.md) |
| `dlcap/` | 比對繪製與播放清單 | [display-list.md](../docs/testing/display-list.md) |
| `capture_index.py`、`pixdiff.py`、`palcmp.py`、`glyph_origin_probe.py`、`refdrive.ps1`、`audio_loopback.c` | 擷圖索引、像素與調色盤比對、原版操作與錄音 | 各檔開頭 |
| `make_manual_kit.py` | 產生人工並排驗證用的資料夾 | [manual-kit.md](../docs/testing/manual-kit.md) |

檔名開頭的 `v13`、`v29` 等是當年的驗證回合編號，留下來的是仍被其他工具或文件使用的部分。其餘一次性腳本在 tag `v1.1.1`。

## 其他

`fsroot.py` 是共用的資料路徑解析；`hooks/`、`agent_cost.py` 供 AI 代理使用。
