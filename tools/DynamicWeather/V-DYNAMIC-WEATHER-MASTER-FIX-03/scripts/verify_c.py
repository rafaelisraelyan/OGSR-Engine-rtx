"""Сверка очереди, времён, датчиков и кадров C без драйвера и запуска нагрузки."""
from pathlib import Path
import csv, json, hashlib, datetime
import numpy as np
from PIL import Image
import sys
root=Path(__file__).resolve().parents[1]
C=root/'phaseC'
def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
def rows(p):
    with p.open(encoding='utf-8-sig',newline='') as f: return list(csv.DictReader(f,skipinitialspace=True))
def ms(s):return round(datetime.datetime.fromisoformat(s).timestamp()*1000)
def validate():
    stamp=[]
    byProduct={}
    for line in rows(root/'data/products.csv'):
        p=root/line['file']
        if p not in byProduct:byProduct[p]=digest(p)
        assert p.stat().st_size==int(line['size']) and byProduct[p]==line['SHA256'],p
    runs=[];nAll=full=0
    for where in ('runs','phaseB','phaseC'):
        for r in (root/where).glob('*/receipt.json'):
            m=json.loads(r.read_bytes())
            assert m['state'] in ('PASS','INCOMPLETE')
            assert digest(r.parent/'jobs.txt')==m['input']
            assert all(digest(root/'build'/m['build']/f)==h for f,h in m['products'].items())
            stamp.append((ms(m['start']),ms(m['end']),r.parent.name,m['state']))
            if m['state']=='PASS':
                for job in (r.parent/'jobs.txt').read_text().splitlines():
                    a=job.split();nAll+=int(a[3])
                    if a[1:3]==['1920','1080']:full+=int(a[3])
    stamp.sort()
    assert all(t[0]<t[1] for t in stamp) and all(t[1]<=u[0] for t,u in zip(stamp,stamp[1:]))
    print('queue',len(stamp),'frames',nAll,'full',full,'excluded',[s[2] for s in stamp if s[-1]!='PASS'])
    times={(a['run'],a['key'],int(a['f'])):a for a in rows(root/'data/phaseC-timing.csv')}
    for row in rows(root/'data/phaseC-runs.csv'):
        tag=row['run'];p=C/tag
        m=json.loads((p/'receipt.json').read_bytes())
        assert row['state']==m['state'] and row['start']==m['start'] and row['end']==m['end']
        cpu=rows(C/(m['cpuFile']+'.csv'))
        low,high=ms(m['start']),ms(m['end'])
        samples=[x for x in cpu if low-3500<int(x['unixMs'])<=high]
        assert samples and all(int(x['game'])==int(x['tz01Throttle'])==int(x['ectzThrottle'])==int(x['limitFlags'])==0 and int(x['performanceLimitPct'])>=100 for x in samples)
        assert max(np.diff([int(x['unixMs']) for x in samples]+[high]))<3500
        assert min(int(x['unixMs']) for x in samples)<=low
        tm=rows(p/'telemetry.csv')
        assert len(tm)==m['samples'],(tag,len(tm),m['samples'])
        cols=list(zip(*[list(t.values()) for t in tm]))
        peak=max(map(float,cols[6]));margin=min(map(float,cols[10]))
        assert peak==m['peakC']==float(row['temperature']) and margin==m['minMargin']==float(row['margin'])
        good=m['state']=='PASS'
        assert (margin>5 and peak<82)==good
        assert all(set(cols[i])=={'Not Active'} for i in [13,14,15])
        assert len(set(cols[21]))==1
        clk=[datetime.datetime.strptime(t,'%Y/%m/%d %H:%M:%S.%f') for t in cols[0]]
        gap=max((v-u).total_seconds() for u,v in zip(clk,clk[1:]))
        assert gap<1.3
        a=dict(run=tag,state=m['state'],samples=len(tm),maxGapMs=round(gap*1000),peak=peak,minMargin=margin,powerInstantMax=max(map(float,cols[18])),utilMax=max(map(float,cols[8])),powerCap=sum(x=='Active' for x in cols[16]),minMHz=min(map(int,cols[4])),maxMHz=max(map(int,cols[4])),maxMemoryMHz=max(map(int,cols[5])))
        runs.append(a)
        if not good:
            assert tag=='perf8mixed' and margin==5 and not (p/'mixed.csv').stat().st_size
            continue
        assert m['exit']==0 and 'errors=0' in (p/'console.log').read_text()
        for line in (p/'jobs.txt').read_text().splitlines():
            args=line.split();k=args[0];frames=int(args[3])
            raw=rows(p/(k+'.csv'));assert len(raw)==frames
            params=np.fromfile(p/(k+'.params'),'<u4').reshape(-1,36)
            assert len(params)==frames and np.array_equal(params[:,2],np.arange(frames))
            for i,v in enumerate(raw):
                check=times.pop((tag,k,i))
                t=(int(v['q7'])-int(v['q0']))*1000/int(v['frequency'])
                assert abs(float(check['total'])-t)<1e-8 and abs(t-float(v['total']))<1e-4
            if int(args[11])==3:assert (p/f'{k}-{frames-1}.rgb').stat().st_size==int(args[1])*int(args[2])*3
        if tag.startswith('cost'):
            assert (p/'all-2.rgb').read_bytes()==(p/'hull-2.rgb').read_bytes()
    assert not times
    figures=[]
    for tag in ['q3b','q4','q4b']:
        p=root/'phaseB/hdsparse' if tag=='q3b' else C/(tag+'sparse')
        f=root/'media'/(tag+'sparse.png')
        crop=f.with_name('crop-'+f.name)
        rgb=p/'sparse-0.rgb'
        with Image.open(f) as im, Image.open(crop) as c:
            assert im.size==(1920,1080) and im.tobytes()==rgb.read_bytes()
            assert c.size==(640,360) and im.crop((530,658,1170,1018)).tobytes()==c.tobytes()
            v=np.asarray(im).copy()
        if tag=='q3b':ref=v
        assert (p/'sparse.params').read_bytes()==(root/'phaseB/hdsparse/sparse.params').read_bytes()
        yy=np.nonzero(np.any(v!=ref,axis=2))[0]
        figures.append(dict(variant=tag,image=f.name,fullSHA=digest(f),rgbSHA=digest(rgb),paramSHA=digest(p/'sparse.params'),cropSHA=digest(crop),x=530,y=658,w=640,h=360,changed=len(yy),minY=int(yy.min()) if len(yy) else -1,maxY=int(yy.max()) if len(yy) else -1))
        print(tag, len(yy),figures[-1]['minY'],figures[-1]['maxY'])
    for name,tab in [('frames-c',figures),('sensors-c',runs)]:
        path=root/'data'/(name+'.csv')
        if '--save' in sys.argv:
            with path.open('x',encoding='utf8',newline='') as fd:
                w=csv.DictWriter(fd,fieldnames=tab[0].keys());w.writeheader();w.writerows(tab)
        assert rows(path)==[{k:str(v) for k,v in x.items()} for x in tab]
    print('OK',len(runs),'receipts',len(byProduct),'distinct files')
if __name__=='__main__':validate()
