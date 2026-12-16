from analyze import *
def seq(tag,k,n=8):
 return np.stack([read(tag,k,i) for i in range(n)])
def movement(v):
 rows=[];reset=[]
 for a in (12,13,14,2,11,8):
  name=v+'move'+str(a)
  h=seq(name,'hist');raw=seq(name,'raw')
  for i in range(8):
   w=h[i,...,11]
   # Кадр 3 имитирует смену поколения. При изменении FOV и телепортах нужен полный сброс.
   cut=i==0 or i==3 or a in (12,13,14) or (a==2 and i==4)
   if cut:assert np.max(w)==0 and np.array_equal(h[i,...,4:8],raw[i,...,4:8])
   reset.append(dict(route=a,frame=i,cut=cut,weightMax=w.max(),positive=(w>0).mean(),maxT=abs(h[i,...,7]-raw[i,...,7]).max(),mid=(h[i,...,10]>.5).mean(),coverage=(raw[i,...,7]<.99).mean()))
  if a in [12,13,14]:
   ref=seq(v+'lod'+str(a),'fine')
   for i in range(8):
    r=delta(f'route{a} frame{i}',raw[i],ref[i])
    r.update(route=a,frame=i,changeT=p95((raw[i,...,7]-raw[i-1,...,7])-(ref[i,...,7]-ref[i-1,...,7])) if i else None,changeY=p95(y(raw[i])-y(raw[i-1])-y(ref[i])+y(ref[i-1])) if i else None)
    rows.append(r)
   if a==12:fwd=raw
   if a==13:
    print('forward/reverse',p95(raw[...,7]-fwd[::-1,...,7]),p95(y(raw)-y(fwd[::-1])))
    write('reverse.csv',[delta(str(j),raw[j],fwd[7-j]) for j in range(8)])
 write('lod.csv',rows);write('reset.csv',reset)
def temporal(v):
 rows=[];summary=[]
 for s in ['1','6','14']:
  lo=seq(v+'q'+s,'lo')
  ref=seq(v+'r'+s,'hi')
  for key in ['lo','raw','res','dense']:
   data=lo if key=='lo' else seq(v+'h'+s,key)
   if key=='raw':raw=data
   if key=='res':assert np.array_equal(data[0],raw[0])
   dy=y(data)-y(ref)
   r=[]
   for i in range(8):
    a=delta(f's{s} {key} {i}',data[i],ref[i])
    t=ref[i,...,7]
    changed=(t>.995)&(ref[i-1,...,7]<.9) if i else np.zeros_like(t,dtype=bool)
    a.update(scene=s,job=key,frame=i,confidence=data[i,...,11].max(),flicker=p95(dy[i]-dy[i-1]) if i else None,
      ghostT=p95(np.maximum(0,t-data[i,...,7])[changed]),ghostY=p95(dy[i][changed]))
    r.append(a);rows.append(a)
   summary.append(dict(scene=s,mode=key,within005=sum(max(b['T95'],b['Y95'])<=.005 for b in r),worstT95=max(b['T95'] for b in r),worstY95=max(b['Y95'] for b in r),motion=np.mean([b['flicker'] for b in r[1:]]),maxConf=data[...,11].max()))
 write('motion.csv',rows);write('temporal.csv',summary)
if __name__=='__main__':temporal('p4');movement('p4')
