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

## Current state and stop rule

- 1.0 is code-complete: every automated check passes. What is left is the owner's own work (a full FS1 + FS2 playthrough and `docs/testing/manual-checklist-next.md` H1-H7). No new features since v1.0.5; only fix what players report.
- Fix only differences a player can see or feel: wrong numbers (damage, EXP, hit / miss), wrong or missing animations, poses and effects, things left on screen, crashes, hangs, timing off by roughly 100 ms or more.
- Anything below that line (1 px rounding, sub-frame or sub-entry timing, DOSBox frame-rate or load stalls, harness artefacts) goes into `docs/known-differences.md` as one line. No `src/` change and no new V round for it.

## Reading budget

- `docs/archive/` holds the development history (roadmap, soak reports, V1-V37 reports). Do not read it unless the task names a report. New documents go into `docs/engine/`, `docs/formats/` or `docs/testing/`, and into the index `docs/README.md`.
- Screenshots: never read a whole PNG / BMP. Print numbers first (`tools/pixdiff.py`, or a short PIL / numpy script that prints the differing region and pixel counts). If you must look, crop the region and read only the crop: `python -c "from PIL import Image; Image.open('A.png').crop((x0,y0,x1,y1)).resize((w*2,h*2)).save('out/crop.png')"`.
- Source and logs: `grep -n` first, then read at most about 80 lines around the hit. Scripts print summaries (counts, first few failures), never whole dumps.

## Delegating work

- Do it in the main session when it already holds the context. Spawn an agent only for real parallel work or to keep the main context from overflowing. Continue an agent that already knows the topic (SendMessage) instead of starting a new one, and batch tasks of the same kind into one agent.
- Brief template (every field filled, so the agent does not explore):
  - Goal: one sentence, plus the player-visible symptom.
  - Files: paths, functions, line ranges to change.
  - Reference: the doc section or capture to compare with (`docs/agent-map.md` row, `docs/testing/captures.md` entry).
  - Check: the exact command that must pass (usually `bash tools/check_all.sh` plus one targeted check).
  - Report: pass / fail counts and one line per failure; no logs, no screenshots.
  - Limits: the stop rule and reading budget above.
- After a delegated task, `python tools/agent_cost.py` shows its first-call context, peak and the tool results that cost most.

## Finishing a session

- Before ending, every branch you made is merged or deleted, and its worktree removed (`git worktree remove`, then delete any leftover folder under `.claude/worktrees/`). Nothing is left half-done without a line in `docs/known-differences.md`.
- Commit messages: Conventional Commits in English, `type(scope): subject` (feat, fix, docs, test, refactor, perf, chore, build, ci); a milestone tag goes in the body.
- `tools/` is frozen after 1.0: change it only when the gate itself is broken or reports false failures.
