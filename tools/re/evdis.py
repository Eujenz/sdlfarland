"""Event-script (EVENTnn.DAT) disassembler / validator for FS1.
Header: repeated  NUL-terminated label + u32 offset  ... terminated by 0xFF.
Body  : stream of  0xFF <opcode> <args...>. Int = int8, or 0x80 + int32 LE. Str = NUL-terminated.
usage: evdis.py file.dat [-v]    (no -v: only report parse status)
"""
import sys, struct, glob
# arg grammar per opcode: I=int, S=cstring, T=text (cstring), L=1-letter+NUL
G = {1:'I',2:'I',3:'I',4:'IL',5:'IL',6:'S',7:'IS',8:'ISI',9:'',10:'I',11:'I',12:'II',13:'I',14:'I',15:'II',16:'S',
     17:'I',18:'IIIII',19:'SIII',20:'III',21:'I',22:'II',23:'II',24:'I',25:'ISS',26:'I',27:'',28:'III',29:'',30:'',
     31:'II',32:'S',33:'I',34:'',35:'',36:'',37:'II',38:'III',39:'IS',40:'IS',41:'SI',42:'SI',43:'SI',44:'SI',
     45:'',46:'S',47:'',48:'',49:'',50:'SI',51:'',52:'I',53:''}
# sub-commands of opcode 0 (see docs): string of arg kinds
SUB = {1:'',2:'I',3:'II',4:'',5:'II',6:'',7:'',8:'',9:'I',10:'',11:'',12:'',13:'I',14:'',15:'I',16:'I',17:'I',18:'I',19:'I',
       20:'',21:'',22:'',23:'',24:'I',25:'',26:'II',27:'',28:'I',29:'',30:'',31:'I',32:'I',33:'I',34:'I',35:'',36:'',37:'',
       38:'',39:'I',40:'I',41:'I',42:'I',43:'',44:'',45:'I',46:'I',47:'',48:'I',49:'I',50:'',51:'S',52:'I',53:'',54:'I',55:''}
def rint(b,p):
    if b[p]==0x80: return struct.unpack_from('<i',b,p+1)[0],p+5
    v=b[p]; return (v-256 if v>127 else v),p+1
def rstr(b,p):
    q=b.index(b'\0',p); return b[p:q],q+1
def parse(b, verbose=False):
    p=0; labels={}
    while b[p]!=0xff:
        q=b.index(b'\0',p); labels[b[p:q].decode()]=struct.unpack_from('<I',b,q+1)[0]; p=q+5
    start=p; out=[]
    ends=sorted(labels.values())
    p=start
    # decode linearly
    while p<len(b):
        if b[p]!=0xff: return out,p,'desync(non-FF byte %02x)'%b[p],labels
        op=b[p+1]; p+=2; args=[]
        try:
            if op==0:
                n,p=rint(b,p); args=['sub%d'%n]
                for k in SUB.get(n,'?'):
                    if k=='I': v,p=rint(b,p); args.append(v)
                    else: s,p=rstr(b,p); args.append(s)
            elif op==0xff: pass            # opcode -1 falls to the default branch == END
            elif op==49:                   # unit-selection dialog: ints until <=0
                while True:
                    v,p=rint(b,p); args.append(v)
                    if v<=0: break
            elif op in G:
                for k in G[op]:
                    if k=='I': v,p=rint(b,p); args.append(v)
                    elif k=='L':
                        if args[0]!=0: s,p=rstr(b,p); args.append(s)
                    else: s,p=rstr(b,p); args.append(s)
            else: return out,p,'unknown opcode %02x'%op,labels
        except Exception as e: return out,p,'overrun',labels
        out.append((p,op,args))
    return out,p,'ok',labels
if __name__=='__main__':
    files=[f for a in sys.argv[1:] if a!='-v' for f in glob.glob(a)]
    for f in files:
        b=open(f,'rb').read()
        out,p,st,lab=parse(b)
        print(f.replace('/', chr(92)).split(chr(92))[-1],len(b),'ops',len(out),st,'@%x'%p)
        if '-v' in sys.argv:
            for q,op,a in out: print('  %04x op%02x %s'%(q,op,a))
