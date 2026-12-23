#!/bin/bash
# Quick local gate: build build3 (CMake + Ninja), then run the headless checks.
#   tools/lint_repo.py, the CMake test targets (rules_test, ai_test, ...) and `python tools/regress.py --smoke`.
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
TIMEOUT="$(resolve timeout)"; PYTHON="$(resolve python)"
export SDL_VIDEODRIVER=offscreen
LOG=out/check_all
mkdir -p "$LOG" out || exit 2
: > "$LOG/timings.txt"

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
# Steps after the test build run in parallel (BG=1): each writes its rc to $LOG/<name>.rc, collect waits and
# adds them to the summary in launch order. Set CHECK_ALL_SERIAL=1 to run everything one after another.
BG=0
bg_names=()
record() {
    local name=$1 rc=$2
    if [ $rc -eq 0 ]; then
        summary+=("$name=PASS")
    elif [ $rc -eq 3 ] && [[ $name == input_sweep_fs* ]]; then
        summary+=("$name=SKIP(no kit saves)")
    elif [ $rc -eq 124 ]; then
        summary+=("$name=FAIL(timeout)")
        overall=1
    else
        summary+=("$name=FAIL(rc=$rc)")
        overall=1
    fi
}
# Result cache: a step that passed is skipped when nothing it depends on changed. The key hashes the command line,
# every file named on it (test exes, farland.exe, scripts), the tracked and modified files under tools/, tests/ and src/,
# and the step's environment. Steps without a cache key (build, lint) always run. CHECK_ALL_NOCACHE=1 disables it.
CACHE="$LOG/cache"
mkdir -p "$CACHE"
TREE_KEY="$( { git ls-files -s tools tests src CMakeLists.txt; git diff HEAD -- tools tests src CMakeLists.txt; git ls-files -o --exclude-standard tools tests src | xargs -r sha1sum; } 2>/dev/null | sha1sum | cut -c1-40)"
step_key() {
    local a
    {
        echo "$TREE_KEY $SDL_VIDEODRIVER $SDL_AUDIODRIVER $FS_BASE $BASE"
        for a in "$@"; do
            echo "arg $a"
            [ -f "$a" ] && sha1sum < "$a"
        done
    } | sha1sum | cut -c1-40
}
run_step() {
    local name=$1 secs=$2
    shift 2
    local t0=$SECONDS key=""
    case $name in build|configure|lint|lint_selftest|tests_build) ;; *) [ -z "$CHECK_ALL_NOCACHE" ] && key="$(step_key "$@")" ;; esac
    if [ -n "$key" ] && [ "$(cat "$CACHE/$name.key" 2>/dev/null)" = "$key" ]; then
        echo "$name 0 cached" >> "$LOG/timings.txt"
        return 0
    fi
    rm -f "$CACHE/$name.key"
    "$TIMEOUT" "$secs" "$@" > "$LOG/$name.log" 2>&1
    local rc=$?
    echo "$name $((SECONDS - t0))" >> "$LOG/timings.txt"
    [ $rc -eq 0 ] && [ -n "$key" ] && echo "$key" > "$CACHE/$name.key"
    return $rc
}
step() {
    local name=$1
    if [ $BG -eq 1 ] && [ -z "$CHECK_ALL_SERIAL" ]; then
        ( run_step "$@"; echo $? > "$LOG/$name.rc" ) &
        bg_names+=("$name")
    else
        run_step "$@"
        record "$name" $?
    fi
}
collect() {
    wait
    local n
    for n in "${bg_names[@]}"; do
        record "$n" "$(cat "$LOG/$n.rc" 2>/dev/null || echo 1)"
    done
    bg_names=()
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

# 1a. repository lint (no game data): hygiene, links, doc index, README translations, documented flags
step lint 60 "$PYTHON" tools/lint_repo.py
step lint_selftest 60 "$PYTHON" tests/lint_repo_test.py

# 2. headless tests: CMake targets, so the source lists live only in CMakeLists.txt
step tests_build 600 cmake --build build3 --target rules_test ai_test config_detect_test video_map_test wave_loop_test desc_fit_test bar_test save_test glyph_audit ui_atom_test draworder_test scenesdump
BG=1
if [[ "${summary[*]}" != *"tests_build=FAIL"* ]]; then
    step rules_test 120 ./build3/rules_test.exe "$BASE/extracted/TGL/FS"
    step ai_test 120 ./build3/ai_test.exe "$BASE/extracted/TGL/FS"
    # game folder / CUE auto-detection (temp trees below out/detect_test, no game data needed)
    step detect_test 60 ./build3/config_detect_test.exe
    # real mouse events: window -> 640x480 mapping (bars, high-DPI ratio, border clamp, injected events untouched)
    step video_map_test 60 ./build3/video_map_test.exe
    # every ITEMCOM / MAGICCOM text of both games fits the description boxes (needs the game data; skips without the MingLiU face)
    SDL_VIDEODRIVER=offscreen step desc_fit_test 120 ./build3/desc_fit_test.exe "$BASE/gamedata"
    # bar / number boundary test: HUD, roster and EXP bars measured from the pixels, "%3d/%3d" fields at 999/999 (both games)
    step bar_test_fs1 60 ./build3/bar_test.exe "$BASE/gamedata/FS"
    step bar_test_fs2 60 ./build3/bar_test.exe "$BASE/gamedata/FS2" --fs2
    # glyph audit (coverage audit G5): every code point of every displayed string drawn at its face and size, plus the confusable-pairs table (out/glyph_audit/)
    SDL_VIDEODRIVER=offscreen step glyph_audit 120 ./build3/glyph_audit.exe "$BASE/gamedata" src
    # UI atom profiles (coverage audit G3): popup, yes/no box, unit panel bar, roster pages, save list drawn in-process against geometry extracted from the original's captures (tests/data/)
    SDL_VIDEODRIVER=offscreen step ui_atom_test_fs1 120 ./build3/ui_atom_test.exe "$BASE/gamedata"
    SDL_VIDEODRIVER=offscreen step ui_atom_test_fs2 120 ./build3/ui_atom_test.exe "$BASE/gamedata" --fs2
    # map draw order / occlusion (coverage audit G1): map_draw against an independent sorted painter on every map of both games, probe sprites on every tile, sprite pairs, walking units
    SDL_VIDEODRIVER=offscreen step draworder_test 120 ./build3/draworder_test.exe "$BASE/gamedata"
    # save file round trip (FS1 format, 5 slots; writes only below out/savetest/) + the original SAVE dir reads
    step save_test 60 ./build3/save_test.exe "$BASE/gamedata/FS"
    # WAVE loop / slot release (needs the FS2 WAVE folder of the data root)
    if [ -d "$BASE/gamedata/FS2/WAVE" ]; then
        SDL_AUDIODRIVER=dummy step wave_test 120 ./build3/wave_loop_test.exe "$BASE/gamedata/FS2"
    else
        summary+=("wave_test=SKIP(no FS2 WAVE data)")
    fi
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

# 2e. in-process input sweep: every screen / modal box of each game, every registered button clicked with real SDL mouse events
#     (tools/input_sweep.sh; needs the fresh build3/farland.exe and the kit saves, else SKIP)
if [ $built -eq 1 ]; then
    for g in 1 2; do
        step input_sweep_fs$g 320 bash tools/input_sweep.sh $g build3/farland.exe
    done
else
    summary+=("input_sweep=SKIP")
fi
# 2f. depth-sort key of script effect sprites: EVENT06 clones keep their PLACE_UNIT tile records (docs/testing/occlusion.md)
if [ $built -eq 1 ]; then
    step depth_probe 300 "$PYTHON" tools/depth_probe.py --exe build3/farland.exe
else
    summary+=("depth_probe=SKIP")
fi

# 2g. display-list comparison against the original (docs/testing/display-list.md): EVENT06 `begin` drawn headless, the sprites / text / portraits / sounds / BGM / fades it
#     emits are diffed against tests/golden/fs1_event06_begin.dl.gz, recorded once from the original (tools/dlcap/dlrun.py)
if [ $built -eq 1 ]; then
    step dl_check 120 "$PYTHON" tools/dlcap/dl_check.py --exe build3/farland.exe
else
    summary+=("dl_check=SKIP")
fi

# 3. smoke regression: first battle of every start event (needs a fresh build3/farland.exe)
if [ $built -eq 1 ]; then
    step regress_smoke 1500 "$PYTHON" tools/regress.py --smoke --exe build3/farland.exe
else
    summary+=("regress_smoke=SKIP(build failed)")
    overall=1
fi

# 3a. draw path (regress --smoke runs --nodraw): 5 events drawn offscreen to their first battle, twice; not blank, no crash, stable hashes
if [ $built -eq 1 ]; then
    step draw_smoke 120 "$PYTHON" tools/draw_smoke.py --exe build3/farland.exe
else
    summary+=("draw_smoke=SKIP(build failed)")
fi

collect
line="check_all: ${summary[*]}"
if [ $overall -eq 0 ]; then
    echo "$line -> PASS"
else
    echo "$line -> FAIL (logs in $ROOT/$LOG)"
    # the first failure lines of each failed step, so a reader needs no log dump
    for item in "${summary[@]}"; do
        case $item in *=FAIL*)
            n=${item%%=*}
            echo "--- $n"
            { grep -m3 -E "^ *(FAIL|ERROR|Error|error|Traceback|Assertion)" "$LOG/$n.log" || grep -m3 -iE "fail|error|mismatch" "$LOG/$n.log" || tail -n 3 "$LOG/$n.log"; } 2>/dev/null | cut -c1-200
        ;; esac
    done
fi
exit $overall
