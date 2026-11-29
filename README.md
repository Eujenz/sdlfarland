# Farland Saga engine reimplementation

開源重製《神奇傳說》(Farland Saga, TGL 2001) 1、2 代的遊戲引擎，做法參照 [sdlpal](https://github.com/sdlpal/sdlpal)：
本專案只包含引擎程式碼，**不含任何遊戲資料**；玩家需自備原版遊戲檔案。

- 語言：C99 + SDL2
- 目前進度：Milestone 1（地圖瀏覽器：1、2 代全部 140 張地圖、單位擺放與待機動畫、深度排序）

## 建置（Windows / MSYS2 UCRT64）

```
pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,SDL2,pkgconf}
cmake -S . -B build -G Ninja
cmake --build build
```

## 執行

```
build/farland.exe <原版安裝資料夾，例如 TGL/FS>
```

## 結構

- `src/` 引擎
- `tools/` 格式分析與資料轉出工具（Python）
- `docs/` 原版格式與引擎逆向文件

```
build/farland.exe <資料夾> --stage 1          # 第 1 關地圖與單位（方向鍵 / 右鍵拖曳捲動）
build/farland.exe <資料夾> --stage 1 --shot out.bmp   # 截一張圖後結束（測試用）
```
