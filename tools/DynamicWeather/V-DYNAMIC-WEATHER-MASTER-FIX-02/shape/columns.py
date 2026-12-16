"""Контроль плотности до refine. Расчёт с нуля на CPU, без текстур GPU и камер."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import numpy as np

HOME = Path(__file__).resolve().parent
CREST = HOME.parents[1] / "V-DYNAMIC-WEATHER-MASTER-FIX-01/src/Crest.hlsl"
SHA = "bddd92c5d7047619952292a002b848dbbf4e09d162d6f90fa6c75f37ced9b144"
G = 6
N = 32 * G
F = np.float64


def sat(x):
    return np.clip(x, 0., 1.)


def sm(a, b, x):
    t = sat((x-a)/(b-a))
    return t*t*(3-2*t)


def profile(y, bottom, top, start, end):
    return sm(bottom, bottom+start, y)*(1-sm(top-end, top, y))


def hash32(v):
    v = np.asarray(v).astype(np.uint32)
    v ^= v >> 16
    v *= 0x7feb352d
    v ^= v >> 15
    v *= 0x846ca68b
    return v ^ (v >> 16)


def lut(seed):
    x, y, z = np.indices((64,)*3).reshape(3, -1)
    sample = hash32(x+64*(y+64*z)+4567*seed) >> 8
    p = (np.array((x,y,z))+.5)/64

    def jitter(cell, n, salt):
        i, j, k = cell % n
        h = hash32(i+37*j+1369*k+4567*seed+salt)
        return (np.array([h,h >> 10,h >> 20]) & 1023)/1024-.5

    def cells(n, salt):
        p0 = (p*n).astype(int)
        frac = p*n-p0
        d = 2.
        for i in np.ndindex(3,3,3):
            step = np.asarray(i)[:, None]-1
            v = step+.5+.82*jitter(p0+step,n,salt)-frac
            d = np.minimum(d, np.sum(v*v,axis=0))
        return sat(1.09-1.18*np.sqrt(d))

    p0 = (p*8).astype(int)
    frac = p*8-p0
    t = frac**3*(10+frac*(6*frac-15))
    v = 0.
    for i in np.ndindex(2,2,2):
        s = np.asarray(i)[:,None]
        r = jitter(p0+s,8,325621)
        weight = np.prod(np.where(s,t,1-t),axis=0)
        v += weight*np.sum((frac-s)*r,axis=0)/np.sqrt(np.maximum(.001,np.sum(r*r,axis=0)))
    raw = np.array((sample/(2**24),sat(.5+1.12*v),cells(8,7187),cells(14,92137)))
    return (np.rint(raw*255)/255).reshape(4,64,64,64)


def lin(a,b,t):
    return a+(b-a)*t


def bilinear(data, x, z, wrap=False):
    if not wrap:
        x = np.clip(x,0,N-1)
        z = np.clip(z,0,N-1)
    i = np.floor(x).astype(int)
    j = np.floor(z).astype(int)
    u, v = x-i, z-j
    i0, i1 = (i%64,(i+1)%64) if wrap else (i,np.minimum(i+1,N-1))
    j0, j1 = (j%64,(j+1)%64) if wrap else (j,np.minimum(j+1,N-1))
    return lin(lin(data[i0,j0], data[i1,j0],u),
               lin(data[i0,j1], data[i1,j1],u),v)


class Field:
    def __init__(self,table):
        self.tri = np.ascontiguousarray(table[1:].transpose(1,2,3,0))-.5
        self.flat = table[0,:,:,18]
        i, j = np.indices((N,N)).reshape(2,-1)
        self.x, self.z = x, z = (i+.5)/G-16, (j+.5)/G-6
        self.fade = sm(.1,2.1,np.minimum(16-np.abs(x),16-np.abs(z-10)))
        self.lo = .55*self.n2(x*.38,z*.38)+.31*self.n2(x*.96+15.2,z*.96+15.2)+.14*self.n2(x*2.7+6,z*2.7+6)
        self.ripple = self.n2(x*.83+53,z*.83+53)-.5

    def n2(self,x,z):
        return bilinear(self.flat,x,z,True)

    def ns(self,x,y,z):
        # Центры текселей, адресация wrap и линейные веса в double.
        x,y,z = np.broadcast_arrays(x*64-.5,y*64-.5,z*64-.5)
        i,j,k = (np.floor(r).astype(int) for r in (x,y,z))
        u,v,w = (r[...,None] for r in (x-i,y-j,z-k))
        i0,j0,k0 = i&63,j&63,k&63
        i1,j1,k1 = (i+1)&63,(j+1)&63,(k+1)&63
        a = self.tri
        lo = lin(lin(a[i0,j0,k0],a[i1,j0,k0],u),lin(a[i0,j1,k0],a[i1,j1,k0],u),v)
        hi = lin(lin(a[i0,j0,k1],a[i1,j0,k1],u),lin(a[i0,j1,k1],a[i1,j1,k1],u),v)
        return np.moveaxis(lin(lo,hi,w),-1,0)

    def weather(self,mode):
        x,z,lo,n = self.x,self.z,self.lo,self.n2
        self.mode = mode
        self.right = sm(-1,4,x) if mode==14 else np.zeros_like(x)
        if mode in (1,3):
            zero = np.zeros_like(x)
            channels = [lo-.235*(mode==1),zero,zero,zero]
        elif mode==14:
            dx,dz = n(x*.52+7,z*.52+7)-.5,n(x*.64+21,z*.64+21)-.5
            first = ((x+1.35*dx+5.4)/3.75)**2+((z+1.35*dz-10.5)/2.85)**2
            second = ((x-1.42*dx-6.6)/4)**2+((z-1.42*dz-15.2)/3.8)**2
            core = np.exp(-np.minimum(first,second))
            mid = .56*n(x*.5,z*.5)+.23*n(x*1.6,z*1.6)+.21*(.5+.5*np.sin(x*3.1+z*1.3+3*n(x*.48,z*.48)))
            tower = sat(core*(.43+.81*n(x*.91,z*.91)+.72*lo))
            rain = sm(.28,.65,core+.14*(lo-.5))*(.38+.62*n(x*2.35,z*2.35))*.94
            channels = [np.maximum(lo-.125,sm(.07,.6,core)*.98),mid*sat(core*3),rain,tower]
        else:
            raise ValueError(mode)
        self.f = (self.fade*np.asarray(channels)).astype('f2').astype(F)
        self.bottom = 1.27-.38*sat(self.f[3]*2)+.25*self.ripple
        if mode==14:
            self.bottom += .54*self.ripple+.35*(n(x*1.72+28,z*1.72+28)-.5)+.19*self.right

    def low(self,y):
        s = (self.f[0]>.065)&(y>self.bottom)&(y<3.86)
        x,z,ns = self.x[s]-.14*y,self.z[s],self.ns
        sparse, storm = self.mode==1,self.mode==14
        b0,b1,b2 = ns(.091*x+.34,.067*y+.34,.104*z+.34)
        u,v,w = .103*x+.055*b0,.087*y+.055*b1,.112*z+.055*b2
        l0,l1,l2 = ns(u,v,w)
        f0,f1,f2 = ns(w*2.39+.52,u*2.39+.52,v*2.39+.52)
        top = 2.57+.82*self.ripple[s]+.35*b1+.51*storm-.51*sparse
        h = profile(y,self.bottom[s],top,.18,.83-.29*sparse)
        cover = self.f[0,s]-storm*(.19+.07*sm(.21,.82,self.f[3,s]))-.068*(self.mode==3)
        if storm:
            form = .50*l0+.48*l1+.21*l2+.28*b0+.26*f1+.16*f2
            fill = cover-.523+form-.37*(1-h)
            sigma = sat(5.6*fill)*h*3.28*np.clip(1+.85*form+.61*f0,.35,1.64)
            return s,sigma,sigma
        head = np.maximum(.24*l0+.71*l1+.11*l2+.20*b0+.25*f1+.102*f2,
                          .175*l0+.55*l1+.45*f1+.21*b0-.076)
        base = cover-.548+.047*sparse+head
        ref = 5.27*h*sm(-.025,.128,base-.295*(1-h))*np.clip(1+1.52*head+.29*f0,.35,1.76)
        vigor = np.clip(1.13*l0+.71*b2+.59*head,-.35,.49)
        roof = np.clip(top+.52*vigor+.13*f1,self.bottom[s]+.33,3.8)
        t = sat((y-self.bottom[s])/(roof-self.bottom[s]))
        h = profile(y,self.bottom[s],roof,.145,.69-.26*sparse)
        a,b,c = ns(y*.299+.057*l2+.029*f0+.67,
                   z*.313+.057*l0+.029*f1+.67,x*.272+.057*l1+.029*f2+.67)
        rim = np.maximum(.38*f1+.29*b,.38*b+.22*c-.032)
        cut = base+.075*vigor+.095*(.58-t)*l2-.295*(1-h)
        cut += (1-sm(.04,.25,cut))*(.40*rim+.055*a-.026)
        rate = np.clip(1+1.23*head+.21*f0+.59*b+.21*vigor,.35,1.76)
        return s,ref,5.27*h*sm(-.031,.153,cut)*rate

    def middle(self,y):
        s = self.f[1]>0
        x,z = self.x[s],self.z[s]
        a,b,c = self.ns(x*.113+.29,y*.24+.29,z*.179+.29)
        _,f,g = self.ns(x*.22+.046*c,y*.27+.046*a,z*.34+.046*b)
        h = profile(y,3.54+.43*a,4.59+.54*a,.35,.55)
        return s,1.71*h*sat(6*(self.f[1,s]+.29*a+.38*f+.19*g-.51-.23*(1-h)))

    def cb(self,y):
        r,ns = self.right,self.ns
        d = sm(4.72,6.92,y)
        sx = self.x-lin(.076,.244,r)*(y-1)-lin(.36,1.87,r)*d
        sz = self.z-lin(.043,-.06,r)*(y-1)-lin(.03,.42,r)*d
        tower = bilinear(self.f[3].reshape(N,N),(sx+16)*G-.5,(sz+6)*G-.5)
        s = (tower>.04)&(self.bottom<y)
        x,z,r,tower = sx[s],sz[s],r[s],tower[s]
        a,b,c = ns(.058*x+.13,.021*y+.13,.069*z+.13)
        u,v,w = ns(.073*x+.039*b+.62,.028*y+.039*c+.62,.082*z+.039*a+.62)
        i,j,k = x+.42*c+.23*v,y+.42*a+.23*w,z+.42*b+.23*u
        a1,b1,c1 = ns(.131*i+.87,.114*j+.87,.137*k+.87)
        a2,b2,c2 = ns(.257*k+.027*b1+.37,.294*i+.027*c1+.37,.259*j+.027*a1+.37)
        rise = .66*a+.37*b+.53*v+.21*u
        life = sm(.06,.91,tower+.31*rise)
        cap = np.clip(4.39+2.21*life+3.06*rise+.66*w-.72*r,2.88,7.83)
        h = profile(y,self.bottom[s],cap,.24,1.09)
        age = sm(1.32,5.86,y)
        stem = .54*life-.268+.54*rise+.16*w-.088*age
        bud = .703*b1+.1*c1+.081*a1
        bumps = .33*b2+.13*c2+.065*a2
        potential = np.maximum(stem+bud+bumps,stem+.37*bud+.88*b2-.084)-.4*(1-h)
        spine = sm(.40,.96,tower+.35*rise)*(1-sm(2.73,5.43,y))
        column = np.maximum(sm(-.017,.093,potential),spine*sat(.72+.56*rise+.37*bud))
        ice,iy,iz = ns(.037*x+.24,.234*y+.24,.112*z+.24)
        anvil = profile(y,4.53+.67*iy,6.46+.47*a+.56*ice,1.21,.55)
        veil = anvil*r*sat(3.7*(tower-.28+.51*a+.32*ice+.24*iz))
        heads = sm(.011,.201,np.maximum(bud+bumps,.88*b2-.084))
        body = (4.65+2.15*age)*h*column*(1+heads*(.34+.42*age))
        return s,sm(.04,.31,tower)*(body+1.18*veil)*np.clip(.94+1.48*bud+1.03*bumps+.44*rise,.31,1.71)

    def rain(self,y):
        s = (self.f[2]>0)&(y<self.bottom+.32)
        x,z,r,n,b = self.x[s],self.z[s],self.ripple[s],self.n2,self.bottom[s]
        m = self.f[2,s]
        shift = .368*(y-b)*(.44+1.12*n(x*.31+17,z*.31+17))
        fx,fz = x+shift+.17*r,z+.27*shift+.18*r
        a,c,d = self.ns(.18*fx+.73,y*.051+.73,.22*fz+.73)
        filament = n(3.57*fx+.81*a+18,2.1*fz+.81*c+18)-.5
        base = m*(1-sm(b,b+.32,y))
        old = (.29+.74*sm(.22,.91,m+.65*c+.58*a))*np.clip(1+1.72*a+.92*d+1.07*filament,.09,2.25)
        dx,dy,dz = self.ns(x*.094+.466,y*.039+.466,z*.106+.466)
        down = .24+.67*sat((b-y)/np.maximum(.18,b))
        wx,wz = fx+down*dx+.15*c,fz+down*dy+.15*d
        l,j,_ = self.ns((.87*wx+.49*wz)*.263+.028*dy+.693,
                        y*.047+.028*dz+.693,(.87*wz-.49*wx)*.135+.028*dx+.693)
        gap = .59*dy+.42*l+.38*a+.21*j
        patch = .17+1.08*sm(-.23,.14,gap+.22*(m-.42))
        new = patch*np.clip(.96+.87*a+.41*d+.90*j+.34*dx,.09,2.1)
        return s,base*old,base*new

    def sample(self,mode):
        self.weather(mode)
        old,new,water,veil = np.zeros((4,G*8,N*N))
        for i in range(G*8):
            y = (i+.5)/G
            if y<3.86:
                s,old_part,new_part = self.low(y)
                old[i,s] = old_part
                new[i,s] = new_part
            if mode==14:
                if 2.65<y<5.12:
                    s,p = self.middle(y)
                    old[i,s] += p
                if y<7.86:
                    s,p = self.cb(y)
                    old[i,s] += p
                if y<2.5:
                    s,w,r = self.rain(y)
                    water[i,s],veil[i,s] = w,r
        return old, (old if mode==14 else new), water, veil


def ci(field):
    a = (np.arange(512)+.5)/16-16
    x,z = np.meshgrid(a,a,indexing='ij')
    ns = field.ns
    u,v,w = ns(x*.016,z*.016,.34)
    i,j,k = ns(.048*x+.056*u,.048*z+.056*v,.1+.056*w)
    sx,sz = x+2.42*v+.41*j,z+2.1*u+.41*i+.14*k
    f,g,_ = ns(.036*sx,.074*sz,.35)
    p,q,_ = ns(.067*sx+.15*f,.174*sz+.15*f,.69)
    b,c,_ = ns(.095*sx+.085*p,.58*sz+.085*q,.89)
    r,s,_ = ns(.125*x+.05*i,.21*z+.05*k,.73)
    u1,v1,_ = ns(.044*(sx+.33*f+.18*q),.69*(sz+.12*i+.081*g+.045*q),.546)
    along = .54*u+.36*i+.09*k+.18*f+.19*p
    material = sm(-.118,.27,along+.09*g)
    thread = sm(-.15,.27,u1+.56*v1+.24*p)
    wisps = material*(.022+.033*thread+.021*v1)
    result = {}
    for footprint in (.01,.1,.25):
        fine = 1-sm(.03,.29,footprint)
        base = 1-sm(.24,1.3,footprint)
        wt = .54*u+.4*i+.17*k+base*(.14*g+.29*f+.27*p+.14*s)+fine*(.16*q+.17*c+.11*b+.11*r)
        old = .082*sm(-.13,.54,wt)*sat(.64+.47*p+fine*(.38*c+.45*r))
        value = lin(old,.51*old+.49*wisps,1-sm(.025,.205,footprint))
        if footprint>.205:
            assert np.array_equal(old,value)
        for variant,tau in [('R18',old),('Ci',value)]:
            assert np.isfinite(tau).all() and np.min(tau)>=0
            dx,dz = (np.mean(np.abs(np.diff(tau,axis=n))) for n in (0,1))
            result[f'{variant}/{footprint}'] = dict(tauMean=tau.mean(),tau95=np.quantile(tau,.95),
                tauMax=tau.max(),over01=np.mean(tau>.01),along=dx,cross=dz,crossAlong=dz/dx)
    return result


def shape(tau,ref,threshold):
    mask = tau>-math.log(threshold)
    other = ref>-math.log(threshold)
    pad = np.pad(mask.reshape(N,N),1)
    boundary = sum(np.count_nonzero(np.diff(pad,axis=ax)) for ax in (0,1))
    count = 0
    largest = 0
    stride = N+2
    pixels = set(np.flatnonzero(pad).tolist())
    while pixels:
        todo = [pixels.pop()]
        count += 1
        size = 0
        while todo:
            i = todo.pop()
            size += 1
            for j in (i-stride,i+stride,i-1,i+1):
                if j in pixels:
                    pixels.remove(j)
                    todo.append(j)
        largest = max(size,largest)
    union = np.count_nonzero(mask|other)
    return dict(area=mask.mean(),iou=np.count_nonzero(mask&other)/max(1,union),perimeterKm=boundary/G,
                components=count,maxAreaKm2=largest/(G*G))


def stats(tau,ref):
    return dict(tauMean=tau.mean(),tau95=np.quantile(tau,.95),tau99=np.quantile(tau,.99),
                meanT=np.mean(np.exp(-tau)),support=np.mean(tau>0),
                masks={str(t):shape(tau,ref,t) for t in (.98,.5,.02)})


def multiplier(x):
    return x*(.52+2.64*sm(.22,2.7,x))


def compare(field,mode):
    old,new,rain,changed = field.sample(mode)
    assert np.isfinite(old).all() and np.isfinite(new).all()
    assert old.min()>=0 and new.min()>=0
    assert np.all(rain>=0) and np.all(changed>=0)
    tau = old.sum(axis=0)/G
    result = multiplier(old)
    assert np.array_equal(old>0,result>0)
    r18 = result.sum(axis=0)/G
    match = r18.mean()/tau.mean()
    report = dict(equalFactor=match,sigmaMax=old.max(),sigmaP95=np.quantile(old[old>0],.95),
                  nonzero=int(np.count_nonzero(old)),thinned=int(np.count_nonzero((old>0)&(old>result))),
                  massHalfError=np.max(np.abs(result.astype('f2').astype(F).sum(axis=0)/G-r18)))
    maps = dict(unity=tau,floor=.52*tau,ceiling=3.16*tau,equal=match*tau,R18=r18)
    if mode!=14:
        maps['Cu'] = multiplier(new).sum(axis=0)/G
    else:
        wr = rain.sum(axis=0)*1.12/G
        wc = changed.sum(axis=0)*1.12/G
        assert np.array_equal(changed>0,rain>0) and np.array_equal(old,new)
        report['rain'] = {'R18':stats(wr,wr),'veil':stats(wc,wr)}
        maps['unity_wet'] = tau+wr
        maps['R18_wet'] = r18+wr
        maps['veil_wet'] = r18+wc
    report['cases'] = {name:stats(value,r18) for name,value in maps.items()}
    return report


def evaluate(seed):
    field = Field(lut(seed))
    assert np.isclose(field.flat[0,0],field.n2(0,0)) and field.n2(0,0)==field.n2(64,64)
    result = {str(k):compare(field,k) for k in (1,3,14)}
    result['ci'] = ci(field)
    return result


if __name__=='__main__':
    cli = argparse.ArgumentParser()
    cli.add_argument('--output',default='columns.json')
    cli.add_argument('--seeds',type=int,nargs='+',default=[71,277])
    args = cli.parse_args()
    sha = hashlib.sha256(CREST.read_bytes()).hexdigest()
    if sha!=SHA:
        raise ValueError('Неверный исходный файл Crest')
    if Path(args.output).name != args.output:
        raise ValueError('Имя результата должно быть локальным')
    p = HOME / args.output
    if p.exists():
        raise FileExistsError(p)
    x = np.linspace(0,30,30001)
    assert np.all(np.diff(multiplier(x))>0)
    report = dict(crest=sha,script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  detail=hashlib.sha256((HOME/'detail.py').read_bytes()).hexdigest(),grid=G,number=N*N,
                  seeds={str(seed):evaluate(seed) for seed in args.seeds})
    for seed,values in report['seeds'].items():
        for mode,item in values.items():
            if mode=='ci':
                print(seed,mode,[(k,round(v['tauMean'],5),round(v['crossAlong'],3)) for k,v in item.items()])
            else:
                print(seed,mode,[(k,round(v['tauMean'],4),round(v['masks']['0.5']['area'],4)) for k,v in item['cases'].items()])
    with p.open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)

