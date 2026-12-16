import json, math, hashlib
from pathlib import Path
import numpy as np
from numpy.polynomial.legendre import leggauss, legvander

F = Path(__file__).resolve().parents[1]
R = 6360.
height = np.array([8., 1.2])
br = np.array([.005802, .013558, .0331])
bm = .00444
bo = np.array([.0006497166, .0018809, .000085018])
# Точные узлы B0. Используются в независимой квадратуре.
br0 = .00124062/np.array([.680,.550,.440])**4
bo0 = 300*2.687e20/15 * np.array([1.209,3.5,.1582])*1e-25

def stats(x):
    a = np.abs(np.asarray(x)).ravel()
    assert np.isfinite(a).all() and len(a)
    return dict(n=len(a), mae=float(a.mean()), rmse=float(np.sqrt((a*a).mean())),
                p95=float(np.quantile(a,.95)), maximum=float(a.max()))

def limit(h,m):
    b = (R+h)*m
    return np.sqrt(b*b+(60-h)*(2*R+60+h))-b

def optical(h,m,n,end=None):
    # FP64, точная сфера, составная квадратура Гаусса по радиусу вдоль луча.
    stop = limit(h,m) if end is None else end
    u,w = leggauss(12)
    t = ((np.arange(n)[:,None]+.5+.5*u)*stop/n).ravel()
    y = np.sqrt((R+h)**2+t*(2*(R+h)*m+t))-R
    dens = np.stack([np.exp(-y/8),np.exp(-y/1.2),np.maximum(0,1-np.abs(y-25)/15)],axis=1)
    masses = np.tile(w,n) @ dens * (.5*stop/n)
    return br0*masses[0]+bm*masses[1]+bo0*masses[2]

def approx(h,m,v=2):
    z = abs(m)*np.sqrt(.5*R/height)
    u=1/(1+.3275911*z)
    scaled=u*(.254829592+u*(-.284496736+u*(1.421413741+u*(-1.453152027+u*1.061405429))))
    positive = np.exp(-h/height)*scaled
    both=2*np.exp(-max(0,h-.5*R*m*m)/height)
    masses=np.sqrt(.5*math.pi*R*height)*(positive if m>=0 else np.maximum(0,both-positive))
    p=np.clip((h-10)/15,0,1)
    q=np.clip((40-h)/15,0,1)
    oz=(15-7.5*p*p if h<25 else 7.5*q*q)/math.sqrt(max(.002,m*m+2*(25-h)/R))
    if v>=2:
        x=abs(R*m); t=h-.5*R*m*m
        roots=np.sqrt(2*R*np.maximum(0,np.array([10,25,40])-t))
        def part(a):
            b=roots[1:]
            c=t+(a*a+a*b+b*b)/(6*R)
            return np.maximum(0,b-a)@np.clip(np.array([c[0]-10,40-c[1]])/15,0,1)
        oz=part(np.maximum(x,roots[:2]))
        if m<0:oz=max(0,2*part(roots[:2])-oz)
    return np.exp(-br*masses[0]-bm*masses[1]-bo*oz)

def finite(h,m,d,v=2):
    a=(m + (d*(1-m*m)/(3*R) if v>=2 else 0))*d/height
    factor=1-a*.5 if np.abs(a).max()<.001 else -np.expm1(-a)/a
    mass=np.exp(-h/height)*d*factor
    return np.exp(-br*mass[0]-bm*mass[1])

def columns(v):
    segments=[]; infinity=[]; ref=[]; samples=[]
    for h in (.002,1.3,2.,5.,8.,12.,24.,32.):
        for deg in (-4,-2,-1,-.5,0,.1,1,3,8,15,30,60,90):
            m = np.sin(np.deg2rad(deg))
            if m<0 and (R+h)**2*(1-m*m)<R**2: continue
            col32=np.exp(-optical(h,m,32)); col96=np.exp(-optical(h,m,96))
            check = approx(h,m,v)
            ref.append(col32-col96);infinity.append(check-col96)
            samples.append(dict(h=h,deg=deg,T=col96.tolist(),estimate=check.tolist()))
            if h<=2. and m>=0:
                for d in (.1,.5,1,4,8,16,24,32,120):
                    if h+d*m<=9:segments.append(finite(h,m,d,v)-np.exp(-optical(h,m,32,d)))
    return dict(gauss32_96=stats(ref),infinite=stats(infinity),finite=stats(segments),rays=samples)

def hg(c,g):
    return (1-g*g)/(1+g*g-2*g*c)**1.5
def phase(c):
    return .83*hg(c,.76)+.17*hg(c,-.27)

def sky(theta,solar,az,n,analytic,multi,end=None,v=2):
    # Первичное рассеяние. Одна шкала облучённости 4*pi*1.55, без диска.
    h=.002
    m,ms=np.sin(np.deg2rad([theta,solar]))
    cos=np.cos(np.deg2rad([theta,solar]))
    mu=m*ms+cos[0]*cos[1]*np.cos(np.deg2rad(az))
    t=(np.arange(n+1)/n)**2*(limit(h,m) if end is None else end)
    steps=np.diff(t)
    mid=(t[:-1]+t[1:])*.5
    radii=np.sqrt((R+h)**2+mid*(mid+2*m*(R+h)))
    alt=radii-R
    sun=((R+h)*ms+mu*mid)/radii
    if analytic:
        visibility=np.clip(.5+(sun+np.sqrt(2*alt/R))/.0093,0,1)
        direct=np.stack([approx(a,k,v) for a,k in zip(alt,sun)])*(visibility**2*(3-2*visibility))[:,None]
    else:
        direct=np.stack([np.exp(-optical(a,k,24)) if k>=0 or (R+a)**2*(1-k*k)>R**2 else np.zeros(3) for a,k in zip(alt,sun)])
    r=np.exp(-alt[:,None]/8)*(br if analytic else br0)
    mie=np.exp(-alt[:,None]/1.2)*bm
    ext=r+mie+(bo if analytic else bo0)*np.maximum(0,1-np.abs(alt[:,None]-25)/15)
    f=.5*(1-np.exp(-1.75*(r*8+.9*mie*1.2))) if multi else 0
    src=direct*(r*(.75*(1+mu*mu))+.9*mie*hg(mu,.8)+(r+.9*mie)*(f/(1-f)))
    tau=ext*steps[:,None]
    tr=np.exp(-tau)
    previousT=np.exp(-np.vstack([np.zeros((1,3)),np.cumsum(tau[:-1],axis=0)]))
    return 1.55*np.sum(previousT*(1-tr)*src/ext,axis=0)

def skies(v):
    controls=[]; conv=[]; err=[]; effects=[]; ap=[]
    for theta,solar,az in [(0,45,90),(5,30,0),(90,45,0),(45,45,0),(25,12,80),(2,2,30),(10,0,0),(3,-1,50),(20,-3,160),(6,-6,15),(60,-10,0)]:
        arg=theta,solar,az
        ref=sky(*arg,384,False,False)
        lo=sky(*arg,192,False,False)
        fast=sky(*arg,32,True,False,v=v)
        ms=sky(*arg,32,True,True,v=v)
        conv.append(ref-lo);err.append(fast-ref);effects.append(ms-fast)
        for d in (1,4,8,20):
            k=np.sin(np.deg2rad(theta))
            if d*k>9:continue
            local=sky(*arg,96,False,False,end=d)
            approxL=fast*np.minimum(1,(1-finite(.002,k,d,v))/(1-approx(.002,k,v)))
            ap.append(approxL-local)
        controls.append(dict(deg=arg,ref=ref.tolist(),approx=fast.tolist(),with_feedback=ms.tolist()))
    return dict(reference192_384=stats(conv),single=stats(err),feedback_delta=stats(effects),
                aerial_single=stats(ap),rays=controls)

def aerial(extended):
    # Проверка первичного рассеяния и отдельно ошибки замыкания при том же f.
    rows=[];old=[];new=[];newms=[];conv=[]
    fixtures=[(0,45,90),(5,30,0),(90,45,0),(45,45,0),(25,12,80),(2,2,30),(10,0,0),(3,-1,50),(20,-3,160),(6,-6,15),(60,-10,0)]
    if extended:
        fixtures=[(a,b,c) for a,b in ((1.2,1.2),(2.5,-1.7),(27,27),(36,7),(15,43),(30,12),(16,0),(2,-3),(14,63),(55,32)) for c in (0,15,114)]
    for arg in fixtures:
        theta,solar,az=arg
        full=sky(*arg,32,True,False)
        k,m=np.sin(np.deg2rad([theta,solar]))
        cos=np.cos(np.deg2rad([theta,solar]))
        mu=k*m+cos[0]*cos[1]*np.cos(np.deg2rad(az))
        def illum(h):
            p=np.clip(.5+(m+np.sqrt(2*h/R))/.0093,0,1)
            return approx(h,m)*p*p*(3-2*p)
        def mean(d):
            a=np.maximum(1e-8,d/height)
            return np.exp(-.002/height)*(-np.expm1(-a))/a
        for d in ((.8,3.7,10,19,30) if extended else (1,4,8,20)):
            if d*k>9: continue
            local=sky(*arg,96,False,False,end=d)
            low=sky(*arg,48,False,False,end=d)
            localms=sky(*arg,96,False,True,end=d)
            T=finite(.002,k,d)
            oldL=full*np.minimum(1,(1-T)/(1-approx(.002,k)))
            dz=k*d+d*d*(1-k*k)/(3*R)
            rho=mean(dz)
            r=br*rho[0]*illum(.002+.43*dz)
            a=.9*bm*rho[1]*illum(.002+min(.42*dz,1.15))
            f=.5*(1-np.exp(-1.75*(br*rho[0]*8+.9*bm*rho[1]*1.2)))
            J=1.55*(1-T)/np.maximum(1e-10,-np.log(T))*d
            fast=J*(r*.75*(1+mu*mu)+a*hg(mu,.8))
            withms=fast+J*(r+a)*f/(1-f)
            new.append(fast-local); old.append(oldL-local);newms.append(withms-localms);conv.append(local-low)
            rows.append(dict(deg=arg,d=d,local=local.tolist(),ap=fast.tolist()))
    return dict(control48_96=stats(conv),sky_fraction=stats(old),finite_source=stats(new),same_feedback=stats(newms),rays=rows)

def slab(tau,n,q,extra=False):
    # Стационарный плоскопараллельный перенос. Внешнее облучение 4*pi по нормали.
    # Дискретные ординаты и разложение азимутально усреднённой фазы по Лежандру.
    mu,w=leggauss(q)
    l=np.arange(q)
    v=legvander(mu,q-1)
    coeff=(2*l+1)*(.83*.76**l+.17*(-.27)**l)
    operator=(v*coeff)@v.T * (.5*w)
    x=tau*(np.arange(n)+.5)/n
    direct=np.exp(-x)[:,None]*phase(mu)
    half=np.exp(-.5*tau/n/np.abs(mu))
    tr=half**2
    source=direct.copy()
    # Обе полусферы обновляются одновременно от противоположных границ.
    for count in range(1,2401):
        halfq=q//2
        a=np.concatenate([source[::-1,:halfq],source[:,halfq:]],axis=1)
        field=np.zeros_like(source)
        carry=np.zeros(q)
        for i in range(n):
            field[i]=carry*half+a[i]*(1-half)
            carry=carry*tr+a[i]*(1-tr)
        field[:,:halfq]=field[::-1,:halfq].copy()
        scatter=field @ operator.T
        residual=np.max(np.abs(direct+scatter-source))
        source=direct+scatter
        if residual<1e-7:break
    check=np.array([-.96,-.73,-.37,.15,.45,.83,.94] if extra else [-.9,-.6,-.2,.2,.6,.9,.98])
    response=(legvander(check,q-1)*coeff)@v.T * (.5*w)
    physical=np.exp(-x)[:,None]*phase(check)+field @ response.T
    def estimate(angles,v):
        T=np.exp(-x)[:,None]
        primary=(.53 if v==1 else .84)*T*phase(angles)
        if v==1:
            return primary+.29*T**.5*(.5+.5*hg(angles,.38))+.18*T**.25, primary
        decay=T**.125 if v==2 else 1/(1+x[:,None]/7)
        if v>=4:decay=.5*(T**.125+1/(1+x[:,None]/7))
        source_fit=primary+1.1*(1-T)*np.sqrt(T)*(.45+.55*hg(angles,.38))+.70*(1-T)**2*decay
        if v==5:
            up=T**.54
            source_fit+=1.15*(1-angles)*(1-T)*(.26+.74*up)/(1+.31*x[:,None])
        return source_fit,primary
    candidate,primary=estimate(check,2)
    diffusion,_=estimate(check,3)
    blend,_=estimate(check,4)
    bounded,_=estimate(check,5)
    previous,_=estimate(check,1)
    def collect(src,angles):
        offset=np.where(angles<0,x[:,None],tau-x[:,None])-.5*tau/n
        return np.sum(src*np.exp(-np.maximum(0,offset)/np.abs(angles))*(-np.expm1(-tau/n/np.abs(angles))),axis=0)
    normalizedFlux=.5*(w*np.abs(mu))@carry+math.exp(-tau)
    empirical,_=estimate(mu,2)
    diffuse,_=estimate(mu,3)
    halfmix,_=estimate(mu,4)
    bonus,_=estimate(mu,5)
    extraFlux=.5*(w*np.abs(mu))@collect(bonus,mu)+math.exp(-tau)
    mixedFlux=.5*(w*np.abs(mu))@collect(halfmix,mu)+math.exp(-tau)
    diffuseFlux=.5*(w*np.abs(mu))@collect(diffuse,mu)+math.exp(-tau)
    approxFlux=.5*(w*np.abs(mu))@collect(empirical,mu)+math.exp(-tau)
    return dict(tau=tau,n=n,q=q,mu=check.tolist(),iterations=count,residual=float(residual),
                reference=collect(physical,check).tolist(),air5=collect(bounded,check).tolist(),air5_energy=float(extraFlux),air4=collect(blend,check).tolist(),mixed_energy=float(mixedFlux),air3=collect(diffusion,check).tolist(),diffuse_energy=float(diffuseFlux),previous=collect(previous,check).tolist(),candidate=collect(candidate,check).tolist(),
                primary_only=collect(primary,check).tolist(),energy=float(normalizedFlux),candidate_energy=float(approxFlux))

def clouds(large=False,extra=False):
    checks=[];delta=[];err=[];single=[];prev=[];other=[];balanced=[];fifth=[]
    for t in ((.25,1.5,4.,8.,14.) if extra else (20.,) if large else (.05,.5,2.,6.,10.)):
        scale=3 if large else 2 if t>10 else 1
        low=slab(t,96*scale,24,extra);high=slab(t,192*scale,48,extra)
        y=np.array(high['reference'])
        delta.append(y-low['reference']);prev.append(y-high['previous']);err.append(y-high['candidate']);single.append(y-high['primary_only'])
        checks.append(dict(coarse=low,dense=high))
        other.append(y-high['air3'])
        balanced.append(y-high['air4'])
        fifth.append(y-high['air5'])
    return dict(convergence=stats(delta),air5=stats(fifth),air4=stats(balanced),air3=stats(other),candidate=stats(err),previous=stats(prev),primary_only=stats(single),slabs=checks)

def flux_scan():
    # Только модель Air5, вертикальный падающий пучок и бесконечный плоский слой.
    mu,w=leggauss(48);q,j=leggauss(128)
    thickness=np.linspace(.001,50,1000)
    ratios=[]
    for tau in thickness:
        x=tau*(q+1)/2
        t=np.exp(-x)[:,None]
        up=np.exp(-.54*x)[:,None]
        src=.84*t*phase(mu)+1.1*(1-t)*np.sqrt(t)*(.45+.55*hg(mu,.38))
        src+=.35*(1-t)**2*(t**.125+1/(1+x[:,None]/7))
        src+=1.15*(1-mu)*(1-t)*(.26+.74*up)/(1+.31*x[:,None])
        dist=np.where(mu<0,x[:,None],tau-x[:,None])
        ratios.append(.25*tau*j@(src*np.exp(-dist/np.abs(mu)))@w+np.exp(-tau))
    return dict(n=len(thickness),tau_max_flux=float(thickness[np.argmax(ratios)]),
                maximum=float(max(ratios)),minimum=float(min(ratios)))

def half_tail():
    # Только ошибка упаковки без моделирования аппаратной интерполяции между текселями.
    tau=np.linspace(0.,50.,50001)
    def tail(t):return .70*(1-t)**2*t**.125
    t=np.exp(-tau)
    def investigate(estimate):
        jump=np.abs(np.diff(tail(estimate)))
        return dict(tau_before_peak=float(tau[np.argmax(jump)]),jump=float(jump.max()),
                    tail_error=stats(tail(t)-tail(estimate)),trans_error=stats(t-estimate))
    tests={str(p):investigate(np.exp(-tau/p).astype(np.float16).astype(np.float64)**p) for p in (1,2,4,8)}
    tests['tau']=investigate(np.exp(-tau.astype(np.float16).astype(np.float64)))
    return tests

if __name__=='__main__':
    data=dict(shader={f:hashlib.sha256((F/'src'/f).read_bytes()).hexdigest() for f in ('Air.hlsli','Air2.hlsli','Aerial.hlsli','Air3.hlsli','Air4.hlsli','Air5.hlsli')},
              numpy=np.__version__,columns1=columns(1),sky1=skies(1),columns=columns(2),sky=skies(2),clouds=clouds(),thick=clouds(True),additional=clouds(extra=True),flux_scan=flux_scan(),ap=aerial(False),ap_extended=aerial(True),half_quantization=half_tail())
    (F/'aircheck.json').write_text(json.dumps(data,indent=2,allow_nan=False),encoding='utf-8')
    for section in ('columns','sky','clouds','thick','additional','ap','ap_extended'):
        print(section,{k:v for k,v in data[section].items() if isinstance(v,dict)})
    for s in data['clouds']['slabs']:
        print({k:v for k,v in s['dense'].items() if k not in ('mu','primary_only')})

