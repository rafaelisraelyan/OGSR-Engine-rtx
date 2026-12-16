import analysis_b as d
from analysis_b import *
C=root/'phaseC'
d.B=C
from gallery import media,crops
def summarize():
 clocks=[];rows=[]
 for f in C.glob('*/receipt.json'):
  p=f.parent;tag=p.name;m=json.loads(f.read_text())
  if m['state']=='RUNNING':continue
  assert m['input']==sha(p/'jobs.txt')
  assert all(sha(root/'build'/m['build']/n)==h for n,h in m['products'].items())
  traces=(p/'telemetry.csv').read_text().splitlines()[1:]
  temp=[r.split(', ') for r in traces if len(r.split(', '))==22]
  success=m['state']=='PASS'
  n=0
  if success:
   assert max(float(t[6]) for t in temp)<82 and min(float(t[10]) for t in temp)>5
   assert all(t[13:16]==['Not Active']*3 for t in temp)
   assert 'errors=0' in (p/'console.log').read_text()
   for line in (p/'jobs.txt').read_text().splitlines():
    a=line.split();k=a[0]
    v=times(tag,k);clocks+=v;assert len(v)==int(a[3])
    t=[r['total'] for r in v];n+=len(v)
    print(tag,k,len(v),round(float(np.median(t)),4),round(float(np.percentile(t,95)),4))
   if tag.startswith('q4'):
    key=tag[:-6]
    raw=(p/'sparse-0.rgb').read_bytes()
    im=Image.frombytes("RGB",(1920,1080),raw)
    x,y0=crops['sparse']
    im.save(media/(tag+'.png'))
    im.crop((x,y0,x+640,y0+360)).save(media/('crop-'+tag+'.png'))
    assert Image.open(media/(tag+'.png')).tobytes()==raw
    assert (p/'sparse.params').read_bytes()==(root/'phaseB/hdsparse/sparse.params').read_bytes()
  rows.append(dict(run=tag,state=m['state'],start=m['start'],end=m['end'],frames=n,temperature=max(float(t[6]) for t in temp),margin=min(float(t[10]) for t in temp),zone=m['zoneMaxdK']*.1-273.15,why=m.get('error','')))
 rows.sort(key=lambda m:m['start'])
 for m,k in zip(rows,rows[1:]):assert m['end']<k['start']
 print('phaseC',len(rows),sum(r['frames'] for r in rows),max(x['temperature'] for x in rows),budget())
 write('phaseC-runs.csv',rows);write('phaseC-timing.csv',clocks)
if __name__=='__main__':summarize()
