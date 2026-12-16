from lab import *
def write(name,items):
    with open(name,'w',encoding='utf-8-sig',newline='') as f:
        c=csv.DictWriter(f,fieldnames=items[0]);c.writeheader();c.writerows(items)
def get(run,n,index=-1):
    return list(frames('runs/'+run,n))[index][1:]
def y(a):return a[...,:3]@[.2126,.7152,.0722]
def p95(a):return float(np.percentile(abs(a),95))
def delta(run,name,a,b):
    ca,ma=a;cb,mb=b
    t=ma[:,:,3];r=mb[:,:,3]
    assert np.all((0<=t)&(t<=1))
    e=t-r;d=y(ma)-y(mb)
    active=r<.99;thin=(r>=.9)&active
    edge=np.hypot(*np.gradient(r))>.03
    return dict(run=run,name=name,T95=p95(e),Y95=p95(d),MAET=np.mean(abs(e)),MAEY=np.mean(abs(d)),rmseT=np.sqrt((e**2).mean()),rmseY=np.sqrt((d**2).mean()),tau95=p95(np.log(t[r>.1].clip(1e-8))-np.log(r[r>.1])) if (r>.1).any() else '',coverage=(t<.99).mean(),active95=p95(e[active]) if active.any() else '',edge95=p95(e[edge]) if edge.any() else '',contrast=float(np.hypot(*np.gradient(t)).mean()),recall=float((t[thin]<.995).mean()) if thin.any() else '',rgb95=p95(ca[:,:,:3]-cb[:,:,:3]),radiance95=p95(ma[:,:,:3]-mb[:,:,:3]))
def profile():
    rows=[];receipts=[]
    for f in sorted(Path('runs').glob('*/receipt.json')):
        meta=json.loads(f.read_text());r=f.parent
        receipts.append(dict(run=r.name,start=meta['start'],end=meta.get('end'),build=meta['build'],status=meta['state'],peakC=meta.get('peakC'),input=meta['input'],exe=meta['products']['Weather.exe'],trace=meta['products']['TraceDirect.dxbc'],validation=meta['cmd'][3],notes=meta.get('error','')))
        if meta['state']!='PASS':continue
        for line in (r/'jobs.txt').read_text().splitlines():
            args=line.split();name=args[0]
            a=np.genfromtxt(r/(name+'.csv'),names=True,delimiter=',',dtype=None,encoding='utf-8',ndmin=1)
            raw=a[a['warm']==0]
            assert len(raw)==int(args[3]) and np.all(np.diff(a['fence'])>0)
            assert np.max(np.abs(raw['total']-(raw['q7']-raw['q0'])*1000/raw['frequency']))<1e-6
            o=dict(run=r.name,job=name,build=meta['build'],scene=args[5],width=args[1],height=args[2],steps=args[7],flags=args[8],cap=args[11],n=len(raw),warm=args[4],mib=raw['bytes'][0]/2**20,noiseCold=a['noise_ms'][0],peakC=meta['peakC'])
            for k in ('sky','field','density','occupancy_ms','light','trace','resolve','compose','record','prep_ms','wait_ms'):
                if k=='density' and 'occupancy_ms' in raw.dtype.names:o[k]=np.median(raw[k]-raw['occupancy_ms'])
                elif k in raw.dtype.names:o[k]=np.median(raw[k])
                else:o[k]=''
            o.update(zip(('p50','p95','p99','max'),np.percentile(raw['total'],[50,95,99,100])))
            rows.append(o)
    write('timings.csv',rows)
    write('EXPERIMENT-REGISTER.csv',receipts)
    for r in rows:
        if r['run'].startswith(('perf','deep')):print(r['run'],r['job'],[round(r[k],4) for k in ['p50','p95','p99','max','mib']])
    print(len(receipts),len(rows),'peak',max(r['peakC'] or 0 for r in receipts))
def ab():
    d={'a0':'ab0','a1':'ab0','b3':'ab3'}
    rows=[delta(a,b,get(d.get(a,a),a),get(d.get(b,b),b)) for a,b in [('a0','a1'),('b3','a1'),('a1','a3zero'),('a2','a4'),('a3','a3zero'),('a4','a3zero'),('a5','a4'),('a6','a4'),('a56','a5')]]
    write('ab.csv',rows)
if __name__=='__main__':profile();ab()
