"""Проверка контрольных кадров FIX-02, абляций и направленной ошибки FIX-03."""
from metric import *
import re,sys

PREV=(BASE/"prev" if (BASE/"prev").is_dir() else BASE.parent/"V-DYNAMIC-WEATHER-MASTER-FIX-02")/"runs"
source={}
metadata={}


def prior(name,key,i):
    a=PREV/name/(key+'.params')
    b=PREV/name/f'{key}-{i}.bin'
    for p in (a,b):
        source[p.relative_to(PREV).as_posix()]=sha(p)
    x=np.fromfile(a,dtype='<u4').reshape(-1,36)
    req(list(x[i,:3])==[160,90,i] and x[i,6]==601,'Регрессия')
    y=np.fromfile(b,dtype='<f4').reshape(3,90*160,4)
    return x[i],y[1:].reshape(90,160,8).astype(float)


def compare_csv(record,measured):
    worst=0.
    for k,target in measured.items():
        if target is None:
            req(not record[k],'Ожидалось пустое поле')
        elif isinstance(target,bool):
            req(str(target)==record[k],'Совпадение '+k)
        else:
            d=abs(float(record[k])-target)
            req(d<1e-8,'Расхождение '+k)
            worst=max(worst,d)
    return float(worst)


def keymap(file,keys):
    path=BASE/'data'/(file+'.csv')
    rows=csvrows(path)
    table={tuple(r[k] for k in keys.split()):r for r in rows}
    req(len(table)==len(rows),'Коллизия')
    metadata[file]=sha(path)
    return table


def corr(e,T):
    # Направленная корреляция ошибки по парам облачных пикселей. Из обеих частей
    # пары отдельно вычитается средняя ошибка. Не обнуляем края и не склеиваем их.
    R={}
    for name,dx,dy in [('x',1,0),('y',0,1),('xy',1,1),('yx',-1,1),('x2',2,0),('y2',0,2)]:
        def shift(a):
            y,x=a.shape
            return a[:y-dy,max(0,-dx):x-max(0,dx)],a[dy:,max(0,dx):x-max(0,-dx)]
        u,v=shift(T)
        mask=(u<.99)&(v<.99)
        a,b=[w[mask] for w in shift(e)]
        R[name]=float(np.corrcoef(a,b)[0,1]) if len(a)>1 and a.std()>0 and b.std()>0 else None
    return R


def spectrum(e):
    y,x=e.shape
    signal=np.multiply.outer(np.hanning(y),np.hanning(x))*e
    sp=abs(np.fft.fft2(signal,norm='ortho'))**2
    z=np.fft.fftfreq(x)+1j*np.fft.fftfreq(y)[:,None]
    m=(abs(z)>.09)&(abs(z)<.45)
    inds=np.floor((np.angle(z[m])%np.pi)*(12/np.pi)).astype(int)%12
    bins=np.bincount(inds,weights=sp[m])/np.bincount(inds)
    d=(e*e).sum()
    return dict(anglePeak=bins.max()/bins.mean(),sector=int(bins.argmax()),
                nearX=(e[:,1:]*e[:,:-1]).sum()/d,nearY=(e[1:,:]*e[:-1,:]).sum()/d,
                rms=float(np.sqrt((e*e).mean())))


def core(row,x,y):
    output={k:row[k] for k in ('T95','Y95','Tmae','Ymae','activeT','activeY','coverage')}
    return dict(output,covRef=row['refCoverage'],dTmax=row['Tmax'],dYmax=row['Ymax'],
                equalT=np.array_equal(x[:,:,3],y[:,:,3]),equalLT=np.array_equal(x[:,:,:4],y[:,:,:4]))


def regression(table,s):
    run='probea'+s
    rows={}
    oldrefs={}
    for test,key,name,job in [('fast','old','p7new','raw'),('ref','ref','p7r','hi'),
                              ('p4','raw','p4h','raw'),('p4ref','ref','p4r','hi'),('dense','dense','p4h','dense')]:
        p,ref=prior(name+s,job,0)
        q=params(run,key)
        change=inputs(q,p[None,:],[7,34])
        x=decode(run,key)[1]
        if test in ['fast','ref']:
            req(not change and np.array_equal(x[:,:,:4],ref[:,:,:4]),'Регрессия P7')
        else:
            req(q[0,7]^p[7]==512 and q[0,34]^p[34]==8,'Различие P4')
            oldrefs[test]=ref
        m,_=metric(x,ref)
        rows[test]=core(m,x,ref)
        compare_csv(table.pop((s+test,)),rows[test])
    for key in ('p4','dense'):
        rows[key+'_vs_own']=metric(oldrefs[key],oldrefs['p4ref'])[0]
    return rows


def ablation(table,s):
    run='probea'+s
    specs={'raw':(0,0),'old':(0,0),'mid':(4096,0),'noskip':(0,2048),'noexit':(8192,0),
           'const':(65536,0),'fixed':(0,16),'strat':(524288,0),'stbn':(16384,0),
           'wide':(32768,0),'small':(131072,0),'dense':(0,0),'noloc':(0,16384),
           'flat':(0,1024),'fl':(0,17408)}
    result={}
    p0=params(run,'raw')
    req(p0[0,34]==(261 if s=='14' else 263) and p0[0,5]==192,'Задание probe')
    for key,(opt,flags) in specs.items():
        ref=key+'r' if key in ['noloc','flat','fl'] else 'ref'
        p=params(run,key)
        q=params(run,ref)
        inputs(p,p0,[5,7,34])
        inputs(p,q,[5,7,34])
        req(q[0,5]==3072 and q[0,7]^p0[0,7]==2064+(flags if ref!='ref' else 0) and q[0,34]==p0[0,34],'Смена эталона')
        req(p[0,34]^p0[0,34]==opt and p[0,7]^p0[0,7]==flags,'Подмена флагов')
        x,r=decode(run,key)[1],decode(run,ref)[1]
        m,e=metric(x,r)
        obs=core(m,x,r)
        obs.update(samples=x[:,:,4:7].sum(axis=-1).mean(),steps=int(p[0,5]),**spectrum(e))
        captured=table.pop((s,key))
        req(captured['ref']==ref,'Неверный контроль')
        m['csvDiff']=compare_csv(captured,obs)
        m.update(ref=ref,meanSamples=x[:,:,4:7].mean(axis=(0,1)).tolist(),correlation=corr(e,r[:,:,3]))
        if key in ('noskip','noexit','mid'):
            m['vsRaw']=metric(x,decode(run,'raw')[1])[0]
        if ref!='ref':
            m['controlDiff']=metric(r,decode(run,'ref')[1])[0]
        result[key]=m
    print(s,'ablation Y95',{k:round(r['Y95'],6) for k,r in result.items()})
    return result


def noise(table,s):
    result={}
    priorSeries=[prior('p7r'+s,'hi',i) for i in range(8)]
    for key,opt,part in [('mid',4096,0),('wide',32768,0),('stbn',16384,0),
                         ('base',0,1),('strat',524288,1),('small',131072,1)]:
        run=f'proben{s}p{part}'
        p=params(run,key)
        q=np.stack([r[0] for r in priorSeries])
        inputs(p,q,[5,7,34])
        req((p[:,5]==192).all() and (p[:,7]^q[:,7]==2064).all() and
            (p[:,34]^q[:,34]==opt).all(),'Шум, несопоставимые входы')
        prev=err=None
        frames=[]
        for i,(_,r) in enumerate(priorSeries):
            x=decode(run,key,i)[1]
            if i==0:
                a=decode('probea'+s,'raw' if key=='base' else key)[1]
                req(np.array_equal(a,x),'Отличается первый кадр')
            m,err=metric(x,r,prev,err)
            values=dict(T95=m['T95'],Y95=m['Y95'],motion=m.get('flicker'),**spectrum(err))
            m['csvDiff']=compare_csv(table.pop((s,key,str(i))),values)
            m.update(correlation=corr(err,r[:,:,3]),samples=x[:,:,4:7].sum(axis=-1).mean())
            frames.append(m)
            prev=r
        mean=lambda k:float(np.mean([r[k] for r in frames if k in r]))
        result[key]=dict(meanY95=mean('Y95'),firstY95=frames[0]['Y95'],meanMotion=mean('flicker'),
                         meanSamples=mean('samples'),frames=frames)
    print(s,'Y95(0)/dy/N',{k:tuple(round(r[z],5) for z in ('firstY95','meanMotion','meanSamples')) for k,r in result.items()})
    return result


def stbn():
    p=BASE/'src/probe.hlsl'
    block=re.search(r'ranks\[1024\]=\{([^}]+)\}',p.read_text(encoding="utf-8"))[1]
    m=np.asarray([int(s.rstrip('u')) for s in block.split(',')],dtype='<u4').view('u1').reshape(16,16,16).astype(float)
    req((np.bincount(m.ravel().astype(int))==16).all(),'Гистограмма')
    xy=np.abs(np.fft.fft2(m))**2
    xy[:,0,0]=0
    t=np.abs(np.fft.fft(m,axis=0))**2
    t[0]=0
    f=np.fft.fftfreq(16)*16
    k=f[None,:]**2+f[:,None]**2
    band=[xy[:,(k<=4)&(k>0)].mean()/xy.mean(),t[1:3].mean()/t.mean()]
    req(np.allclose(json.loads((BASE/'data/mask.json').read_text())['stbn'],band),'Спектр')
    return dict(xy_time=band,sha256=sha(p),period=16)


if __name__=="__main__":
    base=keymap('baseline','name')
    fields=keymap('ablation','scene job')
    active=keymap('noise','scene job frame')
    report=dict(selftest=selftest(),stbn=stbn(),data=metadata,prevSHA256=source)
    for s in ['1','6','14']:
        report[s]=dict(regression=regression(base,s),ablation=ablation(fields,s),noise=noise(active,s))
    req(not base and not fields and not active,'Лишние строки')
    if '--preview' not in sys.argv:
        serialize(report,QA/'probing.json','--save' in sys.argv)
