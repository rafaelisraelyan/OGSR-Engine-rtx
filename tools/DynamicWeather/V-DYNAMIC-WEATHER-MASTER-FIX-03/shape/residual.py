"""Локальная трилинейная Mass против одной функции P7. Квадратуры только по высоте."""
import json
import argparse
from pathlib import Path
import numpy as np
from check_form import sha, HOME, OLD, P7, Field, lut, cu, sm, sat, multiplier, profile
from columns import bilinear


COUNT=2048


class Columns:
    def __init__(self,seed):
        self.field=f=Field(lut(seed))
        f.weather(1)
        self.sparse=f.f[0].copy().reshape(192,192)
        f.weather(3)
        self.part=f.f[0].copy().reshape(192,192)
        self.x,self.z=np.random.default_rng(20261215+seed).uniform(-16,16,(2,COUNT))
        self.z+=10

    def inputs(self,x,z):
        u,v=(x+16)*6-.5,(z+6)*6-.5
        ripple=self.field.n2(x*.83+53,z*.83+53)-.5
        return bilinear(self.sparse,u,v),bilinear(self.part,u,v),ripple

    def sigma(self,x,y,z,check=False):
        sparse,part,r=self.inputs(x,z)
        bottom=1.27+.25*r
        ns=self.field.ns
        # Одинаковые шумовые координаты для обоих режимов, чтобы разделить
        # стоимость проверки на CPU. Отчёт ведётся на режим, без этого совмещения.
        xp=x-.14*y
        a,b,c=ns(.091*xp+.34,.067*y+.34,.104*z+.34)
        u,v,w=.103*xp+.055*a,.087*y+.055*b,.112*z+.055*c
        l,m,n=ns(u,v,w)
        f,g,k=ns(2.39*w+.52,2.39*u+.52,2.39*v+.52)
        head=np.maximum(.24*l+.71*m+.11*n+.20*a+.25*g+.102*k,
                        .175*l+.55*m+.45*g+.21*a-.076)
        vigor=np.clip(1.13*l+.71*c+.59*head,-.35,.49)
        i,j,hk=ns(.299*y+.057*n+.029*f+.67,.313*z+.057*l+.029*g+.67,
                   .272*xp+.057*m+.029*k+.67)
        rim=np.maximum(.38*g+.29*j,.38*j+.22*hk-.032)
        rate=np.clip(1+1.23*head+.21*f+.59*j+.21*vigor,.35,1.76)
        results=[]
        for flag,wet in [(1,sparse),(0,part)]:
            cover=wet-.068*(1-flag)
            roof=np.clip(2.57+.82*r+.35*b-.51*flag+.52*vigor+.13*g,bottom+.33,3.8)
            t=sat((y-bottom)/(roof-bottom))
            height=profile(y,bottom,roof,.145,.69-.26*flag)
            value=cover-.548+.047*flag+head+.075*vigor+.095*(.58-t)*n-.295*(1-height)
            value+=(1-sm(.04,.25,value))*(.40*rim+.055*i-.026)
            occupied=sm(-.031,.153,value-(.043+.033*flag))
            reference=multiplier(5.27*height*occupied*rate)
            if check:
                oracle=cu(x,y,z,bottom,cover,r,flag,ns)[0]
                assert np.max(np.abs(reference-oracle))<1e-10
            results.append(np.where((wet>.065)&(y>bottom)&(y<3.86),reference,0.))
        return np.stack(results)

    def quadrature(self,y,weights,ids,half=False):
        # Фиксированный размер порций, память не растёт вместе с объёмом эксперимента.
        x,z=self.x[ids],self.z[ids]
        return self.integrate(x,z,y,weights,half)

    def integrate(self,x,z,y,weights,half):
        total=np.empty((2,len(x)))
        chunk=max(1,32768//len(y))
        for i in range(0,len(x),chunk):
            sigma=self.sigma(x[i:i+chunk],y[:,None],z[i:i+chunk])
            if half:
                sigma=sigma.astype('f2').astype('f8')
            total[:,i:i+chunk]=np.sum(sigma*weights[None,:,None],axis=1)
        return total

    def tri(self,g):
        # Функция собирается из фактической восьмёрки трилинейных узлов.
        # По вертикали интеграл шляпки равен 1/g, а крайние узлы равны нулю.
        n=32*g
        u=np.clip((self.x+16)*g-.5,0,n-1)
        v=np.clip((self.z+6)*g-.5,0,n-1)
        i,j=np.floor(u).astype(int),np.floor(v).astype(int)
        corners=[]
        coeff=[]
        for a,b in np.ndindex(2,2):
            corners.append(np.minimum(i+a,n-1)*n+np.minimum(j+b,n-1))
            coeff.append((u-i if a else 1-(u-i))*(v-j if b else 1-(v-j)))
        indices,index=np.unique(np.stack(corners).ravel(),return_inverse=True)
        x=(indices//n+.5)/g-16
        z=(indices%n+.5)/g-6
        levels=(np.arange(g,int(3.5*g))+.5)/g
        values=self.integrate(x,z,levels,np.full_like(levels,1/g),True)
        four=values[:,index.reshape(4,COUNT)]
        vertical=np.sum(four*np.asarray(coeff)[None,:,:],axis=1)
        return vertical,four,int(len(indices)*len(levels))


def metrics(candidate,oracle):
    a,b=np.exp(-candidate),np.exp(-oracle)
    e=np.abs(a-b)
    touched=(a<.98)|(b<.98)
    return dict(p95=np.quantile(e,.95),p99=np.quantile(e,.99),maximum=e.max(),
                active95=np.quantile(e[touched],.95),activeCount=int(touched.sum()),
                opaqueMiss=int(np.count_nonzero((a>=.98)&(b<.5))),mae=e.mean(),
                cov=float(np.mean(a<.5)),refCov=float(np.mean(b<.5)),tau=candidate.mean(),
                refTau=oracle.mean())


def mid(n):
    return 1+2.5*(np.arange(n)+.5)/n,np.full(n,2.5/n)


def run(seed):
    c=Columns(seed)
    c.sigma(c.x,1.73,c.z,True)
    grid={g:c.tri(g) for g in (6,12,24)}
    base=grid[12][0]
    coarse=np.abs(np.exp(-base)-np.exp(-grid[6][0]))
    corner=grid[12][1]
    change=np.ptp(np.exp(-corner),axis=1)
    significance=sm(.002,.025,np.maximum(corner.max(axis=1),grid[6][1].max(axis=1)))
    weight=sm(.003,.012,np.maximum(coarse,.25*change))*significance
    random=np.random.default_rng(seed+12152)
    # Отбор не видит отложенную квадратуру. Попытка с тем же бюджетом и перестановкой весов.
    blind=np.stack([random.permutation(w) for w in weight])
    direct_ids=np.flatnonzero(np.any((weight>0)|(blind>0),axis=0))
    fine=np.zeros_like(base)
    fine[:,direct_ids]=c.quadrature(*mid(80),direct_ids)
    adaptive=base+weight*(fine-base)
    negative=base+blind*(fine-base)
    # Эталон иной кратности с другим размещением точек. Прямые расчёты до записи Mass.
    y,w=mid(128)
    g=np.stack((y-w/(2*np.sqrt(3)),y+w/(2*np.sqrt(3))),axis=1)
    gl=c.quadrature(g.ravel(),np.repeat(.5*w,2),slice(None))
    oracle=c.quadrature(*mid(480),slice(None))
    result={}
    for i,mode in enumerate(('sparse','partly')):
        n=int(np.count_nonzero(weight[i]))
        agree=metrics(gl[i],oracle[i])
        errors={str(k):metrics(v[0][i],oracle[i]) for k,v in grid.items()}
        errors.update(adaptive=metrics(adaptive[i],oracle[i]),random=metrics(negative[i],oracle[i]))
        result[mode]=dict(spatial=errors,agreement=agree,
                qualified=bool(agree['p95']<=.001 and agree['active95']<=.005),
                basisNodes={str(k):v[2] for k,v in grid.items()},
                selected=n,fraction=n/COUNT,fullWeight=int(np.sum(weight[i]>=1)),directCalls=80*n,
                fullCalls=80*COUNT,referenceCalls=COUNT*(480+256),
                allControlsUnionCalls=80*len(direct_ids))
        print(seed,mode,n,round(agree['active95'],7),
              [(k,round(float(m['p95']),6),round(float(m['active95']),6)) for k,m in errors.items()],flush=True)
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',default='residual.json')
    args=parser.parse_args()
    assert Path(args.output).name==args.output
    report=dict(count=COUNT,sha={f.name:sha(f) for f in (P7,Path(__file__),HOME/'check_form.py',OLD/'shape/columns.py')},
                seeds={str(s):run(s) for s in (71,277,1531)})
    with (HOME/args.output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
