#!/bin/bash
# V2: offscreen FS2 soak of start events N (turbo, 60 virtual minutes, data COPY under out/soak_v2/, deleted afterwards).
#   tools/v2_soak.sh 2 3 4 15 16 17      (build dir: $FARLAND_BUILD, default build2)
export PATH=/c/msys64/ucrt64/bin:$PATH SDL_VIDEODRIVER=offscreen
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/../../../gamedata/FS2"
[ -d "$SRC" ] || SRC="C:/Users/USER/Documents/Farland Saga/gamedata/FS2"
OUT="$ROOT/out/soak_v2"
EXE="$ROOT/${FARLAND_BUILD:-build2}/farland.exe"
mkdir -p "$OUT"
for n in "$@"; do
  (
    d="$OUT/d$n"
    rm -rf "${d:?}"
    mkdir -p "$d"
    cp -r "$SRC" "$d/FS2"
    cd "$OUT" || exit 1
    timeout 1500 "$EXE" "d$n/FS2" --fs2 --event "$n" --autoplay --autobattle --turbo --max-ms 3600000 2>&1 | grep -v "^audio\|^apd" > "soak_$n.log"
    echo "rc=${PIPESTATUS[0]}" >> "soak_$n.log"
    rm -rf "${d:?}"
  ) &
done
wait
