"""Статическая и численная проверка Q3 и Q3b. Ни компиляции, ни запуска GPU."""
from verify import req,BASE,QA,sha,np,json
import itertools,sys,re


def product(name):
    meta=BASE/'data'/('build-'+name+'.json')
    receipt=json.loads(meta.read_text(encoding="utf-8-sig"))
    build=BASE/'build'/name
    req(receipt['exit']==0,'Сборка')
    for f,h in receipt['source'].items():
        req(sha(BASE/f)==h,'Исходник '+f)
    for f,h in receipt['product'].items():
        req(sha(build/f)==h,'Продукт '+f)
    req(sha(build/'slab.lut')==sha(BASE/'light/slab.bin'),'LUT')
    lines=(build/'shader.log').read_text().splitlines()
    req(len(lines)==13 and all('ABI=144' in line for line in lines),'Reflection')
    req(not any(p.name.startswith(name) for p in (BASE/'runs').iterdir()),'Есть запуск')
    return dict(manifest=sha(meta),reflection=sha(build/'shader.log'),source=sha(BASE/'src'/(name+'.hlsl')))


def source():
    s,b=[(BASE/'src'/f'{v}.hlsl').read_text(encoding='utf8') for v in ['q3','q3b']]
    changes=[('[branch]if(blend<.9999){','[branch]if(blend<1){'),
             ('if((Options&2097152)&&!(Options&16))','if(blend==0&&(Options&2097152)&&!(Options&16))'),
             ('if(!(Flags&1024)){','if(blend<.9999&&!(Flags&1024)){')]
    for x,y in changes:
        req(s.count(x)==1,'Старая ветка')
        s=s.replace(x,y)
    req(s==b,'За пределами трёх условий код должен совпасть')
    for needle in ['(i+2*q)/(6*extent)','a0-1+2*float3(k&3,(k>>2)&3,k>>4)',
                   '.24*a+.063*b','k*.021*c','smoothstep(10.,16.,s*scale-bias)',
                   'smoothstep(14.5,20.5,s*scale-bias)','Lit.Load(int4(cell,0)).z>0',
                   'if(lw==192&&all(cell>=0)&&all(cell<int3(191,47,191)))']:
        req(needle in b,needle)
    host=(BASE/'src/Branch.cpp').read_text(encoding='utf8')
    main=host[host.index('int main('):]
    req(main.index('if(std::string(argv[1])=="bake"){bake(argv[2]);return 0;}')<
        main.index('Window window')<main.index('Renderer r'),'Путь bake')
    block=host[host.index('void bake('):].split('\n}',1)[0]
    req(all(n in block for n in ('D3DCompileFromFile','D3DReflect','D3DWriteBlobToFile')),'Операции bake')
    req(not re.search(r'Dispatch|Initialize|ExecuteImmediate|CreateDevice|Renderer|Window|CreateCommand',block),'Побочные действия')
    return sha(BASE/'src/Branch.cpp')


def coverage():
    radius=(.24+.063+.021)/2
    # Границы в центрах ячеек. Смещение может иметь произвольный знак по каждой оси.
    def bounds(scale,delta):
        return [int(np.floor(scale*(.5-6*delta)-.5)),int(np.floor(scale*(1.5+6*delta)-.5))+1]
    coarse=bounds(1,radius)
    fine=bounds(2,radius)
    tex=lambda taps:sorted({k+t for k in taps for t in [-1,0]})
    mass=tex([0,2])
    local=tex([-1,1,3,5])
    def complete(mask,b):
        return set(range(b[0],b[1]+1)).issubset(mask)
    req(complete(mass,coarse) and complete(local,fine),'Ореол')
    req(not complete(mass[1:],coarse) and not complete(local[:-1],fine),'Укороченный ореол')
    req(not complete(mass,bounds(1,.17)),'Превышенный сдвиг')
    checked=0
    for axis,(n,lo,size) in enumerate([(192,48,192),(48,0,72),(192,42,192)]):
        for i in range(n-1):
            a0=2*(i-lo)
            if a0<-6 or a0>size+4:
                req(a0+3+12*radius<0 or a0+1-12*radius>size,'Внешний пропуск Fine')
            for cells,k,s,b0 in [(mass,i,n,coarse),(local,a0,size,fine)]:
                clamp=lambda r:min(s-1,max(0,k+r))
                need={clamp(t) for t in range(b0[0],b0[1]+1)}
                req(need<={clamp(t) for t in cells},'Индекс или граница')
                checked+=1
    return dict(radius=radius,coarse=coarse,fine=fine,intervals=checked)


def counterexamples():
    # Луч у левой стороны пустой поддержки i−1..i+2. Сосед i−2 имеет массу.
    # При чётном i центры соседних FarField расположены в i−1 и i+1.
    fine_empty=True
    p=.75
    leftWeight=(1-p)/2
    far=leftWeight*.5*(1.18-.43)
    req(fine_empty and far>0,'Ненулевой дальний вклад')
    def simulate(mode,blend,mark,local,farfield):
        # Вход tau=1. После warp tau=2. Нулевая локальная масса сохраняется,
        # но источник для положительной интерполированной массы меняется.
        tau=1.
        close=mode=='q2' or blend<(.9999 if mode=='q3' else 1.)
        ok=mode=='q2' or mark or (mode=='q3b' and blend!=0.)
        localMass=0.
        if close and ok:
            localMass=local
            if blend<.9999:
                req(not local,'Контроль только в пустой локальной поддержке')
                tau=.15*tau+.85*2.
        sigma=localMass*(1-blend)+blend*farfield
        return float(sigma),float(-np.expm1(-sigma)*np.exp(-tau))
    cases=[(.5,False,0.,far),(.99995,True,1.,0.),(.5,True,0.,far),(0.,False,0.,far),(1.,False,0.,far)]
    out=[]
    for i,case in enumerate(cases):
        values={v:simulate(v,*case) for v in ('q2','q3','q3b')}
        req(values['q3b']==values['q2'],'Должна сохраняться Q2')
        req((values['q3']==values['q2'])==(i>=2),'Контрпример Q3')
        out.append(dict(inputs=case,values=values))
    req(out[0]['values']['q3b']==out[2]['values']['q3b'],'Влияние марки при том же входе')
    return out


def disks():
    # Площадь диска через прямую квадратуру по полярному углу. Вычисляем
    # нормальный поток до атмосферы и отсечения горизонтом.
    def reference(R,a):
        ang=2*np.arcsin(np.array([0,max(0,R-a),R+a])*.5)
        power=0.
        x,w=np.polynomial.legendre.leggauss(40)
        for f,l in zip(ang,ang[1:]):
            t=f+(x+1)*(l-f)/2
            chord=2*np.sin(t*.5)
            u=np.clip((chord-R+a)/(2*a),0.,1.)
            power+=np.sum(w*np.sin(t)*np.cos(t)*(1-u*u*(3-2*u)))*(l-f)*np.pi
        return power
    rows=[]
    for R,fov,h in itertools.product((.00465,.00452),(.68,1.04),(32,54,90,180,1080)):
        a=1.2*np.tan(.5*fov)/h
        q=R+a
        m2=R**2+.2*a*a
        m4=R**4+1.2*R*R*a*a+3*a**4/35
        if a>R:
            m2=3*q**4/(16*a**3)*((a-R)/3+q/5)
            m4=3*q**6/(24*a**3)*((a-R)/5+q/7)
        L=4*1.55/(m2-.25*m4)
        weight=reference(R,a)/(4*np.pi*1.55)
        req(abs(weight*L-1)<1e-10,'Нормировка диска')
        rows.append(dict(radius=R,fov=fov,h=h,L=L,before=12000*weight,after=L*weight))
    return rows


if __name__=='__main__':
    out=dict(build={k:product(k) for k in ('q3','q3b')},host=source(),
             coverage=coverage(),counterexamples=counterexamples(),disk=disks())
    print(out['coverage'],out['counterexamples'][:2],out['disk'][4])
    path=QA/'hull.json'
    if '--save' in sys.argv:
        with path.open('x',encoding='utf8') as fp:
            json.dump(out,fp,allow_nan=False,indent=2)
    if '--preview' not in sys.argv:
        req(json.loads(path.read_text())==json.loads(json.dumps(out)),'Результат Q3b')
