from field import *
def deeper(v):
 for s in (1,6,14):
  batch(v,'deep'+str(s),[row(key+'3072',s,k=3072,w=96,h=54,base=64|extra,f=3088,seed=277) for key,extra in [('coarse',0),('local',32),('full',262176),('truth',16)]])
def hd(v,keys=('side','sparse','storms','mixed','partly','clear')):
 for k in keys:
  a=(old/'runs'/('p7'+('match' if k in ('side','sparse','storms') else 'hd')+k)/'jobs.txt').read_text().split()
  s=int(a[5])
  a[7]='320';a[22]=str(settings(s)|quality if s else 0)
  batch(v,'hd'+k,[' '.join(a)])
def brief(v):hd(v,('side','sparse','storms'))
def check(v):
 for s in (1,6,14):
  rows=[row(key,s,k=320,base=settings(s)|o,f=f) for key,o,f in [('work',quality,0),('skipoff',quality,2048),('complete',quality|8192,0),('strong',16384,0),('base',0,0)]]
  batch(v,'d'+str(s),rows)
if __name__=='__main__':
 for i in sys.argv[2:]:globals()[i](sys.argv[1])
