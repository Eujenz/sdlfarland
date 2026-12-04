#!/bin/bash
# V34: the FXT block (stage / pose / clock / wave / entry events) of ONE job step in the port.  usage: tools/origfarm/portfxt.sh <jobs.json> <step id> [grep pattern]
python tools/origfarm/compare.py "$1" --only "$2" > /dev/null
g=${2:0:3}; n=1; [ "$g" = "fs2" ] && n=2
python - "$n" "$3" <<'PY'
import sys, re
n, pat = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else ''
seen = False
for ln in open('out/origfarm/cmp/g%s_0.log' % n, errors='replace'):
    if ln.startswith('FXT') and re.search(pat or '.', ln):
        print(ln.rstrip())
    if ln.startswith('SEQ '):
        break
PY
