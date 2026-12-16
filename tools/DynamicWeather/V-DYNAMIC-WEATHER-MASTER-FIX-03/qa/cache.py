"""Вторая геометрическая гипотеза. Интегрирование кэша столкновений по выходным лучам."""
from sphere import *
from math import factorial
from numpy.polynomial import Legendre

ORDERS=[(l,m) for l in range(5) for m in range(l+1)]
NORM=np.array([(-1)**m*np.sqrt((2*l+1)*factorial(l-m)/factorial(l+m)) for l,m in ORDERS])


def integrate(D,cells,n):
    # Равномерная сетка выходных угловых секторов, углы проекции по Чебышёву.
    u,du=rule(n//4)
    q,dq=rule(n)
    f,df=rule(n+8)
    q=q[:,None]
    radial=np.sqrt(1-q*q)
    h=2*q*f
    axial=q-h
    free=h*(2*q-h)
    extinction=np.exp(-D*q*f)
    m=n
    coeff=2*D*q*q*dq[:,None]*df/m
    angle=np.pi*(np.arange(m)+.5)/m
    X=radial*np.cos(angle)
    Y=radial*np.sin(angle)
    p=np.asarray([(2*(s+u)/10-1) for s in range(10)]).ravel()
    associated=np.asarray([Legendre.basis(l).deriv(j)(p)*(1-p*p)**(.5*j) for l,j in ORDERS]).T*NORM
    packet=np.zeros((2,10))
    integral=np.zeros(2)
    for i,mu in enumerate(p):
        a=np.sqrt(1-mu**2)
        z=mu*axial[...,None]+a*X[:,None,:]
        x=a*axial[...,None]-mu*X[:,None,:]
        r=np.sqrt(x*x+Y[:,None,:]**2)
        cos=x/r
        vertical=np.sqrt(np.maximum(0,z*z+free[...,None]))
        qIndex=(vertical*20).astype(int).clip(0,19)
        fIndex=((z/vertical+1)*14).astype(int).clip(0,27)
        # Отдельный базис по степеням μ и азимутальным полиномам Чебышёва.
        byAzimuth=np.zeros((2,20,28,5))
        for j,(_,order) in enumerate(ORDERS):
            v=associated[i,j]*cells[:,:,j]
            byAzimuth[0,:,:,order]+=v
            if j<3:
                byAzimuth[1,:,:,order]+=v
        t=np.zeros((2,*r.shape))
        cur,prev=1.,cos
        for k in range(5):
            if k:
                cur,prev=prev,2*cos*prev-cur
            t+=cur*byAzimuth[:,qIndex,fIndex,k]
        t=np.maximum(t,0)
        first=.98*source('blend',mu)*np.exp(-.5*D*(vertical+z))
        w=du[i%len(du)]*.1*coeff
        integral+=(t*w[...,None]).sum(axis=(1,2,3))
        packet[:,i//len(du)]+=((first+t)*(w*extinction)[...,None]).sum(axis=(1,2,3))
    beam=2*(-np.expm1(-D)-D*np.exp(-D))/D**2
    out={}
    for i,path in enumerate(('near','far')):
        R=packet[i,:5].sum()
        T=beam+packet[i,5:].sum()
        out[path]=dict(R=R,T=T,A=1-R-T,Avol=.02*(1-beam+integral[i]/.98),ring=packet[i].tolist())
    return out


if __name__=='__main__':
    path=BASE/'light/geo/sphere-lut.bin'
    witness=BASE/'light/geo/cache.json'
    A=json.loads(witness.read_text())
    data=np.fromfile(path,dtype='<f2').astype(float).reshape(3,20,28,15)
    req(np.isfinite(data).all() and np.array_equal(A['LM'],ORDERS),'Маршрут SH')
    result={'hash':sha(path),'witness':sha(witness),'results':[]}
    for ref in A['tests']:
        D=ref['D']
        req(D in (8,12),'Тестовый диаметр')
        i=(D-8)//4
        field=.5*(data[i]+data[i+1])
        low=integrate(D,field,16)
        high=integrate(D,field,24)
        row={'D':D}
        for key in ('near','far'):
            trial=high[key]
            error=lambda v:max(abs(trial[k]-v[k]) for k in ('R','T','A','Avol'))
            photon=ref['ref']
            refDistance=error(dict(photon,Avol=photon['A']))
            radius=np.sqrt(10)*A['band']
            angular=np.linalg.norm(np.array(trial['ring'])-photon['ring'])
            den=np.linalg.norm(photon['ring'])
            bound=(angular+radius)/(den-radius)
            summary=dict(values=trial,coarse=error(low[key]),DvsA=error(ref['fine'][key]),
                         maxError=refDistance,L2=angular/den,angleBound=bound,fluxBound=refDistance+A['band'])
            print(D,key,[(k,float(v)) for k,v in summary.items() if k!='values'])
            row[key]=summary
        result['results'].append(row)
    if '--preview' not in sys.argv:
        serialize(result,QA/'cache.json','--save' in sys.argv)
