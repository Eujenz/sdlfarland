#!/bin/bash
# Quick local gate: build build3 (CMake + Ninja), then run the headless checks.
#   rules_test, ai_test (gcc, MSYS2 UCRT64) and `python tools/regress.py --smoke`.
# Usage (from any directory, MSYS2 bash or Git Bash): tools/check_all.sh
# Every farland.exe run uses SDL_VIDEODRIVER=offscreen and a timeout.
# Logs go to out/check_all/<step>.log. Prints one summary line; exit 0 only if all steps pass.

ROOT="$(cd "$(dirname "$0")/.." && pwd)" || exit 2
cd "$ROOT" || exit 2
export PATH=/c/msys64/ucrt64/bin:$PATH
export SDL_VIDEODRIVER=offscreen
LOG=out/check_all
mkdir -p "$LOG" out || exit 2

summary=()
overall=0

# step NAME TIMEOUT_SECONDS COMMAND...
step() {
    local name=$1 secs=$2
    shift 2
    timeout "$secs" "$@" > "$LOG/$name.log" 2>&1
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
step rules_test_build 300 gcc -std=c99 -O1 -Wall -o out/rules_test.exe tests/rules_test.c src/rules.c src/tables.c \
    src/res.c src/map.c src/stage.c src/video.c src/clock.c $(pkg-config --cflags --libs sdl2)
if [[ "${summary[*]}" != *"rules_test_build=FAIL"* ]]; then
    step rules_test 120 ./out/rules_test.exe
fi
step ai_test_build 300 gcc -std=c99 -Wall -Wextra -Isrc tests/ai_test.c src/ai.c src/rules.c src/stage.c src/tables.c \
    src/map.c src/res.c src/video.c src/apd.c src/clock.c -o out/ai_test.exe $(pkg-config --cflags --libs sdl2)
if [[ "${summary[*]}" != *"ai_test_build=FAIL"* ]]; then
    step ai_test 120 ./out/ai_test.exe
fi

# 3. smoke regression: first battle of every start event (needs a fresh build3/farland.exe)
if [ $built -eq 1 ]; then
    step regress_smoke 1500 python tools/regress.py --smoke --exe build3/farland.exe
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
