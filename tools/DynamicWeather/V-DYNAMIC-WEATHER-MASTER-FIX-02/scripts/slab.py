"""Внешний для HLSL контроль сохранения потока. Нормальный вход, чёрные границы."""
from analyze import *
def reference(tau,N,M,albedo=.98):
    # Углы от падающего луча, средняя по азимуту фаза HG через многочлены Лежандра.
    u,w=np.polynomial.legendre.leggauss(M)
    w*=.5
    k=np.arange(2*M)
    P=np.polynomial.legendre.legvander(u,2*M-1)
    g=(2*k+1)*(.83*.76**k+.17*(-.27)**k)
    direct=P@g
    scatter=(P*g)@P.T
    assert min(scatter.min(),direct.min())>0
    scatter/=w@scatter
    direct/=w@direct
    h=tau/N
    beam=np.exp(-np.arange(N)*h)*(-np.expm1(-h))/h
    attenuation=np.exp(-h/abs(u))
    mean=-np.expm1(-h/abs(u))*abs(u)/h
    reverse=u<0
    field=np.zeros((N,M))
    # Для каждого угла распространяем средний источник до соседней грани.
    # Оператор доводим до фиксированной точки, независимо от формулы Air5.
    powers=attenuation**np.arange(N+1)[:,None]
    kernels=np.fft.rfft(np.vstack([np.zeros((1,M)),powers[:-1]*(1-attenuation)]),2*N+2,axis=0)
    for it in range(1600):
        source=albedo*(beam[:,None]*direct+(field*w)@scatter.T)
        oriented=source.copy()
        oriented[:,reverse]=source[::-1,reverse]
        incoming=np.fft.irfft(np.fft.rfft(oriented,2*N+2,axis=0)*kernels,axis=0)[:N+1]
        entry=incoming[:-1].copy()
        entry[:,reverse]=incoming[-2::-1,reverse]
        updated=entry*mean+(1-mean)*source
        delta=np.max(abs(updated-field))
        field=updated
        if delta<1e-10:break
    assert delta<1e-10
    flux=incoming[-1]*abs(u)*w
    up=flux[reverse].sum();down=flux[~reverse].sum()+np.exp(-tau)
    loss=(1-albedo)*h*np.sum(beam+field@w)
    assert abs(up+down+loss-1)<1e-7
    return dict(R=up,T=down,absorbed=loss,error=abs(up+down+loss-1),iterations=it+1)
def model(tau):
    # Интегрируем угловой источник без неба по вертикали. Углы от направления Солнца.
    u,w=np.polynomial.legendre.leggauss(80)
    z,q=np.polynomial.legendre.leggauss(256)
    x=(.5*(1+z)*tau)[:,None];q=q*.5*tau
    tr=np.exp(-x);blocked=1-tr
    phase=lambda g:(1-g*g)/(1+g*g-2*g*u)**1.5
    first=tr*.84*(.83*phase(.76)+.17*phase(-.27))
    second=blocked*np.exp(-x*.5)*1.1*(.45+.55*phase(.38))
    tail=.35*blocked**2*(1/(1+x/7)+np.exp(-x*.125))
    bounce=1.15*(1-u)*blocked*(.26+.74*np.exp(-.54*x))/(1+.31*x)
    distance=np.where(u<0,x,tau-x)
    outgoing=q@((first+second+tail+bounce)*np.exp(-distance/abs(u)))*w*.5
    return outgoing[u<0].sum(),outgoing[u>0].sum()+np.exp(-tau)
if __name__=='__main__':
    rows=[]
    for tau in [.15,1,4,12,20]:
        a=reference(tau,128,20);b=reference(tau,256,32)
        r,t=model(tau)
        rows.append(dict(tau=tau,**b,refChange=max(abs(a[k]-b[k]) for k in ['R','T','absorbed']),airR=r,airT=t,airFlux=r+t))
        print(tau,b['R'],b['T'],rows[-1]['refChange'],r+t)
    write('slab.csv',rows)

