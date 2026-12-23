r"""Find the FS2 address of an FS1 global by matching the instruction window around each reference (how the A2 table of
origstate.py was derived).  Needs two disassemblies from tools/re/dumpasm.py (FS_EXE selects the exe):

    FS_EXE=<gamedata\FS\FS.EXE>  .venv-re\Scripts\python tools\re\dumpasm.py out\fs1.asm
    FS_EXE=<gamedata\FS2\FS.EXE> .venv-re\Scripts\python tools\re\dumpasm.py out\fs2.asm
    python tools/origtrace/a2_match.py out/fs1.asm out/fs2.asm 3 45de6c 45cf8c ...      (window radius, FS1 addresses in hex)

Prints the FS2 candidates with their vote counts (the number of matching reference windows); the best one is almost always
right, verify with the code (docs/engine/fs2.md) or live."""
import re,sys,collections
def load(p):
    L=[]
    for l in open(p):
        a,rest=l.rstrip('\n').split('  ',1)
        L.append((int(a,16),rest))
    return L
f1=load(sys.argv[1]); f2=load(sys.argv[2])
rx=re.compile(r'0x(4[0-9a-f]{5})\b')
def norm(r):
    return re.sub(r'0x[0-9a-f]{5,8}','A',r.split(' ;')[0])
def index(L):
    d=collections.defaultdict(list)
    for i,(a,r) in enumerate(L):
        for m in rx.finditer(r.split(' ;')[0]):
            d[int(m.group(1),16)].append(i)
    return d
i1=index(f1); i2=index(f2)
# signature of window
W=int(sys.argv[3]) if len(sys.argv)>3 else 3
def sig(L,i,w):
    return tuple(norm(L[j][1]) for j in range(max(0,i-w),min(len(L),i+w+1)))
sigs2=collections.defaultdict(list)
for i,(a,r) in enumerate(f2):
    for m in rx.finditer(r.split(' ;')[0]):
        sigs2[sig(f2,i,W)].append((int(m.group(1),16),i))
def find(addr1,w=W):
    votes=collections.Counter()
    for i in i1[addr1]:
        s=sig(f1,i,w)
        # which operand position? take same token index
        for (a2,j) in sigs2.get(s,[]):
            # check same slot: matching operand pattern in the center instruction
            votes[a2]+=1
    return votes
if __name__=='__main__':
    for a in sys.argv[4:]:
        a=int(a,16)
        print(hex(a),len(i1[a]),[(hex(k),v) for k,v in find(a).most_common(4)])
