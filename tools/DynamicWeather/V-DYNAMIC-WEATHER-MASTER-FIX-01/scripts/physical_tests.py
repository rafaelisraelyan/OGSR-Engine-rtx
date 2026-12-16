from stats import *
def compute():
    rows=[]
    for i in [1,6,14]:
        r='sweep'+str(i)
        def a(run,name):return get(run,'s'+str(i)+name)
        tests=[('view','dbl'),('dbl','more'),('skipoff','dbl'),('dmax','dbl'),('dbl','lmax'),('lightoff','dbl'),('detailoff','dbl'),('far','lmax'),('lo','more'),('mid','more'),('hi','more'),('ultra','more')]
        for m,n in tests:rows.append(delta(r,m+'-'+n,a(r,m),a(r,n)))
        for g1,g2 in [(r,'fine9'),('fine9','fine12'),(r,'fine12')]:
            rows.append(delta(g1,'s%d vs '%i+g2,a(g1,'lmax'),a(g2,'lmax')))
    write('convergence.csv',rows)
    def diag(n):return get('diag',n)[0]
    def png(n,c):Image.fromarray(np.uint8(np.clip(c[:,:,:3],0,1)*255+.5)).save('media/diag-'+n+'.png')
    for n in ('plan','section','weather','brick','motion','skip','lod','sheet','age','light','depth','spectral'):
        a=diag(n).copy()
        if n=='section':a[:,:,0]/=6
        if n=='depth':a[:,:,:2]/=[24,6]
        if n=='age':a[:,:,2]*=10
        png(n,a)
    ref=np.exp(-.37*3)
    slab=float(np.max(abs(get('diag','slab')[1][:,:,:4]-np.array([.28*(1-ref),.61*(1-ref),.09*(1-ref),ref]))))
    empty=float(np.max(abs(get('diag','clear')[1][:,:,:4]-[0,0,0,1])))
    summary=dict(slabMax=slab,clearMax=empty)
    # Спектральный контроль независимой квадратурой по сферическим высотам на расстоянии 10 км.
    c=diag('spectral')[:,:,:3]
    u,v=np.meshgrid(np.arange(320)+.5,np.arange(180)+.5)
    x=(u-160)*np.tan(.52)/90; y0=(90-v)*np.tan(.52)/90
    h=(np.sin(.29)+y0*np.cos(.29))/np.sqrt(1+x*x+y0*y0)
    keep=h>0
    z=h[keep]
    def column(n):
        co=np.zeros((len(z),2))
        for t in (np.arange(n)+.5)*10/n:
            alt=np.sqrt((6360+.065)**2+t*t+2*(6360+.065)*t*z)-6360
            co+=np.exp(-alt[:,None]/[8,1.2])*10/n
        return np.exp(-co[:,0:1]*[.005802,.013558,.0331]-.00444*co[:,1:2])
    q=column(256)
    summary.update(spectralT95=p95(c[keep]-q),spectralConv95=p95(q-column(128)),spectralTmax=float(abs(c[keep]-q).max()),rays=int(keep.sum()))
    for n in ('path','path28','path48'):
        a=diag(n)
        d=a[:,:,0]-a[:,:,1]
        summary[n]=dict(tr95=p95(d),trMax=abs(d).max().item(),beyond95=p95(a[:,:,2]),truncatedDelta95=p95(a[:,:,3]-a[:,:,1]),beyondFrac=float((a[:,:,2]>.01).mean()))
        png(n,np.stack([a[:,:,0],a[:,:,1],abs(d)*3],2))
    lod=diag('lod');summary.update(viewMean=float((255*lod[:,:,1]).mean()),refineMean=float((255*lod[:,:,2]).mean()),blocksMean=float((64*diag('skip')[:,:,0]).mean()),upperTauMax=float(diag('sheet')[:,:,0].max()),TgroundCiMin=float(diag('ci')[:,:,0].min()))
    m=np.stack([a for _,a,_ in frames('runs/mass','mass')])
    l=np.stack([a for _,a,_ in frames('runs/light','light')])
    a=m[m[:,:, :,0]>.01]
    summary.update(sigmaMAE=float(np.mean(abs(a[:,0]-a[:,1]))),sigma95=p95(a[:,0]-a[:,1]),light95=p95(a[:,2]-a[:,3]),lightSamplesMean=float(l[:,:,:,0].mean()),lightSamplesMax=float(l[:,:,:,0].max()))
    for n in [0,4,8,12,16,20,23]:png('slice'+str(n),m[n]/[6,6,1,1])
    print(summary)
    Path('physical.json').write_text(json.dumps(summary,indent=2))
    rain=[]
    for i in [1,6,8,9,10,11,12,13,14,17,23]:
        c,_=get('rainmap','s'+str(i))
        def cell(x,z):return c[round((6+z)*6-.5),round((16+x)*6-.5)]
        rain.append(dict(scene=i,centerRain=cell(0,0)[1],centerSun=cell(0,0)[3],groundMax=c[:,:,1].max(),sourceMax=c[:,:,0].max(),cellWest=cell(-5.4,10.5)[1],cellEast=cell(6.6,15.2)[1],wetFrac=(c[:,:,1]>.01).mean(),solarMean=c[:,:,3].mean()))
        if i in (11,14,17):png('rain'+str(i),c)
    write('rain.csv',rain)
    movements=[]
    for r in sorted(Path('runs').glob('route*')):
        for line in (r/'jobs.txt').read_text().splitlines():
            name=line.split()[0]; samples=list(frames(r,name));c=np.stack([v for _,v,m in samples]);m=np.stack([m for _,v,m in samples])
            dt=np.abs(np.diff(m[:,:,:,3],axis=0))
            movements.append(dict(run=r.name,id=name,frames=len(samples),meanConf=m[:,:,:,7].mean(),maxConf=m[:,:,:,7].max(),T95=p95(dt),jumpMax=float(dt.max()),Y95=p95(np.diff(y(m),axis=0)),display95=p95(np.diff(y(c),axis=0))))
    if movements:write('routes.csv',movements)
    if Path('runs/checks/receipt.json').exists():
        rows=[]
        for a,b in [('reuse','full'),('spatial','plain'),('plain','raw')]:
            for i in range(4):rows.append(delta('checks',a+'-'+b+str(i),get('checks',a,i),get('checks',b,i)))
        write('resolve.csv',rows)
if __name__=='__main__':compute()
