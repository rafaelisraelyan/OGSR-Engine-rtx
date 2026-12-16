from bench import *
from analyze import Image
def option(scene):
 return 261+(2 if scene in [1,3,6] else 0)
def png(ver,k):
 r=root/'runs'/(ver+'hd'+k)
 f=r/(k+'-0.rgb')
 a=Image.frombytes("RGB",(1920,1080),f.read_bytes())
 a.save(root/'media'/(ver+k+'.png'))
 print(k,(r/(k+'.csv')).read_text().splitlines()[-1].split(',')[2:10],flush=True)
def candidate(ver,fast=False):
 steps={'side':192,'storms':176,'sparse':176} if fast else {}
 go(ver,'lin',[ctl(shot(k),option(shots[k][0]),7) for k in shots])
 for k in ['side','storms','sparse']:
  go(ver,'hd'+k,[ctl(shot(k,1920,3,steps.get(k)),option(shots[k][0]),7)])
  png(ver,k)
def tapes():
 for opt in [0,16]:
  for n in [768,1536]:
   go('s2','deep'+str(opt)+'n'+str(n),[ctl(job('tile'+str(i),14,w=n,h=24,steps=n,flags=(20<<21)+512+256+2048+8192+16,seed=277),opt+(i<<12)) for i in range(4)])
def variants(ver):
 go(ver,'mult',[ctl(job(k+str(m),a,steps=320,flags=520),0,m) for k,a in [('cu',1),('cb',14),('mix',6)] for m in (0,8,7)])
 go(ver,'cost',[ctl(job('s'+str(s)+'d'+str(d),s,steps=192,flags=520+(d<<21)),option(s),7) for s in (1,6,14) for d in (1,17,18)])
 go(ver,'skip',[ctl(job('s'+str(s)+'k'+str(k),s,steps=192,flags=520+k),option(s),7) for s in (1,6,14) for k in [0,2048]])
def gbv(ver):
 for g in ['gf','gm']:
  rows=(old/'runs'/(g+'18')/'jobs.txt').read_text().splitlines()
  go(ver,g+"2",[ctl(row,271+1024,7) for row in rows],mode='gbv')
def series(ver):
 for n in [1,6,14]:
  # Световая и пространственная сетки фиксированы. Высокая частота выборки без DDA.
  def part(name,steps,flags):
   return ctl(job(name,n,n=8,steps=steps,seed=601,flags=8+flags,route=1,cap=2),option(n)+8,7)
  go(ver,'q'+str(n),[part('lo',1536,2064)])
  go(ver,'r'+str(n),[part('hi',3072,2064)])
  go(ver,'h'+str(n),[part('raw',192,0),part('res',192,1),part('dense',512,0)])
def movement(ver):
 for a,sc in [(12,1),(13,1),(14,6),(2,14),(11,6),(8,14)]:
  go(ver,'move'+str(a),[ctl(job('hist',sc,n=8,steps=192,flags=9,route=a,cap=2,dt=0 if a in [12,13,14] else .08),option(sc)+8+1024,7),ctl(job('raw',sc,n=8,steps=192,flags=8,route=a,cap=2,dt=0 if a in [12,13,14] else .08),option(sc)+8+1024,7)])
  if a in (12,13,14):
   go(ver,'lod'+str(a),[ctl(job('fine',sc,n=8,steps=512,flags=8,route=a,cap=2,dt=0),option(sc)+8+1024-5,7)])
if __name__=='__main__':
 for key in sys.argv[1:]:
  if key=='tapes':tapes()
  elif key=='grids':grids()
  else:
   algo,ver=key.split('-')
   dict(candidate=candidate,quick=lambda v:candidate(v,True),variants=variants,gbv=gbv,series=series,movement=movement)[algo](ver)
  print(budget(),flush=True)

