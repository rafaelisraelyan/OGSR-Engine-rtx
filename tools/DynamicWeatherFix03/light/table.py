"""Восемь коэффициентов локального источника. Угловой базис фиксирован до выборки."""
import argparse
import hashlib
from pathlib import Path
import numpy as np
from modes import angles, gauss, hg, solution

SIZE=np.array([32,24,16])
MAX=np.array([48.,48.])
WARP=np.array([.12,.24])
LOW=.05
FORWARD=.76**2
HERE=Path(__file__).parent


def basis(m0,u,c):
    one=np.ones_like(u+c)
    r=c-m0*u
    r2=2*r*r-(1-u*u)*(1-m0*m0)
    return np.stack((one,u*one,(1.5*u*u-.5)*one,hg(c,FORWARD),
                     (.5*u*(5*u*u-3))*one,r,r*u,r2),axis=-1)


def projection(m0,n,m):
    u,q=gauss(n)
    # Обе полусферы. Вес нулевой гармоники единица, остальных — два.
    c=angles(u,m0,64)
    A=np.fft.rfft(basis(m0,u[:,None],c),axis=1).real[:,:m,:]/64
    weight=np.sqrt(q[:,None]*np.r_[1.,np.full(m-1,2.)]).ravel()
    A=A.reshape(-1,8)
    # Проекция для дешёвого режима. Добавляем к тем же 4 коэффициентам ещё 4
    # с нулевым средним откликом по полному телесному углу.
    proj=np.linalg.pinv(A[:,:4]*weight[:,None])*weight
    residual=np.linalg.pinv(A[:,4:]*weight[:,None])*weight
    return np.vstack((proj,residual-(residual@A[:,:4])@proj)).T


def make(p='mix',omega=.98,rho=0.,n=14,m=8):
    xs,ys=[w*np.expm1(np.linspace(0,np.log1p(a/w),b)) for w,a,b in zip(WARP,MAX,SIZE[:2])]
    mx,my=np.meshgrid(xs,ys)
    x,y=mx.ravel(),my.ravel()
    result=[]
    for m0 in np.linspace(LOW,1,SIZE[2]):
        source,_=solution(x+y,x,m0,p,omega,rho,n,m)
        coef=(source.reshape(len(x),-1)@projection(m0,n,m)).reshape(len(ys),len(xs),8)
        result.append(coef)
    out=np.asarray(result)
    # Азимут строго вертикального пучка не определён. Вклад r и r² в пределе нулевой.
    out[-1,:,:,5:]=out[-2,:,:,5:]
    assert np.isfinite(out).all() and abs(out).max()<65504
    return out.astype('<f2')


def file_table(data):
    return np.ascontiguousarray(np.concatenate([data[...,:4],data[...,4:]],axis=0),dtype='<f2')


def load_table(path):
    data=np.fromfile(path,dtype='<f2').reshape(2*SIZE[2],SIZE[1],SIZE[0],4)
    return np.concatenate(np.split(data,2,axis=0),axis=-1).astype(float)


def lookup(data,x,y,m0):
    # Вход x = μ₀ τsun. При выходе за доказанный диапазон по x — нулевой
    # предел за счёт продолжения в дальние глубины. По y — полупространство.
    x,y=np.broadcast_arrays(x,y)
    uv=np.log1p(np.stack((x,y),axis=-1)/WARP)/np.log1p(MAX/WARP)
    z=np.broadcast_to((m0-LOW)/(1-LOW),x.shape)
    idx=np.clip(np.concatenate([uv,z[...,None]],axis=-1),0,1)*(SIZE-1)
    lo=np.minimum(np.floor(idx).astype(int),SIZE-2)
    delta=idx-lo
    i,j,k=np.moveaxis(lo,-1,0)
    a,b,c=np.moveaxis(delta,-1,0)
    coef=np.zeros((*x.shape,8))
    for dk,wk in enumerate((1-c,c)):
        for dj,wj in enumerate((1-b,b)):
            for di,wi in enumerate((1-a,a)):
                coef+=(wi*wj*wk)[...,None]*data[k+dk,j+dj,i+di]
    # Наименьший показатель затухания моды m=0 материала P7 вне сетки.
    return coef*np.exp(-np.maximum(0,x-MAX[0])*.15756095197)[...,None]


def save(table,name):
    assert Path(name).name==name and name.endswith('.bin')
    raw=file_table(table).tobytes()
    with (HERE/name).open('xb') as fp:
        fp.write(raw)
    print(name,len(raw),hashlib.sha256(raw).hexdigest())


if __name__=='__main__':
    a=argparse.ArgumentParser()
    a.add_argument('--out',default='slab.bin')
    save(make(),a.parse_args().out)
