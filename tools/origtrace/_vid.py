import sys,os,time
sys.path.insert(0,'.')
import hd
n=int(sys.argv[1]); pid=int(sys.argv[2]); secs=float(sys.argv[3])
d=hd.Desktop('i%d'%n); d.attach(pid)
cap='../../out/origtrace/inst%d/capture'%n
b=set(os.listdir(cap)); d.key('C+A+F5'); time.sleep(secs); d.key('C+A+F5'); time.sleep(1.5)
print(sorted(set(os.listdir(cap))-b))
