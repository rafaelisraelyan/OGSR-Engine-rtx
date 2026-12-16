from validate import *
from phaseb import B
def get(r,k,i=0):
 p=B/r;w,h=np.fromfile(p/(k+'.params'),'<u4')[:2].astype(int)
 a=np.fromfile(p/f'{k}-{i}.bin','<f4').astype(float)
 assert np.isfinite(a).all() and len(a)==w*h*12
 return np.concatenate([a[:w*h*4].reshape(h,w,4),a[w*h*4:].reshape(h,w,8)],-1)
def times(r,k):
 rows=[]
 for a in csv.DictReader(open(B/r/(k+'.csv'))):
  def dt(i,j):return (int(a['q'+str(j)])-int(a['q'+str(i)]))*1e3/int(a['frequency'])
  t=dict(run=r,key=k,f=a['frame'],total=dt(0,7),noise=float(a['noise_ms']),sky=dt(0,1),weather=dt(1,2),mass=dt(2,9),local=dt(9,12),bounds=dt(12,3),light=dt(3,4),far=dt(4,10),outer=dt(10,11),trace=dt(11,5),resolve=dt(5,6),compose=dt(6,7),MiB=int(a['bytes'])/2**20)
  assert abs(sum(list(t.values())[5:-1])-t['total'])<1e-6
  rows.append(t)
 return rows
def raw():
 rows=[];evs=[];hulls=[];prefix=[]
 for s in ('1','6','14'):
  tag='b'+s
  if not (B/tag/'safe-0.bin').exists():continue
  for k in ['fine','safe','fast','far']:
   a=get(tag,k);b=get(tag,'fine')
   d=delta(s+k,a,b)
   d.update(time=times(tag,k)[0]['total'],farFraction=a[...,11].sum()/max(1,a[...,8:11].sum()) if k=='far' else None)
   hulls.append(d)
   if k=='safe':print(s,d['equalLT'],d['dYmax'],d['dTmax'])
  for k in ('q','work','cheap'):
   if not (B/(k+s)/'series-7.bin').exists() or not (B/('r'+s)/'series-7.bin').exists():continue
   load=lambda v:np.stack([get(v+s,'series',i) for i in range(8)])
   r,e=assess(k+s,k,load(k),load('r'))
   rows+=r;evs+=e
  key='band'+s
  if not (B/key/'b4097-0.bin').exists():continue
  base=get(key,'km0')
  prev=0
  for k in ('km1','km2','km3','km0','b1','b4096','b4097'):
   t=times(key,k)[0];a=get(key,k)
   d=delta(s+k,a,base)
   d.update(scene=s,job=k,trace=t['trace'],total=t['total'],prefixDelta=t['trace']-prev if k.startswith('km') else None,prep=t['far']+t['outer'],light=t['light'],near=a[...,8].mean(),mid=a[...,9].mean(),far=a[...,10].mean(),fastFraction=a[...,11].sum()/max(1,a[...,8:11].sum()))
   prefix.append(d); prev=t['trace']
 if rows:write('phaseB-raw.csv',rows)
 if evs:write('phaseB-disocclusion.csv',evs)
 if hulls:write('phaseB-hull.csv',hulls)
 if prefix:write('phaseB-bands.csv',prefix)
def audit():
 log=[];alltimes=[];perf=[]
 for receipt in B.glob('*/receipt.json'):
  m=json.loads(receipt.read_bytes())
  if m['state']=='RUNNING':continue
  tag=m['run'];r=receipt.parent
  inputs=(r/'jobs.txt').read_text().splitlines()
  assert sha(r/'jobs.txt')==m['input']
  assert all(sha(root/'build'/m['build']/f)==h for f,h in m['products'].items())
  traces=[]
  for line in (r/'telemetry.csv').read_text().splitlines()[1:]:
   fields=line.split(', ')
   if len(fields)!=22: continue
   try:x=[float(fields[i]) for i in [4,5,6,7,8,10,18,19,20,21]]
   except ValueError:continue
   traces.append(x+[int(fields[16]=='Active')])
  a=np.array(traces)
  frames=0
  if m['state']=='PASS':
   assert a[:,2].max()<82 and a[:,5].min()>5
   for jobline in inputs:
    v=jobline.split();k=v[0]
    points=times(tag,k)
    assert len(points)==int(v[3]);frames+=len(points);alltimes+=points
    if int(v[1])>=640 or len(points)>8:
     t=np.array([i['total'] for i in points]);tr=np.array([i['trace'] for i in points])
     p=dict(run=tag,job=k,n=len(t),w=v[1],h=v[2],median=np.median(t),p95=np.percentile(t,95),max=t.max(),trace=np.median(tr),MiB=points[0]['MiB'])
     print(tag,k,*(round(float(x),3) for x in [p['median'],p['p95'],p['trace']]))
     perf.append(p)
  log.append(dict(name=tag,variant=m['build'],status=m['state'],start=m['start'],end=m['end'],frames=frames,peak=a[:,2].max(),margin=a[:,5].min(),gpuMHzMin=a[:,0].min(),gpuMHzMax=a[:,0].max(),powerW=a[:,6].max(),load=a[:,4].max(),powerLimitSamples=int(a[:,-1].sum()),zoneMax=(m['zoneMaxdK'] or 0)*.1-273.15,why=m.get('error','')))
 log.sort(key=lambda r:r['start'])
 for m,n in zip(log,log[1:]):assert m['end']<n['start']
 print('records',len(log),len(alltimes),max(t['peak'] for t in log),budget())
 write('phaseB-runs.csv',log);write('phaseB-timing.csv',alltimes)
 if perf:write('phaseB-performance.csv',perf)
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
