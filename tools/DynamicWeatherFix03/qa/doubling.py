"""Перенос через плоский слой по матрицам отражения и пропускания с удвоением."""
import os
os.environ.update(OPENBLAS_NUM_THREADS="1", MKL_NUM_THREADS="1", OMP_NUM_THREADS="1")
import numpy as np
from functools import lru_cache


PHASES={"blend":((.83,.76),(.17,-.27)), "iso":((1.,0.),),"hg":((1.,.45),)}


def half(n):
    x,w=np.polynomial.legendre.leggauss(n)
    return (x+1)*.5,w*.25


def source(phase,x):
    return sum(a*(1-g*g)/((1-g)**2+2*g*(1-x))**1.5 for a,g in PHASES[phase])


@lru_cache(maxsize=12)
def basis(phase,n,m):
    v,q=half(n)
    # Пассивные направления наблюдения имеют нулевой вес в источнике среды.
    if n!=16:
        v=np.r_[v,half(16)[0]]
        q=np.r_[q,np.zeros(16)]
    u=np.r_[v,-v]
    q=np.tile(q,2)
    a=np.sqrt(1-u**2)
    angle=(np.arange(144)+.5)*(np.pi/144)
    c=np.cos(angle)
    modes=np.cos(np.outer(angle,np.arange(m)))/len(c)
    z=np.outer(u,u)[:,:,None]+np.outer(a,a)[:,:,None]*c
    p=np.moveaxis(source(phase,z)@modes,-1,0)
    p/=q@p[0]
    return v,u,q,a,c,modes,p


def doubling(B,mu0,omega=.98,phase="blend",rho=0.,n=16,m=42):
    if not (0<=B<=64 and 0<mu0<=1 and 0<=omega<1 and 0<=rho<=1):
        raise ValueError("Область контрольной задачи")
    if phase=="iso" or mu0==1.:
        m=1
    v,u,q,a,c,modes,p=basis(phase,n,m)
    k=len(v)
    # D = k направлений вниз, интенсивность узкого пучка, накопленное поглощение.
    # U = k направлений вверх. Последовательность D,U удобна при исключении границы.
    d=k+2
    dim=d+k
    beam=source(phase,u[:,None]*mu0+a[:,None]*np.sqrt(1-mu0*mu0)*c)@modes
    beam/=q@beam[:,0]
    scatter=(omega*p*q-np.eye(2*k))/u[:,None]
    offset=np.r_[np.arange(k),np.arange(k)+d]
    A=np.zeros((m,dim,dim))
    A[:,offset[:,None],offset]=scatter
    A[:,offset,k]=omega*beam.T/u
    A[:,k,k]=-1/mu0
    A[0,k+1,offset]=(1-omega)*q
    A[0,k+1,k]=1-omega
    # Начальный слой мал и оптически на самых скользящих лучах.
    steps=max(0,int(np.ceil(np.log2(max(1.,B*np.max(np.sum(abs(A),axis=2))/.15)))))
    H=A*(B/(2**steps))
    Id=np.eye(dim)
    E=H/11+Id
    for j in range(10,0,-1):
        E=Id+(H@E)/j
    # Исключаем верхнюю уходящую интенсивность из уравнения передачи.
    S=np.broadcast_to(np.eye(k),(m,k,k))
    pair=np.linalg.solve(E[:,d:,d:],np.concatenate((-E[:,d:,:d],S),axis=2))
    down=E[:,:d,d:]@pair
    down[:,:,:d]+=E[:,:d,:d]
    J=np.eye(d)
    for _ in range(steps):
        P,Q=down[:,:,:d],down[:,:,d:]
        R,T=pair[:,:,:d],pair[:,:,d:]
        # Поток вниз в середине = P·Dверх + Q·(R·Dсред + T·Uниз).
        mid=np.linalg.solve(J-Q@R,np.concatenate((P,Q@T),axis=2))
        up=R@mid
        up[:,:,d:]+=T
        down=P@mid
        down[:,:,d:]+=Q
        pair=T@up
        pair[:,:,:d]+=R
    # Ламбертово основание как связь только нулевой гармоники, пучок включён.
    w=q[:k]*v
    weight=np.r_[w,mu0,0.]
    bottom=down[:,:,k].copy()
    top=pair[:,:,k].copy()
    hit=bottom[0]@weight
    if rho:
        floor=down[0,:,d:].sum(axis=1)
        glow=4*rho*hit/(1-4*rho*(floor@weight))
        bottom[0]+=glow*floor
        top[0]+=glow*pair[0,:,d:].sum(axis=1)
    direct=np.exp(-B/mu0)
    flux=np.array([top[0]@w,(1-rho)*(bottom[0]@weight),bottom[0,k+1]])/mu0
    # Порядок полусфер — верхняя отражённая и нижняя прошедшая.
    phi=np.arange(48)*(2*np.pi/48)
    W=np.cos(np.outer(np.arange(m),phi))*2
    W[0]=1
    harmonics=np.stack((top[:,-16:],bottom[:,k-16:k]),axis=1)
    I=np.einsum("mni,mk->nik",harmonics,W)
    if not (np.isfinite(I).all() and np.isfinite(flux).all() and abs(bottom[0,k]-direct)<1e-8 and
            abs(flux.sum()-1)<1e-6 and np.min(flux)>-1e-8 and I.min()>-1e-7):
        raise ValueError((B,mu0,omega,phase,rho,flux,I.min()))
    return flux, I


def norm(c,r):
    # Усреднение по углу, без дополнительного веса |μ|.
    q=half(16)[1]
    aa=np.mean((c-r)**2,axis=2)@q
    bb=np.mean(r*r,axis=2)@q
    u=np.r_[aa,aa.sum()]
    v=np.r_[bb,bb.sum()]
    return np.sqrt(u/np.where(v>1e-20,v,1.))
