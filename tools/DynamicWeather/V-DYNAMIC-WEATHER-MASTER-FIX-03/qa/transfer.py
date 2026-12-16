"""Перенос FIX-03. Полный контроль raw/readback без вызова рендерера."""
from metric import *
from slab_qa import read_table,coeff,source
import sys


def table_test(run):
    p=params(run,'table')
    req(p.shape==(1,36) and p[0,34]==8388608 and list(p[0,:2])==[128,32],"Режим LUT")
    buf=decode(run,'table')[1]
    measured,guide=buf[:,:,:4],buf[:,:,4:]
    y,x=np.indices((32,128))
    b=x%16
    down=(x//16).astype(float)
    inc=(y%8+.5)/8
    vy=(y//8+.5)/2-1
    tau=.24*b*b/inc
    refinput=np.stack([tau,down,inc,vy],axis=-1)
    delta=abs(guide-refinput)
    req((delta[:,:,1:]==0).all() and (delta[:,:,0]<6e-5).all(),"Геометрия LUT")
    data=read_table()
    r=.6*np.sqrt((1-vy*vy)*(1-inc*inc))
    c=inc*vy+r
    shape=np.stack([np.ones_like(vy),vy,1.5*vy**2-.5,(1-.5776**2)/(1+.5776**2-2*.5776*c)**1.5,
                    .5*vy*(5*vy*vy-3),r,vy*r,2*r*r-(1-vy**2)*(1-inc**2)],axis=-1)
    signal=np.zeros((32,128,8))
    # Входы восстановлены из координат. Считаем и точки с x>48.
    for i in range(32):
        depth=inc[i]*tau[i]
        signal[i]=shape[i]*coeff(data,depth,depth+down[i],inc[i,0])
    E=np.exp(-tau)
    truth=np.stack([.98*E*source("blend",c),np.maximum(0,signal.sum(axis=-1)),
                    np.maximum(0,signal[:,:,:4].sum(axis=-1)),E],axis=-1)
    diff=abs(truth-measured)
    mx=diff.max(axis=(0,1))
    swap=abs(truth[:,:,1]-measured[:,:,2]).max()
    req(np.all(mx<=[2e-5,.003,.003,3e-7]) and swap>.003,"Прямой, многократный или T")
    return dict(maxAbs=mx.tolist(),p95=np.percentile(diff,95,axis=(0,1)).tolist(),
                guideMax=delta.max(axis=(0,1)).tolist(),swapped=float(swap))


def trajectory(tag,s):
    pair=lambda key:(tag+key+s,key)
    q,r,w=map(pair,'qrw')
    trial=params(*w)
    ref=params(*r)
    req(len(trial)==8 and (trial[:,6]==601).all() and (trial[:,4]==int(s)).all(),"Длина, seed, сцена")
    req((trial[:,5]==320).all() and (ref[:,5]==3072).all() and (trial[:,7]^ref[:,7]==2064).all(),"Различия шагов")
    req(np.all(trial[:,34]^ref[:,34]==65536),"Шаги рабочего режима")
    oracle=sequence(q,r,(5,),True)
    result=sequence(w,r,(5,7,34))
    first=result["frames"][0]
    for f in result["frames"]:
        req(f["samples95Max"][1]<6144,"Достигнут предел цикла")
    mean=np.mean([f['meanSamples'] for f in result["frames"]],axis=0)
    print(tag,s,oracle['converged'],result['withinAvailable'],'counts',mean,mean.sum(),'max Y/T',max(f['Y95'] for f in result['frames']),max(f['T95'] for f in result['frames']),'first',first['Y95'],'dy',result['meanFlicker'])
    return dict(reference=oracle,work=result)


def spatial(tag,s):
    run=tag+'space'+s
    deep=tag+'deep'+s
    output={}
    for variant,opt in [('coarse',64),('local',96),('full',262240),('truth',80)]:
        trio=[(run,variant+'768'),(run,variant+'1536'),(deep,variant+'3072')]
        a,b,c=trio
        p=params(*c)[0]
        req(p[4]==int(s) and p[5]==3072 and p[6]==277 and p[7]==3736 and p[34]==opt,'Контроль сетки')
        data=dict(first=sequence(a,b,[5],True),second=sequence(b,c,[5],True))
        if variant!='truth':
            t=sequence(c,(deep,'truth3072'),[34])
            data['vsContinuous']=t
        if variant=='local':
            data['vsFull']=sequence(c,(deep,'full3072'),[34])
        output[variant]=data
        print(tag,s,variant,[tuple(round(v['frames'][0][k],6) for k in ('T95','Y95')) for v in data.values()])
    return output


def solar(tag,s):
    data={}
    for a,b in [(6,9),(9,12),(6,12)]:
        pair=[(tag+'lit'+str(i),'s'+s) for i in (a,b)]
        for idx,(run,job) in enumerate(pair):
            req(list(map(int,loadrun(run)[0]["cmd"][4:]))==[6,(a,b)[idx]],"Сетка света")
        d=sequence(*pair)
        req(d['frames'][0]['Tmax']==0,'Сетка света изменила плотность')
        data[str(a)+'_'+str(b)]=d
    print(tag,s,'light',[round(d['frames'][0]['Y95'],6) for d in data.values()])
    return data


def complete(*names):
    return all((RUN/n/'receipt.json').exists() and loadrun(n)[0]['state']=='PASS' for n in names)


def inspect(tag):
    out={}
    if complete(tag+'smoke') and (RUN/(tag+'smoke')/'table-0.bin').exists():
        out['table']=table_test(tag+'smoke')
        print(tag,'lut',out['table'])
    for s in ('1','6','14'):
        data={}
        if complete(*(tag+k+s for k in 'qrw')):
            data['trajectory']=trajectory(tag,s)
        if complete(tag+'space'+s,tag+'deep'+s):
            data['density']=spatial(tag,s)
        if complete(*(tag+'lit'+str(n) for n in (6,9,12))):
            data['light']=solar(tag,s)
        if data:
            out[s]=data
    return out


def diagnostics(tag):
    from probing import compare_csv,core,keymap
    raw=keymap(tag+'raw','name frame')
    spatial=keymap(tag+'space','name')
    windows=keymap(tag+'disocclusion','run start')
    err=0.
    result={}
    for s in ('1','6','14'):
        for k in ('q','w'):
            run=tag+k+s
            target=tag+'r'+s
            previous=dy=None
            for i in range(8):
                x=decode(run,k,i)[1]
                y=decode(target,'r',i)[1]
                m,dy=metric(x,y,previous,dy)
                o=core(m,x,y)
                for key in ('edgeT','tau95','recall','ghostA','ghostY','flicker'):
                    o[key]=m.get(key)
                o['ghostN']=m.get('ghostN',0)
                o['near'],o['mid'],o['far']=x[:,:,4:7].mean(axis=(0,1))
                o['passed']=not m['over'] if k=='w' else max(m['T95'],m['Y95'])<=.005
                if o['ghostN']:
                    rec=windows.pop((run,str(i)))
                    req(int(rec['end'])==i and o['ghostA']<=.01 and o['ghostY']<=.015,'Маска')
                err=max(err,compare_csv(raw.pop((run,str(i))),o))
                previous=y
        def check(name,a,b):
            m,_=metric(a,b)
            return compare_csv(spatial.pop((s+'_'+name,)),core(m,a,b))
        d=tag+'deep'+s
        run=tag+'space'+s
        for key in ('coarse','local','full','truth'):
            x=decode(run,key+'768')[1]
            y=decode(run,key+'1536')[1]
            z=decode(d,key+'3072')[1]
            truth=decode(d,'truth3072')[1]
            err=max(err,check(key+'_768_1536',x,y),check(key+'_1536_3072',y,z),check(key+'_direct',z,truth))
        def lit(n):
            return decode(tag+'lit'+str(n),'s'+s)[1]
        for n in (6,9,12):
            err=max(err,check(f'lit{n}_12',lit(n),lit(12)))
        err=max(err,check('light_nested',decode(run,'local1536')[1],lit(6)))
        run=tag+'d'+s
        w=decode(run,'work')[1]
        req(np.array_equal(w,decode(tag+'w'+s,'w')[1]),'Первый кадр')
        observations={}
        for key in ('work','skipoff','complete','strong','base'):
            p=params(run,key)
            inputs(p,params(run,'work'),[7,34])
            x=decode(run,key)[1]
            r=decode(tag+'r'+s,'r')[1]
            rows=dict(ref=metric(x,r)[0],work=metric(x,w)[0],meanSamples=x[:,:,4:7].mean(axis=(0,1)).tolist())
            observations[key]=rows
        result[s]=observations
        print(s,[(key,round(z['ref']['Y95'],6),round(z['work']['Tmax'],7),round(z['work']['Ymax'],7)) for key,z in observations.items()])
    req(not raw and not spatial and not windows,'Лишние результаты')
    return dict(maxCSVDiff=err,controls=result)


if __name__=="__main__":
    result={'selftest':selftest(),'diagnostics':diagnostics('q1')}
    tags=sorted({loadrun(n.name)[0]["build"] for n in RUN.iterdir() if (n/"receipt.json").is_file()})
    for tag in tags:
        if data:=inspect(tag):
            result[tag]=data
    if '--preview' not in sys.argv:
        serialize(result,QA/'transfer.json','--save' in sys.argv)
