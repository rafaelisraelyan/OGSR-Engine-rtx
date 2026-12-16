"""Независимые FP64 эталоны для FIX-02. Только CPU. Результат пишется в новый JSON."""
import argparse
import hashlib
import itertools
import json
import math
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent
R18 = 'bddd92c5d7047619952292a002b848dbbf4e09d162d6f90fa6c75f37ced9b144'
O = np.array([-16., 0., -6.])
E = np.array([32., 8., 32.])
# Пиковая экстинкция в км⁻¹, центр и стандартные отклонения в км.
SHAPES = ((7., (.25, 1.45, 4.20), (.72, .78, .68)),
          (15., (-.52, 2.10, 5.3), (.33, 1.05, .72)),
          (2.1, (.77, 1.8, 4.6), (.085, .68, .68)))
CORNERS = np.array(list(itertools.product((0, 1), repeat=3)))
MU, U = .60, .35


def require(test, label):
    if not test:
        raise AssertionError(label)


def stats(v):
    x = np.asarray(v, dtype=np.float64).ravel()
    require(len(x) > 0 and np.isfinite(x).all(), 'Пустая выборка или нечисловое значение')
    return dict(n=len(x), bias=float(x.mean()), mae=float(np.abs(x).mean()),
                rmse=float(np.sqrt((x*x).mean())), p95=float(np.quantile(np.abs(x), .95)),
                maximum=float(np.abs(x).max()))


def half(x):
    return np.asarray(x, dtype=np.float16).astype(np.float64)


def uniform(tau, mu=MU, up=U, kind='split'):
    """Air5 в единицах E/(4π) до смешивания с небом. Разделяем четыре вклада."""
    def phase(g):
        return (1-g*g)/(1+g*g-2*g*mu)**1.5
    x = np.asarray(tau, dtype=np.float64)
    if kind == 'r18':
        q = half(np.exp(-np.minimum(48., x)/4))
        t = q**4
        depth = -np.log(np.maximum(1e-20, t))
        half_depth = np.sqrt(t)
        eighth = t**.125
    else:
        depth = half(x) if kind != 'exact' else x
        t = np.exp(-depth)
        half_depth = np.exp(-.5*depth)
        eighth = np.exp(-.125*depth)
    a = .84*(.83*phase(.76)+.17*phase(-.27))
    b = 1.10*(.45+.55*phase(.38))
    c = 1.15*(1-mu)
    primary = a*t
    second = b*(1-t)*half_depth
    tail = .35*(1-t)**2*(1/(1+depth/7)+eighth)
    bounce = c*(1-t)*(.26+.74*up)/(1+.31*depth)
    indirect = second+tail+bounce
    if kind == 'bad_zero':
        indirect = indirect*(half(t) > 0)
    return dict(direct_T=t, primary=primary, second=second, tail=tail,
                bounce=bounce, indirect=indirect, cloud=primary+indirect,
                dome_factor=np.broadcast_to(.43*up+.22*np.sqrt(up), x.shape))


def opaque():
    tau = np.array([0., .1, 1., 6., 12., 16., 17.4, 20., 32., 48., 60., 80., 120., 600., 1000.])
    cur, old = uniform(tau), uniform(tau, kind='r18')
    high = tau >= 20
    require(np.all(np.diff(cur['indirect'][high]) < 0), 'Нарушена монотонность на больших τ')
    require(np.all(cur['indirect'][high] > 0), 'Потерян хвост многократного рассеяния')
    require(cur['direct_T'][-1] == 0 and cur['cloud'][-1] > 0, 'Ошибка предельного режима')
    require(cur['indirect'][0] == 0, 'Лишняя энергия при τ=0')
    require(np.allclose(old['cloud'][tau >= 48], old['cloud'][-1]), 'Не воспроизведено плато R18')
    x = np.linspace(0, 1000, 100001)
    q, b = uniform(x), uniform(x, kind='exact')
    errors = {key: stats(q[key]-b[key]) for key in ('direct_T', 'primary', 'indirect', 'cloud')}
    rows = []
    for i, t in enumerate(tau):
        row = dict(tau=t, r18=old['cloud'][i])
        row.update({name: values[i] for name, values in cur.items()})
        rows.append(row)
    return dict(mu=MU, up=U, quantization=errors, rows=rows)


def decode(values, weights, quantized=True):
    """Фильтруем геометрически одинаковые восемь узлов, затем раскрываем код."""
    def avg(a):
        return ((half(a) if quantized else a)*weights).sum(-1)
    tau = avg(values)
    candidates = {'tau': tau}
    for key, p in (('T', 1.), ('quarter', 4.)):
        v = avg(np.exp(-values/p))
        candidates[key] = np.where(v > 0, -p*np.log(np.clip(v, 1e-300, 1)), tau)
    legacy = avg(np.exp(-np.minimum(values, 48.)/4))
    candidates['r18'] = -4*np.log(np.clip(legacy, 1e-300, 1))
    return candidates


def negative():
    # Каждый испорченный вариант должен нарушить свой инвариант.
    d = decode(np.array([0., 16.]), np.array([.5, .5]), False)
    tr = {k:float(np.exp(-a)) for k, a in d.items()}
    e = uniform([120.])['cloud'][0]
    wrong = uniform([120.], kind='bad_zero')['cloud'][0]
    rain = math.exp(-1.12*3*.5)
    err = dict(rain_040=abs(math.exp(-.4*3*.5)-rain),
               root_as_T=abs(math.exp(-1)-math.exp(-4)),
               tau_as_T=abs(4-math.exp(-4)),
               T_as_tau=abs(math.exp(-math.exp(-4))-math.exp(-4)),
               clipped_diffuse=abs(uniform([600.],kind='r18')['cloud'][0]-uniform([600.])['cloud'][0]),
               zero_diffuse=abs(e-wrong), Jensen_tau_area=tr['T']-tr['tau'],
               Jensen_quarter_area=tr['T']-tr['quarter'], Jensen_T_point=tr['T']-math.exp(-8))
    limits = dict(rain_040=.3, root_as_T=.3, tau_as_T=1., T_as_tau=.9, clipped_diffuse=.04,
                  zero_diffuse=.01, Jensen_tau_area=.49, Jensen_quarter_area=.42, Jensen_T_point=.49)
    for k in err:
        require(err[k] > limits[k], 'Отрицательный контроль не сработал: '+k)
    require(min(tr.values()) >= 0 and tr['tau'] < tr['quarter'] < tr['T'] <= 1, 'Нарушено неравенство Йенсена')
    # Вакуум и однородная среда должны быть инвариантны в вещественной арифметике.
    for t in (0., .17, 1., 8., 48.):
        x = decode(np.full(8, t), np.full(8, .125), False)
        require(max(abs(z-t) for z in x.values()) < 2e-14, 'Неоднородная реконструкция константы')
    # При нулевых кодах FP16 T и T^1/4 не теряется значение толщины.
    t = decode(np.array([80., 120.]), np.array([.5, .5]))
    require(t['T'] == t['quarter'] == t['tau'] == 100, 'Ошибка возврата к τ')
    return dict(absolute_error=err, reject_above=limits, half_texel_T=tr,
                zero_code_tau={k:float(v) for k,v in t.items()})


def erf(z):
    return np.fromiter(map(math.erf, z.ravel()), dtype=np.float64, count=z.size).reshape(z.shape)


def length(p, d):
    return np.min((O+E-p)/d, axis=-1)


def exact_tau(points, d):
    """Интеграл гауссиан на отрезке до границы. Все направления положительны."""
    stop = length(points, d)
    total = np.zeros_like(stop)
    for amp, center, width in SHAPES:
        q = (points-center)/width
        axis = d/width
        rate = math.sqrt(float(axis @ axis))
        u = np.sum(q*axis, axis=-1)/rate
        radial2 = np.maximum(0., np.sum(q*q, axis=-1)-u*u)
        primitive = erf((u+rate*stop)/np.sqrt(2))-erf(u/np.sqrt(2))
        total += amp*np.exp(-.5*radial2)*(math.sqrt(math.pi/2)/rate)*primitive
    return np.maximum(total, 0.)


def midpoint(points, d, n, grid=False):
    """Прямая квадратура по непрерывному полю либо по отдельному трилинейному Mass."""
    result = []
    samples = (np.arange(n)+.5)/n
    for part in np.array_split(points, math.ceil(len(points)*n/(65536 if not grid else 4096))):
        ds = length(part, d)
        p = part[:, None, :] + (ds[:, None]*samples)[..., None]*d
        if grid:
            p, w = nodes(p, grid)
        dens = np.zeros(p.shape[:-1])
        for amp, center, width in SHAPES:
            z = (p-center)/width
            dens += amp*np.exp(-.5*(z*z).sum(-1))
        if grid:
            dens = (half(dens)*w).sum(-1)
        result.append(ds*dens.mean(-1))
    return np.concatenate(result)


def nodes(p, grid):
    index = (p-O)*grid-.5
    lo = np.floor(index)
    delta = (index-lo)[..., None, :]
    cells = np.clip(lo[..., None, :]+CORNERS, 0, E*grid-1)
    weights = np.prod(np.where(CORNERS, delta, 1-delta), axis=-1)
    return O+(cells+.5)/grid, weights


def area(p, d, steps):
    """Независимое усреднение освещённости площадки 1/6 км по XZ."""
    offsets = ((np.arange(steps)+.5)/steps-.5)/6
    q = np.array([(a,0,b) for a,b in itertools.product(offsets,repeat=2)])
    return np.exp(-exact_tau(p[:,None,:]+q,d)).mean(axis=-1)


def field(elevation):
    h = math.radians(elevation)
    d = np.array([math.cos(h)*math.sin(.32),math.sin(h),math.cos(h)*math.cos(.32)])
    start = np.array([.25,1.45,4.2])-1.2*d/d[1]
    # Первая высота в 0,25 км, чтобы исключить прижатие 3D-узлов к нижней границе.
    p = start+np.array([(x,0,z) for x in np.linspace(-2.2,2.2,37) for z in np.linspace(-2,2,29)])
    require(np.all(p>O) and np.all(p<O+E), 'Контроль вышел за пределы домена')
    true = exact_tau(p,d)
    t = np.exp(-true)
    q4,q8 = area(p,d,4),area(p,d,8)
    convergence = stats(q4-q8)
    require(convergence['p95'] < .005, 'Площадная квадратура не сошлась')
    valid = np.arange(0,len(p),11)
    numerical = midpoint(p[valid],d,4096)
    check = stats(np.exp(-numerical)-t[valid])
    require(check['p95'] < 1e-5, 'Квадратура первичного света не сошлась')
    grids = {}
    for grid in (6,9,12):
        # Только дискретизация Lit. В восьми вершинах всегда точный интеграл.
        centers, w = nodes(p,grid)
        exact = exact_tau(centers,d)
        dec = decode(exact,w)
        ideal = decode(exact,w,False)
        by_mode = {}
        for key, tau in dec.items():
            trans = np.exp(-tau)
            by_mode[key] = dict(tau=stats(tau-true),point=stats(trans-t),area=stats(trans-q8),
                                filter_precision=stats(trans-np.exp(-ideal[key])),
                                air5=stats(uniform(tau,kind='exact')['cloud']-uniform(true,kind='exact')['cloud']))
        grids[str(grid)]=by_mode
    # Только Mass. Выход сразу на луче, без последующей упаковки в Lit.
    mass = {}
    for grid in (6,9,12):
        t1 = np.exp(-midpoint(p[valid],d,384,grid))
        t2 = np.exp(-midpoint(p[valid],d,768,grid))
        mass[str(grid)] = dict(point=stats(t2-t[valid]), convergence=stats(t1-t2))
    fixed = {str(n):stats(np.exp(-midpoint(p,d,n))-t) for n in (12,24,48,96,192)}
    return dict(elevation=elevation,azimuth=.32,direction=d.tolist(),start=start.tolist(),
                count=len(p),min_T=t.min(),max_T=t.max(),area_convergence=convergence,
                integration_check=check,lit=grids,mass=mass,midpoint=fixed)


def source_checks():
    from split import apply
    base = HERE.parents[1]/'V-DYNAMIC-WEATHER-MASTER-FIX-01'/'src'/'Crest.hlsl'
    if not base.is_file():
        return dict(state='SKIP',reason='нет локального исходника R18')
    require(hashlib.sha256(base.read_bytes()).hexdigest()==R18,'Другой R18')
    s=apply(base.read_text(encoding='utf-8'))
    for tag in ('exp(-readLight(uvw(p)).z)', 'exp(-readLight(uvw(o+d*depth',
                'weather.w,exp(-readLight(', 'cloudSource(float4(1,0,tau*.41,',
                'cloudSource(float4(1,0,.5*sheetTau,1)', 'tr.x-=delta.x;',
                'tr.x-=k*clamp(', 'float4(tau,exp(-tau),exp(-tau*.25)',
                'Mass.SampleLevel(Clamp,uv,0),tau', 'LitOut.GetDimensions('):
        require(tag in s,'Отсутствует потребитель: '+tag)
    for bad in ('trans>0?','exp(-min(tau,48.)','tau>48&&','float trans=saturate(v.z)'):
        require(bad not in s,'Остался старый контракт: '+bad)
    try:
        apply(s)
    except ValueError:
        pass
    else:
        raise AssertionError('Повторное применение патча не обнаружено')
    return dict(state='PASS',baseline_sha256=R18,
                split_lf_sha256=hashlib.sha256(s.encode('utf-8')).hexdigest())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', default='check.json')
    args=parser.parse_args()
    require(Path(args.out).name==args.out and args.out.endswith('.json'),'Только имя нового JSON')
    out=HERE/args.out
    require(not out.exists(),'Требуется новое имя результата')
    res=dict(numpy=np.__version__,source=source_checks(),shapes=SHAPES,
             opaque=opaque(),negative=negative(),fields=[field(h) for h in (12.,35.,65.)])
    for f in res['fields']:
        print('sun',f['elevation'],'integration',f['integration_check']['p95'],'area',f['area_convergence']['p95'])
        for g in ('6','9','12'):
            print(g,'mass',f['mass'][g]['point']['p95'],'conv',f['mass'][g]['convergence']['p95'],
                  'lit',[(k,round(v['point']['p95'],6),round(v['area']['p95'],6)) for k,v in f['lit'][g].items()])
    with out.open('x',encoding='utf-8') as fp:
        json.dump(res,fp,ensure_ascii=False,allow_nan=False,indent=2)


if __name__=='__main__':
    main()
