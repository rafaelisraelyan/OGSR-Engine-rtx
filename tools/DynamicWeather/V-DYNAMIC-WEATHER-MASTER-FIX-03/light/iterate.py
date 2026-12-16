"""Второй путь. Разложение по присоединённым полиномам и итерация источника через БПФ."""
import numpy as np


def associated(u,m,last):
    # Норма интеграла квадрата по dμ/2 равна единице.
    col=np.ones_like(u)
    for k in range(1,m+1):
        col=-np.sqrt((2*k+1)/(2*k)*(1-u*u))*col
    polys=[col,np.sqrt(2*m+3)*u*col]
    for k in range(m+2,last+1):
        a=np.sqrt((4*k*k-1)/(k*k-m*m))
        b=np.sqrt((2*k+1)*((k-1)**2-m*m)/((2*k-3)*(k*k-m*m)))
        polys.append(a*u*polys[-1]-b*polys[-2])
    return np.stack(polys,axis=-1)


def iterate(B,m0,p='mix',omega=.98,rho=0.,n=16,count=17,N=256,eps=1e-10):
    t,z=np.polynomial.legendre.leggauss(n)
    u=np.r_[-(1+t)*.5,(1+t)*.5]
    q=np.tile(z*.25,2)
    d=np.arange(4*n+1)
    if p=='mix':
        g=.83*.76**d+.17*(-.27)**d
    elif p=='iso':
        g=0.**d
    else:
        g=.45**d
    dx=B/N
    beam=np.exp(-np.arange(N)*dx/m0)*(-np.expm1(-dx/m0))*m0/dx
    att=np.exp(-dx/abs(u))
    mean=-np.expm1(-dx/abs(u))*abs(u)/dx
    powers=att[:,None]**np.arange(N+1)
    impulse=np.zeros_like(powers)
    impulse[:,1:]=powers[:,:-1]*(1-att[:,None])
    # Нулевое дополнение даёт линейную свёртку по координате ячейки.
    kernel=np.fft.rfft(impulse,2*N,axis=1)
    modes=[]
    iterations=[]
    for m in range(count):
        A=associated(np.r_[u,m0],m,4*n)
        coeff=A[:-1]@(g[m:,None]*A.T)
        if m==0:
            norm=q@coeff
        coeff/=norm
        K=omega*coeff[:,:-1]*q
        first=omega*coeff[:,-1,None]*beam
        field=np.zeros((2*n,N))
        for it in range(3000):
            S=first+K@field
            prop=S.copy()
            prop[:n]=S[:n,::-1]
            I=np.fft.irfft(np.fft.rfft(prop,2*N,axis=1)*kernel,2*N,axis=1)[:,:N+1]
            if m==0 and rho:
                fog=(q[n:]*u[n:])@I[n:,-1]
                I[:n]+=4*rho*(m0*np.exp(-B/m0)+fog)*powers[:n]
            entry=I[:,:-1].copy()
            entry[:n]=entry[:n,::-1]
            J=mean[:,None]*entry+(1-mean[:,None])*S
            error=np.max(abs(J-field))
            field=J
            if error<eps:
                break
        if error>=eps:
            raise RuntimeError('Итерация не сошлась')
        iterations.append(it+1)
        modes.append(I[:,-1])
        if m==0:
            R=(q[:n]*(-u[:n]))@I[:n,-1]/m0
            T=(1-rho)*(np.exp(-B/m0)+(q[n:]*u[n:])@I[n:,-1]/m0)
            loss=(1-omega)*dx*(beam.sum()+q@field.sum(axis=1))/m0
            flux=np.array([R,T,loss])
            assert abs(flux.sum()-1)<1e-6
    return np.stack(modes,axis=-1),flux,iterations
