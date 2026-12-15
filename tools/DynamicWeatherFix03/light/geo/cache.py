"""Вторая гипотеза. Кэш столкновений конечной сферы, фиксированные контрольные диаметры."""
from sphere import *
from sphere import __file__ as sphere_path
sys.path.insert(0,str(Path(sphere_path).parent.parent))
from iterate import associated
from modes import kernel
from table import load_table

Q,F=20,28
L=4
M=180000
LM=[(l,m) for l in range(L+1) for m in range(l+1)]


def factors(u,phi):
    P={m:associated(u,m,L) for m in range(L+1)}
    return np.stack([P[m][...,l-m]*np.cos(m*phi) for l,m in LM],axis=-1)


def generate(D):
    rng=np.random.Generator(np.random.PCG64DXSM(565432+D))
    r=np.sqrt(rng.random(M))
    p=np.stack([r,0*r,-np.sqrt(1-r*r)],axis=1)
    d=np.zeros_like(p)
    d[:,2]=1.
    cache=np.zeros((Q*F,len(LM)))
    for order in range(1,241):
        # Прямое продолжение до столкновения и проверка выпуклой границы.
        p+=d*(-np.log1p(-rng.random(len(p))))[:,None]*(2/D)
        hit=(p*p).sum(-1)<1.
        p=p[hit]
        d=d[hit]
        if not len(d):
            break
        if order>1:
            q=np.sqrt(1-(p[:,:2]**2).sum(-1))
            f=.5*(1+p[:,2]/q)
            cid=(q*Q).astype(int)*F+(f*F).astype(int)
            phi=np.arctan2(d[:,1],d[:,0])-np.arctan2(p[:,1],p[:,0])
            sample=factors(d[:,2],phi)
            for i,v in enumerate(sample.T):
                cache[:,i]+=ALBEDO**order*np.bincount(cid,v,minlength=Q*F)
        # Независимый от аналогового счётчика базис с опорной осью.
        a=np.cross(d,np.array([1.,0.,0.]))
        a/=np.linalg.norm(a,axis=1)[:,None]
        b=np.cross(d,a)
        g=np.where(rng.random(len(d))<.17,-.27,.76)
        s=1+g*(1-2*rng.random(len(d)))
        c=(1+g*g-((1-g*g)/s)**2)/(2*g)
        u=2*np.pi*rng.random(len(d))
        d=d*c[:,None]+(a*np.cos(u[:,None])+b*np.sin(u[:,None]))*np.sqrt(np.maximum(0.,1-c*c))[:,None]
    norm=2*D/3*np.diff((np.arange(Q+1)/Q)**3)/F
    g=np.array([(.83*.76**l+.17*(-.27)**l)*(2 if m else 1) for l,m in LM])
    out=cache.reshape(Q,F,-1)*g/(M*norm[:,None,None])
    return out.astype('<f2'),len(d)*ALBEDO**order/M


def integrate(D,cells,n,nmu,nphi):
    nodes,weight=rule(n)
    q=(np.arange(Q)[:,None]+nodes)/Q
    f=(np.arange(F)[:,None]+nodes)/F
    z=q[:,None,:,None]*(2*f[None,:,None,:]-1)
    r=np.sqrt(1-q*q)[:,None,:,None]
    jac=2*D*q[:,None,:,None]**2*np.outer(weight,weight)/(Q*F)
    primary=ALBEDO*np.exp(-D*q[:,None,:,None]*f[None,:,None,:])
    phi=2*np.pi*(np.arange(nphi)+.5)/nphi
    c=np.cos(phi)
    p,v=rule(nmu)
    bins=np.zeros((2,BINS))
    J=np.zeros(2)
    for k in range(BINS):
        for mu,du in zip(2*(k+p)/BINS-1,v/BINS):
            pd=z[...,None]*mu+r[...,None]*np.sqrt(1-mu*mu)*c
            s=np.sqrt(np.maximum(0,pd*pd+1-(r*r+z*z)[...,None]))-pd
            esc=(jac[...,None]*np.exp(-.5*D*s)).sum(axis=(2,3))
            prim=kernel(mu,'mix')*((jac*primary)[...,None]*np.exp(-.5*D*s)).sum(axis=(2,3))
            co=factors(np.full(nphi,mu),phi)
            for j,terms in enumerate((len(LM),3)):
                S=np.maximum(0,cells[:,:,:terms]@co[:,:terms].T)
                J[j]+=du*((jac.sum((2,3)))*S.mean(-1)).sum()
                bins[j,k]+=du*(esc*S+prim).sum()/nphi
    beam=2*(1-(1+D)*np.exp(-D))/D**2
    answer={}
    for j,key in enumerate(('near','far')):
        ring=bins[j]
        R=ring[:5].sum()
        T=ring[5:].sum()+beam
        Avol=(1-ALBEDO)*(1-beam+J[j]/ALBEDO)
        answer[key]=dict(R=R,T=T,A=1-R-T,Avol=Avol,balance=R+T+Avol-1,ring=ring.tolist())
    return answer


def main():
    dst=HERE/'cache.json'
    blob=HERE/'sphere-lut.bin'
    assert not dst.exists() and not blob.exists()
    cache={}
    rest={}
    for D in (6,10,14):
        cache[D],rest[D]=generate(D)
        print(D,rest[D],flush=True)
    with blob.open('xb') as fp:
        for x in cache.values():
            fp.write(x.tobytes())
    table=load_table(HERE.parent/'slab.bin')
    rows=[]
    for D in (8,12):
        C=.5*(cache[D-2].astype(float)+cache[D+2].astype(float))
        low=integrate(D,C,2,6,32)
        high=integrate(D,C,3,10,64)
        old=quadrature(D,table,48,72,12,96)
        ref=photons(D,782271+D)
        vals={}
        for name,lim,angle in [('near',.025,.12),('far',.05,.22)]:
            high_order=high[name]
            err={k:high_order[k]-ref[k if k!='Avol' else 'A'] for k in ('R','T','A','Avol')}
            mag=max(abs(a) for a in err.values())
            step=max(abs(low[name][k]-high_order[k]) for k in err)
            j=np.asarray(ref['ring'])
            L2=np.linalg.norm(j-high_order['ring'])
            den=np.linalg.norm(j)
            margin=np.sqrt(BINS)*BOUND
            bounds=(max(0,L2-margin)/(den+margin),(L2+margin)/(den-margin))
            state='INCONCLUSIVE'
            if mag-BOUND>lim or bounds[0]>angle:
                state='FAIL'
            elif mag+BOUND<lim and bounds[1]<angle:
                state='PASS'
            if step>.001:
                state='REFERENCE_HOLD'
            vals[name]=dict(error=err,max_error=mag,grid_delta=step,angular=L2/den,
                            bounds=bounds,status=state)
        print(D,ref,high,vals,flush=True)
        rows.append(dict(D=D,coarse=low,fine=high,control=old,ref=ref,checks=vals))
    with dst.open('x',encoding='utf-8') as fp:
        json.dump(dict(M=M,LM=LM,q=Q,f=F,truncation_bound=rest,band=BOUND,tests=rows),fp,indent=2,allow_nan=False)


if __name__=='__main__':
    main()
