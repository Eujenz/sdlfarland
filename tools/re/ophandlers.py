# summarize each script-opcode handler: byte-stream reads, callees, strings
import sys,re
asm=sys.argv[1]
L=open(asm).read().split('\n')
idx={l.split()[0]:i for i,l in enumerate(L) if l}
table=[int(x,16) for x in """40c6f3 40c717 40c734 40c772 40c7b3 40c94f 40cb04 40ce83 40cfc2 40d0b9 40d0db 40d116 40d1a4 40d217 40d28b 40d2be 40d2fe 40d397 40d43a 40d4f5 40d530 40d735 40d76a 40d7b0 40d7f1 40d85f 40da0c 40da32 40da73 40daca 40dc4d 40dcbe 40ddbf 40cef5 40de6c 40de89 40e52c 40df49 40dff1 40dd2a 40dd2a 40e05d 40e11f 40e196 40e20d 40e2a9 40dd97 40de53 40e2bf 40e303 40e327 40e484 40e4cf 40db7a""".split()]
order=sorted(set(table))
for op,a in enumerate(table):
    nxt=[x for x in order if x>a]
    end=nxt[0] if nxt else 0x40e6a4
    # handler may jump around; just use the linear range (cap)
    seg=[]
    i=idx['%08x'%a]
    while i<len(L) and int(L[i].split()[0],16)<end: seg.append(L[i]); i+=1
    nread=sum('call   0x40e7db' in s for s in seg)
    callees=[]
    for s in seg:
        m=re.search(r'call\s+(0x[0-9a-f]+)$',s)
        if m and m.group(1)!='0x40e7db': callees.append(m.group(1))
        m=re.search(r'; (\w+)$',s)
        if 'call' in s and m and 'dword ptr' in s: callees.append(m.group(1))
    strs=re.findall(r'"([^"]+)"',' '.join(seg))
    print("op %2d (0x%02x) @%x len=%d reads=%d  calls=%s %s"%(op,op,a,end-a,nread,' '.join(dict.fromkeys(callees)),strs))
