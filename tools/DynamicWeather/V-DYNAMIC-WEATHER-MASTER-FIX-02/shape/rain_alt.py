"""Сравнение трёх сдвигов rainVeil02. Отдельная калибровка только по seed 71."""
from pathlib import Path
import hashlib
import json
import numpy as np
from columns import Field, HOME, G, N, lut, sat, sm
from curtains import stripe, measures

VARIANTS = {
    'P2': (.24,.67,.15,0.),
    'A': (.46,1.23,.26,0.),
    'B': (.58,1.52,.32,.45),
    'C': (.35,1.35,.27,.68),
}


def rain(field,y):
    s,ref,p2 = field.rain(y)
    m,b = field.f[2,s],field.bottom[s]
    x,z,r = field.x[s],field.z[s],field.ripple[s]
    slip = .368*(y-b)*(.44+1.12*field.n2(x*.31+17,z*.31+17))
    fx,fz = x+slip+.17*r,z+.27*slip+.18*r
    a,c,d = field.ns(.18*fx+.73,y*.051+.73,.22*fz+.73)
    dx,dy,dz = field.ns(x*.094+.466,y*.039+.466,z*.106+.466)
    drop = sat((b-y)/np.maximum(.18,b))
    data = {'R18':ref}
    for label,(base,step,offset,side) in VARIANTS.items():
        amp = base+step*drop
        wx = fx+amp*dx+offset*c+drop*side*dz
        wz = fz+amp*dy+offset*d-drop*side*dx
        l,j,_ = field.ns((.87*wx+.49*wz)*.263+.028*dy+.693,
                         y*.047+.028*dz+.693,(.87*wz-.49*wx)*.135+.028*dx+.693)
        patch = .17+1.08*sm(-.23,.14,.59*dy+.42*l+.38*a+.21*j+.22*(m-.42))
        intensity = np.clip(.96+.87*a+.41*d+.90*j+.34*dx,.09,2.1)
        data[label] = m*(1-sm(b,b+.32,y))*patch*intensity
        assert np.array_equal(data[label]>0,ref>0)
    assert np.max(np.abs(data['P2']-p2),initial=0)<1e-10
    return s,data


def evaluate(seed,gains):
    field = Field(lut(seed))
    field.weather(14)
    totals = {k:0 for k in ['R18',*VARIANTS]}
    traces = {k:{} for k in totals}
    for level in range(15):
        y = (level+.5)/G
        s,water = rain(field,y)
        for key,row in water.items():
            totals[key] += 1.12*row.sum()/(G*N*N)
            if level not in (0,2,4):
                continue
            layer = np.zeros(N*N)
            layer[s] = row
            for side,center,extent in [('L',np.arctan2(-5.4,10.5),.255),('R',np.arctan2(6.6,15.2),.178)]:
                traces[key][f'{side}/{level}'] = stripe(layer,np.linspace(center-extent,center+extent,256))
    if seed==71:
        gains.update({k:round(float(totals['R18']/totals[k]),3) for k in ('A','B','C')})
    result = {}
    for name in totals:
        rows = {k:measures(v*gains[name]) for k,v in traces[name].items()}
        mean = lambda key: float(np.mean([v[key] for v in rows.values() if v[key] is not None]))
        relative = np.mean([abs(v['mean']/traces['R18'][k].mean()-1) for k,v in rows.items()])
        result[name] = dict(tau=totals[name]*gains[name],meanPeak=mean('peakShare'),meanGapCV=mean('gapCV'),
                            sectorError=relative,score=mean('peakShare')+relative,rows=rows)
    return result


if __name__=='__main__':
    gains = {'R18':1.,'P2':1.}
    primary = evaluate(71,gains)
    chosen = min('ABC',key=lambda k:primary[k]['score'])
    data = {71:primary,277:evaluate(277,gains),919:evaluate(919,gains)}
    for seed,values in data.items():
        print(seed)
        for k,r in values.items():
            print(k,gains[k],*[round(r[q],4) for q in ('tau','meanPeak','meanGapCV','sectorError','score')])
    print('Выбран по 71',chosen)
    report = dict(script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  columns=hashlib.sha256((HOME/'columns.py').read_bytes()).hexdigest(),
                  curtains=hashlib.sha256((HOME/'curtains.py').read_bytes()).hexdigest(),
                  chosen=chosen,variants=VARIANTS,gains=gains,seeds=data)
    with (HOME/'rain-alt.json').open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
