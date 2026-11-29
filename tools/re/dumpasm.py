# full linear disassembly with string/import annotation -> file
import sys
from common import *
im=Img()
out=sys.argv[1]
strs={}
for m in re.finditer(rb'[\x20-\x7e]{3,}', im.data):
    strs[im.base+m.start()]=m.group().decode()
start,size=im.text
code=im.read(start,size)
f=open(out,'w')
def gen():
    off=0
    while off<len(code):
        got=False
        for ins in im.md.disasm(code[off:],start+off):
            got=True; off=ins.address+ins.size-start; yield ins
        if off<len(code):
            yield None if False else type('X',(),{'address':start+off,'mnemonic':'db','op_str':'0x%02x'%code[off],'size':1})()
            off+=1
for ins in gen():
    ops=ins.op_str
    note=''
    for m in re.finditer(r'0x([0-9a-f]{6,8})',ops):
        a=int(m.group(1),16)
        if a in im.imports: note=' ; '+im.imports[a][1]
        elif a in strs and 0x44b000<=a<0x46e000: note=' ; "%s"'%strs[a][:50]
    f.write("%08x  %-6s %s%s\n"%(ins.address,ins.mnemonic,ops,note))
