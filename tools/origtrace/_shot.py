import sys,os,time
sys.path.insert(0,'.')
import hd
n=int(sys.argv[1]); pid=int(sys.argv[2])
d=hd.Desktop('i%d'%n); d.attach(pid)
cap='../../out/origtrace/inst%d/capture'%n
b=set(os.listdir(cap)); d.key('C+F5'); time.sleep(1)
new=sorted(set(os.listdir(cap))-b); print(os.path.join(cap,new[-1]) if new else None)
