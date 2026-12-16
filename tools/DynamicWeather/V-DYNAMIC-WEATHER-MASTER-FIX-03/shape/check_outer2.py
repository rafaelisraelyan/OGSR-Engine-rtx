"""Повтор B8 на прежней выборке с другой интерполяцией плотности."""
import check_outer as base
from check_outer import HOME, sha, q3, np, hash32, direct, offset, sm, Field, lut, stats
from outer2 import transform
import hashlib, json


def rootfield(x,y,z,new):
    assert new
    u=np.clip((x+48)*2-.5,0,191)
    v=np.clip((z+12)*2-.5,0,191)
    w=np.clip((y-offset(x,z))/.105-.5,0,17)
    i,j,k=(a.astype(int) for a in (u,v,w))
    out=np.zeros_like(x)
    table=np.full(192*192*18,np.nan)
    for a,b,c in np.ndindex(2,2,2):
        ids=np.minimum(191,i+a)+192*(np.minimum(191,j+b)+192*np.minimum(17,k+c))
        take=np.unique(ids[np.isnan(table[ids])])
        xx,zz=(take%192+.5)/2-48,((take//192)%192+.5)/2-12
        yy=(take//(192*192)+.5)*.105
        side=np.where(hash32(take%(192*192))&1,.125,-.125)
        def tap(sign):
            tx,tz=xx+.125*sign,zz+side*sign
            return direct(tx,yy+offset(tx,tz),tz)
        table[take]=np.sqrt((tap(1)+tap(-1))*.5).astype('f2')
        out+=table[ids]*(u-i if a else 1-u+i)*(v-j if b else 1-v+j)*(w-k if c else 1-w+k)
    return out*out*(1-sm(42,47,np.abs(x)))*sm(-12,-9,z)


if __name__=='__main__':
    base.field=rootfield
    report=dict(sha={s:sha(HOME/s) for s in ('outer2.py','check_outer2.py','outer.json')},seeds={})
    report['newLF']=hashlib.sha256(transform(q3.read_text('utf-8')).encode()).hexdigest()
    for seed in [71,277]:
        base.f=Field(lut(seed))
        ref=base.trace(384,True,True)
        r=stats(base.trace(96,True),ref)
        report['seeds'][seed]=r
        print(seed,r,flush=True)
    with (HOME/'outer2.json').open('x') as out:
        json.dump(report,out,indent=2,allow_nan=False)
