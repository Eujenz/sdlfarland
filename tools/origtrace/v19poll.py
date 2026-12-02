"""V19: v18poll.py's effect-buffer poller on the TARGETED FS2 spell steps of v13scen.py (v13drive.py main) - same arguments as v13drive.py.

  python v19poll.py --inst 152 --steps out/v19/t2_steps.json --layout out/v19/t2_SAVE30.DAT --out out/v19/ot2 [--only 1,4,5]

<out>.poll.jsonl as written by v18poll.py (FS2: no --game argument, the default 2 is used)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v18poll  # noqa: E402,F401  (patches v13drive.Orig)
import v13drive  # noqa: E402

if __name__ == '__main__':
    v13drive.main()
