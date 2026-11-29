from common import *
import sys
im=Img()
for a in sys.argv[1:]:
    v=int(a,16); pat=struct.pack('<I',v)
    for m in re.finditer(re.escape(pat), im.data):
        print(a,'found at %x'%(im.base+m.start()))
