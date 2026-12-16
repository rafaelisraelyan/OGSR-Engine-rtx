"""Опорная CPU-проверка предлагаемого контракта NativeFrame. Без D3D и игрового кода."""
import os
os.environ.update(OPENBLAS_NUM_THREADS="1", MKL_NUM_THREADS="1", OMP_NUM_THREADS="1")
import numpy as np
from pathlib import Path
import json,sys,itertools
from dataclasses import dataclass,replace

MAX=2**64-1


@dataclass(frozen=True)
class Snapshot:
    frame:int
    session:int
    epoch:int
    scene:int
    field:int
    view:int
    target:int
    emitter:int
    paused:bool=False


def reuse(snapshot,observed,submitted,has_hdr,world_depth,single_owner):
    exact=snapshot==observed and has_hdr and world_depth and single_owner
    return exact and not submitted.paused and not snapshot.paused and replace(submitted,frame=submitted.frame+1)==snapshot


def schedule(events,capacity=32):
    # Один активный список. Модель единицы ресурса, версий и зависимостей RAW/WAR/WAW.
    state={}
    barriers=[]
    for i,(name,resource,access,revision,deps) in enumerate(events):
        if resource not in state:
            state[resource]=(0,'COMMON',set(),None)
        version,usage,readers,last=state[resource]
        target='UAV' if access!='sample' else 'NPS'
        read=access!='write'
        write=access in ('write','rmw','partial')
        required=({last} if last is not None else set())|(readers if write else set())
        if (access not in ('write','rmw','partial','read','sample') or
            not required.issubset(deps) or (read and not version) or revision!=version):
            raise ValueError((name,i,resource,version,access,required))
        if target!=usage:
            barriers.append((i,resource,usage,target))
        elif target=='UAV' and (write or last is not None and not readers):
            barriers.append((i,resource,'UAV','UAV'))
        if write:
            version+=1
            last=i
            readers=set()
        else:
            readers.add(i)
        state[resource]=(version,target,readers,last)
    if len(barriers)>capacity:
        raise ValueError('Недостаточная ёмкость')
    return barriers


def graph():
    events=[('Density','Mass','write',0,[]),('Read1','Mass','read',1,[0]),
            ('Read2','Mass','read',1,[0]),('Adjust','Mass','rmw',1,[0,1,2]),
            ('Write','Mass','write',2,[0,1,2,3]),('Light','Mass','sample',3,[4])]
    assert [b[0] for b in schedule(events)]==[0,1,3,4,5]
    failed=0
    for bad,cap in [(events,4),(events[:2]+[('alias','Mass','rmw',1,[0])],32),
                    (events[:1]+[('second','Mass','write',1,[])],32),
                    (events[:1]+[('stale','Mass','sample',0,[0])],32),
                    ([('partial','Lit','partial',0,[])],32),
                    (events[:1]+[('missing','Mass','read',1,[])],32)]:
        try:
            schedule(bad,cap)
        except ValueError:
            failed+=1
    assert failed==6
    return dict(barriers=schedule(events),rejected=failed)


def state_machine():
    current=Snapshot(200,2,3,7,5,16,5,9)
    old=replace(current,frame=199)
    assert reuse(current,current,old,True,True,True)
    cases=0
    for k in current.__dict__:
        change=replace(current,**{k:getattr(current,k)+1})
        assert not reuse(current,change,old,True,True,True)
        assert not reuse(change,change,old,True,True,True)
        cases+=2
    for flags in itertools.product((False,True),repeat=3):
        assert reuse(current,current,old,*flags)==all(flags)
        cases+=1
    # Последнее использование элемента включает чтение на следующем слоте.
    def safe(completed,writer,reader,execute,signal):
        if execute and not signal:
            return False
        return 0<=max(writer,reader)<=completed<MAX
    assert not safe(9,9,10,True,True)
    assert not safe(MAX,9,10,True,True)
    assert safe(10,9,10,True,True)
    assert safe(10,9,10,False,False)
    assert not safe(11,9,10,True,False)
    return dict(identities=cases,fenceChecks=5)


def projection():
    # Синтетическая D3D z ∈ [0,1]. Асимметричная камера + джиттер, разная пропорция.
    worst=0.
    distances=[]
    for w,h in ((1920,1080),(1024,1024),(3440,1440)):
        for fov in (.68,1.04):
            for x0,y0 in ((0,0),(.38,-.27)):
                a,b=.07,2400.
                sy=1/np.tan(fov*.5)
                P=np.array([[sy*h/w,0,2*x0/w,0],[0,sy,2*y0/h,0],
                            [0,0,b/(b-a),-a*b/(b-a)],[0,0,1,0]])
                R=np.array([[.8,0,-.6,0],[0,1,0,0],[.6,0,.8,0],[0,0,0,1]])
                eye=np.array([100.,77.,-9.])
                R[:3,3]=-R[:3,:3]@eye
                vp=P@R
                for x,y,z in itertools.product([0,w//2,w-1],[0,h//2,h-1],[0.,.5,.9,.9999]):
                    ndc=np.array([2*(x+.5)/w-1,1-2*(y+.5)/h,z,1.])
                    W=np.linalg.solve(vp,ndc)
                    W/=W[-1]
                    clip=vp@W
                    err=abs(clip[:3]/clip[-1]-ndc[:3])
                    worst=max(worst,max(err*[w/2,h/2,1.]))
                    t=np.linalg.norm(W[:3]-eye)
                    distZ=a*b/(b-z*(b-a))
                    assert t>=distZ-1e-8
                    distances.append(t/distZ)
    assert worst<1e-7 and max(distances)>1.3
    return dict(rays=len(distances),maxPixelDepthError=worst,maxDistanceToAxial=max(distances))


def algebra():
    # Префикс перед полупрозрачным объектом и отдельный луч преломления.
    worst=0.
    for a,T,F in itertools.product((0.,.25,.95,1.),(0.,.05,.41,1.),(.02,.64,1.)):
        L=np.array([.4,.15,.87])*(1-T)
        B=np.array([2.4,.7,.2])
        P=np.array([.53,.1,3.8])
        R=np.array([.1,1.6,.9])
        G=np.array([1.25,2.1,2.44])
        background=L+T*B
        front=a*(L+T*P)+(1-a)*background
        exact=L+T*(a*P+(1-a)*B)
        water=L+T*(F*R+(1-F)*G)
        other=F*(L+T*R)+(1-F)*(L+T*G)
        worst=max(worst,max(abs(water-other)),max(abs(front-exact)))
    assert worst<1e-12
    prefix=.45
    trans=.4
    behind=2.
    emitted=prefix+trans*behind
    doubled=prefix+trans*emitted
    assert abs(doubled-emitted)>.1
    return dict(combinationError=worst,doubleFogError=abs(doubled-emitted))


if __name__=='__main__':
    report=dict(graph=graph(),identity=state_machine(),projection=projection(),transport=algebra())
    print(report)
    file=Path(__file__).with_name('contract.json')
    if '--save' in sys.argv:
        with file.open('x',encoding='utf8') as fp:
            json.dump(report,fp,allow_nan=False,indent=2)
    assert json.loads(file.read_text(encoding="utf-8"))==json.loads(json.dumps(report))
