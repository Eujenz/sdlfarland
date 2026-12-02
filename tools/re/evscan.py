import os
import glob,collections,sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fsroot
D=os.path.join(fsroot.gamedata(), 'FS', 'DATA', 'EVENT*.DAT')
ops=collections.defaultdict(list)
for f in sorted(glob.glob(D)):
    b=open(f,'rb').read()
    p=0
    while b[p]!=0xff: p=b.index(b'\0',p)+5
    p+=1
    # scan: split on 0xff followed by opcode<=0x35 heuristically
    i=p
    while i<len(b):
        if b[i]==0xff and i+1<len(b) and b[i+1]<=0x35:
            j=i+2
            while j<len(b) and not (b[j]==0xff and j+1<len(b) and b[j+1]<=0x35): j+=1
            ops[b[i+1]].append(b[i+2:j])
            i=j
        else: i+=1
for op in sorted(ops):
    l=ops[op]
    print("op %02x n=%d"%(op,len(l)), [x[:24] for x in l[:3]])
