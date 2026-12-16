"""Контроль измерений вдали от Солнца, той же экспозиции и отдельного слоя Ci."""
from highlights import HOME, Y, load, measure, display
from pathlib import Path
import argparse
import hashlib
import json
import numpy as np


def sun_angle(frame):
    p = frame.view('<f4')
    w,h = map(int,frame[:2])
    az = -1.24 if frame[7]&131072 else (2.4 if frame[7]&524288 else .32)
    el,yaw,pitch,fov = p[10],p[14],p[22],p[15]
    x,y = np.meshgrid(np.arange(w)+.5-.5*w,.5*h-np.arange(h)-.5)
    x *= 2*np.tan(fov*.5)/h
    y *= 2*np.tan(fov*.5)/h
    z = np.cos(pitch)-y*np.sin(pitch)
    return ((x*np.cos(yaw)+z*np.sin(yaw))*np.sin(az)*np.cos(el)
            +(np.sin(pitch)+y*np.cos(pitch))*np.sin(el)
            +(z*np.cos(yaw)-x*np.sin(yaw))*np.cos(az)*np.cos(el))/np.sqrt(1+x*x+y*y)


def evaluate(runs):
    out = {}
    for shot in ['sparse','side','storms','ice']:
        data = out[shot] = {}
        for i,run in enumerate(runs):
            frame,rgb,t,sha = load(run,shot)
            if not i:
                root = frame
                inp = rgb
                mu = sun_angle(root)
            if set(np.flatnonzero(root[:32]!=frame[:32]))-{5,7,20}:
                raise ValueError(f'Несовпадение условий {run} {shot}')
            result = data[run] = dict(sha256=sha,exposure=float(frame.view('<f4')[21]))
            if shot=='ice':
                assert np.all(t==1)
                delta = ((rgb-inp)@Y)[mu<.98]
                code = display(rgb)[1]
                first = display(inp)[1]
                result.update(relativeMeanAbs=float(np.mean(np.abs(delta))/np.mean((inp@Y)[mu<.98])),
                              y95=np.quantile(np.abs(delta),.95),yMax=np.max(np.abs(delta)),
                              pixelsChanged=np.mean(np.any(code!=first,-1)[mu<.98]))
            else:
                for label,mask in [('core',mu>=.999),('near',(mu>=.98)&(mu<.999)),('outside',mu<.98)]:
                    bright = mask&(t<.7)&(rgb@Y>=1)
                    result[label] = measure(rgb,t,bright).get('bright',{})
    return out


if __name__=='__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('folders',nargs='+')
    cli.add_argument('--output',required=True)
    args = cli.parse_args()
    assert all(v==Path(v).name for v in args.folders+[args.output])
    report = dict(script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  highlights=hashlib.sha256((HOME/'highlights.py').read_bytes()).hexdigest(),
                  data=evaluate(args.folders))
    for name,row in report['data']['sparse'].items():
        print(name,[(k,q.get('pixels',0),round(q.get('toneFraction',0),5),round(q.get('anyClipped',0),5))
                    for k,q in row.items() if isinstance(q,dict)])
    print(report['data']['ice'])
    with (HOME/args.output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
