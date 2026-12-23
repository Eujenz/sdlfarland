# 翻譯指引（README）

目前有三種語言：[README.md](../README.md)（繁體中文，**正本**）、[README.en.md](../README.en.md)（英文）、[README.ja.md](../README.ja.md)（日文）。
已知差異清單（[known-differences.md](known-differences.md)）也有這三種語言，改正本時一起改。
其他文件（`docs/`、`farland.cfg.example`、程式內的介面文字）目前只有中文或英文，不在翻譯範圍內。

## 1. 同步規則

- **先改正本**：內容的增刪一律先改 `README.md`，再在**同一個 commit** 裡更新各譯本。來不及翻譯時，在譯本開頭的說明框加一行「最後同步：<日期>，之後的變更尚未翻譯」，並開 Issue 追蹤。
- **結構一致**：章節、表格列、程式碼區塊、徽章、相對連結與語言切換列由 `python tools/lint_repo.py` 檢查（`check_all.sh` 與 GitHub Actions 都會跑）。譯本只多一個「本文譯自 README.md，以正本為準」的說明框。
- **不新增內容**：譯本不寫正本沒有的功能、承諾或限制。覺得正本該補充，就先改正本。
- **語言切換列**：目前語言用粗體、不加連結。
- **新增語言**：檔名用 `README.<語言代碼>.md`（BCP 47，例如 `README.zh-CN.md`、`README.ko.md`），照本指引翻譯，並在第 4 節的用語表加一欄。

## 2. 不翻譯、照原樣保留的部分

- 程式碼區塊、命令列、檔名與路徑（`FS.EXE`、`farland.cfg`、`docs/DEVELOPMENT.md`）、設定項目與值（`music=cd`、`sharp`）、命令列參數（`--fs2`、`--cd`）、按鍵名稱（F1-F12、Ctrl、Shift、Alt+F4、Esc、Enter）。
- 連結網址與相對路徑。連到只有中文的文件時，可在連結後註明（例如英文寫 `(in Chinese)`、日文寫「（台湾華語）」，第一次出現時加讀音「台湾華語〔たいわんかご〕」）。
- 徽章（badge）的圖片網址照抄；只有 Linux、macOS 兩個「未測試」徽章的文字要換成該語言（網址內的文字要 URL 編碼），`alt` 文字維持英文。
- 遊戲畫面上的中文字（例如啟動選單的「取消」）：照抄原文，後面括號附上譯文，讓讀者對得上畫面。
- 數字（測試項數、話數、版本號）必須和正本一致；正本更新數字時譯本一起改。

## 3. 一定要譯得精確的部分

- **授權與版權段落**：意思必須和正本完全相同，不可增減或軟化，包括「不含原版程式或資料」「版權屬 TGL」「與 TGL 無關、未獲授權或背書」「請自備合法取得的原版遊戲」。LICENSE 本身不翻譯。
- **限制與未測試的說明**：「未測試」「尚未比對完」「日文版遊戲未測試」等字眼不可譯成較樂觀的說法。
- **存檔備份的提醒**：保持粗體。

## 4. 用語表

| 繁體中文 | English | 日本語 |
|---|---|---|
| 神奇傳說 | Farland Saga | ファーランドサーガ |
| 1 代 / 2 代 | part 1 / part 2 | 1 作目 / 2 作目 |
| 引擎重製版 | engine reimplementation | エンジン再実装 |
| 原版（遊戲） | the original (game) | オリジナル版 |
| 繁體中文版 | Traditional Chinese release | 繁体中文版 |
| 遊戲資料 | game data | ゲームデータ |
| 音樂光碟映像 | music CD image | 音楽 CD のイメージ |
| 存檔 | save | セーブデータ |
| 劇情 | story | シナリオ |
| 話（關卡單位） | chapter | 話 |
| 環境設定（啟動選單） | settings dialog | 環境設定 |
| 選項（F11） | options | オプション |
| 整體地圖 | whole map | 全体マップ |
| 角色一覽 | character list | キャラクター一覧 |
| 回合結束 | end turn | ターン終了 |
| 法術、魔法 | spell | 魔法 |
| 道具 | item | 道具 |
| 已驗證 / 未測試 | verified / untested | 検証済み / 未検証 |
| 發行包 | release package | 配布パッケージ |

## 5. 文體

- **英文**：簡短直述句，第二人稱 you；英式或美式拼法擇一並全文一致（目前用英式：behaviour、authorised）。
- **日文**：です・ます調；全形標點；英數字與日文之間留半形空格（例如「1 作目」「F11 で」）。
- **共通**：每段只講一件事，不加行銷語氣與表情符號；正本精簡時譯本也維持同樣長度，不展開解釋。

## 6. 提交前檢查

1. `python tools/lint_repo.py` 通過。
2. 對照正本逐段確認意思沒有漏、沒有多（lint 只看結構，看不出意思），內文的數字一致。
3. commit 訊息寫明同步到正本的哪一版（例如 `README.ja: sync with README.md <commit>`）。
