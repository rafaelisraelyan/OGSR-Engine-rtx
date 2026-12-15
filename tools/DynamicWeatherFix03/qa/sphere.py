"""Оптическая сфера. Выходной поток через интеграл по проекции и обратным хордам."""
from metric import *
from slab_qa import read_table,coeff,source
import sys


def rule(n):
    v,w=np.polynomial.legendre.leggauss(n)
    return (v+1)*.5,w*.5


def sphere(D,n,data):
    # Наблюдатель с направлением μ. По осевой симметрии все его азимуты равны.
    # Координаты в диске проекции характеризуются полухордой q и углом alpha.
    u,dmu=rule(n)
    q,dq=rule(n)
    f,df=rule(n+4)
    q=q[:,None]
    radial=np.sqrt(1-q*q)
    h=2*q*f
    axial=q-h
    free=h*(2*q-h)
    extinction=np.exp(-D*q*f)
    radialWeight=2*q*dq[:,None]
    w=radialWeight*D*q*df*extinction
    direct=2*np.dot(q.ravel()*np.exp(-D*q.ravel()),dq)
    analytic=2*(-np.expm1(-D)-D*np.exp(-D))/D**2
    req(abs(direct-analytic)<1e-8,'Прямой луч')
    # Узлы Чебышёва для среднего по углу в диске проекции.
    m=n+4
    xproj=radial*np.cos(np.pi*(np.arange(m)+.5)/m)
    wt=np.broadcast_to(w[...,None]/m,(*w.shape,m)).ravel()
    out={k:[0.,direct] for k in ('near','far','first')}
    for side,sign in enumerate([-1.,1.]):
        for mu,du in zip(sign*u,dmu*.5):
            z=mu*axial[...,None]+np.sqrt(1-mu**2)*xproj[:,None,:]
            vertical=np.sqrt(np.maximum(0,z*z+free[...,None]))
            x=((vertical+z)*(.5*D)).ravel()
            B=(vertical*D).ravel()
            c=coeff(data,x,B,1.)
            primary=.98*source('blend',mu)*np.exp(-x)
            a=.5776
            broad=c[:,:4]@np.array([1.,mu,1.5*mu*mu-.5,(1-a*a)/(1+a*a-2*a*mu)**1.5])
            p3=mu*(2.5*mu*mu-1.5)
            near=broad+c[:,4]*p3
            for key,signal in [('first',primary),('near',primary+np.maximum(0,near)),('far',primary+np.maximum(0,broad))]:
                out[key][side]+=du*np.dot(wt,signal)
    result={k:dict(R=values[0],T=values[1],A=1-sum(values)) for k,values in out.items()}
    result.update(direct=direct,single=sum(out['first'])-direct)
    return result


if __name__=='__main__':
    data=read_table()
    path=BASE/'light/geo/sphere.json'
    A=json.loads(path.read_text(encoding="utf-8"))
    report={'source':sha(path),'tests':[]}
    for ref in A['tests']:
        D=ref['D']
        low=sphere(D,14,data)
        result=sphere(D,24,data)
        check=ref['fine']
        compare=lambda a:max(abs(a[k][z]-result[k][z]) for k in ('near','far') for z in ('R','T','A'))
        delta=compare(low)
        diff=compare(check)
        single=abs(result['single']-check['single'])
        mc=ref['photons']
        req(abs(mc['R']+mc['T']+mc['A']-1)<1e-11 and abs(sum(mc['ring'])+mc['direct']+mc['A']-1)<1e-11,'Баланс A')
        req(abs(result['direct']-mc['direct'])<A['bound'] and abs(result['single']-mc['single'])<A['bound'],'Аналоговые фотоны')
        req(delta<.003 and diff<.001 and single<.001,'Согласование направлений')
        req(result['near']['A']<-.2 and result['far']['A']<-.2,'Оптическая сфера')
        row=dict(D=D,coarse=low,fine=result,change=delta,A_vs_D=diff,firstDiff=single)
        print(D,result,delta,diff,single)
        report['tests'].append(row)
    if '--preview' not in sys.argv:
        serialize(report,QA/'sphere.json','--save' in sys.argv)
