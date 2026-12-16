from cases import *
os.environ['OPENBLAS_NUM_THREADS']='1'
import numpy as np
from PIL import Image
def write(name,rows):
 with open(root/'data'/name,'w',encoding='utf-8-sig',newline='') as f:
  c=csv.DictWriter(f,list(rows[0]));c.writeheader();c.writerows(rows)
def read(run,key,i=0):
 r=root/'runs'/run
 p=np.fromfile(r/(key+'.params'),'<u4')
 w,h=map(int,p[:2]);n=w*h
 a=np.fromfile(r/f'{key}-{i}.bin','<f4')
 assert len(a)==n*12 and np.isfinite(a).all()
 return np.concatenate([a[:4*n].reshape(h,w,4),a[4*n:].reshape(h,w,8)],axis=2).astype('f8')
def y(a):return a[...,4:7]@[.2126,.7152,.0722]
def p95(a):return float(np.percentile(abs(a),95)) if a.size else None
def delta(name,a,b):
 t,r=a[...,7],b[...,7]
 e=t-r;d=y(a)-y(b)
 act=r<.99
 return dict(name=name,T95=p95(e),Y95=p95(d),Tmae=abs(e).mean(),Ymae=abs(d).mean(),activeT=p95(e[act]),activeY=p95(d[act]),coverage=(t<.99).mean(),covRef=act.mean(),dTmax=abs(e).max(),dYmax=abs(d).max(),equalT=np.array_equal(t,r),equalGuide=np.array_equal(a[...,8:11],b[...,8:11]))
def reference():
 rows=[]
 for i in range(6):
  rows.append(delta('s1:'+str(i),read('s1refa','lo',i),read('s1refb','hi',i)))
  print(i,rows[-1]['T95'],rows[-1]['Y95'])
 write('convergence.csv',rows)
 a=read('s1test','slab')
 t=np.exp(-.37*3)
 print('slab',abs(a[...,7]-t).max(),abs(a[...,4:7]-np.array([.28,.61,.09])*(1-t)).max())
def cpu():
 rows=[];report=[]
 for k in (0,16):
  prev=None
  for n in (384,768,1536):
   a=read('s1tape'+str(k),'q'+str(n))
   dt=a[...,7]*a[...,8]
   start=np.cumsum(dt,axis=1)-dt
   tr=np.exp(-dt.sum(1))
   L=(np.exp(-start)[...,None]*(-np.expm1(-dt))[...,None]*a[...,4:7]).sum(1)
   value=np.zeros((24,12));value[:,4:7]=L;value[:,7]=tr
   if prev is not None: report.append(delta(f'tape{k}_{n}',prev,value))
   for j in range(len(tr)):
    rows.append(dict(mode=k,n=n,ray=j,R=L[j,0],G=L[j,1],B=L[j,2],T=tr[j]))
   prev=value
  if not k:base=value
 report.append(delta('table_vs_cont',base,value))
 print([(a['name'],a['T95'],a['Y95']) for a in report])
 write('segments.csv',rows);write('segment_error.csv',report)
if __name__=='__main__':reference();cpu()
