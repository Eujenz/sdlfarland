"""v13probe.py INST [keys...]: attach to a served instance, optionally press keys, print the battle state (debug aid)."""
import sys
import time
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from v3lib import Orig  # noqa: E402

o = Orig(int(sys.argv[1]), 2, out=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'out', 'v13', 'probe0.jsonl'))
time.sleep(2)
for k in sys.argv[2:]:
    o.keys(k)
    time.sleep(1.5)
s = o.last.get('s')
print({k: s.get(k) for k in ('mode', 'mode_raw', 'ev', 'turn', 'ui', 'phase', 'sel', 'pc', 'label', 'say')} if s else None)
print('ui', o.ui(), hex(o.m.u16(0x47020c)))
o.close()
