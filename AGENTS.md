# Agent notes

Only what the automated checks cannot catch. The rest is enforced by `tools/lint_repo.py`, CMake and `tools/check_all.sh`.

- Read `docs/agent-map.md` before exploring (subsystem -> source -> doc, verification tools, original-game evidence, addresses).
- Build (MSYS2 UCRT64; put /c/msys64/ucrt64/bin first on PATH, or farland.exe exits with rc 127): `cmake -S . -B build -G Ninja && cmake --build build`
- Gate before finishing: `bash tools/check_all.sh` (finds the game data above the checkout by itself).
- Game data and CD images are read-only: never write into them.
- farland.exe test runs use `SDL_VIDEODRIVER=offscreen` and `--turbo`.

## Verification: fast path first

When a faster check covers the case, use it; the slow path needs a stated reason.

| Need | Use | Not (old path) |
|---|---|---|
| Any farland.exe run | `SDL_VIDEODRIVER=offscreen` + `--turbo` (a PreToolUse hook blocks runs without them; `--realtime` only for a real-time timing check, with the reason) | windowed or real-time runs |
| UI input and bar rendering | in-process self-test (input sweep, bar boundary test in `check_all.sh`) | one uiflow flow per case, screenshots read by an agent |
| Story / battle state vs the original | `tools/origtrace` state diffs, `tools/regress.py --full` | screenshot comparisons |
| Reporting | pass / fail counts, one line per failure; screenshots only of failures | full logs or screenshots pasted into context |

The hook script is `tools/hooks/guard_farland.py`; it is registered in the local `.claude/settings.json` (ignored by git).
