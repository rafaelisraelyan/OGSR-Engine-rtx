"""FIX-03. Независимая сверка slab.bin, выходов и эталонных решений A."""
from doubling import doubling,half,source,norm
from pathlib import Path
import numpy as np
import csv,json,hashlib,sys

HERE=Path(__file__).resolve().parent
LIGHT=HERE.parent/'light'
HOLD='{"B":[0.082,0.291,0.844,2.38,4.87,8.52,15.46,24.21],"mu":[0.175,0.321,0.61,0.889],"omega":0.98,"phase":"blend","rho":0}'
COMMIT='386790F070C85114CA26DF15941A0C6DD65C99E2E586C500D1C82C8767F0018C'
TABLE='558f9e2999d504bb3c39693f1a0b27c44b8021ed47193dd8dba401304f9ae68d'
LIM={'near':(.025,.12),'far':(.05,.22),'reference':(.005,.02),'iterative':(.005,.02)}
PREV={.15:(.02466158520372374,.9721203869782259,.0032180278180458867),
      1.:(.1474817057910236,.8260968935769527,.026421400632024042),
      4.:(.39340226089619657,.4717832368243893,.13481450227941608),
      12.:(.5264090811398938,.1242523127082896,.3493386061518106),
      20.:(.5363886244923802,.03498497517134513,.4286264003362638)}
U,Q=half(16)
D=np.stack((-U,U))[:,:,None]
PHI=np.arange(48)*np.pi/24
HASH=lambda p: hashlib.sha256(p.read_bytes()).hexdigest()


def read_table():
    assert HASH(LIGHT/'slab.bin')==TABLE and hashlib.sha256(HOLD.encode()).hexdigest().upper()==COMMIT
    data=np.fromfile(LIGHT/'slab.bin',dtype='<f2').astype(float).reshape(2,16,24,32,4)
    assert np.isfinite(data).all()
    return data


def coeff(data,x,B,m0):
    # Сначала интерполируем две страницы по высоте солнца. Затем по X, Y.
    z=15*(np.clip(m0,.05,1.)-.05)/.95
    k=min(14,int(z))
    plane=data[:,k]+(z-k)*(data[:,k+1]-data[:,k])
    i=np.minimum(31,31*np.log1p(x/.12)/np.log(401))
    j=np.minimum(23,23*np.log1p((B-x)/.24)/np.log(201))
    a=np.minimum(30,i.astype(int))
    b=np.minimum(22,j.astype(int))
    ix=(i-a)[:,None]
    iy=(j-b)[:,None]
    line=lambda y: plane[:,y,a]*(1-ix)+plane[:,y,a+1]*ix
    c=line(b)*(1-iy)+line(b+1)*iy
    return np.hstack(c)*np.exp(-.15756095197*np.maximum(0,x[:,None]-48.))


def integrate(B,m0,data,n=6):
    # Разбивка на интервалы между узлами трилинейного фильтра. Уточняем обе границы.
    first=np.r_[.001*2**np.arange(10),.12*(401**(np.arange(32)/31)-1)]
    last=np.r_[.001*2**np.arange(10),.24*(201**(np.arange(24)/23)-1)]
    edges=np.unique(np.clip(np.r_[first,B-last],0.,B))
    e,w=np.polynomial.legendre.leggauss(n)
    h=.5*np.diff(edges)[:,None]
    x=(edges[:-1,None]+(1+e)*h).ravel()
    dx=(w*h).ravel()
    s=coeff(data,x,B,m0)
    # Первая кратность аналитическая. Предельная формула нужна при μ=μ₀.
    X=np.sqrt((1-m0*m0)*(1-D*D))
    r=X*np.cos(PHI)
    c=D*m0+r
    z=1/D-1/m0
    f=np.where(D<0,-np.expm1(B*z.clip(max=0)),np.exp(-B/m0)-np.exp(-B/abs(D)))
    val=np.divide(f,D*z,out=np.zeros_like(f),where=abs(z)>1e-8)
    val=np.where(abs(z)>1e-8,val,B/abs(D)*np.exp(-B/m0))
    single=.98*source('blend',c)*val
    g=.5776
    H=(1-g*g)/(1+g*g-2*g*c)**1.5
    basis=np.stack(np.broadcast_arrays(1.,D,1.5*D*D-.5,H,.5*D*(5*D*D-3),r,D*r,2*r*r-X*X),axis=-1)
    mat=basis.reshape(-1,8)
    weight=dx*np.exp(-np.stack([x,B-x])[:,None,:]/U[:,None])/U[:,None]
    out={'first':single}
    for path,count in [('near',8),('far',4)]:
        J=(mat[:,:count]@s[:,:count].T).reshape(2,16,48,-1)
        out[path]=single+np.einsum('ijkl,ijl->ijk',np.maximum(J,0),weight)
    return out


def balances(B,m0,I,rho=0):
    R,F=(I.mean(axis=2)@(Q*U))/m0
    T=(1-rho)*(np.exp(-B/m0)+F)
    return np.array([R,T,1-R-T])


def compare(I,flux,ref,path):
    F,J=ref
    a,b=LIM.get(path,LIM['near'])
    delta=abs(F-flux)
    angles=norm(I,J)
    assert np.isfinite(I).all() and np.isfinite(flux).all()
    return dict(RTA=flux.tolist(),abs=delta.tolist(),upper_lower_total=angles.tolist(),minI=float(I.min()),
                within=bool(max(delta)<=a and angles[-1]<=b and min(I.min(),flux.min())>=-1e-10))


def controls():
    e0=0.
    for B,m0,rho in [(0.,.31,.6),(.2,.82,.39),(2.3,.46,.74),(13.,.11,0.)]:
        flux,I=doubling(B,m0,0.,'iso',rho)
        check=np.zeros_like(I)
        check[0]=4*rho*m0*np.exp(-B/m0-B/U[:,None])
        e0=max(e0,float(abs(I-check).max()),float(abs(flux-balances(B,m0,check,rho)).max()))
    vac,J=doubling(0.,.37)
    assert e0<1e-9 and max(abs(vac-[0,1,0]))<1e-10 and abs(J).max()<1e-10
    before,K=doubling(.5,.4)
    rotated=np.roll(K,24,axis=2)
    dphi=float(abs(balances(.5,.4,rotated)-balances(.5,.4,K)).max())
    bad=float(norm(rotated,K)[2])
    assert bad>.22 and dphi<1e-12
    prev={str(B):max(abs(doubling(B,1.,n=32)[0]-old)) for B,old in PREV.items()}
    assert max(prev.values())<1.e-6
    return dict(omega0Max=e0,turnFlux=dphi,turnAngular=bad,previousMaxError=prev)


def blind(data):
    sample=json.loads(HOLD)
    rows=[]
    for B in sample['B']:
        for m0 in sample['mu']:
            coarse=doubling(B,m0,n=16,m=38)
            ref=doubling(B,m0,n=24,m=54)
            assert abs(sum(ref[0])-1)<1e-6
            row=dict(B=B,mu=m0,reference=ref[0].tolist(),residual=abs(sum(ref[0])-1),
                     coarse=compare(coarse[1],coarse[0],ref,'reference'))
            fast=integrate(B,m0,data,4)
            for key,I in integrate(B,m0,data,8).items():
                row[key]=compare(I,balances(B,m0,I),ref,key)
                row[key]['quad']=float(norm(fast[key],I)[2])
            rows.append(row)
    return rows


def published(data):
    mapping={'mix':'blend','iso':'iso','hg45':'hg'}
    with (LIGHT/'slab.csv').open(encoding='utf-8-sig',newline='') as fp:
        rows=list(csv.DictReader(fp))
    out=[]
    with np.load(LIGHT/'angular.npz',allow_pickle=False) as pack:
        assert len(rows)==90
        assert np.allclose(pack['phi'],PHI) and np.allclose(pack['mu'],D.ravel())
        assert np.allclose(pack['q'],np.tile(Q,2))
        series={key:pack[key].reshape(90,2,16,48) for key in ('reference','iterative','near','far','first','air5')}
    for i,r in enumerate(rows):
        B,m0,omega,rho=[float(r[k]) for k in ('B','m0','omega','rho')]
        phase=mapping[r['phase']]
        is_p7=r['case']=='p7'
        assert (omega==.98 and rho==0 and phase=='blend')==is_p7
        ref=doubling(B,m0,omega,phase,rho,n=24,m=54)
        row=dict(B=B,mu=m0,omega=omega,rho=rho,phase=phase,case=r['case'],ref=ref[0].tolist(),residual=abs(sum(ref[0])-1))
        fit=integrate(B,m0,data,8) if is_p7 else {}
        for label,a in series.items():
            I=a[i]
            F=np.array([float(r[label+'_'+key]) for key in 'RTA'])
            ratio=norm(I,series['reference'][i])
            claim=np.array([float(r[label+'_'+key]) for key in ('top','bottom','angle')])
            assert max(abs(ratio-claim))<1e-8, (label,i,ratio,claim)
            row[label]=compare(I,F,ref,label)
            row[label]['fromAngles']=max(abs(F-balances(B,m0,I,rho)))
            if label in ('reference','iterative'):
                assert abs(sum(F)-1)<1e-6
            if label in fit:
                other=fit[label]
                test=balances(B,m0,other)
                check=compare(other,test,ref,label)
                check.update(A_vs_D_angle=float(norm(I,other)[2]),A_vs_D_flux=max(abs(F-test)))
                row['own_'+label]=check
        out.append(row)
    actual={(r['B'],r['mu']) for r in out if r['case']=='p7'}
    assert actual=={(B,m) for B in (.06,.15,.42,1.,1.9,4.,7.3,12.,20.,28.) for m in (.12,.25,.53,.78,1.)}
    assert len({(r['case'],r['B'],r['mu']) for r in out})==90
    return out


def summarize(rows,keys):
    print('N',len(rows),'balance',max(r['residual'] for r in rows))
    for k in keys:
        fail=[(r['B'],r['mu']) for r in rows if not r[k]['within']]
        print(k,'fails',len(fail),'max abs',np.max([r[k]['abs'] for r in rows],axis=0),
              'upper/lower/total',np.max([r[k]['upper_lower_total'] for r in rows],axis=0),
              'other maxima',{p:max(r[k][p] for r in rows) for p in ('quad','fromAngles','A_vs_D_angle','A_vs_D_flux') if p in rows[0][k]})
        if k not in ('air5','first') and fail:
            print(fail[:6])


if __name__=='__main__':
    data=read_table()
    ctl=controls()
    print(ctl)
    hidden=blind(data)
    summarize(hidden,['coarse','near','far','first'])
    if '--blind' in sys.argv:
        sys.exit(0)
    rows=published(data)
    summarize(rows,['reference','iterative'])
    work=[r for r in rows if r['case']=='p7']
    other=[r for r in rows if r['case']!='p7']
    summarize(work,['near','own_near','far','own_far','first','air5'])
    summarize(other,['near','far'])
    files=[HERE/'doubling.py',HERE/'PROTOCOL.md',Path(__file__).resolve()]
    files+=[LIGHT/p for p in ('slab.csv','angular.npz','slab.bin','slab.hlsli','modes.py','iterate.py','series.py','table.py','evaluate.py')]
    sha={p.relative_to(HERE.parent).as_posix():HASH(p) for p in files}
    result=dict(sha256=sha,commit=COMMIT,checks=ctl,blind=hidden,observed=rows)
    file=HERE/'slab-qa.json'
    if '--save' in sys.argv:
        with file.open('x',encoding='utf8') as fp:
            json.dump(result,fp,allow_nan=False,indent=1)
    elif '--preview' not in sys.argv:
        assert json.loads(file.read_text(encoding='utf8'))==result
        print('JSON OK')
