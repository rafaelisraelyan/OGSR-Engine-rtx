from validate import *
# Оценка вне игры. Рекурсия только по собственному предыдущему результату.
# Направляющие P4 переносят вклады двух слоёв. Четвёртый канал содержит вес, не дисперсию.
def basis(a,b):
 c,s=np.cos(a),np.sin(a);u,v=np.cos(b),np.sin(b)
 return np.array([[c,0,-s],[-s*v,u,-c*v],[s*u,v,c*u]])
def reconstruct(raw,params,method):
 out=raw.copy();out[...,11]=0
 h,w=raw.shape[1:3]
 y,x=np.indices((h,w));px=np.stack([x,y],-1)
 uv=(px+.5-[w*.5,h*.5])*[1,-1]
 for k in range(1,len(raw)):
  p=params[k];a=p.view('<f4').astype(float)
  if p[7]&128:continue
  ray=np.dstack((uv,np.full((h,w),h*.5/np.tan(.5*a[15]))))@basis(a[14],a[22])
  ray/=np.linalg.norm(ray,axis=-1,keepdims=True)
  shift=a[[12,29,13]]-a[[16,30,17]]
  wind=a[9]*a[11]*np.array([1.,0.,.27])
  cur=raw[k];t=cur[...,7];ratio=cur[...,10];hist=out[k-1]
  assert t.min()>=0 and t.max()<=1 and ratio.min()>=0 and ratio.max()<=1.0001
  f=np.clip((a[12]+ray[...,0]*cur[...,8]+1)/5,0,1)
  speed=1.1-1.82*f*f*(3-2*f) if p[4]==14 else np.ones_like(f)
  def pos(layer,velocity):
   r=(shift+ray*cur[...,layer,None]-wind*velocity[...,None])@basis(a[18],a[23]).T
   q=r[...,:2]*[1,-1]*(h*.5/np.tan(a[19]*.5))/np.maximum(.0001,r[...,2:])
   valid=(r[...,2]>.0001)&(abs(q[...,0])<w*.5-.5)&(abs(q[...,1])<h*.5-.5)
   return q+[w*.5-.5,h*.5-.5],np.linalg.norm(r,axis=-1),valid
  lo,zl,vl=pos(8,speed);hi,zh,vh=pos(9,np.full_like(speed,-1.45))
  at=np.where((ratio>.5)[...,None],hi,lo)
  conflict=np.minimum(ratio,1-ratio)*np.linalg.norm(lo-hi,axis=-1)
  ok=(vl|(ratio>.999))&(vh|(ratio<.001))&(t<.998)&(conflict<.5)
  # Контрольный перенос признаёт движение >3.57 px. Порог геометрии заменяет отсечение только по скорости.
  q=np.floor(at).astype(int);r=at-q
  val=np.zeros_like(cur[...,4:8]);ws=np.zeros_like(t)
  for i,j in np.ndindex(2,2):
   prev=hist[(q[...,1]+j).clip(0,h-1),(q[...,0]+i).clip(0,w-1)]
   w0=(r[...,0] if i else 1-r[...,0])*(r[...,1] if j else 1-r[...,1])
   z=abs(prev[...,8]-zl)*(1-ratio)+abs(prev[...,9]-zh)*ratio
   d=abs(prev[...,10]-ratio)
   trust=np.maximum(0,1-2*z-6*d-12*abs(prev[...,7]-t))
   wi=w0*trust*ok*(prev[...,7]<.998)
   val+=wi[...,None]*prev[...,4:8];ws+=wi
  base=cur[...,4:8]
  corr=val/np.maximum(ws[...,None],1e-8)-base
  hood=np.lib.stride_tricks.sliding_window_view(np.pad(base,((1,1),(1,1),(0,0)),mode='edge'),(3,3),axis=(0,1))
  # Устойчивый диапазон по текущему окну. Разброс между кадрами оцениваем отдельно от пространственного.
  delta=np.minimum(hood.std((-2,-1)),[.015,.015,.015,.01])
  bound=np.maximum(abs(corr)/np.array([.015,.015,.015,.01]),0).max(-1)
  if method=='clip':
   corr=np.clip(corr,-delta,delta)
  else:
   ws*=1/(1+bound*bound)
   lo0=hood.min((-2,-1));hi0=hood.max((-2,-1))
   corr=np.clip(corr,lo0-base,hi0-base)
  weight=.5*ws*np.clip(1-2*conflict,0,1)
  out[k,...,4:8]=base+weight[...,None]*corr
  out[k,...,11]=weight
 assert np.array_equal(out[0,...,4:8],raw[0,...,4:8])
 return out
def replay():
 rows=[];gates=[];allrows=[]
 for tag,n in [('wind',8),('back',6)]:
  r='p4'+tag+'hist';a=seq(r,'raw',n,old);h=seq(r,'res',n,old)
  params=np.fromfile(old/'runs'/r/'raw.params','<u4').reshape(n,36)
  b=seq('p4'+tag+'high','hi',n,old)
  c=seq('p4'+tag+'ref','lo',n,old)
  for k,v in [('q',c),('raw',a),('p4',h),('clip',reconstruct(a,params,'clip')),('innovation',reconstruct(a,params,'innovation'))]:
   stats,events=assess(tag+'_'+k,k,v,b)
   for i,z in enumerate(stats):
    z.update(weightMax=v[i,...,11].max(),positive=int((v[i,...,11]>0).sum()))
   allrows.extend(stats);gates.extend(events)
   flicker=np.mean([d['flicker'] for d in stats[1:]])
   if k=='raw':base=flicker
   rows.append(dict(route=tag,variant=k,flicker=flicker,change=None if k=='q' else flicker/base-1,meanY=np.mean([d['Y95'] for d in stats]),nonzero=sum(d['positive'] for d in stats),maxWeight=max(d['weightMax'] for d in stats),windows=len(events),unresolved=sum(e['end']==None for e in events)))
 write('history.csv',rows);write('history-frames.csv',allrows);write('history-windows.csv',gates)
if __name__=='__main__':replay()
