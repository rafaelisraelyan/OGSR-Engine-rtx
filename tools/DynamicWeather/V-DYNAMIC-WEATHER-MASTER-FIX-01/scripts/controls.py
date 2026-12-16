from repair import *
def legacy(dest,src):
    d=Path('build')/dest
    d.mkdir()
    shutil.copyfile('build/v6/Weather.exe',d/'Weather.exe')
    (d/'Weather.hlsl').write_bytes(Path(src).read_bytes())
    if dest=='b3check':
        s=(d/'Weather.hlsl').read_text()
        s=s.replace('m2=0,rain=0;', 'm2=0,rain=0,difference=0;')
        s=s.replace('float sigmaR=v.y*1.46;', 'float sigmaR=v.y*1.46,original=v.x;')
        s=s.replace('float sigma=v.x+sigmaR+air;', 'difference+=abs(v.x-original)*ds;float sigma=v.x+sigmaR+air;')
        assert s.count('difference+=')==1
        (d/'Weather.hlsl').write_text(s.replace(')),rain,0);',')),difference,0);'))
    with (d/'shader.log').open('w') as log:
        subprocess.run([str((d/'Weather.exe').resolve()),'bake','Weather.hlsl'],cwd=d,stdout=log,stderr=subprocess.STDOUT,check=True)
def r15():
    # Стационарные узлы, ограничение веса по рассогласованию яркости для каждого соседа до интерполяции.
    s=read('Review.hlsl')
    s=s[:s.index('float jitter=')]+ 'float jitter=.5;\n    '+s[s.index('float T=1;',s.index('float jitter=')):]
    s=s.replace('if(m.lt.w>.999)w=0;', '''float dl=dot(abs(m.lt.rgb-cur.lt.rgb),float3(.2126,.7152,.0722));
                    float ell=dot(cur.lt.rgb,float3(.2126,.7152,.0722));
                    float tol=(.004+.005*min(ell,3))*clamp(192./Steps,.35,1.8);
                    w*=rcp(1+dl*dl/(tol*tol));
                    if(m.lt.w>.999)w=0;''')
    return s
if __name__=='__main__':
    print(budget())
    for name,file in [('check6','src/V6.hlsl'),('check3','build/shape1/Storm.hlsl'),('b3check','build/shape1/Storm.hlsl')]:
        if not Path('build',name).exists():legacy(name,file)
    if not Path('build/r15').exists():patch('r15',r15())
    if not Path('runs/b3check').exists():run('b3check','b3check',Path('runs/ab3/jobs.txt').read_text().splitlines())
    for scene in [1,6,14,0]:
        tag='phase'+str(scene)
        if Path('runs',tag).exists():continue
        common=256 if scene==1 else 2304
        i=scene or 14
        run('r15',tag,[job('s'+str(i)+suffix,i,n=8,steps=512,flags=f+common,seed=193,route=(1 if scene else 2),cap=2) for suffix,f in [('raw',526),('fine',527)]])
    print(budget())
