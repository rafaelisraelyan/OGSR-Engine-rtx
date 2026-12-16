"""Контроль геометрии P7 и варианта B на одних координатах без света и камеры."""
import sys, hashlib, argparse, json
from pathlib import Path
import numpy as np
from form import transform

HOME = Path(__file__).resolve().parent
OLD = HOME.parents[1]/'V-DYNAMIC-WEATHER-MASTER-FIX-02'
P7 = OLD/'src'/'p7.hlsl'
sys.path.append(str(OLD/'shape'))
from columns import Field, G, N, lut, sm, sat, profile, multiplier, stats
from curtains import stripe, measures
from rain_alt import rain as old_rain


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def cu(x,y,z,bottom,cover,ripple,sparse,ns):
    x = x-.14*y
    a,b,c = ns(x*.091+.34,y*.067+.34,z*.104+.34)
    u,v,w = x*.103+.055*a,y*.087+.055*b,z*.112+.055*c
    l,m,n = ns(u,v,w)
    f,g,k = ns(w*2.39+.52,u*2.39+.52,v*2.39+.52)
    cap = 2.57+.82*ripple+.35*b-.51*sparse
    head = np.maximum(.24*l+.71*m+.11*n+.20*a+.25*g+.102*k,
                      .175*l+.55*m+.45*g+.21*a-.076)
    vigor = np.clip(1.13*l+.71*c+.59*head,-.35,.49)
    roof = np.clip(cap+.52*vigor+.13*g,bottom+.33,3.8)
    t = sat((y-bottom)/(roof-bottom))
    h = profile(y,bottom,roof,.145,.69-.26*sparse)
    j,q,r = ns(y*.299+.057*n+.029*f+.67,z*.313+.057*l+.029*g+.67,
               x*.272+.057*m+.029*k+.67)
    rim = np.maximum(.38*g+.29*q,.38*q+.22*r-.032)
    growth = .075*vigor+.095*(.58-t)*n
    cut = cover-.548+.047*sparse+head+growth-.295*(1-h)
    edge = 1-sm(.04,.25,cut)
    cut += edge*(.40*rim+.055*j-.026)
    up = sm(.12,.74,t)
    fold = cut+edge*(up*(.11*q+.062*r+.051*g)-.047*(1-up)*rim)
    bias = .043+.033*sparse
    sigma = 5.27*h*np.clip(1+1.23*head+.21*f+.59*q+.21*vigor,.35,1.76)
    old = multiplier(sigma*sm(-.031,.153,cut-bias))
    new = multiplier(sigma*sm(-.038,.160,fold-bias))
    return old,new


def run_cu(field,mode):
    field.weather(mode)
    clouds = np.zeros((2,N*N))
    for level in range(6,23):
        y = (level+.5)/G
        s = (field.f[0]>.065)&(field.bottom<y)
        old,new = cu(field.x[s],y,field.z[s],field.bottom[s],field.f[0,s]-.068*(mode==3),
                     field.ripple[s],mode==1,field.ns)
        clouds[0,s]+=old/G
        clouds[1,s]+=new/G
    a,b = clouds
    assert clouds.min()>=0 and np.isfinite(clouds).all()
    coverage = np.mean(b>np.log(2))-np.mean(a>np.log(2))
    rel = b.mean()/a.mean()-1
    return dict(p7=stats(a,a),alt=stats(b,a),relativeTau=rel,areaDelta=coverage,
                within=bool(abs(coverage)<=.01 and abs(rel)<=.1))


def rain(field,y):
    s = (field.f[2]>0)&(y<field.bottom+.32)
    x,z,b,m,r = field.x[s],field.z[s],field.bottom[s],field.f[2,s],field.ripple[s]
    wind = .368*(y-b)*(.44+1.12*field.n2(x*.31+17,z*.31+17))
    fx,fz = x+wind+.17*r,z+.27*wind+.18*r
    i,j,k = field.ns(.18*fx+.73,y*.051+.73,.22*fz+.73)
    a,c,d = field.ns(x*.094+.466,y*.039+.466,z*.106+.466)
    t = sat((b-y)/np.maximum(.18,b))
    u = fx+(.35+1.35*t)*a+.27*j+.68*t*d
    v = fz+(.35+1.35*t)*c+.27*k-.68*t*a
    def value(x,z,second):
        l,g,h = field.ns((.87*x+.49*z)*(.338 if second else .263)+.028*c+.693,
                         y*.047+.028*d+.693,(.87*z-.49*x)*(.156 if second else .135)+.028*a+.693)
        gap = (.44*c+.46*l+.34*i+.22*g+.22*h if second else .59*c+.42*l+.38*i+.21*g)
        patch = .17+1.08*sm(-.23,.14,gap+.22*(m-.42))
        intensity = np.clip(.96+.87*i+.41*k+.90*g+.34*a,.09,2.1)
        return m*(1-sm(b,b+.32,y))*.889*patch*intensity
    old = value(u,v,False)
    new = value(u+k*(.18+.43*t)+d*(.37-.58*t),v-i*(.18+.43*t)+c*(.37-.58*t),True)
    assert np.array_equal(old>0,new>0)
    return s,old,new


def run_rain(field):
    field.weather(14)
    columns = np.zeros((2,N*N))
    strips = [{},{}]
    for i in range(15):
        y = (i+.5)/G
        s,a,b = rain(field,y)
        base = old_rain(field,y)[1]['C']*.889
        assert np.allclose(a,base,rtol=0,atol=1e-10)
        columns[:,s]+=np.stack((a,b))*1.12/G
        if i not in (0,2,4):
            continue
        for data,water in zip(strips,[a,b]):
            m = np.zeros(N*N)
            m[s] = water
            for label,center,extent in [('L',np.arctan2(-5.4,10.5),.255),('R',np.arctan2(6.6,15.2),.178)]:
                data[f'{label}/{i}'] = measures(stripe(m,np.linspace(center-extent,center+extent,256)))
    a,b = columns
    rel = b.mean()/a.mean()-1
    return dict(p7=stats(a,a),alt=stats(b,a),relativeTau=rel,within=bool(abs(rel)<=.1),
                profiles=strips,meanPeak=[np.mean([v['peakShare'] for v in group.values()]) for group in strips],
                gapCV=[np.mean([v['gapCV'] for v in group.values() if v['gapCV'] is not None]) for group in strips])


def main(output):
    if sha(P7)!='431e576124224803300d42bc5c9823dbedaacaf2c9537ba97aa289ae0f5ce029':
        raise ValueError('Смена исходного P7')
    src = P7.read_text('utf-8')
    alt = transform(src)
    assert alt.partition('float cuSigma02(')[0]==src.partition('float cuSigma02(')[0]
    assert alt.partition('float cirrus02(')[2]==src.partition('float cirrus02(')[2]
    baseline = json.loads((OLD/'shape/calibrate.json').read_text('utf-8'))
    report = dict(sha={f.name:sha(f) for f in (P7,HOME/'form.py',Path(__file__),OLD/'shape/columns.py',
                  OLD/'shape/curtains.py',OLD/'shape/rain_alt.py',OLD/'shape/calibrate.json')},
                  altLF=hashlib.sha256(alt.encode()).hexdigest(),seeds={})
    for seed in [71,277,919]:
        f = Field(lut(seed))
        items = {'1':run_cu(f,1),'3':run_cu(f,3),'14':run_rain(f)}
        for key,data in items.items():
            if seed!=919 and key!='14':
                assert abs(baseline[str(seed)][key]['Cu2']['tauMean']-data['p7']['tauMean'])<1e-9
            print(seed,key,data['within'],round(data['relativeTau'],6),round(data.get('areaDelta',0),6),
                  data.get('meanPeak',[]),data.get('gapCV',[]),flush=True)
        report['seeds'][seed] = items
    with (HOME/output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)


if __name__=='__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--output',default='check-form.json')
    output = parser.parse_args().output
    assert output==Path(output).name
    main(output)
