# ファーランドサーガ（Farland Saga）エンジン再実装

[繁體中文](README.md) | [English](README.en.md) | **日本語**

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue?style=for-the-badge&logo=gnu&logoColor=white" alt="License: GPL-3.0-or-later"></a>
  <a href="https://github.com/Eujenz/sdlfarland/releases"><img src="https://img.shields.io/badge/release-v1.0.6-blue?style=for-the-badge&logo=github&logoColor=white" alt="Release: v1.0.6"></a>
  <img src="https://img.shields.io/badge/language-C99-A8B9CC?style=for-the-badge&logo=c&logoColor=white" alt="Language: C99">
  <img src="https://img.shields.io/badge/library-SDL2%20(sdl2--compat%20on%20SDL3)-1d4f91?style=for-the-badge" alt="Library: SDL2 (sdl2-compat on SDL3)">
  <a href="docs/DEVELOPMENT.md"><img src="https://img.shields.io/badge/build-CMake%20%2B%20Ninja-064F8C?style=for-the-badge&logo=cmake&logoColor=white" alt="Build: CMake + Ninja"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2064--bit%20(tested)-0078D6?style=for-the-badge" alt="Platform: Windows 64-bit (tested)">
  <img src="https://img.shields.io/badge/Linux-%E3%83%93%E3%83%AB%E3%83%89%E5%8F%AF-blue?style=for-the-badge&logo=linux&logoColor=white" alt="Linux: builds (CI), not play-tested">
  <img src="https://img.shields.io/badge/macOS-%E3%83%93%E3%83%AB%E3%83%89%E5%8F%AF-blue?style=for-the-badge&logo=apple&logoColor=white" alt="macOS: builds (CI), not play-tested">
  <a href="docs/ROADMAP.md"><img src="https://img.shields.io/badge/tests-3632%20rules%20%C2%B7%2072%20regress%20%C2%B7%20531%20UI-brightgreen?style=for-the-badge" alt="Tests: 3632 rules, 72 regress, 531 UI"></a>
</p>

> [README.md](README.md)（繁体中文）からの翻訳です。内容が食い違う場合は README.md が正となります。翻訳方針は [docs/TRANSLATING.md](docs/TRANSLATING.md) を参照してください。

『ファーランドサーガ』（*Farland Saga*、TGL、2001 年）の 1 作目と 2 作目を、現在の Windows で遊ぶための無料のエンジンです。[SDLPAL](https://github.com/sdlpal/sdlpal) と同じ考え方で作られています。
オリジナルのゲームファイルを変換せずにそのまま読み込みます。シナリオ、戦闘、敵の行動、セーブ形式はオリジナルに合わせて作り直し、オリジナルと項目ごとに比較済みです。
**ゲームの内容は一切含まれていません。** お手持ちのオリジナル版をご用意ください。開発と検証には**繁体中文版**を使用しており、日本語版は未検証です。エンジン独自のメニューも繁体中文です。

## ライセンス

エンジンのコードは **GPL-3.0-or-later**（[LICENSE](LICENSE)）です。作者と謝辞は [AUTHORS.md](AUTHORS.md) にあります。フォントは同梱せず、お使いの PC のフォントで文字を表示します。
本プロジェクトには、オリジナル版のプログラムやデータ（画像、音楽、音声、シナリオなど）は**一切含まれず**、これらは本ライセンスの対象外です。
『ファーランドサーガ』の著作権は **TGL** に帰属します。本プロジェクトは TGL とは無関係で、許諾や承認も受けていません。正規に入手したオリジナル版をご用意ください。

## 必要なもの

1. **オリジナル版のインストールフォルダ**：`FS.EXE` と `DATA` があるフォルダです（2 作とも実行ファイル名は `FS.EXE`）。どちらか一方だけでも構いません。
2. （任意）**音楽 CD のイメージ** `.CUE` / `.BIN`：オリジナルの CD 音楽を流すために使います。なければ MIDI 音楽になります。

## ダウンロードとインストール

- **Windows 10/11 64 ビット（検証済み）**：[Releases](https://github.com/Eujenz/sdlfarland/releases) から zip をダウンロードし、中のファイルをすべてオリジナル版のフォルダ（`FS.EXE` と同じ階層）に置いて、`farland.exe` をダブルクリックします。ほかにインストールするものはありません。
- **自分でビルドする場合**（MSYS2 UCRT64）：

  ```shell
  pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,SDL2_ttf,SDL2_mixer,pkgconf}
  cmake -S . -B build -G Ninja && cmake --build build
  ```

- **更新履歴**：各バージョンの変更点は [CHANGELOG.md](CHANGELOG.md)（台湾華語〔たいわんかご〕）にあります。
- **Linux、macOS**：ビルドはできますが**未検証**です。手順は [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)（台湾華語）にあります。

## 起動

`farland.exe` は、置かれたフォルダによって 1 作目か 2 作目かを判断します。ほかに次の方法もあります。

- ゲームのフォルダを `FS`、`FS2` という名前で `farland.exe` の隣か一つ上に置く（2 作目は `--fs2`）。
- `farland.cfg` に `game_dir=` を書く（例は [farland.cfg.example](farland.cfg.example)）。
- コマンドラインで指定する：`farland.exe "D:\Games\TGL\FS"`。

CD イメージはゲームのフォルダか `ISO` サブフォルダに置きます。ファイル名に `FS2` を含むものが 2 作目用、それ以外が 1 作目用です。`--cd ファイル.CUE` で指定することもできます。
ダブルクリックで起動すると、オリジナルと同じ環境設定（フルスクリーン、音源、効果音）が最初に表示されます。「取消」（キャンセル）で終了します。ゲーム中は **F11** でオプションを開けます。設定は `farland.cfg` に自動保存されます。

**セーブデータはオリジナル版と共通**です。オリジナルと同じ場所に保存され、互いに読み込めます。**先に既存のセーブフォルダをバックアップしてください。**

### 操作（オリジナルと同じ）

| キー | 機能 |
|---|---|
| シナリオ中の左／右クリックか任意のキー | 次のページ（Ctrl 押しっぱなしで早送り） |
| 戦闘中の左クリック | 味方をクリックしてから、マスで移動、敵で攻撃 |
| 右クリック | メニュー（行動、魔法、道具、地図、キャラクター一覧など）。モード中はキャンセル |
| Shift + ドラッグ | マップのスクロール |
| 矢印キー、Enter、Esc | カーソル移動、決定、右クリックと同じ |
| F1 / F5 | ロード / セーブ |
| F2 / F3 | キャラクター一覧 / 全体マップ |
| F4 | フルスクリーン切り替え |
| F8 | 次に行動できるキャラクターを選択 |
| F10 | ターン終了 |
| F11 | オプション |
| F12、Alt+F4 | ゲーム終了（Esc はダイアログを閉じるだけ） |

### このエンジン独自の機能（オリジナルにはありません。初期設定はオフ）

F11 のオプションか `farland.cfg` でオンにします。

- クイックセーブ／ロード（`quick_save=1`）：戦闘の自軍ターンと 2 代目の町で、F6 でセーブ、F9 でロードします。保存先は `SAVE/QUICK.DAT` です。このファイルはセーブ／ロードの一覧に表示されず、オリジナルでは読めません。
- 戦闘経験値 2 倍（`exp_double=1`）。

## 設定

`farland.cfg` のよく使う項目です（詳細は [farland.cfg.example](farland.cfg.example)、台湾華語）。

- `music`：`cd`、`midi`、`off`。MIDI はシステムの音源で鳴らすため、音色は PC によって異なります。
- `fullscreen`、`window_scale`（1～4）、`keep_aspect`（4:3 を保つ）。
- `scale_filter`：`sharp`（既定）、`nearest`、`linear`。`border`：`blur`（既定）、`black`。
- `master_volume`、`bgm_volume`、`voice_volume`、`sfx_volume`（0～100）。`swap_mouse`：左右ボタンの入れ替え。
- `font`、`ui_font`：ゲーム内の文字と Windows 95 風ウィンドウのフォント。既定ではシステムの Microsoft JhengHei と MingLiU（繁体中文フォント）を自動で探します。
- 文字が表示されない（起動時に中国語フォントが見つからないと表示される）場合：繁体中文フォント（Windows のオプション機能「中国語 (繁体字) 補助フォント」）を追加するか、`font=` に漢字を含む TTF/TTC ファイルを指定してください。
- サウンドデバイスがない（または開けない）場合も、音なしでそのまま動作します。

## 検証済みの内容

オリジナル版（DOSBox 上で実行）と本エンジンに同じ操作をさせ、項目ごとに比較しました。登場キャラクターと位置、2 作目の街画面（ピクセル単位で一致）、ダメージ・命中・経験値とレベルアップ、魔法と道具、敵の最初の数ターンの移動、ゲームオーバー、シナリオ中の演出、会話テキストの配置（大小の文字の混在や行間を、オリジナルのスクリーンショットと 1 ドットずつ比較）、全体マップ（F3）のユニット位置と背景、オープニング・エンディング・スタッフロールのタイミングと画面です。
自動テスト：1 作目の全 50 話と 2 作目の全 18 話をクリアでき、インターフェースのテスト 531 項目もすべて通っています。詳しくは [docs/ROADMAP.md](docs/ROADMAP.md) と `docs/verify/` を参照してください。

## 既知の相違点

- 実機確認は Windows 10/11 のみです。
- 2 作目の一部の対象指定型の魔法は、オリジナルとの比較が終わっていません。ほかの魔法と道具の数値は一致しています。
- 敵の行動は最初の数ターンはオリジナルと同じですが、乱数が異なるためその後は分岐していきます。
- 新しい音声は再生中の音声を中断します（オリジナルは重なって再生されますが、意図的に変えています）。
- 1 作目の隠しシナリオ（第 50 話）の最後のスタッフリストを表示します。オリジナルは不具合（レイヤー順の設定漏れで黒いレイヤーが文字を覆う）のため黒い画面と音楽だけになりますが、意図的に変えています。
- 1 作目で知られている裏技のうち、「アイテムの引き継ぎ」「アイテム無限」「お金無限」はオリジナルの不具合によるもので、本エンジンでは使えません。ロード画面の「重新開始」（はじめから）でアイテムが消えないこと、アイテムを減らす処理が増やす時の上限チェックを使っているため、99 個（または所持数と減らす数の合計が 99 を超える）ときに減らず、売っても代金だけ入ることが原因です。意図的に再現していません。「隠し宝箱」と「隠しシナリオ」は通常のゲーム内容なので、そのまま遊べます。
  - 判断の理由：本プロジェクトはオリジナルのゲーム内容とルールを再現しますが、プログラムの不具合は再現しません（前項の隠しシナリオのスタッフロールと同じ扱いです）。この 3 つの裏技は意図された機能ではなく、残すにはアイテムを減らす処理と「はじめから」をわざと誤った形で書く必要があります。また、これらの不具合は通常のプレイでも起こります（例：99 個のアイテムを使っても減らない）。気軽に遊びたい方は、F11 のオプションで「戦闘経験値 2 倍」とクイックセーブ／ロードを有効にできます。
- オプション画面と一部の一覧は本エンジン独自のものです。2 作目のセーブ・ロード画面はピクセル単位の比較をしていません（2 作目のショップ画面はオリジナルとピクセル単位で比較済みです）。

問題があればお知らせください。セーブデータと操作手順を添えていただけると助かります。

## 開発と貢献

- **不具合の報告**：[GitHub](https://github.com/Eujenz/sdlfarland) で Issue を作成してください。台湾華語または英語でお願いします。
- **コードの貢献**：Pull Request を歓迎します。ライセンスは GPL-3.0-or-later と互換である必要があります。**オリジナル版のデータは絶対に含めないでください。**
- **ビルド、テスト、ディレクトリ構成**：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)（台湾華語）。提出前に MSYS2 UCRT64 で `bash tools/check_all.sh` を実行してください。`tools/` は開発者向けの比較ツールで、プレイヤーには不要です。
- **README の翻訳**：[docs/TRANSLATING.md](docs/TRANSLATING.md) を参照してください。
