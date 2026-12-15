"""FIX-03. Полный протокол проверки замороженной таблицы, без доступа к GPU."""
import math
import csv
import hashlib
from pathlib import Path
import numpy as np
from modes import gauss,solution,restore
from evaluate import trace,err
from iterate import iterate
from table import load_table,make,HERE

HASH='558f9e2999d504bb3c39693f1a0b27c44b8021ed47193dd8dba401304f9ae68d'
THICK=(.06,.15,.42,1.,1.9,4.,7.3,12.,20.,28.)
MU=(.12,.25,.53,.78,1.)
N=16
M=33
PHI=48


def grid(t,m0):
    # При малом μ₀ оптические ячейки должны разрешать спад пучка вблизи поверхности.
    return 2**math.ceil(math.log2(max(256.,t/.04,t/(m0*.125))))


def cases():
    yield ('p7','mix',.98,0.,[(B,m) for B in THICK for m in MU])
    for key,p,o,rho in [('black','mix',0.,0.),('o60','mix',.6,0.),
                        ('o90','mix',.9,0.),('o995','mix',.995,0.),
                        ('iso','iso',.98,0.),('hg45','hg45',.98,0.),
                        ('floor25','mix',.98,.25),('floor60','mix',.98,.6)]:
        yield (key,p,o,rho,[(.42,.25),(1.,1.),(4.,.53),(12.,.78),(20.,.25)])


def one(data,baseline,key,p,o,rho,B,m0):
    u,q=gauss(N)
    ref,F=solution(B,0,m0,p,o,rho,N,M,True)
    J=restore(ref[0],PHI)
    Jp,Fp=solution(B,0,m0,p,o,rho,N,45,True)
    refined=err(restore(Jp[0],PHI),J,q)
    # Две сетки вертикали углов. Для 24 узлов проверяем интегральные величины.
    _,finer=solution(B,0,m0,p,o,rho,24,1,True)
    steps=grid(B,m0)
    sec,Fs,iterations=iterate(B,m0,p,o,rho,N,M,steps)
    I2=restore(sec,PHI)
    base=dict(case=key,phase=p,omega=o,rho=rho,B=B,m0=m0,steps=steps,iter0=iterations[0],
              beam=math.exp(-B/m0),min_ref=float(J.min()),
              ref_balance=abs(1-F[0].sum()),fft_balance=abs(1-Fs.sum()),
              solver_dflux=max(abs(Fs-F[0])),solver_angle=err(I2,J,q),
              refine_angle=refined,refine_flux=max(abs(finer[0]-F[0])))
    matrix={'reference':(J,F[0]),'iterative':(I2,Fs)}
    model=trace(data,B,m0,p,o,rho,N,PHI)
    matrix.update(model)
    if key!='p7':
        matrix['wrong_material']=trace(baseline,B,m0,p,o,rho,N,PHI)['near']
    # Меняем распределение, сохраняя оба исходящих потока и баланс.
    altered=J.copy()
    for side in [slice(None,N),slice(N,None)]:
        weight=q[side]*abs(u[side])
        den=weight@J[side].mean(-1)
        if den>0:
            altered[side]*=(.15+1.7*abs(u[side,None]))
            altered[side]*=den/(weight@altered[side].mean(-1))
    matrix['wrong_angles']=(altered,F[0])
    for label,(I,flux) in matrix.items():
        assert np.isfinite(I).all() and np.isfinite(flux).all()
        for name,val in zip(('R','T','A'),flux):
            base[label+'_'+name]=float(val)
        base[label+'_angle']=err(I,J,q)
        base[label+'_top']=err(I[:N],J[:N],q[:N])
        base[label+'_bottom']=err(I[N:],J[N:],q[N:])
        base[label+'_dflux']=max(abs(flux-F[0]))
    base['solver_pass']=int(base['solver_dflux']<=.005 and base['solver_angle']<=.02)
    for label,lim,angle in [('near',.025,.12),('far',.05,.22)]:
        base[label+'_pass']=int(base[label+'_dflux']<=lim and base[label+'_angle']<=angle and
                               min(base[label+'_'+k] for k in ('R','T','A'))>=-1e-10 and
                               matrix[label][0].min()>=-1e-10)
    return base,{k:matrix[k][0] for k in ('reference','iterative','near','far','first','air5')}


def main():
    source=HERE/'slab.bin'
    assert hashlib.sha256(source.read_bytes()).hexdigest()==HASH
    slug=HERE/'slab.csv'
    save=HERE/'angular.npz'
    assert not slug.exists() and not save.exists()
    baseline=load_table(source)
    rows=[]
    values=[]
    for name,p,o,rho,pairs in cases():
        data=baseline if name=='p7' else make(p,o,rho).astype(float)
        group=[]
        for B,m in pairs:
            row,store=one(data,baseline,name,p,o,rho,B,m)
            group.append(row)
            values.append(store)
        print(name,len(group),*(k+':'+str(round(max(r[k] for r in group),7)) for k in
            ('solver_dflux','solver_angle','near_dflux','near_angle','far_dflux','far_angle')),
              *(k+':'+str(sum(r[k] for r in group)) for k in ('solver_pass','near_pass','far_pass')),flush=True)
        rows+=group
    fields=sorted({key for row in rows for key in row})
    with slug.open('x',encoding='utf-8',newline='') as fp:
        out=csv.DictWriter(fp,fields)
        out.writeheader()
        out.writerows(rows)
    mu,q=gauss(N)
    stacked={k:np.stack([v[k] for v in values]) for k in values[0]}
    with save.open('xb') as fp:
        np.savez_compressed(fp,mu=mu,q=q,phi=np.arange(PHI)*(2*np.pi/PHI),**stacked)


if __name__=='__main__':
    main()
