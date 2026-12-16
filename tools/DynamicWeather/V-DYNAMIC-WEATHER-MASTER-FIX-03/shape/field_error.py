"""Контроль двух входов P7 до построения Mass. Изолированная арифметика CPU FP64."""
import argparse
import json
from pathlib import Path
import numpy as np
from check_form import HOME, OLD, P7, Field, lut, cu, sm, sat, sha


def err(a,b):
    v=np.asarray(a)-np.asarray(b)
    if not np.isfinite(v).all():
        raise ValueError('Неконечное значение')
    return dict(mean=v.mean(),mae=np.abs(v).mean(),rms=np.sqrt(np.mean(v**2)),
                p95=np.quantile(np.abs(v),.95),p99=np.quantile(np.abs(v),.99),maximum=np.max(np.abs(v)))


def random32(x):
    mask=0xffffffff
    z=np.asarray(x,np.uint64)&mask
    z=((z^(z>>16))*0x7feb352d)&mask
    z=((z^(z>>15))*0x846ca68b)&mask
    return z^(z>>16)


def analytic(p,seed):
    # p содержит координаты в долях периода. Вычисление в точках, без 3D-текстуры.
    p=np.asarray(p,dtype=float)%1.
    def jitter(x,y,z,n,salt):
        i=(x%n)+37*(y%n)+1369*(z%n)+4567*seed+salt
        h=random32(i)
        return tuple(((h>>d)&1023).astype(float)/1024-.5 for d in (0,10,20))
    def cells(n,salt):
        x,y,z=(p*n).astype('i8')
        dx,dy,dz=.5-(p*n)%1.
        value=2.
        for i,j,k in np.ndindex(3,3,3):
            a,b,c=jitter(x+i-1,y+j-1,z+k-1,n,salt)
            d=(dx+i-1+.82*a)**2+(dy+j-1+.82*b)**2+(dz+k-1+.82*c)**2
            value=np.minimum(value,d)
        return sat(1.09-1.18*np.sqrt(value))
    x,y,z=(p*8).astype('i8')
    frac=(p*8)%1.
    u,v,w=frac
    l,m,r=frac**3*(10+frac*(6*frac-15))
    total=0.
    for i,j,k in np.ndindex(2,2,2):
        a,b,c=jitter(x+i,y+j,z+k,8,325621)
        scale=np.sqrt(np.maximum(.001,a*a+b*b+c*c))
        weight=(l if i else 1-l)*(m if j else 1-m)*(r if k else 1-r)
        total+=weight*(a*(u-i)+b*(v-j)+c*(w-k))/scale
    return np.array([sat(.5+1.12*total),cells(8,7187),cells(14,92137)])


def corners(p,n,seed):
    # Посещаются только восемь соседей каждой пробы. Глобальная 128³ не создаётся.
    q=p*n-.5
    rem=q%1.
    base=np.floor(q)
    raw=quantized=0.
    for i,j,k in np.ndindex(2,2,2):
        offset=np.array([[i],[j],[k]])
        v=analytic((base+offset+.5)/n,seed)
        coeff=np.prod(np.where(offset,rem,1-rem),axis=0)
        raw+=coeff*v
        quantized+=coeff*(np.rint(v*255)/255)
    return raw,quantized


def lattice2d(seed,quantize):
    # R задаёт решётку независимых чисел. Увеличение частоты при пересоздании
    # R меняет поле. Контроль здесь — те же хэши и те же билинейные веса.
    def sample(x,z):
        i,j=np.floor(x).astype('i8'),np.floor(z).astype('i8')
        a,b=x-i,z-j
        total=0.
        for l,m in np.ndindex(2,2):
            key=((i+l)&63)+64*(((j+m)&63)+64*18)+4567*seed
            y=(random32(key)>>8).astype(float)/16777216
            if quantize:
                y=np.rint(y*255)/255
            total+=y*(a if l else 1-a)*(b if m else 1-b)
        return total
    return sample


def weather(x,z,n):
    # Вычисление formulas Weather/region для 1, 3, 6 и 14 при времени 0.
    lo=.55*n(.38*x,.38*z)+.31*n(.96*x+15.2,.96*z+15.2)+.14*n(2.7*x+6,2.7*z+6)
    mid=.56*n(.5*x,.5*z)+.23*n(1.6*x,1.6*z)+.105*(1+np.sin(3.1*x+1.3*z+3*n(.48*x,.48*z)))
    dx,dz=n(x*.52+7,z*.52+7)-.5,n(x*.64+21,z*.64+21)-.5
    c1=((x+1.35*dx+5.4)/3.75)**2+((z+1.35*dz-10.5)/2.85)**2
    c2=((x-1.42*dx-6.6)/4)**2+((z-1.42*dz-15.2)/3.8)**2
    core=np.exp(-np.minimum(c1,c2))
    rain=.94*sm(.28,.65,core+.14*(lo-.5))*(.38+.62*n(2.35*x,2.35*z))
    tower=sat(core*(.43+.81*n(.91*x,.91*z)+.72*lo))
    mask=sm(.1,2.1,np.minimum(16-np.abs(x),16-np.abs(z-10)))
    return dict(sparse=(lo-.235)*mask,lo=lo*mask,mid=mid*mask,
                storm=np.maximum(lo-.125,sm(.07,.6,core)*.98)*mask,
                stormMid=mid*sat(core*3)*mask,rain=rain*mask,tower=tower*mask)


def sample_field(x,z,n,freq):
    r=freq*32
    q=(np.arange(r)+.5)/freq
    table=weather(q[:,None]-16,q[None,:]-6,n)
    u=np.clip((x+16)*freq-.5,0,r-1)
    v=np.clip((z+6)*freq-.5,0,r-1)
    i,j=u.astype(int),v.astype(int)
    def interp(data):
        ans=0.
        for dx,dz in np.ndindex(2,2):
            weight=(u-i if dx else 1-(u-i))*(v-j if dz else 1-(v-j))
            ans+=weight*data[np.minimum(i+dx,r-1),np.minimum(j+dz,r-1)]
        return ans
    return ({k:interp(v) for k,v in table.items()},
            {k:interp(v.astype('f2').astype('f8')) for k,v in table.items()})


def measure_noise(seed,field):
    rng=np.random.default_rng(128316)
    xyz=rng.uniform(-1.25,2.25,size=(3,4096))
    direct=analytic(xyz,seed)
    probes={'direct':direct}
    for n in (32,64,128):
        probes[str(n)],probes[f'u{n}']=corners(xyz,n,seed)
    center=(rng.integers(0,64,size=(3,4096))+.5)/64
    oracle=analytic(center,seed)
    assert np.max(np.abs(field.ns(*center)+.5-np.rint(oracle*255)/255))<1e-12
    assert np.max(np.abs(field.ns(*xyz)+.5-probes['u64']))<1e-12
    assert np.max(np.abs(analytic(xyz+1,seed)-direct))<1e-11
    out={}
    for i,key in enumerate(('gradient','billow8','billow14')):
        out[key]={k:err(a[i],direct[i]) for k,a in probes.items() if k!='direct'}
        out[key]['quant64']=err(probes['u64'][i],probes['64'][i])
    return out


def measure_field(seed,field):
    rng=np.random.default_rng(331178)
    x,z=rng.uniform(-16,16,size=(2,16384))
    z+=10
    q=lattice2d(seed,True)
    exact=lattice2d(seed,False)
    assert np.max(np.abs(field.n2(x,z)-q(x,z)))<1e-13
    direct=weather(x,z,q)
    baseline=weather(x,z,exact)
    out={k:{'redUNORM8':err(direct[k],baseline[k])} for k in direct}
    cases={'direct':direct}
    for freq in (3,6,12):
        f,half=sample_field(x,z,q,freq)
        cases[str(freq)]=half
        for key in direct:
            row=out[key]
            row[f'grid{freq}']=err(f[key],direct[key])
            row[f'fp16_{freq}']=err(half[key],f[key])
            row[f'p7_{freq}']=err(half[key],direct[key])
            if key in ('tower','rain'):
                wet=direct[key]>.01
                row[f'wet_{freq}']=err(half[key][wet],direct[key][wet])
                row['wetCount']=int(wet.sum())
    # Только распространение ошибки в Cu. Никакой Mass, Lit или видовой трассировки.
    # Берём те же столбцы и одинаковые контрольные высоты, чтобы вклад ds сократился.
    size=3072
    x,z=x[:size],z[:size]
    y=(np.arange(18)[:,None]+.5)/8+1.125
    ripple=q(x*.83+53,z*.83+53)-.5
    bottom=1.27+.25*ripple
    def ns(x,y,z):
        return analytic(np.array(np.broadcast_arrays(x,y,z)),seed)-.5
    tau={}
    for label,mode,cover in [('sparse',1,'sparse'),('partly',3,'lo')]:
        def integrate(f,sampler):
            c=f[cover][:size]
            sigma,_=cu(x,y,z,bottom,c-.068*(mode==3),ripple,mode==1,sampler)
            return (sigma*((c>.065)&(y>bottom))).sum(axis=0)/8
        ref=integrate(direct,field.ns)
        mass={name:integrate(value,field.ns) for name,value in cases.items() if name!='direct'}
        resolved=integrate(direct,ns)
        def delta(a,b):
            return dict(tau=err(a,b),T=err(np.exp(-a),np.exp(-b)),
                        eitherT98=err(np.exp(-a[np.maximum(a,b)>.020202707]),np.exp(-b[np.maximum(a,b)>.020202707])),
                        meanTau=a.mean(),meanRef=b.mean(),coverage=np.mean(a>np.log(2)),refCoverage=np.mean(b>np.log(2)))
        tau[label]={f'field{k}':delta(a,ref) for k,a in mass.items()}
        tau[label]['noise64']=delta(ref,resolved)
        tau[label]['both']=delta(mass['6'],resolved)
    return dict(weather=out,noiseR=err(q(x,z),exact(x,z)),columns=tau)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',default='field-error.json')
    args=parser.parse_args()
    assert Path(args.output).name==args.output
    report=dict(sha={f.name:sha(f) for f in (P7,Path(__file__),HOME/'check_form.py',OLD/'shape/columns.py')},
                seeds={})
    for seed in [71,277]:
        field=Field(lut(seed))
        record=measure_field(seed,field)
        record['noise']=measure_noise(seed,field)
        report['seeds'][seed]=record
        for k,r in record['columns'].items():
            print(seed,k,[(v,round(x['T']['p95'],5),round(x['eitherT98']['p95'],5)) for v,x in r.items()],flush=True)
    with (HOME/args.output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
