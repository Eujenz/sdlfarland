# Builds a Release farland.exe, assembles the player package in dist\farland\ and zips it to dist\farland-win64-<yyyymmdd>.zip (engine only, no game data).
# Windows PowerShell 5.1 compatible. Usage (from anywhere):
#   powershell -NoProfile -ExecutionPolicy Bypass -File win32\package.ps1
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
$cfg = [IO.File]::ReadAllText((Join-Path $Root 'farland.cfg.example'), (New-Object System.Text.UTF8Encoding($false)))
$cfg = $cfg -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'farland.cfg.example'), $cfg, (New-Object System.Text.UTF8Encoding($true)))

Write-Host '== Copy LICENSE, write README.md (player part) and LICENSE-NOTE.txt'
Copy-Item -LiteralPath (Join-Path $Root 'LICENSE') -Destination (Join-Path $Out 'LICENSE') -Force
Copy-Item -LiteralPath (Join-Path $Root 'AUTHORS.md') -Destination (Join-Path $Out 'AUTHORS.md') -Force
$readme = [IO.File]::ReadAllText((Join-Path $Root 'README.md'), (New-Object System.Text.UTF8Encoding($false)))
$readme = $readme -replace '(?s)-----\s*\r?\n\s*## 開發與貢獻.*$', ''
$readme = $readme.Replace('見 `docs/ROADMAP.md` 與 `docs/verify/`。', '見原始碼倉庫的 docs/ROADMAP.md 與 docs/verify/。')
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
