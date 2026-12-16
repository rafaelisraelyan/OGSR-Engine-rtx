"""Контроль нормальной освещённости диска до атмосферы и экспозиции."""
import json
import argparse
from pathlib import Path
import numpy as np
from check_form import HOME, sm, sha


def moment2_4(r,a):
    if a<=r:
        return r*r+a*a/5,r**4+1.2*r*r*a*a+3*a**4/35
    b=a+r
    m2=3*b**4/(16*a**3)*((a-r)/3+b/5)
    m4=3*b**6/(24*a**3)*((a-r)/5+b/7)
    return m2,m4


def radial(r,a):
    # Независимая квадратура по кольцам, разбиение в обеих точках smoothstep.
    x,w=np.polynomial.legendre.leggauss(16)
    lo=max(0,r-a)
    p=lo+(x+1)*.5*(r+a-lo)
    upper=np.sum(w*p*(1-.5*p*p)*(1-sm(r-a,r+a,p)))*(r+a-lo)
    return lo*lo-.25*lo**4+upper


def pixel_energy(height,fov,center,rad=.00465):
    dx=2*np.tan(.5*fov)/height
    a=.6*dx
    m2,m4=moment2_4(rad,a)
    norm=np.pi*(m2-.25*m4)
    # Угловой якобиан перспективы, фиксированная оптическая ось и 16×16 фаз.
    rc=int(np.ceil(3*(rad+a)/dx+2))
    u,v=np.meshgrid(np.arange(-rc,rc+1)*dx,np.arange(-rc,rc+1)*dx)
    norm_dir=np.sqrt(1+center*center)
    values=[]
    for i,j in np.ndindex(16,16):
        x=u+center+(i/16-.5)*dx
        y=v+(j/16-.5)*dx
        inv=1/np.sqrt(1+x*x+y*y)
        cosine=(1+center*x)*inv/norm_dir
        d=np.sqrt(np.maximum(0,2-2*cosine))
        value=1-sm(rad-a,rad+a,d)
        values.append(np.sum(dx*dx*inv**3*value*cosine)/norm)
        assert value[0].sum()+value[-1].sum()+value[:,0].sum()+value[:,-1].sum()==0
    values=np.asarray(values)
    return dict(mean=values.mean(),minimum=values.min(),maximum=values.max(),
                p95abs=np.quantile(np.abs(values-1),.95),peakRadiance=4*np.pi*1.55/norm)


def main(output):
    report={'sha':sha(Path(__file__)),'continuum':{},'discrete':{}}
    for rad in [.00465,.00452]:
        for ratio in [1e-4,.2,.9,1,1.00001,1.5,2,4,8]:
            a=ratio*rad
            x,y=moment2_4(rad,a)
            rel=radial(rad,a)/(x-.25*y)-1
            report['continuum'][f'{rad}/{ratio}']=rel
            assert abs(rel)<1e-12
    for height in (90,180,360,720,1080,2160):
        for center in (0,.72):
            entry=pixel_energy(height,1.04,center)
            report['discrete'][f'{height}/{center}']=entry
            print(height,center,*[round(float(x),6) for x in entry.values()])
    with (HOME/output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',default='disk.json')
    output=parser.parse_args().output
    assert Path(output).name==output
    main(output)
