import re,sys
L=open(sys.argv[1]).read().split('\n')
for i,l in enumerate(L):
    if 'call   0x43dc46' in l:
        k=None
        for j in range(i-1,max(0,i-16),-1):
            m=re.search(r'push   (.*)$',L[j])
            if m and 'ebp' not in m.group(1) or (m and 'ebp' in m.group(1) and False):
                k=m.group(1);break
        print(l.split()[0],k)
