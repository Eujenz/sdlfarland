# usage: callers.py asmfile target_hex [ctx]  -> list call sites with preceding ctx lines
import sys,re
L=open(sys.argv[1]).read().split('\n')
t=sys.argv[2]; ctx=int(sys.argv[3]) if len(sys.argv)>3 else 6
for i,l in enumerate(L):
    if re.search(r'(call|jmp)\s+0x%s$'%t,l):
        print('--- %s'%l.split()[0])
        for j in range(max(0,i-ctx),i+1): print('   ',L[j])
