"""Вторая фаза. Все шесть исходных GPU RGB, сохранённые PNG и контроль Q2 без правки изображений."""
from phase_b import *
from PIL import Image
from probing import compare_csv,keymap

MEDIA=BASE/'media'


def read_image(path):
    with Image.open(path) as f:
        req(f.size==(1920,1080) and f.mode=='RGB','Неожиданный формат PNG')
        return np.asarray(f)


def frame(key,report,stats):
    run='hd'+key
    pdir=B/run
    p=params(run,key)
    req((p[0,:4]==[1920,1080,0,1]).all() and (p[0,5:7]==[320,71]).all() and
        p.view('<f4')[0,21]==np.float32(.72),'Параметры')
    png=MEDIA/('q3b'+key+'.png')
    rgb=pdir/(key+'-0.rgb')
    image=read_image(png)
    req(image.tobytes()==rgb.read_bytes(),'Кадр изменён')
    times=report['runs'][run]['tasks'][key]
    ms=times['total'][0]
    t=times['traceOnly'][0]
    compare_csv(stats.pop((run,key)),dict(n=1,w=1920,h=1080,median=ms,p95=ms,max=ms,trace=t))
    codes=image@Y
    result=dict(png=sha(png),rgb=sha(rgb),params=sha(pdir/(key+'.params')),
                nearWhite=float(np.mean(codes>=250)),all255=float(np.mean((image==255).all(axis=2))),
                total=ms,trace=t,traceShare=t/ms)
    if key in ['partly','mixed','clear']:
        # Диск и окружение в координатах исходной сетки.
        region=codes[298:379,1198:1279]
        y,x=np.mgrid[-40:41,-40:41]
        d=x*x+y*y
        ring=region[(d>15**2)&(d<39**2)]
        result['sun']=dict(whitePixels=int((region>=254.5).sum()),center=float(region[40,40]),
                           ring=np.percentile(ring,[5,50,95]).tolist())
    if key in ['side','sparse','storms']:
        old=BASE/'runs'/('q2hd'+key)
        p0=np.fromfile(old/(key+'.params'),'<u4').reshape(1,-1)
        inputs(p,p0,[34])
        req(p[0,34]^p0[0,34]==2097152,'Опции построения марки')
        v=read_image(MEDIA/('q2hd'+key+'.png'))
        req(v.tobytes()==(old/(key+'-0.rgb')).read_bytes(),'Исходный Q2')
        error=np.abs(image.astype('i2')-v)
        j,i=np.nonzero(error.max(axis=2))
        result['q2']=dict(diffPixels=len(i),maxCode=int(error.max()),mae=error.mean(),
                          bbox=[int(i.min()),int(j.min()),int(i.max()),int(j.max())] if len(i) else [])
    return result


if __name__=='__main__':
    report=json.loads((QA/'phase-b.json').read_text(encoding='utf-8'))
    stats=keymap('phaseB-performance','run job')
    data={s:frame(s,report,stats) for s in ('clear','sparse','partly','mixed','side','storms')}
    for (run,key),row in stats.items():
        req(run.startswith('ramp'),'Диагностика вне Full HD')
        task=report['runs'][run]['tasks'][key]
        ms=task['total'][0]
        compare_csv(row,dict(n=1,w=task['w'],h=task['h'],median=ms,p95=ms,max=ms,trace=task['traceOnly'][0]))
    for key,v in data.items():
        print(key,v['nearWhite'],v['all255'],v.get('sun'),v.get('q2'))
    if not PREVIEW:
        serialize(data,QA/'imagery-b.json','--save' in sys.argv)
