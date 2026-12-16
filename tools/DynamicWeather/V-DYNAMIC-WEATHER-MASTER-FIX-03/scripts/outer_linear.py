"""B11. При отсутствии уточнения сохраняем линейное среднее узлов B8."""
from pathlib import Path
import sys, json, hashlib
import numpy as np
root=Path(__file__).resolve().parents[1]
# Сначала подключаем адресные копии прежних функций, если распакован ZIP.
sys.path[:0]=[str(root/'shape'),str(root/'prev/shape')]
import check_outer as base
from check_outer import offset, direct, hash32, sm, stats, Field, lut
from check_outer2 import rootfield
linear=base.field

def refine(x,y,z,new):
    # Один и тот же восьмиузловой интерполянт с двумя моментами в RG16F.
    assert new
    u=np.clip((x+48)*2-.5,0,191)
    v=np.clip((z+12)*2-.5,0,191)
    w=np.clip((y-offset(x,z))/.105-.5,0,17)
    i,j,k=(a.astype(int) for a in (u,v,w))
    mu=np.zeros_like(x);m2=np.zeros_like(x)
    table=np.full((192*192*18,2),np.nan)
    for a,b,c in np.ndindex(2,2,2):
        ids=np.minimum(191,i+a)+192*(np.minimum(191,j+b)+192*np.minimum(17,k+c))
        take=np.unique(ids[np.isnan(table[ids,0])])
        xx,zz=(take%192+.5)/2-48,((take//192)%192+.5)/2-12
        yy=(take//(192*192)+.5)*.105
        side=np.where(hash32(take%(192*192))&1,.125,-.125)
        def tap(sign):
            tx,tz=xx+.125*sign,zz+side*sign
            return direct(tx,yy+offset(tx,tz),tz)
        s=(tap(1)+tap(-1))*.5
        table[take]=np.stack((np.sqrt(s),s),axis=-1).astype('f2')
        weight=(u-i if a else 1-u+i)*(v-j if b else 1-v+j)*(w-k if c else 1-w+k)
        mu+=table[ids,0]*weight
        m2+=table[ids,1]*weight
    a=mu*mu
    window=(1-sm(42,47,np.abs(x)))*sm(-12,-9,z)
    bound=.68*.105*window*np.maximum(m2-a,0)
    blend=sm(.0075,.015,bound)
    pick=blend>0
    count.update(queries=int(x.size),refined=int(pick.sum()),uniqueNodes=int(np.isfinite(table[:,0]).sum()))
    # Только фиксированный мировой вес. Нет зависимости от ошибки относительно эталона.
    a=m2.copy()
    a[pick]+=blend[pick]*(direct(x[pick],y[pick],z[pick])-a[pick])
    return a*window
def trial(seed):
    base.f=Field(lut(seed))
    ref=base.trace(384,True,True)
    check=base.trace(192,True,True)
    direct96=base.trace(96,True,True)
    results=dict(reference=stats(ref,ref),check192=stats(check,ref),direct96=stats(direct96,ref))
    for label,fun in [('B8',linear),('B9',rootfield),('B11',refine)]:
        base.field=fun
        t=base.trace(96,True)
        results[label]=stats(t,ref)
        results[label]['bias']=(ref-t).mean()
        results[label]['same96mae']=np.abs(t-direct96).mean()
    q,r=results['B9'],results['B11']
    results.update(count)
    results['better']=bool(all(abs(r[key])<abs(q[key]) for key in ('mae','p95','bias','same96mae')))
    return results
if __name__=='__main__':
    count={}
    out={}
    for seed in [71,277,1801,2377,3011,4217]:
        out[str(seed)]=d=trial(seed)
        print(seed,d['refined'],d['queries'],d['better'],[(x,round(d[x]['mae'],5),round(d[x]['p95'],5),round(d[x]['bias'],5)) for x in ('B8','B9','B11')],flush=True)
    file=root/'data/outer-linear.json'
    if '--save' in sys.argv:
        with file.open('x') as stream:json.dump(out,stream,indent=2,allow_nan=False)
    assert json.loads(file.read_text())==out
