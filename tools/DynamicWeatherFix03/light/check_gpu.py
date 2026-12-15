"""Проверка уже записанного GPU-ответа q1 на маску 8388608. GPU не запускается."""
from pathlib import Path
import argparse
import hashlib
import json
import numpy as np
from modes import kernel
from table import basis,lookup,load_table,HERE
from series import HASH


def checksum(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def measure(a,b):
    v=np.abs(a-b)
    idx=np.unravel_index(v.argmax(),a.shape)
    return dict(max=float(v[idx]),p95=float(np.quantile(v,.95)),mae=float(v.mean()),
                xy=[int(idx[1]),int(idx[0])],gpu=float(a[idx]),cpu=float(b[idx]))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--save',action='store_true')
    arg=parser.parse_args()
    base=HERE.parent
    run=base/'runs/q1smoke'
    data=run/'table-0.bin'
    params=run/'table.params'
    shader=base/'src/q1.hlsl'
    table=HERE/'slab.bin'
    assert checksum(table)==HASH
    constants=np.fromfile(params,'<u4')
    w,h=map(int,constants[:2])
    debug=int(constants[7])>>21
    assert int(constants[34])&8388608
    # Result = (L+T*фон)*Exposure,shade при debug=0. Лишь эти номера debug
    # действительно копируют m.lt. Исходная проверка не учитывала ветвление.
    raw_output=debug in (1,2,3,12,16,17,18,20)
    raw=np.fromfile(data,'<f4').astype(np.float64)
    assert np.isfinite(raw).all() and len(raw)==12*w*h and h<=32
    display=raw[:4*w*h].reshape(h,w,4)
    rec=raw[4*w*h:].reshape(h,w,8)
    jj,ii=np.indices((h,w))
    a=(ii%16)**2*.24
    down=ii//16
    m0=(jj%8+.5)/8
    u=(jj//8+.5)/2-1
    tau=a/m0
    z=m0*u+.6*np.sqrt(np.maximum(0,(1-m0*m0)*(1-u*u)))
    tr=np.exp(-tau)
    first=.98*kernel(z,'mix')*tr
    coeff=lookup(load_table(table),a,down,m0)
    angular=coeff*basis(m0,u,z)
    near=np.maximum(0,angular.sum(-1))
    far=np.maximum(0,angular[:,:,:4].sum(-1))
    expected=(first,near,far,tr,tau,down,m0,u)
    names=('first','near','far','trans','tau','down','sun','view')
    bounds=dict(zip(names,(2e-5,.003,.003,3e-7,.0002,0.,0.,0.)))
    metrics={name:measure(rec[:,:,i],expected[i]) for i,name in enumerate(names)}
    ok=all(metrics[k]['max']<=bounds[k] for k in names)
    displayed=float(abs(display-rec[:,:,:4]).max())
    swapped=measure(rec[:,:,1],far)['max']
    res=dict(input_sha256={p.name:checksum(p) for p in (shader,table,data,params)},width=w,height=h,
             limits=bounds,error=metrics,raw_display_max=displayed,
             debug=debug,compare_display_to_raw=raw_output,
             wrong_near_far_max=swapped,
             passed=bool(ok and (not raw_output or displayed==0) and swapped>bounds['near']))
    print(json.dumps(res,indent=2))
    if arg.save:
        with (HERE/'gpu-raw.json').open('x',encoding='utf-8') as fp:
            json.dump(res,fp,allow_nan=False,indent=2)


if __name__=='__main__':
    main()
