from analyze import *
def timings():
 out=[];records=[]
 for p in (root/'runs').glob('*/receipt.json'):
  d=p.parent
  r=json.loads(p.read_text())
  rows=[t.split() for t in (d/'jobs.txt').read_text().splitlines()]
  records.append(dict(name=d.name,state=r['state'],start=r['start'],end=r.get('end'),peak=r.get('peakC'),version=r['build'],mode=r['cmd'][3],frames=sum(int(t[3]) for t in rows),jobs=len(rows),reason=r.get('error','')))
  if r['state']!='PASS':continue
  telem=list(csv.DictReader((d/'telemetry.csv').read_text().splitlines(),skipinitialspace=True))
  clock=[float(x['clocks.current.graphics [MHz]']) for x in telem if x.get('clocks.current.graphics [MHz]','') and x['clocks.current.graphics [MHz]'].isdigit()]
  for a in rows:
   for c in csv.DictReader((d/(a[0]+'.csv')).read_text().splitlines()):
    ms=lambda u,v:1000*(int(c['q'+str(v)])-int(c['q'+str(u)]))/int(c['frequency'])
    assert abs(ms(0,7)-float(c['total']))<1e-6
    m=11 if 'q11' in c else 4
    out.append(dict(run=d.name,job=a[0],version=r['build'],mode=r['cmd'][3],frame=c['frame'],w=a[1],h=a[2],scene=a[5],steps=a[7],flags=a[8],opts=a[22] if len(a)>20 else '',band=a[23] if len(a)>20 else '',sky=ms(0,1),weather=ms(1,2),mass=ms(2,9),occupancy=ms(9,3),light=ms(3,4),prefilter=ms(4,10) if m==11 else 0,interior=ms(10,11) if m==11 else 0,trace=ms(m,5),resolve=ms(5,6),composite=ms(6,7),total=ms(0,7),noise=float(c['noise_ms']),cpuWait=c['wait_ms'],resident=int(c['bytes'])/1048576,clockMin=min(clock,default=''),clockMax=max(clock,default='')))
 out.sort(key=lambda x:(x['run'],x['job'],int(x['frame'])))
 write('runs.csv',sorted(records,key=lambda x:x['start']))
 write('timings.csv',out)
 write('fullhd.csv',[r for r in out if r['w']=='1920'])
 if any('bands' in r['run'] for r in out):write('bands.csv',[r for r in out if 'bands' in r['run']])
 print('runs',len(records),'frames',len(out),'max',max(r['peak'] for r in records if r['peak']),'HD',sum(r['w']=='1920' for r in out))
def cache():
 a=seq=lambda n:np.stack([read('p5reuse',n,i) for i in range(4)])
 a,b=seq('cache0'),seq('cache1048576')
 assert np.array_equal(a,b)
 print('cache bit exact')
if __name__=='__main__':
 timings()
 if (root/'runs/p5reuse').exists():cache()
