from plan import *
import numpy as np
from PIL import Image
def write(name,rows):
 with open(root/'data'/name,'w',encoding='utf-8-sig',newline='') as f:
  c=csv.DictWriter(f,list(rows[0]));c.writeheader();c.writerows(rows)
def read(run,key,i=0,base=root):
 r=base/'runs'/run
 w,h=map(int,np.fromfile(r/(key+'.params'),'<u4')[:2]);n=w*h
 a=np.fromfile(r/f'{key}-{i}.bin','<f4')
 assert len(a)==n*12 and np.isfinite(a).all()
 return np.concatenate([a[:4*n].reshape(h,w,4),a[4*n:].reshape(h,w,8)],axis=2).astype('f8')
def seq(tag,k,n=8,base=root):
 return np.stack([read(tag,k,i,base) for i in range(n)])
def y(a):return a[...,4:7]@[.2126,.7152,.0722]
def p95(a):return float(np.percentile(abs(a),95)) if a.size else None
def delta(name,a,b):
 t,r=a[...,7],b[...,7]
 e=t-r;d=y(a)-y(b)
 act=r<.99
 return dict(name=name,T95=p95(e),Y95=p95(d),Tmae=abs(e).mean(),Ymae=abs(d).mean(),activeT=p95(e[act]),activeY=p95(d[act]),coverage=(t<.99).mean(),covRef=act.mean(),dTmax=abs(e).max(),dYmax=abs(d).max(),equalT=np.array_equal(t,r),equalLT=np.array_equal(a[...,4:8],b[...,4:8]))
def spectra(d):
 # Анизотропия остатка во внутренней части спектра и корреляция ошибки с соседями.
 h,w=d.shape
 z=d*np.hanning(h)[:,None]*np.hanning(w)
 energy=abs(np.fft.fft2(z))**2
 v,u=np.meshgrid(np.fft.fftfreq(h),np.fft.fftfreq(w),indexing='ij')
 r=np.hypot(u,v);m=(r>.09)&(r<.45)
 bins=np.floor((np.arctan2(v,u)%np.pi)/np.pi*12).astype(int)%12
 p=np.array([energy[m&(bins==i)].mean() for i in range(12)])
 norm=(d*d).sum()+1e-20
 return dict(rms=np.sqrt(np.mean(d*d)),anglePeak=p.max()/max(1e-20,p.mean()),sector=p.argmax(),nearX=(d[:,1:]*d[:,:-1]).sum()/norm,nearY=(d[1:,:]*d[:-1,:]).sum()/norm)
def ablation():
 out=[];matched=[]
 for s in ('1','6','14'):
  run='probea'+s
  for name,k,prev,id in [('fast','old','p7new','raw'),('ref','ref','p7r','hi'),('p4','raw','p4h','raw'),('p4ref','ref','p4r','hi'),('dense','dense','p4h','dense')]:
   a=read(run,k);b=read(prev+s,id,base=old)
   matched.append(delta(s+name,a,b))
  for line in (root/'runs'/run/'jobs.txt').read_text().splitlines():
   k=line.split()[0];ref={'noloc':'nolocr','flat':'flatr','fl':'flr'}.get(k,'ref')
   if k in ['ref','flr','nolocr','flatr']:continue
   a=read(run,k);b=read(run,ref)
   r=delta(s+k,a,b)
   r.update(scene=s,job=k,ref=ref,steps=int(line.split()[7]),samples=a[...,8:11].sum(-1).mean(),**spectra(y(a)-y(b)))
   out.append(r)
  print(s,[(r['job'],round(r['Y95'],5),round(r['samples'],1)) for r in out if r['scene']==s])
 write('ablation.csv',out);write('baseline.csv',matched)
 print('vs archive',[(r['name'],round(r['dYmax'],7)) for r in matched])
def motion():
 out=[]
 for s in ('1','6','14'):
  ref=seq('p7r'+s,'hi',base=old)
  for part in range(2):
   run='proben'+s+'p'+str(part)
   for line in (root/'runs'/run/'jobs.txt').read_text().splitlines():
    k=line.split()[0]
    a=seq(run,k);d=y(a)-y(ref)
    for i in range(8):
     out.append(dict(scene=s,job=k,frame=i,Y95=p95(d[i]),T95=p95(a[i,...,7]-ref[i,...,7]),motion=p95(d[i]-d[i-1]) if i else None,**spectra(d[i])))
    print(s,k,*(round(x,5) for x in [p95(d[0]),np.mean([p95(m) for m in np.diff(d,axis=0)]),np.mean([spectra(m)['anglePeak'] for m in d])]))
 write('noise.csv',out)
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
