"""Контроль сохранённых подстановок, исходных данных и явного интеграла 8 узлов."""
import json
import hashlib
import argparse
from pathlib import Path
import numpy as np
from check_form import HOME, OLD, P7, sha
from form import initial, transform
from residual import Columns
from hdr import SOURCES, inputs


def digest(s):
    return hashlib.sha256(s.encode('utf-8')).hexdigest()


def initial_sources():
    # Обратная однозначная подстановка кода B1, без повторного запуска или записи.
    form=(HOME/'form.py').read_text('utf-8').split('def transform(')[0].rstrip()+'\n'
    form=form.replace('def initial(','def transform(')
    test=(HOME/'check_form.py').read_text('utf-8')
    test=test.replace('sparse,ns):','sparse,ns,return_tips=False):')
    test=test.replace('sm(-.038,.160,fold-bias)','sm(-.047,.169,fold-bias)')
    test=test.replace('(.338 if second else .263)','.263').replace('(.156 if second else .135)','.135')
    return {'form.py':digest(form),'check_form.py':digest(test)}


def explicit(field,g):
    field.x=field.x[:256]
    field.z=field.z[:256]
    # Точки посреди интервалов между соседними высотными узлами.
    # Для линейной функции это точный интеграл. Строим все восемь выборок.
    x,z=field.x,field.z
    u=np.clip((x+16)*g-.5,0,32*g-1)
    v=np.clip((z+6)*g-.5,0,32*g-1)
    bx,bz=np.floor(u),np.floor(v)
    levels=np.arange(g-1,int(3.5*g))
    ysum=0.
    for i,j,k in np.ndindex(2,2,2):
        ax=(np.minimum(32*g-1,bx+i)+.5)/g-16
        az=(np.minimum(32*g-1,bz+k)+.5)/g-6
        ay=(levels+.5+j)/g
        rho=field.sigma(ax,ay[:,None],az).astype('f2').astype('f8')
        w=.5*(u-bx if i else 1-u+bx)*(v-bz if k else 1-v+bz)
        ysum+=w*rho
    return np.sum(ysum,axis=1)/g


def audit():
    report={}
    p=P7.read_text('utf-8')
    src=HOME.parent/'src'
    q1,q2=((src/f'q{i}.hlsl').read_text('utf-8') for i in [1,2])
    assert transform(q1)==q2
    report['Q1toQ2']=[digest(q1),digest(q2)]
    report['initial']=initial_sources()
    files=list(HOME.glob('*.py'))+[P7,*SOURCES,OLD/'shape/calibrate.json']
    files+=[OLD/'shape'/n for n in ('columns.py','rain_alt.py','curtains.py','highlights.py','sun.py')]
    known={f.name:sha(f) for f in files}
    for name in ['check-form','check-form-b','field-error','residual','hdr-base','hdr-shape']:
        obj=json.loads((HOME/(name+'.json')).read_text('utf-8'))
        expected=known if name!='check-form' else known|report['initial']
        for path,h in obj['sha'].items():
            assert expected[path]==h,(name,path)
        if name.startswith('check-form'):
            fn=initial if name=='check-form' else transform
            assert digest(fn(p))==obj['altLF']
        if name.startswith('hdr'):
            for shot,cases in obj['shots'].items():
                root=None
                for run,row in cases.items():
                    par,_,_,info=inputs(run,shot)
                    assert info=={k:row[k] for k in ('frame','params')}
                    if name=='hdr-shape':
                        if root is None:
                            root=par
                        assert np.array_equal(root,par)
        report[name]=sha(HOME/(name+'.json'))
    report['trilinear']={}
    field=Columns(1531)
    # Сначала основной расчёт на всех столбцах, затем независимая схема на 256.
    values={g:field.tri(g)[0][:,:256] for g in (6,12,24)}
    for g,a in values.items():
        delta=float(np.max(np.abs(a-explicit(field,g))))
        assert delta<1e-10
        report['trilinear'][g]=delta
    report['script']=sha(Path(__file__))
    return report


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--output',default='verification.json')
    args=parser.parse_args()
    assert Path(args.output).name==args.output
    report=audit()
    with (HOME/args.output).open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
    print(report)
