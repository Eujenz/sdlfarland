# Agent notes

Only what the automated checks cannot catch. The rest is enforced by `tools/lint_repo.py`, CMake and `tools/check_all.sh`.

- Build (MSYS2 UCRT64; put /c/msys64/ucrt64/bin first on PATH, or farland.exe exits with rc 127): `cmake -S . -B build -G Ninja && cmake --build build`
- Gate before finishing: `bash tools/check_all.sh` (finds the game data above the checkout by itself).
- Game data and CD images are read-only: never write into them.
- farland.exe test runs use `SDL_VIDEODRIVER=offscreen` and `--turbo`.
