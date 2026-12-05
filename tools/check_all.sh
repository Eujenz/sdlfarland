#!/bin/bash
# Quick local gate: build build3 (CMake + Ninja), then run the headless checks.
#   rules_test, ai_test (gcc, MSYS2 UCRT64) and `python tools/regress.py --smoke`.
# Usage (from any directory, MSYS2 bash or Git Bash): tools/check_all.sh
# Every farland.exe run uses SDL_VIDEODRIVER=offscreen and a timeout.
# Logs go to out/check_all/<step>.log. Prints one summary line; exit 0 only if all steps pass.

ROOT="$(cd "$(dirname "$0")/.." && pwd)" || exit 2
cd "$ROOT" || exit 2
# MSYS2 UCRT64 first on PATH (also for Git Bash / PowerShell-launched shells), then resolve every tool to an
# absolute path: `timeout` and some shells do not see PATH-relative gcc / pkg-config (rc 127).
for d in /c/msys64/ucrt64/bin /ucrt64/bin; do [ -d "$d" ] && export PATH="$d:$PATH"; done
export PATH="/usr/bin:$PATH"
resolve() { local p; p="$(command -v "$1" 2>/dev/null)"; [ -n "$p" ] && echo "$p" || echo "$1"; }
GCC="$(resolve gcc)"; PKGCONFIG="$(resolve pkg-config)"; TIMEOUT="$(resolve timeout)"; PYTHON="$(resolve python)"
export SDL_VIDEODRIVER=offscreen
LOG=out/check_all
mkdir -p "$LOG" out || exit 2

# Data root (the folder holding extracted/ and gamedata/): env FS_BASE, else walk up from the
# checkout, else (git worktree) walk up from the main checkout found via git's common dir.
find_base() {
    local d
    if [ -n "$FS_BASE" ] && [ -d "$FS_BASE/extracted/TGL/FS" ]; then echo "$FS_BASE"; return 0; fi
    for d in "$ROOT" "$(cd "$(git rev-parse --git-common-dir 2>/dev/null)/.." 2>/dev/null && pwd)"; do
        while [ -n "$d" ] && [ "$d" != "/" ]; do
            if [ -d "$d/extracted/TGL/FS" ]; then echo "$d"; return 0; fi
            d="$(dirname "$d")"
        done
    done
    return 1
}
BASE="$(find_base)" || { echo "check_all: data root not found; set FS_BASE (folder holding extracted/ and gamedata/)"; exit 2; }
export FARLAND_DATA="$BASE/extracted/TGL"
export FARLAND_GAMEDATA="$BASE/gamedata"

summary=()
overall=0

# step NAME TIMEOUT_SECONDS COMMAND...
step() {
    local name=$1 secs=$2
    shift 2
    "$TIMEOUT" "$secs" "$@" > "$LOG/$name.log" 2>&1
    local rc=$?
    if [ $rc -eq 0 ]; then
        summary+=("$name=PASS")
    elif [ $rc -eq 124 ]; then
        summary+=("$name=FAIL(timeout)")
        overall=1
    else
        summary+=("$name=FAIL(rc=$rc)")
        overall=1
    fi
}

# 1. build3: configure once (Ninja), then build the farland target
if [ ! -f build3/build.ninja ]; then
    step configure 300 cmake -S . -B build3 -G Ninja
fi
if [[ "${summary[*]}" != *"configure=FAIL"* ]]; then
    step build 900 cmake --build build3 --target farland
fi
built=0
[[ "${summary[*]}" == *"build=PASS"* ]] && built=1

# 2. headless tests, built with gcc exactly as in the file headers
step rules_test_build 300 "$GCC" -std=c99 -O1 -Wall -o out/rules_test.exe tests/rules_test.c src/rules.c src/tables.c \
    src/res.c src/map.c src/stage.c src/video.c src/clock.c $("$PKGCONFIG" --cflags --libs sdl2)
if [[ "${summary[*]}" != *"rules_test_build=FAIL"* ]]; then
    step rules_test 120 ./out/rules_test.exe "$BASE/extracted/TGL/FS"
fi
step ai_test_build 300 "$GCC" -std=c99 -Wall -Wextra -Isrc tests/ai_test.c src/ai.c src/rules.c src/stage.c src/tables.c \
    src/map.c src/res.c src/video.c src/apd.c src/clock.c -o out/ai_test.exe $("$PKGCONFIG" --cflags --libs sdl2)
if [[ "${summary[*]}" != *"ai_test_build=FAIL"* ]]; then
    step ai_test 120 ./out/ai_test.exe "$BASE/extracted/TGL/FS"
fi

# 2a. game folder / CUE auto-detection (temp trees below out/detect_test, no game data needed)
step detect_test_build 300 "$GCC" -std=gnu99 -Wall -Wextra -Isrc -o out/config_detect_test.exe tests/config_detect_test.c src/config.c src/cue.c     $("$PKGCONFIG" --cflags --libs sdl2)
if [[ "${summary[*]}" != *"detect_test_build=FAIL"* ]]; then
    step detect_test 60 ./out/config_detect_test.exe
fi

# 2a2. real mouse events: window -> 640x480 mapping (bars, high-DPI ratio, border clamp, injected events untouched); no game data needed
step video_map_test_build 300 "$GCC" -std=c99 -Wall -Isrc -include clock.h -o out/video_map_test.exe tests/video_map_test.c src/video.c src/res.c src/clock.c     $("$PKGCONFIG" --cflags --libs sdl2)
if [[ "${summary[*]}" != *"video_map_test_build=FAIL"* ]]; then
    step video_map_test 60 ./out/video_map_test.exe
fi

# 2b. WAVE loop / slot release test (needs the FS2 WAVE folder of the data root; skipped without it)
if [ -d "$BASE/gamedata/FS2/WAVE" ]; then
    step wave_test_build 300 "$GCC" -std=c99 -O1 -Wall -Isrc -include clock.h -o out/wave_loop_test.exe tests/wave_loop_test.c \
        src/audio.c src/cue.c src/res.c src/clock.c $("$PKGCONFIG" --cflags --libs sdl2) -lwinmm
    if [[ "${summary[*]}" != *"wave_test_build=FAIL"* ]]; then
        SDL_AUDIODRIVER=dummy step wave_test 120 ./out/wave_loop_test.exe "$BASE/gamedata/FS2"
    fi
else
    summary+=("wave_test=SKIP(no FS2 WAVE data)")
fi

# 2c. every WAV of both games decodes with the loader of src/audio.c (PCM, 1-2 channels, 8/16 bit)
if [ -d "$BASE/gamedata/FS/WAVE" ]; then
    FS_BASE="$BASE" step wave_scan 120 "$PYTHON" tools/wave_scan.py
else
    summary+=("wave_scan=SKIP(no gamedata WAVE)")
fi

# 2d. battle sound probe: footsteps / attack sounds come from the APD "(n)" events (needs the fresh build3/farland.exe)
if [ $built -eq 1 ] && [ -d "$BASE/gamedata/FS2/WAVE" ]; then
    FS_BASE="$BASE" step se_probe 900 "$PYTHON" tools/se_probe.py --exe build3/farland.exe
else
    summary+=("se_probe=SKIP")
fi

# 3. smoke regression: first battle of every start event (needs a fresh build3/farland.exe)
if [ $built -eq 1 ]; then
    step regress_smoke 1500 "$PYTHON" tools/regress.py --smoke --exe build3/farland.exe
else
    summary+=("regress_smoke=SKIP(build failed)")
    overall=1
fi

line="check_all: ${summary[*]}"
if [ $overall -eq 0 ]; then
    echo "$line -> PASS"
else
    echo "$line -> FAIL (logs in $ROOT/$LOG)"
fi
exit $overall
