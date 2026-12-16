from cases import *
def ctl(row,opts=0,shape=0,fil=0,band=0):
 return row+f' {fil} {shape} {opts} {band}'
def inspect(ver='p2'):
 go(ver,'lin',[ctl(shot(k),5,7) for k in shots])
def ref():
 for tag,n,label in [('a',3072,'lo'),('b',6144,'hi')]:
  go('s1','ref'+tag,[ctl(job(label,14,n=6,steps=n,flags=2846,seed=277,route=1,cap=2))])
def sanity():
 go('s1','test',[ctl(job('slab',1,steps=128,flags=512+64+16)),ctl(job('empty',0,steps=144,flags=520)),ctl(job('s',6,steps=144,flags=520),3,7)])
def probes():
 for opts in (0,16):
  rows=[ctl(job('q'+str(w),14,w=w,h=24,steps=w,flags=(20<<21)+512+256+2048+8192+16,seed=277),opts) for w in (384,768,1536)]
  go('s1','tape'+str(opts),rows)
def grids():
 # Удельный источник постоянен. Убираем AP и локальные поправки света в контроле Mass.
 flags=512+16+8192+256+2048+16384
 for grid in [6,9,12]:
  go('s1','mass'+str(grid),[ctl(job('s'+str(scene),scene,steps=1536,flags=flags),2112) for scene in [1,6,14]]+[ctl(job('base',6,steps=1536,flags=flags+1024),2112)],grid=grid,lit=6)
 for opt in [16,2]:
  rows=([ctl(job('s'+str(scene),scene,steps=1536,flags=flags),2112+opt) for scene in [1,6,14]]+[ctl(job('base',6,steps=1536,flags=flags+1024),2112+opt)])
  for row in rows:go('s1','mass'+('continuous' if opt==16 else 'nested')+row.split()[0],[row])
 for lit in [6,9,12]:
  go('s1','lit'+str(lit),[ctl(job('s'+str(scene),scene,steps=1536,flags=flags+4096+8)) for scene in [1,6,14]],lit=lit)
 go('s1','filter',[ctl(job('k'+str(k),6,steps=1536,flags=flags+4096+8),fil=k) for k in range(3)]+[ctl(job('g'+str(sun)+'k'+str(k),6,steps=48,flags=512+4096+(8<<21),sun=sun),fil=k) for k in range(3) for sun in (6,28)])
def hd(ver='p2',steps=None,opts=5):
 for k in ['side','storms','sparse']:
  go(ver,'hd'+k,[ctl(shot(k,1920,3,steps),opts,7)])
if __name__=='__main__':
 for key in sys.argv[1:]:
  print(budget(),key,flush=True)
  {'sanity':sanity,'inspect':inspect,'ref':ref,'probes':probes,'grids':grids,'hd':hd}[key]()
