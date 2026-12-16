from bench import *
def verify():
 from analyze import write,np,read
 rows=[]
 for k in ('clear','sparse','partly','mixed','storms','side'):
  ref='p5'+('hd' if k in ('sparse','side','storms') else 'equal')+k
  a=root/'runs'/ref;b=root/'runs'/('p7hd'+k)
  assert (a/(k+'.params')).read_bytes()==(b/(k+'.params')).read_bytes()
  def values(d):
   p=np.fromfile(d/(k+'-0.rgb'),'u1').reshape(-1,3)
   c=list(csv.DictReader((d/(k+'.csv')).read_text().splitlines()))[0]
   return p.astype(int),float(c['total']),int(c['bytes'])/2**20
  x,t,r=values(a);y,u,q=values(b)
  rows.append(dict(scene=k,changed=np.any(x!=y,axis=1).sum(),maxCode=abs(x-y).max(),oldMS=t,ms=u,oldMiB=r,MiB=q))
 print(rows)
 write('compact.csv',rows)
def gpu():
 for k in ('side','storms','sparse','mixed','partly','clear'):
  ref='p5'+('hd' if k in ('sparse','side','storms') else 'equal')+k
  go('p7','hd'+k,(root/'runs'/ref/'jobs.txt').read_text().splitlines())
 verify()
def test():
 rows=[]
 for tag in ('gf','gm'):
  for line in (old/'runs'/(tag+'18')/'jobs.txt').read_text().splitlines():
   a=line.split()
   a[8]=str((int(a[8])|512)&~1)
   rows.append(ctl(' '.join(a),263,7))
 go('p7','gboth',rows,mode='gbv')
def visual():
 go('p7','lin',(root/'runs/p5lin/jobs.txt').read_text().splitlines())
 for scene in [1,6,14]:
  opts=261 if scene==14 else 263
  go('p7','new'+str(scene),[ctl(job('raw',scene,n=8,steps=192 if scene==6 else 176,flags=520,seed=601,route=1,cap=2),opts,7)])
def resolve():
 go('p4','gfslow',[ctl(job('slow',6,80,45,n=3,steps=80,flags=9,route=11,cap=2),271,7)],mode='gbv')
if __name__=='__main__':
 for key in sys.argv[1:]:dict(gpu=gpu,test=test,visual=visual,resolve=resolve,verify=verify)[key]()
