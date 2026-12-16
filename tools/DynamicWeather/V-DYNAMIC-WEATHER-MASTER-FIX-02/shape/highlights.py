"""Выделение потери локального контраста при отображении линейных кадров."""
import argparse
import hashlib
import json
from pathlib import Path
import numpy as np

HOME = Path(__file__).resolve().parent
Y = np.array([.2126,.7152,.0722])


def display(rgb):
    v = np.maximum(0,rgb.astype('f4'))
    x = np.clip(v*(2.51*v+.03)/(v*(2.43*v+.59)+.14),0,1)
    gamma = np.where(x<.0031308,12.92*x,1.055*x**(1/2.4)-.055)
    code = np.floor(255*gamma+.5).astype('u1')
    d = code/255
    decoded = np.where(d<=.04045,d/12.92,((d+.055)/1.055)**2.4)
    return x,code,decoded


def gradients(y,mask):
    result = []
    for axis in (0,1):
        a = np.moveaxis(y,axis,0)
        m = np.moveaxis(mask,axis,0)
        delta = 2*np.abs(a[1:]-a[:-1])/np.maximum(1e-8,a[1:]+a[:-1])
        result.append(delta[m[1:]&m[:-1]])
    return np.concatenate(result)


def measure(rgb,t,roi=None):
    """RGB с экспозицией непосредственно из Result. T только из History.lt.w."""
    pre,code,output = display(rgb)
    y = rgb@Y
    cloud = t<.7
    peak = cloud&(y>=1) if roi is None else roi
    ret = {'cloud':int(cloud.sum()),'meanT':float(t.mean()),
           't50':float(np.mean(t<.5)),'t98':float(np.mean(t<.98))}
    for name,m in [('bright',peak),('middle',cloud&(y>=.25)&(y<.85))]:
        p = int(m.sum())
        if not p:
            continue
        l,mapped,replay = (gradients(v,m) for v in (y,pre@Y,output@Y))
        value = dict(pixels=p,pairs=len(l),meanY=y[m].mean(),p95Y=np.quantile(y[m],.95),
                     anyClipped=np.mean(np.any(pre[m]>=1,axis=-1)),allClipped=np.mean(np.all(pre[m]>=1,axis=-1)),
                     any255=np.mean(np.any(code[m]==255,axis=-1)),all255=np.mean(np.all(code[m]==255,axis=-1)))
        if len(l) and l.sum()>0:
            value.update(linear=l.mean(),tone=mapped.mean(),out=replay.mean(),toneFraction=mapped.sum()/l.sum(),
                         displayFraction=replay.sum()/l.sum(),zeroPair=np.mean((l>1e-5)&(replay==0)))
        ret[name] = value
    return ret


def load(folder,name):
    root = HOME.parent/'runs'/folder
    par = np.fromfile(root/(name+'.params'),'<u4')
    assert len(par) in (32,36)
    w,h = map(int,par[:2])
    fp = root/(name+'-0.bin')
    values = np.fromfile(fp,'<f4')
    assert len(values)==w*h*12 and np.isfinite(values).all()
    rgb = values[:w*h*4].reshape(h,w,4)[...,:3]
    hist = values[w*h*4:].reshape(h,w,8)
    t = hist[...,3]
    assert t.min()>=0 and t.max()<=1.000001 and rgb.min()>=0
    return par,rgb,t,hashlib.sha256(values.tobytes()).hexdigest()


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('folders',nargs='*',default=['r18lin'])
    parser.add_argument('--shots',nargs='+',default=['side','storms','sparse','partly','mixed'])
    parser.add_argument('--output',default='highlights.json')
    args = parser.parse_args()
    assert all(v==Path(v).name for v in args.folders+args.shots+[args.output])
    path = HOME/args.output
    if path.exists():
        raise FileExistsError(path)
    report = dict(script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),shots={})
    for name in args.shots:
        results = report['shots'][name] = {}
        for i,run in enumerate(args.folders):
            par,rgb,t,sha = load(run,name)
            exposure = float(par.view('<f4')[21])
            if not i:
                root = par
                roi = (t<.7)&(rgb@Y>=1)
            # Шаги, экспериментальные флаги, разрешение Mass и дополнения ABI
            # могут различаться. Физические входы и экспозиция обязаны совпасть.
            diff = np.flatnonzero(root[:32]!=par[:32]).tolist()
            if set(diff)-{5,7,20}:
                raise ValueError(f'{name} {run} отличаются параметры {diff}')
            x = measure(rgb,t)
            x.update(sha256=sha,params=hashlib.sha256(par.tobytes()).hexdigest(),
                     exposure=exposure,width=int(par[0]),height=int(par[1]),grid=float(par.view('<f4')[20]),
                     flags=int(par[7]),steps=int(par[5]),changedIndices=diff,extras=par[32:].tolist())
            if i:
                x['baselineBright'] = measure(rgb,t,roi).get('bright',{})
            results[run] = x
            peak = x.get('bright',{})
            print(name,run,round(x['t50'],4),peak.get('pixels',0),
                  *[round(float(peak.get(k,0)),5) for k in ('meanY','linear','tone','out','toneFraction','anyClipped','zeroPair')])
    with path.open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
