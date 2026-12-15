"""Вторая фаза. Контроль масок, расстояния, счётчиков и времён по файлам B."""
from phase_b import *
from probing import compare_csv,core,keymap


def trajectory(s,report,raw,events):
    results={}
    p0=params('r'+s,'series')
    req((p0[:,5]==3072).all() and (p0[:,6]==601).all() and len(p0)==8,'Эталон')
    for k,opt in [('q',0),('work',65536|2097152),('cheap',16384|2097152)]:
        run=k+s
        pair=(run,'series')
        p=params(*pair)
        req((p[:,5]==(1536 if k=='q' else 320)).all() and (p[:,34]^p0[:,34]==opt).all() and
            (p[:,7]^p0[:,7]==(0 if k=='q' else 2064)).all(),'Смена маршрута')
        q=sequence(pair,('r'+s,'series'),(5,7,34),k=='q')
        if raw:
            for i,f in enumerate(q['frames']):
                x=decode(*pair,i)[1]
                ref=decode('r'+s,'series',i)[1]
                values=core(f,x,ref)
                values.update({key:f.get(key) for key in ('edgeT','tau95','recall','ghostA','ghostY','flicker')})
                values['passed']=not f['over'] if k!='q' else max(f['T95'],f['Y95'])<=.005
                values['near'],values['mid'],values['far']=f['meanSamples']
                values['ghostN']=f.get('ghostN',0)
                compare_csv(raw.pop((run,str(i))),values)
            for ev in q['recovery']:
                row=events.pop((run,str(ev['start'])))
                req(isinstance(ev['delay'],int) and int(row['end'])==ev['delay']+ev['start'],'Окно')
        print(s,k,q['converged'],q['withinAvailable'],max(f['Y95'] for f in q['frames']),
              max(f['flicker'] for f in q['frames'][1:]),sum(f.get('ghostN',0) for f in q['frames']))
        results[k]=q
    return results


def profile(report,key,job):
    record=report['runs'][key]['tasks'][job]
    return dict(total=record['total'][0],trace=record['traceOnly'][0],
                prep=record['prefilter'][0]+record['interior'][0])


def support(s,report,table):
    keys=['fine','safe','fast','far']
    run='b'+s
    variants={key:decode(run,key)[1] for key in keys}
    x=variants['fine']
    req(np.array_equal(x,variants['safe']),'Изменился сигнал из-за марки')
    req(np.array_equal(variants['safe'],decode('work'+s,'series')[1]),'Первый кадр work')
    req(np.array_equal(variants['fast'],decode('cheap'+s,'series')[1]),'Первый кадр cheap')
    out={}
    p=params(run,'fine')
    expected=[0,2097152,2097152|16384|65536,2097152|16384|65536|1048576|4194304]
    for key,mask in zip(keys,expected):
        v=params(run,key)
        inputs(v,p,[34])
        req(v[0,34]^p[0,34]==mask,'Несогласованное включение')
        data=variants[key]
        density=data[:,:,4:7].sum()
        frac=data[:,:,7].sum()/density if key=='far' else None
        m=metric(data,x)[0]
        t=profile(report,run,key)
        if table:
            compare_csv(table.pop((s+key,)),dict(core(m,data,x),farFraction=frac,time=t['total']))
        out[key]=dict(vsFine=m,fullFar=frac,samples=density/data.shape[0]/data.shape[1],**t)
    out['shiftedVsSameStep']=metric(variants['far'],variants['fast'])[0]
    print(s,'far',out['far']['fullFar'],out['shiftedVsSameStep']['Y95'])
    return out


def bands(s,report,table):
    run='band'+s
    base=params(run,'km0')
    source=decode(run,'km0')[1]
    out={}
    previous=0.
    for key in ('km1','km2','km3','km0','b1','b4096','b4097'):
        idx=int(key[2:]) if key.startswith('km') else None
        p=params(run,key)
        expected=base.copy()
        if idx is not None:
            expected[0,35]=idx
        else:
            expected[0,34]^=int(key[1:])
        req(np.array_equal(p,expected),'Соответствие диапазона')
        x=decode(run,key)[1]
        m=metric(x,source)[0]
        byDistance=x[:,:,4:7].mean(axis=(0,1))
        req(not (x[:,:,7]>x[:,:,4:7].sum(axis=2)).any(),'Число дальних выборок')
        frac=x[:,:,7].sum()/x[:,:,4:7].sum()
        t=profile(report,run,key)
        gap=t['trace']-previous if idx is not None else None
        previous=t['trace']
        if table:
            values=dict(core(m,x,source),prefixDelta=gap,near=byDistance[0],mid=byDistance[1],
                        far=byDistance[2],fastFraction=frac,**t)
            compare_csv(table.pop((s+key,)),values)
        out[key]=dict(relative=m,distanceCounts=byDistance.tolist(),fullFar=frac,delta=gap,**t)
    req(np.array_equal(source[:,:,:7],decode('work'+s,'series')[1][:,:,:7]),'Изменение сигнала счётчиком')
    req(np.array_equal(decode(run,'b1')[1],decode(run,'b4097')[1]),'Ограничение далёкого света при запрете всей ветки')
    req(np.array_equal(source[:,:,3:],decode(run,'b4096')[1][:,:,3:]),'Изменение T при переключении освещения')
    print(s,'band fractions',out['km0']['fullFar'],'trace prefix',[(k,v['delta']) for k,v in out.items() if v['delta'] is not None])
    return out


def timing(report):
    api=keymap('phaseB-timing','run key f')
    runs=keymap('phaseB-runs','name')
    jobs=0
    mx=0.
    for name,r in report['runs'].items():
        info=runs.pop((name,))
        e=r['environment']
        req(info['status']=='PASS' and info['variant']==r['build'],'Статус')
        compare_csv(info,dict(frames=r['n'],peak=e['peak'],margin=e['minMargin'],powerW=e['maxPower'],
                              powerLimitSamples=e['powerCap']))
        for key,d in r['tasks'].items():
            for i,x in enumerate(d['total']):
                v=api.pop((name,key,str(i)))
                z=dict(total=x,trace=d['traceOnly'][i],far=d['prefilter'][i],outer=d['interior'][i],
                       local=d['nested'][i],noise=d['noise'][i])
                diff=compare_csv(v,z)
                sum_check=sum(float(v[k]) for k in ('sky','weather','mass','local','bounds','light','far','outer','trace','resolve','compose'))
                mx=max(mx,diff,abs(sum_check-x))
                jobs+=1
    for name in report['excluded']:
        req(runs.pop((name,))['status']!='PASS','Статус незавершённого запуска')
    req(mx<=1e-6 and not runs and not api,'Сводка времён')
    return dict(n=jobs,maxAbsError=mx)


if __name__=='__main__':
    report=all_runs() if PREVIEW else json.loads((QA/'phase-b.json').read_text(encoding="utf-8"))
    fields={} if PREVIEW else keymap('phaseB-raw','name frame')
    events={} if PREVIEW else keymap('phaseB-disocclusion','run start')
    hull={} if PREVIEW else keymap('phaseB-hull','name')
    band={} if PREVIEW or not (BASE/'data/phaseB-bands.csv').is_file() else keymap('phaseB-bands','name')
    results={}
    for s in ('1','6','14'):
        result=dict(series=trajectory(s,report,fields,events),support=support(s,report,hull))
        if 'band'+s in report['runs']:
            result['bands']=bands(s,report,band)
        results[s]=result
    if not PREVIEW:
        req(not fields and not events and not hull and not band,'Непроверенные строки')
        results['timing']=timing(report)
        serialize(results,QA/'quality-b.json','--save' in sys.argv)
