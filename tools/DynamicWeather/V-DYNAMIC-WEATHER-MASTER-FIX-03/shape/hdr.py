"""Автономная проверка действующих функций дисплея на неизменном RGB и экспозиции."""
import argparse
import json
import re
from pathlib import Path
import numpy as np
from check_form import HOME, OLD, P7, sha, sat, sm
from highlights import Y, display, gradients
from sun import sun_angle


import os
GAME=Path(os.environ['OGSR_INTEGRATION'])
D=GAME/'Game/Resources_CoP_1.6.02/gamedata/shaders/r3'
NATIVE=GAME/'ogsr_engine/xr_3da'
SOURCES=[D/n for n in ('srgb.h','tonemap_srgb.h','ACES.h','ACES_LMT.h','ACES_Color_Grading.h',
                     'ACES_settings.h','ACES_LMTs/LMT_Contrast_Reduction.h','ACES_LMTs/LMT_Blue_Fix.h')]
SOURCES.extend((NATIVE/'GameDx12FrameComposition.cpp',NATIVE/'GameDx12Exposure.h'))


def matrix(name,source='ACES.h'):
    src=(D/source).read_text('utf-8')
    raw=re.search(r'float3x3\s+'+name+r'\s*=\s*(\{[^;]*\})',src)
    if not raw:
        raise ValueError(f'Нет матрицы {name}')
    return np.array([float(x) for x in raw[1].replace('{','').replace('}','').split(',') if x.strip()]).reshape(3,3)


def neutral_lmt(source):
    # Параметры ExposureSettings по умолчанию. При нейтральном ASC-CDL
    # преобразования ACEScc взаимно сокращаются, остаются границы диапазона.
    return .18*(np.clip(source,0,65504)/.18)**.7


def stock(v):
    linear=neutral_lmt(v)
    x=.18*(linear/.18)**1.42857
    return sat(x/(x+1)*(12.2/11.2))


def aces(v):
    # Анализ варианта USE_ACES из игрового набора. Прямой перенос формул в FP64.
    # Числа матриц всегда извлекаются из проверяемого игрового среза.
    film=(v@matrix('sRGB_2_AP0').T)@matrix('AP0_2_AP1').T
    ap0=(neutral_lmt(film)@matrix('AP1_2_AP0').T)@matrix('correctionMatrix','ACES_LMTs/LMT_Blue_Fix.h')
    hi,lo=np.max(ap0,axis=-1),np.min(ap0,axis=-1)
    saturation=(np.maximum(hi,1e-4)-np.maximum(lo,1e-4))/np.maximum(hi,1e-2)
    r,g,b=np.moveaxis(ap0,-1,0)
    yc=(b+g+r+1.75*np.sqrt(np.maximum(0,b*(b-g)+g*(g-r)+r*(r-b))))/3
    a=(saturation-.4)/.2
    gain=.025*(1+np.sign(a)*(1-np.maximum(1-np.abs(a*.5),0)**2))
    glow=gain*sat(.08/np.maximum(yc,1e-9)-.5)
    ap0*=1+glow[...,None]
    hue=np.degrees(np.arctan2(np.sqrt(3)*(g-b),2*r-g-b))
    ap0[...,0]+=sm(0,1,1-np.abs(2*hue/135))**2*saturation*(.03-r)*.18
    ap1=np.clip(np.clip(ap0,0,65504)@matrix('AP0_2_AP1').T,0,65504)
    def desat(x,amount):
        mean=x@np.array([.272229,.674082,.0536895])
        return (1-amount)*mean[...,None]+amount*x
    x=desat(ap1,.96)*1.4
    fitted=x*(278.5085*x+10.7772)/(x*(293.6045*x+88.7122)+80.6889)
    xyz=fitted@matrix('AP1_2_XYZ_MAT').T
    chroma=xyz[...,:2]/np.maximum(1e-4,xyz.sum(axis=-1,keepdims=True))
    y=np.clip(xyz[...,1],0,65504)**.9811
    w=y/np.maximum(1e-4,chroma[...,1])
    xyz=np.stack((chroma[...,0]*w,y,(1-chroma.sum(axis=-1))*w),axis=-1)
    out=desat(xyz@matrix('XYZ_2_AP1_MAT').T,.93)@matrix('AP1_2_sRGB').T
    return sat(out)


def meter(v):
    # MeterPS, затем 4×4 усреднение на серединах пар в AdaptPS.
    # FP16 промежуточного RT и история адаптации для этого контроля исключены.
    h,w,_=v.shape
    xx,yy=np.meshgrid((np.arange(64)+.5)*w/64-.5,(np.arange(64)+.5)*h/64-.5)
    i,j=np.floor(xx).astype(int),np.floor(yy).astype(int)
    total=0.
    for di,dj in np.ndindex(2,2):
        weight=(xx-i if di else 1-(xx-i))*(yy-j if dj else 1-(yy-j))
        total+=weight[...,None]*v[np.clip(j+dj,0,h-1),np.clip(i+di,0,w-1)]
    return ((total**(1/2.2))@np.array([.2125,.7154,.0721])).mean()**2.2


def contrast(v,mask):
    y=v@Y
    d=gradients(y,mask)
    return dict(pixels=int(mask.sum()),pairs=len(d),delta=float(d.mean()) if len(d) else None)


def evaluate(v,t,mu,exposure):
    bright=(t<.7)&(v@Y>=1)
    masks={'bright':bright,'outside':bright&(mu<.98),'core':bright&(mu>=.999),
           'mid':(t<.7)&(v@Y>=.25)&(v@Y<.85)}
    masks={k:m for k,m in masks.items() if m.any()}
    raw=v/exposure
    orig={k:contrast(v,m) for k,m in masks.items()}
    result=dict(linear=orig,meanUnexposed=(raw@Y).mean(),maxUnexposed=(raw@Y).max(),
                meter=meter(raw),coverage=float(np.mean(t<.5)))
    mapped,_,decoded=display(v)
    for tag,a in [('png',mapped),('stock',stock(v)),('aces',aces(v)),('fallback',v/(1+v))]:
        if not np.isfinite(a).all() or a.min()<0 or a.max()>1:
            raise ValueError(tag)
        if tag=='png':
            b=decoded
        else:
            # Диагностика кодирования штатных ветвей в гамме 2,2.
            b=(np.rint(a**(1/2.2)*255)/255)**2.2
        table=result[tag]={}
        for label,m in masks.items():
            val=contrast(a,m)
            code=contrast(b,m)
            ref=orig[label]['delta']
            table[label]=dict(**val,remaining=val['delta']/ref if ref else None,
                              in8bit=code['delta']/ref if ref else None,
                              clipped=np.any(a[m]>=1,axis=-1).mean(),
                              clippedAll=np.all(a[m]>=1,axis=-1).mean())
    return result


def physical():
    # Сферическое кольцо в координате хорды r=|d-s|. dΩ=2πr dr.
    # Для измерителя, нормального к оси диска, косинус равен 1−r²/2.
    x,w=np.polynomial.legendre.leggauss(40)
    mu=(x+1)*.5
    weights=.5*w
    peak=.00465
    ref=4*np.pi*1.55
    total={}
    for height in [180,1080,2160]:
        aa=.6*2*np.tan(1.04/2)/height
        start=max(0,peak-aa)
        end=peak+aa
        r=start+mu*(end-start)
        solid=(start*start/2-start**4/8)+(end-start)*np.sum(weights*r*(1-.5*r*r)*(1-sm(peak-aa,peak+aa,r)))
        total[height]=12000*2*np.pi*solid
    dot=2*mu-1
    phase=lambda g:(1-g*g)/np.maximum(.001,1+g*g-2*g*dot)**1.5
    hg=np.sum(weights*(.83*phase(.76)+.17*phase(-.27)))
    assert abs(hg-1)<1e-6
    e=12000*np.pi*peak**2*(1-peak**2/4)
    ramp=np.array([0,.01,.18,.5,1,2,4,8,11.2,16,32,64],dtype=float)
    rgb=ramp[:,None]*np.ones(3)
    stock_ramp=stock(rgb)@Y
    assert np.max(np.abs(stock_ramp-sat(ramp/(1+ramp)*(12.2/11.2))))<2e-6
    return dict(source=ref,diskE=e,fraction=e/ref,filtered=total,hgMean=hg,level=ramp.tolist(),
                stock=stock_ramp.tolist(),aces=(aces(rgb)@Y).tolist(),png=(display(rgb)[0]@Y).tolist())


def inputs(run,shot):
    path=(OLD if run in ('p7lin','r18lin') else HOME.parent)/'runs'/run
    params=path/(shot+'.params')
    p=np.fromfile(params,'<u4')
    assert len(p)>=32
    n=int(p[0])*int(p[1])
    binary=path/(shot+'-0.bin')
    data=np.fromfile(binary,'<f4')
    if not np.isfinite(data).all() or len(data)!=12*n:
        raise ValueError(str(binary))
    h,w=int(p[1]),int(p[0])
    v=data[:4*n].reshape(h,w,4)[...,:3].astype(float)
    t=data[4*n:].reshape(h,w,8)[...,3]
    assert v.min()>=0 and t.min()>=0 and t.max()<1.00001
    return p,v,t,dict(frame=sha(binary),params=sha(params))


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('runs',nargs='+')
    parser.add_argument('--shots',nargs='+',default=['side','storms','sparse','partly','mixed'])
    parser.add_argument('--output',required=True)
    args=parser.parse_args()
    assert all(Path(k).name==k for k in args.runs+args.shots+[args.output])
    report=dict(sha={s.name:sha(s) for s in SOURCES+[Path(__file__),OLD/'shape/highlights.py',
                    OLD/'shape/sun.py',P7]},normalization=physical(),shots={})
    for shot in args.shots:
        result=report['shots'][shot]={}
        for i,run in enumerate(args.runs):
            p,v,t,info=inputs(run,shot)
            if not i:
                root=p[:32]
            diff=np.flatnonzero(root!=p[:32]).tolist()
            if set(diff)-{5,7,20}:
                raise ValueError(f'{run}/{shot} различаются физические параметры {diff}')
            exposure=float(p.view('<f4')[21])
            row=evaluate(v,t,sun_angle(p),exposure)
            row.update(**info,exposure=exposure,changed=diff,steps=int(p[5]),flags=int(p[7]),width=int(p[0]),height=int(p[1]))
            print(shot,run,round(row['coverage'],4),*[round(float(row[k]['bright']['remaining']),4)
                  for k in ('png','stock','aces')],flush=True)
            result[run]=row
    with (HOME/args.output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
