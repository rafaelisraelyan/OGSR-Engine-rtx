"""Контроль дальнего пояса на лучах реальной камеры. Только оптическая толщина."""
import json
import hashlib
import numpy as np
from check_form import HOME, OLD, Field, lut, cu, sm, sha
from outer import transform
from columns import hash32


params=HOME.parent/'runs/q2hdsparse/sparse.params'
q3=HOME.parent/'src/q3b.hlsl'
p=np.fromfile(params,'<u4')
assert p[33]==7 and p[34]&2 and p[6]==71
W,H=p[:2]
X,Z,yaw,fov=p.view('f4')[12:16].astype(float)
pitch,h=p.view('f4')[[22,29]].astype(float)
assert p[8]==0 and X==Z==0
px,py=np.meshgrid(np.arange(9,1920,20)+.5,np.arange(851,947,4)+.5)
q=(px.ravel()-W*.5)*2*np.tan(fov*.5)/H
v=(H*.5-py.ravel())*2*np.tan(fov*.5)/H
r=np.cos(pitch)-v*np.sin(pitch)
d=np.array([q*np.cos(yaw)+r*np.sin(yaw),np.sin(pitch)+v*np.cos(pitch),r*np.cos(yaw)-q*np.sin(yaw)])
d/=np.linalg.norm(d,axis=0)
dx,dy,dz=d[:,:,None]
assert dx.ndim==2 and np.min(dy)>0 and np.min(dz)>0
seam=np.minimum(16/np.abs(dx),26/dz)-1.4


def direct(x,y,z):
    a=f.n2
    ripple=a(x*.83+53,z*.83+53)-.5
    bottom=1.27+.25*ripple
    lo=.55*a(.38*x,.38*z)+.31*a(.96*x+15.2,.96*z+15.2)+.14*a(2.7*x+6,2.7*z+6)-.235
    use=(lo>.065)&(y>bottom)&(y<3.86)
    m=np.zeros_like(y)
    m[use]=cu(x[use],y[use],z[use],bottom[use],lo[use],ripple[use],1,f.ns)[1]
    return m


def offset(x,z):
    return 1.145+.25*(f.n2(x*.83+53,z*.83+53)-.5)


def field(x,y,z,new):
    # Вычисляем только затронутые узлы, глубина 18 из 20.
    u=np.clip((x+48)*2-.5,0,191)
    v=np.clip((z+12)*2-.5,0,191)
    w=np.clip((y-offset(x,z))/.105-.5 if new else y/.2-.5,0,17)
    i,j,k=(a.astype(int) for a in (u,v,w))
    out=np.zeros_like(x)
    table=np.full(192*192*18,np.nan)
    for a,b,c in np.ndindex(2,2,2):
        ids=np.minimum(191,i+a)+192*(np.minimum(191,j+b)+192*np.minimum(17,k+c))
        take=np.unique(ids[np.isnan(table[ids])])
        xx,zz=(take%192+.5)/2-48,((take//192)%192+.5)/2-12
        yy=(take//(192*192)+.5)*(.105 if new else .2)
        if new:
            side=np.where(hash32(take%(192*192))&1,.125,-.125)
            def tap(sign):
                tx,tz=xx+.125*sign,zz+side*sign
                return direct(tx,yy+offset(tx,tz),tz)
            values=(tap(1)+tap(-1))*.5
        else:
            values=direct(xx,yy,zz)
        table[take]=values.astype('f2')
        out+=table[ids]*(u-i if a else 1-u+i)*(v-j if b else 1-v+j)*(w-k if c else 1-w+k)
    return out*(1-sm(42,47,np.abs(x)))*sm(-12,-9,z)


def trace(n,new,oracle=False):
    def hit(b):
        return 2*(b-h)/(dy+np.sqrt(dy**2+(b-h)/3180))
    start=np.maximum(seam,hit(1) if new else (.72-h)/dy)
    stop=np.minimum(54,hit(3.2)) if new else np.minimum(64,(3.12-h)/dy)
    ds=np.maximum(0,stop-start)/n
    s=start+ds*(np.arange(n)+.5)
    x,y,z=s*dx,h+s*dy+s*s/12720,s*dz
    val=direct(x,y,z) if oracle else field(x,y,z,new)
    fade=seam if new else start
    tau=.68*ds.ravel()*(val*sm(fade,fade+2,s)*(1-sm(32,54,s))).sum(axis=1)
    return np.exp(-tau).reshape(px.shape)


def stats(t,ref):
    err=np.abs(t-ref)
    grad=np.abs(np.diff(t,axis=0)-np.diff(ref,axis=0))
    return dict(meanOpacity=(1-t).mean(),mae=err.mean(),p95=np.quantile(err,.95),
                gradientMAE=grad.mean(),falseClear=int(((t>.95)&(ref<.5)).sum()),
                falseOpaque=int(((t<.5)&(ref>.95)).sum()))


if __name__=='__main__':
    result=dict(rays=px.size,sha={a.name:sha(a) for a in [HOME/'outer.py',HOME/'check_outer.py',
                params,q3,HOME/'check_form.py',OLD/'shape/columns.py']},seeds={})
    result['newLF']=hashlib.sha256(transform(q3.read_text('utf-8')).encode()).hexdigest()
    for seed in [71,277]:
        f=Field(lut(seed))
        ref=trace(384,True,True)
        cases=dict(reference=ref,mid192=trace(192,True,True),old64=trace(64,False),
                   old96=trace(96,False),new96=trace(96,True))
        result['seeds'][seed]={k:stats(t,ref) for k,t in cases.items()}
        print(seed,result['seeds'][seed],flush=True)
    with (HOME/'outer.json').open('x') as out:
        json.dump(result,out,indent=2,allow_nan=False)
