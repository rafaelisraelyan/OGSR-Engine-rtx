from measure import *
def process():
 runs=[];products=[];times=[];skips=[]
 for m in sorted((root/'data').glob('build-*.json')):
  j=json.loads(m.read_bytes())
  v=m.stem[6:]
  assert not j['exit']
  for group in ('source','product'):
   for name,h in j[group].items():
    p=root/name if group=='source' else root/'build'/v/name
    assert sha(p)==h
    products.append(dict(variant=v,kind=group,file=p.relative_to(root).as_posix(),SHA256=h,size=p.stat().st_size))
 for f in sorted((root/'runs').glob('*/receipt.json')):
  r=f.parent;m=json.loads(f.read_bytes())
  jobs=(r/'jobs.txt').read_text().splitlines();frames=sum(int(x.split()[3]) for x in jobs)
  assert sha(r/'jobs.txt')==m['input']
  assert all(sha(root/'build'/m['build']/p)==h for p,h in m['products'].items())
  status=m['state']
  runs.append(dict(id=r.name,build=m['build'],status=status,start=m['start'],end=m['end'],frames=frames if status=='PASS' else 0,planned=frames,peakC=m['peakC'],mode=m['cmd'][3],jobsSHA256=m['input']))
  if status!='PASS':continue
  for line in jobs:
   args=line.split();k=args[0]
   for j in csv.DictReader(open(r/(k+'.csv'))):
    def dt(a,b):return 1000*(int(j['q'+str(b)])-int(j['q'+str(a)]))/int(j['frequency'])
    probe=m['build']=='probe'
    v=dict(run=r.name,job=k,frame=j['frame'],w=args[1],h=args[2],steps=args[7],total=dt(0,7),noise=float(j['noise_ms']),sky=dt(0,1),weather=dt(1,2),mass=dt(2,9),nested=0 if probe else dt(9,12),bounds=dt(9 if probe else 12,3),light=dt(3,4),far=dt(4,10),outer=dt(10,11),trace=dt(11,5),resolve=dt(5,6),compose=dt(6,7),residentMiB=int(j['bytes'])/2**20)
    assert abs(sum(list(v.values())[8:-1])-v['total'])<1e-6
    times.append(v)
    if int(v['w'])==1920:print(v)
 runs.sort(key=lambda m:m['start'])
 for m,n in zip(runs,runs[1:]):assert m['end']<n['start']
 for s in ('1','6','14'):
  tag='q1d'+s
  for k in ('skipoff','complete','strong','base','work'):
   a=read(tag,k);b=read(tag,'work')
   v=delta(s+k,a,read('q1r'+s,'r'));e=delta(s+k,a,b)
   v.update(near=a[...,8].mean(),mid=a[...,9].mean(),far=a[...,10].mean(),vsWorkMaxY=e['dYmax'],vsWorkMaxT=e['dTmax'],same=e['equalLT'])
   skips.append(v)
 write('diagnostics.csv',skips);write('products.csv',products);write('timing.csv',times);write('runs.csv',runs)
 print(len(runs),len(times),max(x['peakC'] for x in runs if x['status']=='PASS'))
if __name__=='__main__':process()
