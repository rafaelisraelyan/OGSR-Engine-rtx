from pathlib import Path
import shutil,subprocess,sys,hashlib,json
src=Path('src')
def read(name):return (src/name).read_text(encoding='utf-8')
def assemble(mode):
    base=read('V6.hlsl')
    def part(a,b=None):return base[base.index(a):base.index(b,base.index(a)+len(a)) if b else None]
    old=mode in ['a3','v6']
    header=f"#define OLD_MORPH {int(old)}\n#define OLD_LIGHT {int(mode in ('a2','a3','a4','a6'))}\n#define OLD_SKY {int(mode in ('a2','a3','a4','a5'))}\n"
    if mode=='v6':return base
    common=base[:base.index('[numthreads')] +part('static const float3 extent','float3 lightDir')+part('float3 eye()','[numthreads(4,4,4)]\nvoid Density')
    body=header+common+read('Morph.hlsli' if mode.startswith('a') else ('Morph6.hlsli' if mode=='tower' else 'Morph3.hlsli'))+'\n'+read('Occupancy.hlsli')+'\n'
    density=part('[numthreads(4,4,4)]\nvoid Density','[numthreads(4,4,4)]\nvoid Light')
    density=density.replace('(i+.5)/6','(i+.5)/Mix').replace('Field.Load(int4(i.x,0,i.z,0))','Field.SampleLevel(Clamp,float3(uvw(pos).x,.5,uvw(pos).z),0)')
    if not old:
        density=density[:density.index('    float layer')]+('''    float2 sig=morph(pos,f);
    float3 u=float3(advect(pos.xz,1),pos.y).xzy;
    float3 b=structureAt(u*.089);
    float4 n=NoiseTex.SampleLevel(Wrap,u*float3(.115,.19,.115)+.047*b,0);
    float transfer=saturate((.54*n.y+.32*n.z+.14*n.w-(1-f.x))/max(.001,f.x));
    float envelope=profile(pos.y,1-.38*f.w,2.4+4.4*f.w,.23,.55);
    float erode=NoiseTex.SampleLevel(Wrap,u*.32+.31,0).z;
    float mass=transfer*envelope*lerp(1,saturate(erode*1.15),.55*(1-smoothstep(.35,.75,transfer)));
    mass*=lerp(1,lerp(.30,1,smoothstep(.35,.65,b.x+.5)),1-smoothstep(.30,.50,mass));
    MassOut[i]=float2(mass*6.2,sig.y);
}
''' if mode=='a2' else '    MassOut[i]=morph(pos,f);\n}\n')
    body+=density+part('float exitDistance','float highCloud')
    air=read('Air.hlsli' if mode.startswith('a') or mode=='light1' else ('Air5.hlsli' if mode=='tower' else 'Air2.hlsli'))+'\n'
    if mode.startswith('a') and mode in ['a2','a3','a4','a5','a6','a56']:
        body+=part('float highCloud','// Таблица')+air+part('[numthreads(4,4,4)]\nvoid Light','// Выход').replace('(i+.5)/6','(i+.5)/Mix')
        body+=part('float2 phaseOffset','float3 sky(float3 d)')+part('float3 optics')
    else:
        body+=part('float phase(','// Таблица')+air+read('Aerial.hlsli')+'\n'+read('Horizon.hlsli')+'\n'+read('Transport.hlsli')+'\n'+part('float2 project(float3 d,float angle,float pitch,float fov){','[numthreads(8,8,1)]')+part('float3 optics')
        if mode!='light1':
            body=body.replace('float3 sunRGB=lightColor();','float3 sunRGB=lightColor();CloudLight co=prepareCloud(mu);').replace('float3 c=cloudSource(v,mu);','float3 c=cloudSource(v,co);')
        body=body.replace('float3 color=m.lt.rgb+m.lt.w*boundary;',"""if(!clear&&d.y>0&&!(Flags&64)&&(mode(2)+mode(6)+mode(16)+mode(21)+mode(22)>0)){
        float t=exp(-iceTau(eye(),d,2*tan(.5*Fov)/H));
        float3 Ta=airT(d,min(140,(9-Y)/max(d.y,.025)));
        float3 ice=cloudSource(float4(1,0,sqrt(t),1),dot(d,lightDir()));
        boundary=t*boundary+(1-t)*(Ta*ice+skyL(d)*airFraction(d,Ta));
    }
    if(d.y>0&&d.y<.34&&!(Flags&64))boundary=distant(d,boundary);\n    float3 color=m.lt.rgb+m.lt.w*boundary;""")
        body=body.replace('vis*=smoothstep','float fd=0;vis*=exp(-iceTau(eye(),l,0)-outerTau(eye(),l,fd));vis*=smoothstep')
        body=body.replace("if(!clear&&dist<=exitDistance","if(!clear&&dist<=exitDistance")
        body=body.replace('    Result[id]=float4(max(0,color)*Exposure,shade);',read('Debug.hlsli'))
    if not mode.startswith('a'):
        body=body.replace('return float3(sin(.32)*cos(Sun),sin(Sun),cos(.32)*cos(Sun));','float az=(Flags&131072)?-1.24:(Flags&524288)?2.4:.32;return float3(sin(az)*cos(Sun),sin(Sun),cos(az)*cos(Sun));')
        body=body.replace("Lit.SampleLevel(Clamp,","readLight(").replace("float4 v=readLight(uv,0);","float4 v=Lit.SampleLevel(Clamp,uv,0);")
        import re
        body=re.sub(r"readLight\((.*?)\,0\)",r"readLight(\1)",body)
    return body
def bake(mode,version,exe='host'):
    d=Path('build')/version;d.mkdir()
    shutil.copyfile(Path('build')/exe/'Weather.exe',d/'Weather.exe')
    s=assemble(mode);(d/'Weather.hlsl').write_text(s,encoding='utf-8')
    with (d/'shader.log').open('w') as log:
        proc=subprocess.run(['Weather.exe','bake','Weather.hlsl'],cwd=d,executable=str((d/'Weather.exe').resolve()),stdout=log,stderr=subprocess.STDOUT)
    log=(d/'shader.log').read_text(errors='replace');print(version,proc.returncode,log[:1600] if proc.returncode else [l for l in log.splitlines() if 'warning' in l][:3],flush=True)
    proc.check_returncode()
if __name__=='__main__':
    for opt in sys.argv[1:]:bake(*opt.split(':'))
