"""Перенос в слое. Две границы, собственные моды и азимутальные гармоники."""
import math
from functools import lru_cache
import numpy as np


def gauss(n):
    v,w=np.polynomial.legendre.leggauss(n)
    v=(1+v)*.5
    return np.r_[-v,v], np.tile(.25*w,2)


def hg(c,g):
    return (1-g*g)/(1+g*g-2*g*c)**1.5


def kernel(c,p):
    if p=='mix':
        return .83*hg(c,.76)+.17*hg(c,-.27)
    return hg(c,0 if p=='iso' else .45)


def angles(u,v,n):
    c=np.cos(np.arange(n)*math.tau/n)
    return (u*v)[...,None]+np.sqrt((1-u*u)*(1-v*v))[...,None]*c


def harmonics(c,p):
    return np.fft.rfft(kernel(c,p),axis=-1).real/c.shape[-1]


@lru_cache(maxsize=24)
def scat(n,p):
    u,q=gauss(n)
    k=harmonics(angles(u[:,None],u[None,:],128),p)
    k/= (q@k[:,:,0])[None,:,None]
    return k


@lru_cache(maxsize=512)
def operator(n,p,omega,m):
    u,q=gauss(n)
    H=omega*scat(n,p)[:,:,m]*q
    A=(H-np.eye(2*n))/u[:,None]
    e,V=np.linalg.eig(A)
    assert np.isrealobj(e) and (e>0).sum()==n
    return H,A,e,V


def solution(B,x,m0,p='mix',omega=.98,rho=0.,n=16,count=9,output=False):
    """I_m и источник от второго порядка. Ряды вида I_0+2 sum I_m cos(mφ)."""
    u,q=gauss(n)
    B=np.atleast_1d(B)
    x=np.broadcast_to(x,B.shape)
    beam=np.exp(-B/m0)
    k0=harmonics(angles(u,m0,128),p)
    k0/=q@k0[:,0]
    D=q*np.maximum(0,u)
    C=q*np.maximum(0,-u)
    result=[]
    flux=None
    for m in range(count):
        H,A,e,V=operator(n,p,omega,m)
        c=-np.linalg.solve(A+np.eye(2*n)/m0,omega*k0[:,m]/u) if omega else 0*u
        pos=np.maximum(e,0)
        neg=np.minimum(e,0)
        # Отсчитываем экспоненты от соответствующих границ, исключая растущую моду.
        upper=V*np.exp(-B[:,None,None]*pos)
        lower=V*np.exp(B[:,None,None]*neg)
        coeff=upper.copy()
        coeff[:,:n,:]=lower[:,:n,:]
        rhs=np.broadcast_to(-c,(len(B),len(u))).copy()
        rhs[:,:n]*=beam[:,None]
        if rho and m==0:
            coeff[:,:n,:]-=4*rho*(D@lower)[:,None,:]
            rhs[:,:n]+=4*rho*beam[:,None]*(m0+D@c)
        a=np.linalg.solve(coeff,rhs[...,None])[:,:,0]
        if output:
            top=c+np.einsum('bij,bj->bi',upper,a)
            bottom=c*beam[:,None]+np.einsum('bij,bj->bi',lower,a)
            result.append(np.c_[top[:,:n],bottom[:,n:]])
            if m==0:
                J=-m0*np.expm1(-B/m0)
                integr=c*J[:,None]+(a*(-np.expm1(-B[:,None]*abs(e)))/abs(e))@V.T
                R=(top@C)/m0
                T=(1-rho)*(beam+(bottom@D)/m0)
                loss=(1-omega)*(J+integr@q)/m0
                flux=np.stack([R,T,loss],axis=-1)
                assert np.max(abs(flux.sum(-1)-1))<1e-6
        else:
            local=c*np.exp(-x/m0)[:,None]+(a*np.exp(x[:,None]*neg-(B-x)[:,None]*pos))@V.T
            result.append(local@H.T)
    return np.stack(result,axis=-1),flux


def restore(coeff,nphi=48):
    c=np.cos(np.arange(coeff.shape[-1])[:,None]*np.arange(nphi)*(math.tau/nphi))
    c[1:]*=2
    return coeff@c
