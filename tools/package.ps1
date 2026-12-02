# Builds a Release farland.exe, assembles the player package in dist\farland\ and zips it to dist\farland-win64-<yyyymmdd>.zip (engine only, no game data).
# Windows PowerShell 5.1 compatible. Usage (from anywhere):
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\package.ps1
#
# Requires MSYS2 UCRT64 at C:\msys64\ucrt64\bin (gcc, cmake, ninja, pkgconf, objdump).
# Non-system DLLs are found recursively with `objdump -p` ("DLL Name:" lines) and copied
# from that folder. DLLs that are not present there are assumed to be Windows system DLLs.

$ErrorActionPreference = 'Stop'

$Root    = Split-Path -Parent $PSScriptRoot
$Mingw   = 'C:\msys64\ucrt64\bin'
$Build   = Join-Path $Root 'build_release'
$Dist    = Join-Path $Root 'dist'
$Out     = Join-Path $Dist 'farland'
$ExeSrc  = Join-Path $Build 'farland.exe'
$Objdump = Join-Path $Mingw 'objdump.exe'
$Cmake   = Join-Path $Mingw 'cmake.exe'

function Invoke-Checked {
    param([string]$Exe, [string[]]$Arguments)
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe exited with code $LASTEXITCODE" }
}

function Get-DllNames {
    param([string]$Path)
    $lines = & $Objdump -p $Path
    if ($LASTEXITCODE -ne 0) { throw "objdump failed on $Path" }
    foreach ($line in $lines) {
        if ($line -match '^\s*DLL Name:\s*(\S+)') { $Matches[1] }
    }
}

if (-not (Test-Path -LiteralPath $Cmake)) { throw "MSYS2 UCRT64 tools not found in $Mingw" }
$env:PATH = "$Mingw;$env:PATH"
Set-Location -LiteralPath $Root

Write-Host '== Configure (Release)'
Invoke-Checked $Cmake @('-S', '.', '-B', 'build_release', '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release')

Write-Host '== Build'
Invoke-Checked $Cmake @('--build', 'build_release')
if (-not (Test-Path -LiteralPath $ExeSrc)) { throw "build did not produce $ExeSrc" }

Write-Host '== Assemble dist\farland'
if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out -Recurse -Force }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Copy-Item -LiteralPath $ExeSrc -Destination $Out

# DLLs loaded at runtime with LoadLibrary, so objdump does not list them. The ucrt64 SDL2.dll
# is sdl2-compat, which loads SDL3.dll at startup and shows "Failed loading SDL3 library" if absent.
$RuntimeDlls = @('SDL3.dll')

$queue  = New-Object System.Collections.Queue
$seen   = @{}
$copied = New-Object System.Collections.ArrayList
$queue.Enqueue((Join-Path $Out 'farland.exe'))
$seen['farland.exe'] = $true
foreach ($dep in $RuntimeDlls) {
    $seen[$dep.ToLowerInvariant()] = $true
    $src = Join-Path $Mingw $dep
    if (-not (Test-Path -LiteralPath $src -PathType Leaf)) { throw "runtime DLL missing: $src" }
    Copy-Item -LiteralPath $src -Destination (Join-Path $Out $dep)
    [void]$copied.Add($dep)
    $queue.Enqueue((Join-Path $Out $dep))
}
while ($queue.Count -gt 0) {
    $current = $queue.Dequeue()
    foreach ($dep in @(Get-DllNames $current)) {
        $key = $dep.ToLowerInvariant()
        if ($seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $src = Join-Path $Mingw $dep
        if (-not (Test-Path -LiteralPath $src -PathType Leaf)) { continue }  # Windows system DLL
        $dst = Join-Path $Out $dep
        Copy-Item -LiteralPath $src -Destination $dst
        [void]$copied.Add($dep)
        $queue.Enqueue($dst)
    }
}
Write-Host ("Copied {0} DLL(s): {1}" -f $copied.Count, ($copied -join ', '))

Write-Host '== Write farland.cfg.example'
$cfg = @'
# 神奇傳說 (Farland Saga) 引擎 - 設定檔範例
#
# 用法：複製本檔為 farland.cfg（與 farland.exe 放在同一個資料夾），
# 拿掉想修改的那一行開頭的 # 再改值。每個項目都可省略。
# 格式：key=value。以 # 或 ; 開頭的是註解。
# 命令列參數（遊戲資料夾、--cd、--fs2 ...）優先於本檔。
# 遊戲中按 F11 開選項畫面，改的設定也會寫回 farland.cfg。
#
# 本引擎不含任何遊戲資料，請自備原版遊戲檔案。

# 遊戲資料夾：含 FS.EXE（1 代）或 FS2.EXE（2 代）與 DATA 資料夾的那個資料夾。
# 留空＝自動偵測 farland.exe 旁邊或上一層名為 FS / FS2（或 TGL\FS）的資料夾。
#game_dir=D:\Games\TGL\FS
#game_dir=D:\Games\TGL\FS2

# 玩哪一代：1 或 2。通常由 game_dir 自動判斷（資料夾內有 FS2.EXE 就是 2）。
#game=1

# 光碟映像（.cue），用來播放原版 CD 音軌音樂。沒有就留空（改用 MIDI）。
#cd_image=D:\Games\FS_Music.CUE

# 音樂來源：cd（CD 音軌，需 cd_image）、midi、off（關閉）。
#music=midi

# 全螢幕：1＝全螢幕，0＝視窗。遊戲中按 F4 也能切換。
#fullscreen=0

# 視窗放大倍率：1～4。
#window_scale=2

# 音效：on 或 off。
#sfx=on

# 音量 0～100。
#master_volume=100
#bgm_volume=80
#voice_volume=100
#sfx_volume=100

# 左右鍵對調（原版 ExchangeButton 選項）。
#swap_mouse=0

# 關閉縮放效果（原版 DisableZoom 選項）。
#disable_zoom=0

# 跳過戰鬥動畫：我方 / 敵方。
#skip_battle_anim_friend=0
#skip_battle_anim_enemy=0

# 關閉調色盤淡入淡出／閃光效果。
#disable_palette_fx=0

# 關閉特效動畫。
#disable_effect_anim=0

# 2 代「隔物可見」選項（原版選項）：1＝開。
#see_through=0

# 遊戲內文字字型檔（TTF/TTC）。留空＝自動找系統的微軟正黑體或細明體。
# 引擎不附帶字型，請用你電腦上已有的字型。
#font=C:\Windows\Fonts\msjh.ttc

# 系統視窗（存讀檔、角色一覽、商店等 Windows 95 風格對話框）的字型。
#   auto（預設）＝使用 Windows 內建的細明體 mingliu.ttc（PMingLiU），畫面最接近原版
#   off＝一律使用上面的遊戲字型
#   或填入其他 TTF/TTC 檔案路徑
#ui_font=auto
'@
$cfg = $cfg -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'farland.cfg.example'), $cfg, (New-Object System.Text.UTF8Encoding($true)))

Write-Host '== Copy LICENSE, write README.md (player part) and LICENSE-NOTE.txt'
Copy-Item -LiteralPath (Join-Path $Root 'LICENSE') -Destination (Join-Path $Out 'LICENSE') -Force
$readme = [IO.File]::ReadAllText((Join-Path $Root 'README.md'), (New-Object System.Text.UTF8Encoding($false)))
$readme = $readme -replace '(?s)## 開發者.*$', ''
$readme = $readme.Replace('見 `docs/ROADMAP.md` 與 `docs/verify/`。', '見原始碼倉庫的 docs/ROADMAP.md 與 docs/verify/。')
$readme = $readme.Replace(' Developer and test notes are in [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).', '')
$readme = $readme -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'README.md'), $readme.TrimEnd() + "`r`n", (New-Object System.Text.UTF8Encoding($true)))

$note = @'
授權與資料聲明 / License and data notice
==========================================

神奇傳說 (Farland Saga) 引擎重製版 / Farland Saga engine reimplementation

1. 本發行包只含引擎執行檔 (farland.exe) 與它需要的執行階段 DLL，不含任何
   原版遊戲資料（圖片、音樂、語音、劇本、存檔等）。要遊玩必須自備合法取得的
   《神奇傳說》1 代與／或 2 代原版檔案。
   This package contains ONLY the engine executable and the runtime DLLs it
   needs. It contains NO game data. You must supply your own copy of the
   original game.

2. 《神奇傳說》(Farland Saga) 及其美術、音樂、語音、劇本等版權屬 TGL
   (c) 2001 所有。本專案與 TGL 無關，也未獲其授權或背書。
   Farland Saga and all its assets are (c) TGL. This project is not affiliated
   with or endorsed by TGL.

3. 引擎程式碼依 GNU GPL 第 3 版或更新版本（GPL-3.0-or-later）授權，全文見隨附的
   LICENSE 檔。原版遊戲資料不包含在本發行包中，也不受本授權涵蓋。
   Engine code is licensed under the GNU GPL v3 or later (GPL-3.0-or-later);
   see the bundled LICENSE file. Original game data is NOT included and is NOT
   covered by this license.

4. 字型：引擎不附帶任何字型，文字使用你電腦上的系統字型（例如 Windows 的
   微軟正黑體、細明體 mingliu.ttc），這些字型的授權屬其原廠商。
   Fonts: none are bundled; the engine uses fonts installed on your system.

5. 隨附的第三方 DLL 各依其自身授權 / Bundled third-party DLLs, each under its
   own license:
@@DLLS@@
   SDL2.dll 為 sdl2-compat（zlib 授權），執行時載入 SDL3.dll（zlib 授權）；
   SDL2_ttf 為 zlib 授權；FreeType 為 FreeType License (FTL) 或 GPLv2；
   其餘為 MSYS2 (MinGW-w64) 的執行階段函式庫（zlib / BSD / MIT / LGPL 或
   GPL 例外授權），來源為 MSYS2 UCRT64 套件，授權以各上游專案為準。
'@
$dllList = ($copied | Sort-Object | ForEach-Object { "     - $_" }) -join "`r`n"
$note = $note.Replace('@@DLLS@@', $dllList)
$note = $note -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'LICENSE-NOTE.txt'), $note, (New-Object System.Text.UTF8Encoding($true)))

Write-Host '== Zip'
$stamp = Get-Date -Format 'yyyyMMdd'
$Zip = Join-Path $Dist ("farland-win64-$stamp.zip")
if (Test-Path -LiteralPath $Zip) { Remove-Item -LiteralPath $Zip -Force }
Compress-Archive -Path (Join-Path $Out '*') -DestinationPath $Zip -CompressionLevel Optimal

Write-Host '== Done'
Get-ChildItem -LiteralPath $Out | Select-Object Name, Length | Format-Table -AutoSize | Out-String | Write-Host
$total = (Get-ChildItem -LiteralPath $Out -Recurse -File | Measure-Object -Property Length -Sum).Sum
Write-Host ("Total size: {0:N0} bytes ({1:N2} MB) in {2}" -f $total, ($total / 1MB), $Out)
Write-Host ("Zip: {0} ({1:N2} MB)" -f $Zip, ((Get-Item -LiteralPath $Zip).Length / 1MB))
