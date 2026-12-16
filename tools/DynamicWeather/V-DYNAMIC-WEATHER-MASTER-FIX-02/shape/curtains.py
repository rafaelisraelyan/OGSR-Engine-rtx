"""Контроль изменения осадков при неизменном поле влажности, режим 14."""
import hashlib
import json
from pathlib import Path
import numpy as np
from columns import Field, HOME, G, N, lut, bilinear


def stripe(water,angle):
    # Горизонтальные лучи из x=z=0. Высота — центр фиксированной ячейки.
    # Разделение двух фронтов по x, чтобы один не влиял на профиль другого.
    ds = 1/(G*4)
    dist = np.arange(.5/G/4,26.,ds)[:,None]
    x,z = np.sin(angle)*dist,np.cos(angle)*dist
    valid = (np.abs(x)<16)&(z<26)
    density = bilinear(water.reshape(N,N),(x+16)*G-.5,(z+6)*G-.5)
    return 1.12*ds*np.sum(np.where(valid,density,0),axis=0)


def measures(tau):
    t = np.exp(-tau)
    # Показатели в центре выбранного сектора. Линейный уклон удаляется.
    x = np.arange(len(tau))
    detrend = tau-np.polyval(np.polyfit(x,tau,1),x)
    power = np.abs(np.fft.rfft(detrend*np.hanning(len(tau))))[1:]**2
    assert power.sum()>0 and np.isfinite(tau).all()
    power /= power.sum()
    pos = np.flatnonzero((tau[1:-1]>tau[2:])&(tau[1:-1]>tau[:-2]))+1
    # Прокси регулярности, включая мелкие пики. Не оценка качества рендера.
    gaps = np.diff(pos)
    return dict(mean=tau.mean(),meanT=t.mean(),tauStd=tau.std(),tStd=t.std(),
                peakShare=power.max(),peakIndex=int(power.argmax()+1),peaks=int(len(pos)),
                gapCV=(gaps.std()/gaps.mean()) if len(gaps)>1 else None)


def evaluate(seed):
    f = Field(lut(seed))
    f.weather(14)
    result = {}
    for level in (0,2,4):
        y = (level+.5)/G
        s,a,b = f.rain(y)
        assert np.array_equal(a>0,b>0)
        layers = np.zeros((2,N*N))
        layers[0,s],layers[1,s] = a,b
        for side,center,extent in [('L',np.arctan2(-5.4,10.5),.255),('R',np.arctan2(6.6,15.2),.178)]:
            angle = np.linspace(center-extent,center+extent,256)
            for name,layer in zip(('R18','veil'),layers):
                result[f'{side}/{level}/{name}'] = measures(stripe(layer,angle))
    return result


if __name__=='__main__':
    base = json.loads((HOME/'columns.json').read_text('utf-8'))
    assert base['script']==hashlib.sha256((HOME/'columns.py').read_bytes()).hexdigest()
    report = dict(columns=base['script'],script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  seeds={seed:evaluate(seed) for seed in [71,277]})
    for seed,values in report['seeds'].items():
        for key,row in values.items():
            print(seed,key,*[round(float(row[k]),3) for k in ('mean','meanT','peakShare','peaks')],row['gapCV'])
    with (HOME/'curtains.json').open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
