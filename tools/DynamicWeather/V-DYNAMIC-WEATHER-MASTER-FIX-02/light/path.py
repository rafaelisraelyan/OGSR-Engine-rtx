"""Проверка шага Light отдельно от дискретизации Mass. Только CPU, без Lit."""
import argparse
import json
import math
import numpy as np
from check import HERE, O, E, SHAPES, exact_tau, half, length, nodes, stats, require, uniform


def density(p, grid):
    if grid:
        p, w = nodes(p, grid)
    sig = np.zeros(p.shape[:-1])
    for a,c,r in SHAPES:
        delta = (p-c)/r
        sig += a*np.exp(-.5*np.sum(delta*delta, axis=-1))
    return np.sum(half(sig)*w, axis=-1) if grid else sig


def line_sum(p, d, t, weight, grid):
    q = p[:,None,:]+t[...,None]*d
    return np.sum(density(q, grid)*weight, axis=-1)


def gauss_mass(p, d, grid):
    # Между центрами соседних вокселей трёхлинейная интерполяция
    # вдоль прямой даёт полином степени <=3. Двухточечное правило точно.
    end = length(p,d)[:,None]
    entry = [0*end, end]
    for k in range(3):
        centers = O[k]+(np.arange(E[k]*grid)+.5)/grid
        entry.append(np.clip((centers-p[:,k,None])/d[k],0,end))
    segments = np.sort(np.concatenate(entry,axis=1),axis=1)
    w = np.diff(segments,axis=1)*.5
    mid = segments[:,:-1]+w
    t = np.concatenate((mid-w/np.sqrt(3),mid+w/np.sqrt(3)),axis=1)
    return line_sum(p,d,t,np.tile(w,(1,2)),grid)


def schedule(p,d,n,method,grid):
    x = np.arange(n+1)/n
    t = length(p,d)[:,None]*(x*(.45+.55*x))
    width = np.diff(t,axis=1)
    mid = t[:,:-1]+.5*width
    if method=='mid':
        return line_sum(p,d,mid,width,grid)
    shift = .25 if method=='quarter' else .5/math.sqrt(3)
    q = np.concatenate((mid-width*shift,mid+width*shift),axis=1)
    return line_sum(p,d,q,np.tile(width*.5,(1,2)),grid)


def batched(p,fn):
    return np.concatenate([fn(q) for q in np.array_split(p,math.ceil(len(p)/12))])


def error(tau,ref):
    return dict(tau=stats(tau-ref),T=stats(np.exp(-tau)-np.exp(-ref)),
                air5=stats(uniform(tau,kind='exact')['cloud']-uniform(ref,kind='exact')['cloud']))


def test(f,y,grid=6):
    d=np.array(f['direction'])
    start=np.array([.25,1.45,4.2])-(1.45-y)*d/d[1]
    p=start+np.array([(x,0,z) for x in np.linspace(-2.2,2.2,37) for z in np.linspace(-2.,2.,29)])
    analytic=exact_tau(p,d)
    ref=batched(p,lambda q:gauss_mass(q,d,grid))
    mass_err=error(ref,analytic)
    if y==.25:
        sub=np.arange(0,len(p),11)
        coarse=f['mass'][str(grid)]['point']['p95']
        exact=error(ref[sub],analytic[sub])['T']['p95']
        require(abs(coarse-exact)<.0001,'Ранее рассчитанная квадратура не сходится')
    runs={}
    for n,method in ((10,'mid'),(12,'mid'),(12,'quarter'),(12,'gauss'),
                     (24,'mid'),(24,'gauss'),(48,'mid'),(48,'gauss'),(96,'mid')):
        tau=batched(p,lambda q:schedule(q,d,n,method,grid))
        runs[f'{n}_{method}']=dict(used=n*(1 if method=='mid' else 2),
                                    quadrature=error(tau,ref),total=error(tau,analytic))
    return dict(y=y,start=start.tolist(),elevation=f['elevation'],grid=grid,
                mass=mass_err,paths=runs)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--out',default='path.json')
    args=parser.parse_args()
    require(args.out==HERE.joinpath(args.out).name and args.out.endswith('.json'),'Только имя нового JSON')
    out=HERE/args.out
    require(not out.exists(),'Требуется новое имя результата')
    data=json.loads((HERE/'check.json').read_text(encoding='utf-8'))
    tests=[test(f,y) for f in data['fields'] for y in (.25,1.1)]
    for row in tests:
        print(row['elevation'],row['y'],round(row['mass']['T']['p95'],7),
              ' '.join(f"{key} {v['quadrature']['T']['p95']:.7f}" for key,v in row['paths'].items()))
    with out.open('x',encoding='utf-8') as fp:
        json.dump(tests,fp,allow_nan=False,indent=2)


if __name__=='__main__':
    main()
