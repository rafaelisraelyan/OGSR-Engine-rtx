from analyze import *
def split():
 rows=[]
 for k in ['s1','s6','s14','base']:
  f=lambda a:read('s1mass'+a+(k if a in ('continuous','nested') else ''),k)
  for a in ('6','9','12','nested'):
   rows.append(delta('mass '+a+'->continuous '+k,f(a),f('continuous')))
   if a!='12':rows.append(delta('mass '+a+'->12 '+k,f(a),f('12')))
  if k!='base':
   for l in ['6','9']:
    d=delta('lit '+l+'->12 '+k,read('s1lit'+l,k),read('s1lit12',k))
    assert d['equalT'] and d['equalGuide']
    rows.append(d)
 for fil in range(3):
  rows.append(delta('filter '+str(fil)+'->0',read('s1filter','k'+str(fil)),read('s1filter','k0')))
 for grid in ('6','9','12'):
  rows.append(delta('refine '+grid,read('s1mass'+grid,'s6'),read('s1mass'+grid,'base')))
 write('spatial.csv',rows)
 table=[]
 for sun in [6,28]:
  for k in range(3):
   a=read('s1filter',f'g{sun}k{k}')
   t=a[...,0]-a[...,1]
   table.append(dict(sun=sun,filter=['tau','meanT','root'][k],p95=p95(t),mae=abs(t).mean(),bias=t.mean(),maximum=abs(t).max()))
 write('ground.csv',table)
def deep():
 rows=[];result=[]
 for opt in (0,16):
  data=[]
  for n in (768,1536):
   a=np.concatenate([read(f's2deep{opt}n{n}','tile'+str(i)) for i in range(4)],axis=1)
   ds=a[...,8]
   assert np.allclose(a[...,9],ds*(np.arange(4*n)+.5)) and (ds>0).all() and (a[...,7]>=0).all()
   dt=ds*a[...,7]
   tr=np.exp(-dt.sum(1))
   wt=np.exp(dt-dt.cumsum(1))*(-np.expm1(-dt))
   assert np.allclose(wt.sum(1)+tr,1,rtol=0,atol=1e-11)
   L=(wt[...,None]*a[...,4:7]).sum(1)
   v=np.zeros((24,12));v[:,4:7]=L;v[:,7]=tr
   data.append(v)
   for i,x in enumerate(v):rows.append(dict(mode=opt,N=n*4,ray=i,R=x[4],G=x[5],B=x[6],T=x[7]))
  result.append(delta('deep'+str(opt),*data))
  if not opt:base=data[1]
 result.append(delta('grid6 vs continuous',base,data[1]))
 print([(v['name'],v['T95'],v['Y95']) for v in result])
 write('deep.csv',rows);write('deep_error.csv',result)
def variants(ver):
 rows=[];steps=[];changes=[]
 for k,s in [('cu',1),('cb',14),('mix',6)]:
  for key in ['0','7','8']:
   a=read(ver+'mult',k+key)
   t=a[...,7];tau=-np.log(t.clip(1e-8))
   base=read(ver+'mult',k+'8')[...,7]
   changes.append(dict(scene=s,mask=key,coverage99=(t<.99).mean(),coverage50=(t<.5).mean(),coverage10=(t<.1).mean(),meanClampedTau=tau.mean(),edge=np.hypot(*np.gradient(t)).mean(),iou50=((t<.5)&(base<.5)).sum()/max(1,((t<.5)|(base<.5)).sum())))
  rows.append(delta('skip '+str(s),read(ver+'skip',f's{s}k0'),read(ver+'skip',f's{s}k2048')))
  a,b,c=[read(ver+'cost',f's{s}d{d}')[...,:4].mean((0,1)) for d in [1,17,18]]
  assert np.allclose(b.sum()-b[-1],a[1]*255,atol=1e-4)
  steps.append(dict(scene=s,total=255*a[1],refine=255*a[2],near=b[0],mid=b[1],far=b[2],fullFarCache=c[2]))
 print(ver,[(a['T95'],a['dTmax'],a['dYmax']) for a in rows],steps)
 write(ver+'-skip.csv',rows);write(ver+'-steps.csv',steps);write(ver+'-multiplier.csv',changes)
if __name__=='__main__':
 split()
 deep()
 for ver in sys.argv[1:]:variants(ver)
