# Summarize handler ranges reached through a jump table.
# usage: summ.py asmfile tablebase_hex count [first_index]
# For each table entry prints: address, length, number of script-stream reads
# (ReadInt 0x40e7db / ReadUnit 0x40e835 in FS1), string skips, other callees, APIs, string literals.
import sys, re
sys.path.insert(0, '.')
from common import *

asm, base, n = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3])
first = int(sys.argv[4]) if len(sys.argv) > 4 else 0
READINT, READUNIT = '0x40e7db', '0x40e835'
if len(sys.argv) > 6:
    READINT, READUNIT = sys.argv[5], sys.argv[6]
im = Img()
L = [l for l in open(asm).read().split('\n') if l]
idx = {l.split()[0]: i for i, l in enumerate(L)}
t = [struct.unpack('<I', im.read(base + 4 * i, 4))[0] for i in range(n)]
order = sorted(set(t))
for k, a in enumerate(t):
    nxt = [x for x in order if x > a]
    end = nxt[0] if nxt else a + 400
    i = idx.get('%08x' % a)
    if i is None:
        continue
    seg = []
    while i < len(L) and int(L[i].split()[0], 16) < end:
        seg.append(L[i]); i += 1
    calls, api, strs = [], [], []
    for x in seg:
        m = re.search(r'call\s+(0x[0-9a-f]+)\s*$', x)
        if m: calls.append(m.group(1))
        m = re.search(r'call\s+dword ptr .*; (\w+)\s*$', x)
        if m: api.append(m.group(1))
        m = re.search(r'"([^"]+)"', x)
        if m: strs.append(m.group(1))
    ri = calls.count(READINT); ru = calls.count(READUNIT)
    o = [c for c in calls if c not in (READINT, READUNIT, '0x446040')]
    print("%2d @%x L%-4d int=%d unit=%d | %s | %s | %s" % (
        k + first, a, end - a, ri, ru, ' '.join(dict.fromkeys(o)), ' '.join(dict.fromkeys(api)), strs))
