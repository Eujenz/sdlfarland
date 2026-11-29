import sys
from common import *
path=sys.argv[1] if len(sys.argv)>1 else EXE
pe=pefile.PE(path)
names={pefile.RESOURCE_TYPE.get(k,k):k for k in pefile.RESOURCE_TYPE}
def nm(e):
    return e.name.__str__() if e.name else e.id
for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    tn=pefile.RESOURCE_TYPE.get(t.id,str(nm(t))) if t.id else str(t.name)
    for r in t.directory.entries:
        for l in r.directory.entries:
            print(tn, nm(r), 'size',l.data.struct.Size)
