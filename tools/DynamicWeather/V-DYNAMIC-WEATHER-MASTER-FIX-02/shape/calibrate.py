"""Подбор сдвига порога компактности при неизменных высоте и множителе R18."""
import json
import hashlib
import numpy as np
from columns import Field, HOME, G, N, lut, sat, sm, profile, multiplier, stats


def cuts(field, mode):
    field.weather(mode)
    sparse = mode==1
    active = np.where(field.f[0]>.065)[0]
    coord,cut,weight = [],[],[]
    for level in range(6,23):
        y = (level+.5)/G
        s = active[y>field.bottom[active]]
        x,z = field.x[s]-.14*y, field.z[s]
        bn,by,bz = field.ns(.091*x+.34,.067*y+.34,.104*z+.34)
        u,v,w = .103*x+.055*bn, .087*y+.055*by, .112*z+.055*bz
        l,m,n = field.ns(u,v,w)
        f,g,k = field.ns(2.39*w+.52,2.39*u+.52,2.39*v+.52)
        top = 2.57+.82*field.ripple[s]+.35*by-.51*sparse
        head = np.maximum(.24*l+.71*m+.11*n+.20*bn+.25*g+.102*k,
                          .175*l+.55*m+.45*g+.21*bn-.076)
        vigor = np.clip(1.13*l+.71*bz+.59*head,-.35,.49)
        roof = np.clip(top+.52*vigor+.13*g,field.bottom[s]+.33,3.8)
        t = sat((y-field.bottom[s])/(roof-field.bottom[s]))
        h = profile(y,field.bottom[s],roof,.145,.69-.26*sparse)
        a,b,c = field.ns(y*.299+.057*n+.029*f+.67,
                         z*.313+.057*l+.029*g+.67,x*.272+.057*m+.029*k+.67)
        rim = np.maximum(.38*g+.29*b,.38*b+.22*c-.032)
        shape = field.f[0,s]-.068*(mode==3)-.548+.047*sparse+head+.075*vigor+.095*(.58-t)*n-.295*(1-h)
        shape += (1-sm(.04,.25,shape))*(.40*rim+.055*a-.026)
        rate = 5.27*h*np.clip(1+1.23*head+.21*f+.59*b+.21*vigor,.35,1.76)
        keep = (shape>-.031)&(h>0)
        coord.append(s[keep])
        cut.append(shape[keep])
        weight.append(rate[keep])
    index = np.concatenate(coord)
    cut = np.concatenate(cut)
    weight = np.concatenate(weight)

    def integrate(offset):
        rho = multiplier(weight*sm(-.031,.153,cut-offset))
        return np.bincount(index,rho,minlength=N*N)/G

    return integrate


if __name__=='__main__':
    base = json.loads((HOME/'columns.json').read_text('utf-8'))
    assert base['script']==hashlib.sha256((HOME/'columns.py').read_bytes()).hexdigest()
    report = {'columns':base['script'],'detail':base['detail'],
              'script':hashlib.sha256((HOME/'calibrate.py').read_bytes()).hexdigest()}
    offsets = {}
    for seed in [71,277]:
        field = Field(lut(seed))
        report[seed] = {}
        for mode in [1,3]:
            orig = base['seeds'][str(seed)][str(mode)]['cases']
            tau = multiplier(field.sample(mode)[0]).sum(0)/G
            integrate = cuts(field,mode)
            assert abs(integrate(0).mean()-orig['Cu']['tauMean'])<1e-10
            tau_ref = tau.mean()
            covered = np.mean(tau>np.log(2))
            if seed==71:
                options = []
                for step in range(141):
                    offset = step*.001
                    cand = integrate(offset)
                    loss = (cand.mean()/tau_ref-1)**2+(np.mean(cand>np.log(2))/covered-1)**2
                    options.append((loss,offset))
                offsets[mode] = min(options)[1]
            alt = integrate(offsets[mode])
            report[seed][mode] = {'offset':offsets[mode],'Cu2':stats(alt,tau)}
            print(seed,mode,offsets[mode],tau_ref,alt.mean(),covered,np.mean(alt>np.log(2)))
    with (HOME/'calibrate.json').open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
