from run import *
import msvcrt
old=root.parent/'V-DYNAMIC-WEATHER-MASTER-FIX-02'
def row(name,s,o=0,f=0,k=192,n=1,route=1,seed=601,w=160,h=90,base=None,band=0,**kw):
 options=(261 if s==14 else 263) if base==None else base
 return job(name,s,w=w,h=h,n=n,steps=k,flags=520|f,route=route,seed=seed,cap=kw.pop('cap',2),**kw)+f' 0 7 {options|o} {band}'
def batch(v,tag,rows,**kw):
 d=root/'runs'/(v+tag)
 if d.exists():
  assert json.loads((d/'receipt.json').read_text())['state']=='PASS' and (d/'jobs.txt').read_text().splitlines()==rows
  return
 with (root/'tmp/queue.lock').open('a+b') as handle:
  handle.seek(0);msvcrt.locking(handle.fileno(),msvcrt.LK_NBLCK,1)
  run(v,v+tag,rows,**kw)
def probe():
 for s in (1,6,14):
  pack=[row(key,s,o,f,k) for key,o,f,k in [('raw',0,0,192),('old',0,0,176 if s!=6 else 192),('ref',0,2064,3072),('mid',4096,0,192),('noskip',0,2048,192),('noexit',8192,0,192),('const',65536,0,192),('fixed',0,16,192),('strat',524288,0,192),('stbn',16384,0,192),('wide',32768,0,192),('small',131072,0,192),('dense',0,0,512),('noloc',0,16384,192),('nolocr',0,18448,3072),('flat',0,1024,192),('flatr',0,3088,3072),('fl',0,17408,192),('flr',0,19472,3072)]]
  batch('probe','a'+str(s),pack)
def noise():
 for s in (1,6,14):
  for part,keys in enumerate([[('mid',4096),('wide',32768),('stbn',16384)],[('base',0),('strat',524288),('small',131072)]]):
   batch('probe','n'+str(s)+'p'+str(part),[row(key,s,opt,k=192,n=8) for key,opt in keys])
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
