# Builds a Release farland.exe and assembles a self-contained folder in dist\farland\.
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
# Farland Saga engine - example settings file
#
# Copy this file to farland.cfg in the same folder as farland.exe, then
# uncomment and edit the lines you want to change. Every key is optional.
# Format: key=value. Lines starting with # or ; are comments.
# Command-line arguments (game folder, --cd, --fs2, ...) override this file.
#
# The engine contains NO game data. You must supply your own original files.

# Folder that holds FS.EXE (or FS2.EXE for part 2), plus its DATA folder.
# Empty = auto-detect next to the executable and common relative paths.
# Example (part 1):
#game_dir=C:\FarlandSaga\extracted\TGL\FS
# Example (part 2):
#game_dir=C:\FarlandSaga\extracted\TGL\FS2

# Which game: 1 = Farland Saga I, 2 = Farland Saga II.
# Normally detected from game_dir (a folder with FS2.EXE sets it to 2).
#game=1

# CD image (.cue) for CD audio music. Used when music=cd.
# Example:
#cd_image=C:\FarlandSaga\Win95 on DOSBox\DOSBox\ISO\FS_Music.CUE

# Music source: cd (CD audio from cd_image), midi (MIDI files), off.
#music=midi

# 1 = fullscreen, 0 = windowed.
#fullscreen=0

# Window size multiplier, 1..4.
#window_scale=2

# Sound effects: on or off.
#sfx=on

# Volumes, 0..100.
#master_volume=100
#bgm_volume=80
#voice_volume=100
#sfx_volume=100

# Swap mouse button actions (original ExchangeButton option).
#swap_mouse=0

# Disable the zoom effect (original DisableZoom option).
#disable_zoom=0

# Skip battle animations for friendly / enemy units.
#skip_battle_anim_friend=0
#skip_battle_anim_enemy=0

# Disable palette fade / flash effects.
#disable_palette_fx=0

# Disable effect animations.
#disable_effect_anim=0

# TrueType font file for text. Empty = built-in search.
# Use a font that covers the characters the game displays.
# Example:
#font=C:\Windows\Fonts\arial.ttf
'@
$cfg = $cfg -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'farland.cfg.example'), $cfg, (New-Object System.Text.UTF8Encoding($false)))

Write-Host '== Copy README.md and write LICENSE-NOTE.txt'
Copy-Item -LiteralPath (Join-Path $Root 'README.md') -Destination (Join-Path $Out 'README.md')
$note = @'
Farland Saga engine reimplementation - license and data notice

This package contains only the engine executable (farland.exe) and the
runtime DLLs it needs (SDL2 and its dependencies, each under its own license).

The engine contains NO game data. This package does not include any files
from the original Farland Saga games (TGL, 2001).

To play, you must supply your own original Farland Saga I and/or II game
files, and point the engine at them with game_dir in farland.cfg or as a
command-line argument (see farland.cfg.example).
'@
$note = $note -replace "\r?\n", "`r`n"
[IO.File]::WriteAllText((Join-Path $Out 'LICENSE-NOTE.txt'), $note, (New-Object System.Text.UTF8Encoding($false)))

Write-Host '== Done'
Get-ChildItem -LiteralPath $Out | Select-Object Name, Length | Format-Table -AutoSize | Out-String | Write-Host
$total = (Get-ChildItem -LiteralPath $Out -Recurse -File | Measure-Object -Property Length -Sum).Sum
Write-Host ("Total size: {0:N0} bytes ({1:N2} MB) in {2}" -f $total, ($total / 1MB), $Out)
