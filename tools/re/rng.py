# usage: rng.py asm start end  -> compact one-line-ish view of an address range
import sys,textwrap
L=open(sys.argv[1]).read().split('\n')
a=int(sys.argv[2],16); b=int(sys.argv[3],16)
out=[]
for l in L:
    if not l: continue
    v=int(l.split()[0],16)
    if a<=v<b and 'add    esp' not in l:
        out.append(l[10:].strip().replace('dword ptr ','').replace('byte ptr ','b:').replace('word ptr ','w:'))
print('## %x-%x'%(a,b))
print(textwrap.fill(' | '.join(out),230))
