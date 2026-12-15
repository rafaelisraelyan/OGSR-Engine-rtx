"""Оптическая сфера. Фотонный контроль и интеграл локального источника FIX-03."""
import os
for key in ('OPENBLAS_NUM_THREADS','MKL_NUM_THREADS','OMP_NUM_THREADS','NUMEXPR_NUM_THREADS'):
    os.environ[key]='1'
from pathlib import Path
import math
import hashlib
import json
import sys
import numpy as np

HERE=Path(__file__).resolve().parent
N=400000
BINS=10
ALBEDO=.98
HASH='558f9e2999d504bb3c39693f1a0b27c44b8021ed47193dd8dba401304f9ae68d'
BOUND=math.sqrt(math.log(2*32/.01)/(2*N))


def photons(D,seed):
    # Нормальная ось направлена вниз. Азимут точки входа фиксирован по симметрии.
    rng=np.random.default_rng(seed)
    primary=lost=single=reflected=transmitted=0
    ring=np.zeros(BINS,dtype=np.int64)
    max_order=0
    for _ in range(N//20000):
        r2=rng.random(20000)
        x=np.sqrt(r2)
        y=np.zeros_like(x)
        z=-np.sqrt(1-r2)
        a=np.zeros_like(x)
        b=np.zeros_like(x)
        c=np.ones_like(x)
        order=0
        while len(x):
            pd=x*a+y*b+z*c
            reach=np.sqrt(np.maximum(0,pd*pd+1-x*x-y*y-z*z))-pd
            flight=rng.exponential(2/D,len(x))
            exits=flight>=reach
            n=int(exits.sum())
            up=int((c[exits]<0).sum())
            reflected+=up
            transmitted+=n-up
            if order==0:
                primary+=n
            else:
                ids=np.minimum(BINS-1,np.maximum(0,((c[exits]+1)*BINS/2).astype(int)))
                ring+=np.bincount(ids,minlength=BINS)
                if order==1:
                    single+=n
            collide=(~exits)&(rng.random(len(x))<ALBEDO)
            lost+=len(x)-n-int(collide.sum())
            x,y,z,a,b,c,flight=(v[collide] for v in (x,y,z,a,b,c,flight))
            x+=flight*a
            y+=flight*b
            z+=flight*c
            n=len(x)
            if not n:
                break
            # Инверсия CDF HG, затем случайный азимут в ортонормированном базисе.
            g=np.where(rng.random(n)<.83,.76,-.27)
            t=np.clip((1+g*g-((1-g*g)/(1-g+2*g*rng.random(n)))**2)/(2*g),-1,1)
            phi=2*np.pi*rng.random(n)
            u=np.sqrt(1-t*t)*np.cos(phi)
            v=np.sqrt(1-t*t)*np.sin(phi)
            h=np.hypot(a,b)
            ca=np.divide(a,h,out=np.ones(n),where=h>0)
            sa=np.divide(b,h,out=np.zeros(n),where=h>0)
            a,b,c=t*a+u*c*ca-v*sa,t*b+u*c*sa+v*ca,t*c-u*h
            order+=1
        max_order=max(max_order,order)
    assert reflected+transmitted+lost==N and primary+int(ring.sum())+lost==N
    return dict(seed=seed,n=N,R=reflected/N,T=transmitted/N,A=lost/N,
                direct=primary/N,single=single/N,ring=(ring/N).tolist(),max_order=max_order)


def rule(n):
    x,w=np.polynomial.legendre.leggauss(n)
    return (x+1)*.5,w*.5


def quadrature(D,table,nq,nf,nu,nphi):
    from table import lookup,basis
    from modes import kernel
    # q — полухорда. f — доля глубины от верхней границы этой хорды.
    q,w=rule(nq)
    f,t=rule(nf)
    q=q[:,None]
    x=D*q*f
    y=D*q*(1-f)
    coeff=lookup(table,x,y,1.)
    z=q*(2*f-1)
    r=np.sqrt(1-q*q)
    jac=2*D*q*q*w[:,None]*t
    cos_phi=np.cos(2*np.pi*(np.arange(nphi)+.5)/nphi)
    direct=2*(1-(1+D)*np.exp(-D))/(D*D)
    ma=np.zeros(2)
    bins=np.zeros((3,BINS))
    p,v=rule(nu)
    for k in range(BINS):
        for mu,du in zip(2*(k+p)/BINS-1,v/BINS):
            pd=z[...,None]*mu+r[...,None]*np.sqrt(1-mu*mu)*cos_phi
            L=np.sqrt(np.maximum(0,pd*pd+1-(r*r+z*z)[...,None]))-pd
            vis=np.exp(-.5*D*L).mean(-1)
            single=ALBEDO*kernel(mu,'mix')*np.exp(-x)
            source=coeff*basis(1.,mu,mu)
            near=np.maximum(0,source.sum(-1))
            far=np.maximum(0,source[...,:4].sum(-1))
            m=jac*du
            ma+=np.array([(near*m).sum(),(far*m).sum()])
            bins[:,k]+=np.array([(m*vis*s).sum() for s in (single+near,single+far,single)])
    out={}
    for j,key in enumerate(('near','far')):
        ring=bins[j]
        R=ring[:BINS//2].sum()
        T=ring[BINS//2:].sum()+direct
        vol=(1-ALBEDO)*(1-direct+ma[j]/ALBEDO)
        out[key]=dict(R=R,T=T,A=1-R-T,Avol=vol,balance=R+T+vol-1,ring=ring.tolist())
    return dict(direct=direct,single=bins[2].sum(),**out)


def test(D):
    seed=423790+D
    ref=photons(D,seed)
    sys.path.insert(0,str(HERE.parent))
    from table import load_table
    path=HERE.parent/'slab.bin'
    assert hashlib.sha256(path.read_bytes()).hexdigest()==HASH
    data=load_table(path)
    lo=quadrature(D,data,24,36,6,48)
    hi=quadrature(D,data,48,72,12,96)
    direct_err=abs(ref['direct']-hi['direct'])
    single_err=abs(ref['single']-hi['single'])
    gates={}
    for name,budget,ang in [('near',.025,.12),('far',.05,.22)]:
        flux_err={k:float(hi[name][k]-ref['A' if k=='Avol' else k]) for k in ('R','T','A','Avol')}
        grid_delta=max(abs(hi[name][k]-lo[name][k]) for k in flux_err)
        norm=np.linalg.norm(ref['ring'])
        diff=np.linalg.norm(np.array(hi[name]['ring'])-ref['ring'])
        e=BOUND*np.sqrt(BINS)
        flux=max(abs(x) for x in flux_err.values())
        angle_lo=max(0,diff-e)/(norm+e)
        angle_hi=(diff+e)/(norm-e)
        if max(direct_err,single_err)>BOUND or grid_delta>.001:
            state='REFERENCE_HOLD'
        elif flux-BOUND>budget or angle_lo>ang:
            state='FAIL'
        elif flux+BOUND<budget and angle_hi<ang:
            state='PASS'
        else:
            state='INCONCLUSIVE'
        gates[name]=dict(state=state,error=flux_err,grid_delta=grid_delta,
                         angle=diff/norm,angle_lo=angle_lo,angle_hi=angle_hi)
    print('D',D,ref,hi,gates,flush=True)
    return dict(D=D,photons=ref,coarse=lo,fine=hi,direct_error=direct_err,
                single_error=single_err,comparison=gates)


if __name__=='__main__':
    dst=HERE/'sphere.json'
    if dst.exists():
        raise FileExistsError(dst)
    result=dict(numpy=np.__version__,hash=HASH,bound=BOUND,tests=[test(d) for d in (4,20)])
    with dst.open('x',encoding='utf-8') as fp:
        json.dump(result,fp,allow_nan=False,indent=2)
