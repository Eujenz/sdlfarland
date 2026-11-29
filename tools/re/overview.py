from common import *
im=Img()
pe=im.pe
print("base %x entry %x"%(im.base, pe.OPTIONAL_HEADER.AddressOfEntryPoint+im.base))
for s in pe.sections: print(s.Name, hex(im.base+s.VirtualAddress), hex(s.Misc_VirtualSize), hex(s.SizeOfRawData), hex(s.Characteristics))
for e in pe.DIRECTORY_ENTRY_IMPORT:
    print(e.dll.decode(), ', '.join(i.name.decode() if i.name else str(i.ordinal) for i in e.imports))
