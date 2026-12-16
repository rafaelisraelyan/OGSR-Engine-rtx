from measure import *
from field import settings,quality
def space(v):
 results=[]
 for s in ('1','6','14'):
  for case in ('coarse','local','full','truth'):
   run=v+'space'+s
   b=read(run,case+'1536')
   hi=root/'runs'/(v+'deep'+s)
   a=read(run,case+'768')
   results.append(delta(f'{s}_{case}_768_1536',a,b))
   target=read(run,'truth1536')
   if (hi/(case+'3072-0.bin')).exists():
    a,b=b,read(hi.name,case+'3072')
    target=read(hi.name,'truth3072')
    results.append(delta(f'{s}_{case}_1536_3072',a,b))
   results.append(delta(f'{s}_{case}_direct',b,target))
  for m in ['6','9','12']:
   b=read(v+'lit'+m,'s'+s)
   a=read(v+'lit12','s'+s)
   assert np.array_equal(a[...,7],b[...,7])
   results.append(delta(f'{s}_lit{m}_12',b,a))
  results.append(delta(f'{s}_light_nested',read(v+'space'+s,'local1536'),read(v+'lit6','s'+s)))
 write(v+'space.csv',results)
 for r in results:
  if 'direct' in r['name'] or 'lit9' in r['name'] or '3072' in r['name']:print(r['name'],round(r['T95'],5),round(r['Y95'],5))
def assess(run,key,a,b):
 out=[];epochs=[];dy=y(a)-y(b)
 for i,(l,r) in enumerate(zip(a,b)):
  d=delta(run,l,r)
  t,T=l[...,7],r[...,7];thin=(T>=.90)&(T<=.99)
  edge=np.zeros_like(T,dtype=bool)
  for axis in (0,1):
   mask=abs(np.diff(T,axis=axis))>.05
   for j in (0,1):
    sl=[slice(None)]*2;sl[axis]=slice(j,j+mask.shape[axis])
    edge[tuple(sl)]|=mask
  lost=(T>.995)&(b[i-1,...,7]<.9) if i else np.zeros_like(edge)
  if lost.any():epochs.append([i,lost.copy(),None])
  for event in epochs:
   if event[2]!=None:continue
   event[1]&=T>.995
   w=event[1]
   if not w.any():event[2]=-1
   elif p95(np.maximum(0,T-t)[w])<=.01 and p95(dy[i][w])<=.015:event[2]=i
  d.update(frame=i,key=key,edgeT=p95((t-T)[edge]),tau95=p95((np.log(T.clip(1e-12))-np.log(t.clip(1e-12)))[T>.1]),recall=float((t[thin]<.995).mean()) if thin.any() else None,
    ghostN=lost.sum(),ghostA=p95(np.maximum(0,T-t)[lost]),ghostY=p95(dy[i][lost]),flicker=p95(dy[i]-dy[i-1]) if i else None,
    near=l[...,8].mean(),mid=l[...,9].mean(),far=l[...,10].mean())
  d['over']=' '.join(k for k,lim in dict(T95=.02,Y95=.015,tau95=.1,activeT=.04,activeY=.03,edgeT=.05,ghostA=.01,ghostY=.015,flicker=.02).items() if d[k]!=None and d[k]>lim)
  if d['recall']!=None and d['recall']<.95:d['over']+=' recall'
  d['passed']=not d['over'] if key!='q' else max(d['T95'],d['Y95'])<=.005
  out.append(d)
 print(run,sum(d['passed'] for d in out),round(max(d['Y95'] for d in out),6),round(max(d['T95'] for d in out),6),round(max(d['flicker'] or 0 for d in out),6),sorted(set(d['over'] for d in out)),round(np.mean(a[...,8:11].sum(-1)),1))
 return out,[dict(run=run,start=e[0],end=e[2]) for e in epochs]
def work(v):
 rows=[];events=[]
 for s in ('1','6','14'):
  for k in ('q','w','x','y','z'):
   run=v+k+s
   if not (root/'runs'/run/(k+'-7.bin')).exists():continue
   a=seq(run,k);b=seq(v+'r'+s,'r')
   r,ev=assess(run,k,a,b)
   rows+=r;events+=ev
 write(v+'raw.csv',rows)
 if events:write(v+'disocclusion.csv',events)
if __name__=='__main__':
 for i in sys.argv[2:]:globals()[i](sys.argv[1])
