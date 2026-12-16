"""Аудит Full HD, V-LUT/HDR, APNG и AVI по исходным пикселям. Файлы не редактирует."""
from metric import *
from PIL import Image
import io,hashlib,sys,struct

MEDIA=BASE/'media'
PREV=BASE/'prev' if (BASE/'prev').is_dir() else BASE.parent/'V-DYNAMIC-WEATHER-MASTER-FIX-02'
HASH=lambda b:hashlib.sha256(b).hexdigest()


def photo(catalog,s,variant):
    name=variant+s
    rec=catalog.pop(name+'.png')
    image=MEDIA/rec['image']
    crop=MEDIA/rec['crop']
    req(rec['sha']==sha(image) and rec['cropSHA']==sha(crop),'SHA изображения')
    p0=params('q2hd'+s,s)
    if variant=='q2hd':
        par=RUN/name/(s+'.params')
    elif variant=='r18':
        par=PREV/'media'/f'r18{s}.params'
    else:
        par=PREV/'runs'/name/(s+'.params')
    p=np.fromfile(par,dtype='<u4')
    req(sha(par)==rec['paramSHA'] and int(rec['steps'])==p[5],'Параметры')
    inputs(p0[:,:32],p[None,:32],(5,))
    req(list(p[:2])==[1920,1080] and p[3]==1,'Размер трассировки')
    with Image.open(image) as f,Image.open(crop) as c:
        req(f.mode==c.mode=='RGB' and f.size==(1920,1080) and c.size==(640,360),'Размер изображения')
        g=np.asarray(f)
        x,y,w,h=[int(rec[k]) for k in ('x','y','w','h')]
        req(np.array_equal(g[y:y+h,x:x+w],np.asarray(c)),'Изменены пиксели фрагмента')
        digest=HASH(g.tobytes())
        if variant=='q2hd':
            req(digest==rec['sourceSHA'],'SHA readback')
            file=RUN/name/(s+'-0.rgb')
            if file.exists():
                req(sha(file)==digest,'Пиксели readback')
        else:
            req(sha(image)==rec['sourceSHA'],'Контроль предыдущего опыта')
    roi={'side':(717,240,1437,690),'storms':(1230,405,1710,687),'sparse':(0,848,1920,938)}[s]
    x0,y0,x1,y1=roi
    code=g@Y
    roiCodes=code[y0:y1,x0:x1]
    d=abs(np.diff(roiCodes,n=2,axis=0))
    return dict(sha=sha(image),rgb=digest,params=sha(par),steps=int(p[5]),crop=sha(crop),offset=[x,y],
                nearWhite=float(np.mean(code>=250)),all255=float(np.mean((g==255).all(axis=2))),
                roi=list(roi),Ycodes=np.percentile(roiCodes,[0,5,50,95,100]).tolist(),
                second95=pct(d),second99=pct(d,99),above8=int((d>8).sum()),n=int(d.size))


def display(v):
    u=np.maximum(0,v[:,:,:3].astype('<f4'))
    u=np.clip(u*(2.51*u+.03)/(u*(2.43*u+.59)+.14),0.,1.)
    srgb=np.where(u<.0031308,12.92*u,1.055*np.power(u,1/2.4)-.055)
    return np.floor(srgb*255+.5).astype('u1')


def linear(tag,scene):
    run=tag+'lin'
    p=params(run,scene)
    inputs(p,params('q1lin',scene))
    c,lt=decode(run,scene)
    gamma=display(c)/255.
    decoded=np.where(gamma>.04045,((gamma+.055)/1.055)**2.4,gamma/12.92)
    y=c[:,:,:3]@Y
    x=decoded@Y
    mask=(lt[:,:,3]<.7)&(y>=1)
    def contrast(a):
        v=[]
        for t,m in [(a,mask),(a.T,mask.T)]:
            active=m[:,1:]&m[:,:-1]
            u,w=t[:,1:][active],t[:,:-1][active]
            v.extend(2*abs(w-u)/np.maximum(1e-8,w+u))
        return len(v),float(np.mean(v))
    n,raw=contrast(y)
    m,mapped=contrast(x)
    req(n==m and n>0 and raw>0,'Пары соседей')
    return dict(exposure=float(p.view('<f4')[0,21]),bright=int(mask.sum()),n=n,linear=raw,
                png=mapped,ratio=mapped/raw,maximum=y.max(),active=float(np.mean(lt[:,:,3]<.7)))


def movie(catalog,run,k):
    png=MEDIA/(run+'.png')
    avi=MEDIA/(run+'.avi')
    z=avi.read_bytes()
    u32=lambda i:struct.unpack_from('<I',z,i)[0]
    req(z[:4]==b'RIFF' and u32(4)==len(z)-8 and z[8:12]==b'AVI ','AVI контейнер')
    start=z.index(b'movi')
    idx=z.rindex(b'idx1')
    avih=z.index(b'avih')+8
    req(u32(idx+4)==16*8 and u32(avih+16)==8 and u32(avih+32)==160 and u32(avih+36)==90,'AVI число кадров')
    dt=params(run,k).view('<f4')[1:,9]
    worst=0.
    with Image.open(png) as apng:
        req(apng.n_frames==8 and apng.size==(160,90),'APNG размер')
        duration=[]
        for i in range(8):
            rec=catalog.pop((run,i))
            req(sha(png)==rec['apngSHA'] and sha(RUN/run/f'{k}-{i}.bin')==rec['sourceSHA'],'Путь клипа')
            target=display(decode(run,k,i)[0])
            apng.seek(i)
            duration.append(apng.info['duration'])
            req(HASH(target.tobytes())==rec['pixelSHA'] and np.array_equal(np.asarray(apng),target),'Кадр APNG')
            name,flags,off,size=struct.unpack_from('<4sIII',z,idx+8+i*16)
            q=start+off
            req(name==z[q:q+4]==b'00dc' and flags==16 and size==u32(q+4),'Индекс AVI')
            with Image.open(io.BytesIO(z[q+8:q+8+size])) as f:
                error=abs(np.asarray(f).astype(float)-target)
                worst=max(worst,error.mean())
    req(worst<2,'Среднее отклонение MJPEG')
    return dict(avi=sha(avi),png=sha(png),aviFps=1e6/u32(avih),apngMs=duration,physicalDt=dt.tolist(),maxMeanAbsMJPEG=worst)


if __name__=='__main__':
    rec={r['image']:r for r in csvrows(BASE/'data/frames.csv')}
    clips={(r['run'],int(r['frame'])):r for r in csvrows(BASE/'data/clips.csv')}
    photos={s:{tag:photo(rec,s,tag) for tag in ('r18','p7match','q2hd')} for s in ('side','storms','sparse')}
    req(all(len({tuple(w['offset']) for w in rows.values()})==1 for rows in photos.values()),'Сдвинутые фрагменты')
    linearRows={tag:{k:linear(tag,k) for k in ('s1','s3','s6','s14')} for tag in ('q1','q2')}
    movies={'q1'+k+s:movie(clips,'q1'+k+s,k) for k in 'rw' for s in ('1','6','14')}
    req(not rec and not clips,'Непроверенные строки')
    for s,rows in photos.items():
        print(s,'white/d2/above8',[(k,v['nearWhite'],v['second99'],v['above8']) for k,v in rows.items()])
    for tag,d in linearRows.items():
        print(tag,[(k,v['ratio'],v['n']) for k,v in d.items()])
    print('AVI',max(c['maxMeanAbsMJPEG'] for c in movies.values()))
    if '--preview' not in sys.argv:
        serialize(dict(photos=photos,movies=movies,linear=linearRows),QA/'visual.json','--save' in sys.argv)
