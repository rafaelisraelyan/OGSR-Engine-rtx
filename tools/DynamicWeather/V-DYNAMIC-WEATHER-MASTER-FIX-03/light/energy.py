"""Объёмное поглощение и простые альтернативы слоевой таблице."""
import csv
import numpy as np
from modes import angles,gauss,hg
from table import basis,lookup,load_table,make,HERE
from series import cases,N,PHI
from evaluate import err


def volume(data,B,m0,omega,order):
    if not omega:
        return np.full(2,-np.expm1(-B/m0))
    u,q=gauss(N)
    angle=basis(m0,u[:,None],angles(u,m0,PHI))
    # Кусочно гладкое поле. Независимый интеграл по объёму для обоих вариантов,
    # включая фактическую отсечку отрицательных локальных источников в HLSL.
    z,w=np.polynomial.legendre.leggauss(order)
    x=(1+z)*.5*B
    coeff=lookup(data,x,B-x,m0)
    out=[]
    for bands in (8,4):
        S=np.maximum(0,(coeff[:,:bands]@angle[:,:,:bands].reshape(-1,bands).T))
        avg=S.reshape(order,len(u),PHI).mean(axis=-1)@q
        loss=(1-omega)*(-np.expm1(-B/m0)+.5*B*(avg@w)/(m0*omega))
        out.append(loss)
    return np.array(out)


def diffusion(B,m0,omega=.98):
    # Замыкание P1. J=средняя интенсивность, F=первый момент. На границах
    # нулевой входящий полусферический поток в приближении Маршака.
    g=.83*.76-.17*.27
    A=np.array([[0.,-3*(1-omega*g)],[-(1-omega),0.]])
    c=-np.linalg.solve(A+np.eye(2)/m0,omega*np.array([3*g*m0,1.]))
    e,V=np.linalg.eig(A)
    top=V*np.exp(-B*np.maximum(e,0))
    bot=V*np.exp(B*np.minimum(e,0))
    uv=np.array([.5,1.])
    dv=np.array([-.5,1.])
    beam=np.exp(-B/m0)
    k=np.linalg.solve(np.stack([uv@top,dv@bot]),[-uv@c,-beam*(dv@c)])
    up=c+top@k
    down=beam*c+bot@k
    u,q=gauss(N)
    a=np.where(u<0,up[0]+3*u*up[1],down[0]+3*u*down[1])
    return np.broadcast_to(a[:,None],(2*N,PHI))


def octaves(B,m0):
    # Контрольная сумма четырёх октав. Ослабление, анизотропия и вес делятся
    # пополам на каждой следующей октаве. Это отдельная проверяемая гипотеза.
    u,q=gauss(N)
    z,w=np.polynomial.legendre.leggauss(96)
    d=np.minimum(48.,B/abs(u))
    s=.5*d[:,None]*(z+1)
    x=np.where(u[:,None]<0,0.,B)-u[:,None]*s
    c=angles(u,m0,PHI)
    total=np.zeros_like(c)
    for k in range(4):
        r=.5**k
        P=.83*hg(c,.76*r)+.17*hg(c,-.27*r)
        L=(.5*d)*((np.exp(-s-r*x/m0))@w)
        total+=.98*r*P*L[:,None]
    return total


def integrate(I,B,m0):
    u,q=gauss(N)
    R=((q*np.maximum(-u,0))@I.mean(-1))/m0
    T=((q*np.maximum(u,0))@I.mean(-1))/m0+np.exp(-B/m0)
    return np.array([R,T,1-R-T])


def main():
    with (HERE/'slab.csv').open(encoding='utf-8') as fp:
        rows=list(csv.DictReader(fp))
    reference=np.load(HERE/'angular.npz')['reference']
    u,q=gauss(N)
    result=[]
    for key,p,o,rho,group in cases():
        data=load_table(HERE/'slab.bin') if key=='p7' else make(p,o,rho).astype(float)
        for B,m in group:
            i=len(result)
            src=rows[i]
            assert src['case']==key and float(src['B'])==B and float(src['m0'])==m
            F=np.array([float(src['reference_'+k]) for k in 'RTA'])
            a=volume(data,B,m,o,96)
            b=volume(data,B,m,o,192)
            row=dict(case=key,B=B,m0=m,ref_loss=F[2],loss_step=max(abs(a-b)))
            for j,name in enumerate(('near','far')):
                row[name+'_loss']=b[j]
                row[name+'_err']=b[j]-F[2]
                row[name+'_balance']=b[j]-float(src[name+'_A'])
            if key=='p7':
                for label,J in [('P1',diffusion(B,m)),('oct4',octaves(B,m))]:
                    flux=integrate(J,B,m)
                    for k,v in zip('RTA',flux):
                        row[label+'_'+k]=v
                    row[label+'_dflux']=max(abs(F-flux))
                    row[label+'_angle']=err(J,reference[i],q)
            result.append(row)
        print(key,flush=True)
    with (HERE/'energy.csv').open('x',encoding='utf-8',newline='') as fp:
        writer=csv.DictWriter(fp,list(result[0]))
        writer.writeheader()
        writer.writerows(result)


if __name__=='__main__':
    main()
