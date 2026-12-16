"""FIX-03. Независимая рекурсия кандидатов истории по readback P4."""
from metric import *
from probing import PREV,keymap,core,compare_csv
import sys

sources={}


def load(tag,name,key):
    path=PREV/('p4'+tag+name)
    def read(file,dtype):
        p=path/file
        sources[p.relative_to(PREV).as_posix()]=sha(p)
        return np.fromfile(p,dtype)
    p=read(key+'.params','<u4').reshape(-1,36)
    req((p[:,0]==160).all() and (p[:,1]==90).all() and (p[:,2]==np.arange(len(p))).all(),'Параметры P4')
    n=160*90
    y=np.stack([read(f'{key}-{i}.bin','<f4')[4*n:].reshape(90,160,8) for i in range(len(p))])
    req(np.isfinite(y).all() and (y[...,6]>=0).all() and (y[...,6]<=1.0001).all(),'Сигнал направляющих')
    return p,y.astype(float)


def directions(p):
    # Собственная развёртка поворотов. Камера вправо X, проекция вниз по строкам.
    h,w=90,160
    y,x=np.indices((h,w))
    slope=np.tan(p[15]*.5)/(h/2)
    a=(x+.5-w/2)*slope
    b=(h/2-.5-y)*slope
    lateral=np.cos(p[22])*b+np.sin(p[22])
    depth=np.cos(p[22])-np.sin(p[22])*b
    return np.stack((a*np.cos(p[14])+depth*np.sin(p[14]),lateral,
                     depth*np.cos(p[14])-a*np.sin(p[14])),axis=2)/np.sqrt(1+a*a+b*b)[:,:,None]


def project(points,p):
    x,y,z=np.moveaxis(points,-1,0)
    forward=x*np.sin(p[18])+z*np.cos(p[18])
    depth=forward*np.cos(p[23])+y*np.sin(p[23])
    v=forward*np.sin(p[23])-y*np.cos(p[23])
    u=x*np.cos(p[18])-z*np.sin(p[18])
    factor=45/np.tan(.5*p[19])/np.maximum(.0001,depth)
    col,row=79.5+factor*u,44.5+factor*v
    valid=(depth>.0001)&(row>0)&(col>0)&(row<89)&(col<159)
    return col,row,np.sqrt(x*x+y*y+z*z),valid


def neighborhood(signal):
    # Девять сдвигов с повторением крайней строки или столбца.
    h,w=signal.shape[:2]
    i,j=np.indices((h,w))
    return np.stack([signal[np.clip(i+dy-1,0,h-1),np.clip(j+dx-1,0,w-1)] for dy,dx in np.ndindex(3,3)])


def rerun(p,signal,mode):
    result=signal.copy()
    result[...,7]=0
    for i,packed in enumerate(p):
        if not i or packed[7]&128:
            continue
        v=packed.view('<f4').astype(float)
        ray=directions(v)
        frame=signal[i]
        l,h,ratio=np.moveaxis(frame[:,:,4:7],-1,0)
        origin=v[[12,29,13]]-v[[16,30,17]]
        wind=np.array([1.,0.,.27])*v[9]*v[11]
        t=np.clip(.2*(v[12]+ray[:,:,0]*l+1),0,1)
        flow=1.1-1.82*t*t*(3-2*t) if packed[4]==14 else np.ones_like(l)
        x0,y0,z0,a=project(origin+l[:,:,None]*ray-flow[:,:,None]*wind,v)
        x1,y1,z1,b=project(origin+h[:,:,None]*ray+1.45*wind,v)
        split=np.minimum(ratio,1-ratio)*np.hypot(x1-x0,y1-y0)
        common=(a|(ratio>.999))&(b|(ratio<.001))&(frame[:,:,3]<.998)&(split<.5)
        x=np.where(ratio>.5,x1,x0)
        y=np.where(ratio>.5,y1,y0)
        previous=result[i-1]
        weighted=[]
        weights=[]
        for j,k in np.ndindex(2,2):
            col=np.floor(x).astype(int)+j
            row=np.floor(y).astype(int)+k
            sample=previous[row.clip(0,89),col.clip(0,159)]
            err=abs(sample[:,:,4]-z0)*(1-ratio)+abs(sample[:,:,5]-z1)*ratio
            err=2*err+6*abs(sample[:,:,6]-ratio)+12*abs(sample[:,:,3]-frame[:,:,3])
            bilinear=(1-abs(x-col))*(1-abs(y-row))
            conf=np.maximum(0,1-err)*common*(sample[:,:,3]<.998)*bilinear
            weights.append(conf)
            weighted.append(conf[:,:,None]*sample[:,:,:4])
        total=np.sum(weights,axis=0)
        center=frame[:,:,:4]
        difference=np.sum(weighted,axis=0)/np.maximum(1e-8,total[:,:,None])-center
        window=neighborhood(center)
        scale=np.array([.015,.015,.015,.01])
        if mode=='clip':
            limit=np.minimum(np.std(window,axis=0),scale)
            difference=np.sign(difference)*np.minimum(abs(difference),limit)
        else:
            total/=1+np.max((difference/scale)**2,axis=2)
            difference=np.maximum(np.minimum(difference,np.max(window,axis=0)-center),np.min(window,axis=0)-center)
        w=total*np.clip(.5-split,0,.5)
        result[i,:,:,:4]=center+w[:,:,None]*difference
        result[i,:,:,7]=w
    return result


def compare_routes(tag,frames,windows,summaries):
    p,raw=load(tag,'hist','raw')
    p4,previous=load(tag,'hist','res')
    qp,q=load(tag,'ref','lo')
    rp,r=load(tag,'high','hi')
    inputs(p,p4,[7])
    inputs(p,rp,[5,7])
    inputs(qp,rp,[5])
    req((p[:,5]==512).all() and (p4[:,7]^p[:,7]==1).all() and (p[:,7]^rp[:,7]==2064).all(),'Флаги P4')
    req((qp[:,5]==1536).all() and (rp[:,5]==3072).all() and not raw[:,:,:,7].any(),'Эталон')
    req((p[:,6]==(601 if tag=='wind' else 277)).all() and len(p)==(8 if tag=='wind' else 6),'Seed')
    out={}
    base=None
    for key,v in [('q',q),('raw',raw),('p4',previous),('clip',rerun(p,raw,'clip')),('innovation',rerun(p,raw,'innovation'))]:
        if key!='q':
            req(np.array_equal(v[...,4:7],raw[...,4:7]) and (v[...,7]>=0).all() and (v[...,7]<=1).all(),'Направляющие')
            reset=(p[:,7]&128)>0
            req(not (v[reset]-raw[reset]).any(),'Ошибка сброса')
            req(not (v[v[...,7]==0,:4]-raw[v[...,7]==0,:4]).any(),'Изменение без веса')
        data=[]
        prev=err=None
        cases=[]
        for i,(current,ref) in enumerate(zip(v,r)):
            m,err=metric(current,ref,prev,err)
            values=core(m,current,ref)
            for k in ('edgeT','tau95','recall','ghostA','ghostY','flicker'):
                values[k]=m.get(k)
            positive=int((current[:,:,7]>0).sum())
            values.update(ghostN=m.get('ghostN',0),positive=positive,weightMax=current[:,:,7].max())
            rec=frames.pop((tag+'_'+key,str(i)))
            # Для вычислительных вариантов побитовое равенство не критерий.
            if key in ['innovation','clip']:
                values.pop('equalLT')
            delta=compare_csv(rec,values)
            m.update(positive=positive,deltaCSV=delta)
            data.append(m)
            if values['ghostN']:
                item=windows.pop((tag+'_'+key,str(i)))
                req(item['end']==str(i) and m['ghostA']<=.01 and m['ghostY']<=.015,'Маска')
                cases.append([i,m['ghostN']])
            prev=ref
        flicker=float(np.mean([m['flicker'] for m in data[1:]]))
        if key=='raw':
            base=flicker
        totals=dict(flicker=flicker,change=flicker/base-1 if base else None,
                    meanY=float(np.mean([m['Y95'] for m in data])),
                    nonzero=sum(m['positive'] for m in data),maxWeight=float(v[...,7].max()),windows=len(cases),unresolved=0)
        compare_csv(summaries.pop((tag,key)),totals)
        out[key]=dict(totals,frames=data,masks=cases)
        print(tag,key,totals,cases)
    return out


if __name__=='__main__':
    frames=keymap('history-frames','name frame')
    windows=keymap('history-windows','run start')
    summary=keymap('history','route variant')
    report={k:compare_routes(k,frames,windows,summary) for k in ('wind','back')}
    report['prevSHA256']=sources
    req(not frames and not windows and not summary,'Остались строки истории')
    if '--preview' not in sys.argv:
        serialize(report,QA/'replay.json','--save' in sys.argv)
