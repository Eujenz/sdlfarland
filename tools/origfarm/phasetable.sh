#!/bin/bash
# V34: port timeline per step against the original's (guest ms from the wave-buffer set).  usage: tools/origfarm/phasetable.sh <orig results.json> [<vclock|--real>]
# run from the repo root; needs the DB, the layouts and the orig wav results (out/origfarm/results/v34_wav_*.json)
set -e
R=out/origfarm/results
python tools/origfarm/compare.py tools/origfarm/jobs_v28v29.json --phases $2 > /dev/null
sleep 1.2   # the result files are named by the second
python tools/origfarm/compare.py tools/origfarm/jobs_v33_extras.json --phases $2 > /dev/null
python - <<'PY'
import glob, json, os
fs = sorted(glob.glob('out/origfarm/results/compare-*.json'), key=os.path.getmtime)[-2:]
rows = []
for f in fs:
    rows += json.load(open(f))
json.dump(rows, open('out/origfarm/results/ph_cur.json', 'w'))
PY
python tools/origfarm/origphases.py "$1" --ph $R/ph_cur.json --json $R/ph_orig_cur.json
