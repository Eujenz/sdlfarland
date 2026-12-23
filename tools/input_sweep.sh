#!/bin/bash
# In-process input sweep: one farland process opens every UI screen and modal box of one game and clicks every registered
# button with real SDL mouse events (src/selftest_input.c, docs/testing/ui-flows.md "Input sweep").
# Usage: tools/input_sweep.sh <1|2> [farland.exe]       prints `input-sweep: N buttons, F fail` + one line per failure
# Needs the game data root (folder holding gamedata/ and manual_verify/saves/): FS_BASE, else found above the checkout.
# The sweep WRITES saves (overwrite box), so it works on a throw-away copy of the kit saves (out/input_sweep/saves<N>) via
# FARLAND_SAVE_DIR; without the kit it prints SKIP and exits 3.  Exit 0 = pass, 1 = failures, 2 = setup problem.
ROOT="$(cd "$(dirname "$0")/.." && pwd)" || exit 2
cd "$ROOT" || exit 2
for d in /c/msys64/ucrt64/bin /ucrt64/bin; do [ -d "$d" ] && export PATH="$d:$PATH"; done
G=${1:-1}
EXE=${2:-build3/farland.exe}
BASE="$FS_BASE"
if [ -z "$BASE" ]; then
    d="$ROOT"
    while [ -n "$d" ] && [ "$d" != "/" ]; do
        [ -d "$d/gamedata" ] && BASE="$d" && break
        d="$(dirname "$d")"
    done
fi
if [ -z "$BASE" ]; then
    d="$(cd "$(git rev-parse --git-common-dir 2>/dev/null)/.." 2>/dev/null && pwd)"
    while [ -n "$d" ] && [ "$d" != "/" ]; do
        [ -d "$d/gamedata" ] && BASE="$d" && break
        d="$(dirname "$d")"
    done
fi
[ -n "$BASE" ] || { echo "input-sweep: data root not found; set FS_BASE"; exit 2; }
SAVES="$BASE/manual_verify/saves/fs$G"
if [ ! -f "$SAVES/SAVE00.DAT" ]; then
    echo "input-sweep: SKIP (no $SAVES: the kit saves are the start states)"
    exit 3
fi
if [ "$G" = 2 ]; then GD="$BASE/gamedata/FS2"; FS2ARG=--fs2; else GD="$BASE/gamedata/FS"; FS2ARG=; fi
OUT="$ROOT/out/input_sweep/saves$G"
rm -rf "$OUT"
mkdir -p "$OUT" || exit 2
cp "$SAVES"/*.DAT "$OUT"/ || exit 2
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy FARLAND_SAVE_DIR="$OUT"
timeout 300 "$EXE" "$GD" $FS2ARG --turbo --selftest-input 2>"$ROOT/out/input_sweep/stderr$G.txt"
rc=$?
[ $rc -eq 124 ] && echo "input-sweep: timeout"
exit $rc
