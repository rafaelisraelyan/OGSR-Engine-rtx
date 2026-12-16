"""Сверка погодного поля и процедурной структуры P7 по точкам отчёта B."""
from metric import *
import sys


def rnd(x):
    a=x.astype(np.uint32)
    for shift,mul in [(16,0x7feb352d),(15,0x846ca68b)]:
        a=(a^(a>>shift))*np.uint32(mul)
    return a^(a>>16)


def geometry(points,n,seed):
    base=np.floor(n*points).astype(int)
    delta=points*n-base
    offsets=np.array(list(np.ndindex(3,3,3)))-1
    idx=np.arange(n**3)
    q=np.array(np.unravel_index(idx,(n,n,n)))
    def coords(salt):
        hashes=rnd(q[0]+37*q[1]+1369*q[2]+4567*seed+salt)
        return (((hashes[:,None]>>np.array([0,10,20]))&1023)/1024-.5).reshape(n,n,n,3)
    def lookup(grid,off):
        ix=(base+off)%n
        return grid[tuple(ix.T)]
    sites=coords(7187 if n==8 else 92137)
    d2=2.
    norm=lambda X:np.einsum('ij,ij->i',X,X)
    for off in offsets:
        point=.5+off+.82*lookup(sites,off)
        d2=np.minimum(d2,norm(point-delta))
    cell=np.clip(1.09-1.18*np.sqrt(d2),0,1)
    if n==14:
        return cell
    s=delta**3*(10+delta*(-15+6*delta))
    dirs=coords(325621)
    result=0.
    for off in np.ndindex(2,2,2):
        grad=lookup(dirs,off)
        u=np.prod(np.where(off,s,1-s),axis=1)
        result+=u*np.einsum('ij,ij->i',grad,delta-off)/np.sqrt(np.maximum(.001,norm(grad)))
    return np.clip(.5+1.12*result,0,1),cell


def error(a,b,current):
    d=np.abs(a-b)
    result=dict(p95=pct(d),p99=pct(d,99),mae=d.mean(),maximum=d.max(),rms=np.linalg.norm(d)/np.sqrt(d.size))
    req(max(abs(current[k]-v) for k,v in result.items())<1.e-10,'Статистика поля')
    return result


def repeat(seed,record):
    p=np.random.default_rng(128316).uniform(-1.25,2.25,size=(3,4096)).T
    fields=lambda x:np.stack([*geometry(x,8,seed),geometry(x,14,seed)],axis=1)
    exact=fields(p)
    u=p*64-.5
    i=np.floor(u).astype(int)
    frac=u-i
    grid,inv=np.unique(((i[:,None,:]+list(np.ndindex(2,2,2)))%64).reshape(-1,3),axis=0,return_inverse=True)
    corners=fields((grid+.5)/64)[inv].reshape(len(p),2,2,2,3)
    w=np.stack([1-frac,frac],axis=1)
    interpolate=lambda C:np.einsum('ni,nj,nk,nijkc->nc',w[:,:,0],w[:,:,1],w[:,:,2],C)
    raw=interpolate(corners)
    tex=interpolate(np.rint(255*corners)/255)
    results={}
    for i,k in enumerate(('gradient','billow8','billow14')):
        ref=record['noise'][k]
        results[k]=dict(grid=error(raw[:,i],exact[:,i],ref['64']),
                        complete=error(tex[:,i],exact[:,i],ref['u64']),
                        quant=error(tex[:,i],raw[:,i],ref['quant64']))
    return results


def regional(seed,record):
    ix,iy=np.indices((64,64))
    red=np.rint((rnd(ix+64*(iy+64*18)+4567*seed)>>8).astype(float)*255/16777216)/255
    def n(x,z):
        x,z=x%64,z%64
        a,b=x.astype(int),z.astype(int)
        lo=red[a,b]+(red[(a+1)%64,b]-red[a,b])*(x-a)
        j=(b+1)%64
        hi=red[a,j]+(red[(a+1)%64,j]-red[a,j])*(x-a)
        return lo+(z-b)*(hi-lo)
    def evaluate(x,z):
        m=np.clip((np.minimum(16-abs(x),16-abs(z-10))-.1)/2,0,1)
        border=m*m*(3-2*m)
        lo=.55*n(.38*x,.38*z)+.31*n(.96*x+15.2,.96*z+15.2)+.14*n(2.7*x+6,2.7*z+6)
        dx,dz=n(x*.52+7,z*.52+7)-.5,n(x*.64+21,z*.64+21)-.5
        a=(x+1.35*dx+5.4)/3.75+1j*(z+1.35*dz-10.5)/2.85
        b=(x-1.42*dx-6.6)/4+1j*(z-1.42*dz-15.2)/3.8
        shape=np.exp(-np.minimum(abs(a),abs(b))**2)
        r=np.clip((shape+.14*(lo-.5)-.28)/.37,0,1)
        rain=.94*r*r*(3-2*r)*(.38+.62*n(2.35*x,2.35*z))
        return np.stack([lo-.235,lo,rain],axis=-1)*border[:,None]
    x,z=np.random.default_rng(331178).uniform(-16,16,size=(2,16384))
    z+=10
    original=evaluate(x,z)
    report={}
    for freq in (3,6,12):
        a,b=(x+16)*freq-.5,(z+6)*freq-.5
        weight=(a%1,b%1)
        ix,iz=np.floor(a),np.floor(b)
        predicted=0.
        for i,j in np.ndindex(2,2):
            xf=((ix+i).clip(0,32*freq-1)+.5)/freq-16
            zf=((iz+j).clip(0,32*freq-1)+.5)/freq-6
            w=(weight[0] if i else 1-weight[0])*(weight[1] if j else 1-weight[1])
            predicted+=w[:,None]*evaluate(xf,zf).astype('<f2').astype(float)
        for k,key in enumerate(('sparse','lo','rain')):
            report[key+str(freq)]=error(predicted[:,k],original[:,k],record['weather'][key]['p7_'+str(freq)])
    return report


if __name__=='__main__':
    file=BASE/'shape/field-error.json'
    data=json.loads(file.read_text())
    req(data['sha']['p7.hlsl']==sha(BASE/'src/p7.hlsl'),'Версия P7')
    report={'source':sha(file)}
    for seed,record in data['seeds'].items():
        report[seed]=dict(noise=repeat(int(seed),record),weather=regional(int(seed),record))
        print(seed,'p95',[(k,v['complete']['p95']) for k,v in report[seed]['noise'].items()],
              [(k,v['p95']) for k,v in report[seed]['weather'].items()])
    if '--preview' not in sys.argv:
        serialize(report,QA/'structure.json','--save' in sys.argv)
