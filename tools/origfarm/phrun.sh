#!/bin/bash
# V35: port phases for the V28 / V29 + extras tables -> out/origfarm/results/ph_cur.json  (run from the repo root; python = py -3.13)
R=out/origfarm/results
py -3.13 tools/origfarm/compare.py tools/origfarm/jobs_v28v29.json --phases "$@" > $R/ph_a.txt
sleep 1.2
py -3.13 tools/origfarm/compare.py tools/origfarm/jobs_v33_extras.json --phases "$@" > $R/ph_b.txt
py -3.13 - <<'PY'
import glob, json, os
fs = sorted(glob.glob('out/origfarm/results/compare-*.json'), key=os.path.getmtime)[-2:]
rows = []
for f in fs:
    rows += json.load(open(f))
json.dump(rows, open('out/origfarm/results/ph_cur.json', 'w'))
PY
cat $R/ph_a.txt $R/ph_b.txt | grep -E "within|LONG|SHORT"
