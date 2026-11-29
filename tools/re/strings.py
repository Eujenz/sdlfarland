from common import *
im=Img()
# strings in .rdata/.data (min len 3), print va + text; plus xref list from text
data=im.data
res=[]
for m in re.finditer(rb'[\x20-\x7e]{3,}', data):
    va=im.base+m.start()
    if va>=0x46e000: continue
    res.append((va,m.group().decode()))
# xrefs: scan text for imm32 operands equal to string va
text=im.read(im.text[0], im.text[1])
strset={va for va,_ in res}
xr={}
for i in range(len(text)-3):
    v=struct.unpack_from('<I',text,i)[0]
    if v in strset: xr.setdefault(v,[]).append(im.text[0]+i)
if __name__=='__main__':
    for va,s in res:
        print("%08x %s %s"%(va, s[:90], ' '.join('%x'%x for x in xr.get(va,[])[:6])))
