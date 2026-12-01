"""python v1shot.py INST PID : Ctrl+F5 screenshot of a running instance of this worktree (out/origtrace/instN/capture)."""
import sys, os, time
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import hd
n, pid = sys.argv[1], int(sys.argv[2])
d = hd.Desktop('x'); d.name = 'ot_i' + n; d.attach(pid)
cap = os.path.join(os.path.dirname(os.path.dirname(here)), 'out', 'origtrace', 'inst%s' % n, 'capture')
b = set(os.listdir(cap)); d.key('C+F5'); time.sleep(1)
print([os.path.join(cap, x) for x in sorted(set(os.listdir(cap)) - b)])
