"""Перенос от источников к границам по направлениям с фиксированной квадратурой."""
import numpy as np
from modes import angles,gauss,kernel,hg,solution,restore
from table import basis,lookup


def trace(data,B,m0,p='mix',omega=.98,rho=0.,n=16,nphi=48,order=96):
    u,q=gauss(n)
    v=u[:,None,None]
    c=angles(u,m0,nphi)[:,None,:]
    z,dz=np.polynomial.legendre.leggauss(order)
    total=np.minimum(B/abs(u),48.)
    s=(z+1)*.5*total[:,None]
    x=np.where(u[:,None]<0,0.,B)-u[:,None]*s
    x=np.clip(x,0,B)
    w=dz*.5*total[:,None]*np.exp(-s)
    tr=np.exp(-x/m0)
    primary=omega*tr[...,None]*kernel(c,p)
    coef=lookup(data,x,B-x,m0)
    ab=basis(m0,v,c)
    far=np.sum(coef[:,:,:4,None]*ab[:,:,:,:4].transpose(0,1,3,2),axis=2)
    extra=np.sum(coef[:,:,4:,None]*ab[:,:,:,4:].transpose(0,1,3,2),axis=2)
    block=1-tr[...,None]
    air=(.84*kernel(c,'mix')*tr[...,None]+
         1.1*(.45+.55*hg(c,.38))*np.sqrt(tr[...,None])*block+
         .35*block**2*(1/(1+x[...,None]/m0/7)+np.exp(-x[...,None]/m0/8))+
         1.15*(1-c)*block*(.26+.74*np.exp(-.54*x[...,None]))/(1+.31*x[...,None]/m0))
    direct=np.exp(-B/m0)
    def arrival(src):
        I=np.einsum('ij,ijk->ik',w,src)
        T=direct+((q*np.maximum(u,0))@I.mean(-1))/m0
        if rho:
            I[:n]+=4*rho*m0*T*np.exp(-B/abs(u[:n,None]))
            T*=1-rho
        R=((q*np.maximum(-u,0))@I.mean(-1))/m0
        return I,np.array([R,T,1-R-T])
    out={}
    for name,val in [('near',primary+np.maximum(0,far+extra)),('far',primary+np.maximum(0,far)),
                     ('first',primary),('air5',air)]:
        out[name]=arrival(val)
    return out


def err(I,J,q):
    # Норма по dΩ объединённых выходящих полусфер.
    denom=q@np.mean(J*J,axis=-1)
    return float(np.sqrt((q@np.mean((I-J)**2,axis=-1))/(denom if denom else 1)))


def compare(data,B,m0,p='mix',omega=.98,rho=0.,n=16,nphi=48,order=96):
    u,q=gauss(n)
    ref,rat=solution(B,0,m0,p,omega,rho,n,17,True)
    J=restore(ref[0],nphi)
    out=trace(data,B,m0,p,omega,rho,n,nphi,order)
    return {key:(en-rat[0],err(I,J,q)) for key,(I,en) in out.items()}
