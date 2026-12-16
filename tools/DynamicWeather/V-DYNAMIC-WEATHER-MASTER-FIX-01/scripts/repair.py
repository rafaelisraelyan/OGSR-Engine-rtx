from variants import *
from lab import *
def patch(ver,s):
 d=Path('build')/ver;d.mkdir()
 shutil.copyfile(Path('build/final/Weather.exe'),d/'Weather.exe')
 (d/'Weather.hlsl').write_text(s)
 with (d/'shader.log').open('w') as log:
    subprocess.run([str((d/'Weather.exe').resolve()),'bake','Weather.hlsl'],cwd=d,stdout=log,stderr=subprocess.STDOUT,check=True)
 print([l for l in (d/'shader.log').read_text(errors='replace').splitlines() if 'warning' in l][:3])
def variant():
 s=read('Weather.hlsl')
 # Ореол из трёх ячеек даже для reference при шаге 83 м. Повторяем 8³ по нескольким порциям.
 a=s.index('    int3 p=clamp(int3(g*6+l)-1');b=s.index('    GroupMemoryBarrierWithGroupSync();',a)
 s=s[:a]+'''    float mx=0;
    uint halo=Mix==6?2u:3u;
    uint span=6u+2u*halo;
    [loop]for(uint v=idx;v<span*span*span;v+=512u){
        uint3 offset=uint3(v%span,(v/span)%span,v/(span*span));
        int3 p=clamp(int3(g*6+offset)-int(halo),0,int3(extent*Mix)-1);
        float2 density=Mass.Load(int4(p,0));
        mx=max(mx,density.x+density.y*1.12);
    }
    if(mx>0)InterlockedMax(full,asuint(mx));
'''+s[b:]
 s=s.replace('if(v.x>0&&!(Flags&1024))','if(!(Flags&1024))').replace('sigma*=smoothstep(0,.082,v.x);','sigma*=smoothstep(0,.41,base);')
 # Пропуск только после полного выхода за пределы нулевого блока.
 s=s.replace('max(1,floor((nextBlock-s)/stepKm));continue;', 'max(1,ceil((nextBlock-s)/stepKm));nextBlock=-1;continue;')
 s=s.replace('if(v.x>0)fine=refine','fine=refine')
 s=s.replace('float lower=A==5||A==24?2.45:((A==1||A==3||A==6)?.85:.11);','float lower=A==5||A==24?2.34:((A==1||A==3||A==6)?.74:0);').replace('?5.32:4.08','?5.43:4.19')
 return s
def balanced():
 s=variant()
 s=s.replace('LitOut[i]=float4(a,',"""// В сетке 6 на км warp < одного вокселя по каждой оси. 8 линейных чтений
    // покрывают 27 исходных центров. Малая метка хранит поддержку, а не новый облачный слой.
    if(a.x==0&&Mix==6){
        float support=0;
        [unroll]for(uint bit=0;bit<8;bit++){
            float3 offset=(float3(bit&1,(bit>>1)&1,bit>>2)-.5)/6;
            support+=Mass.SampleLevel(Clamp,uvw(p+offset),0).x;
        }
        if(support>0)a.x=.00006103515625;
    }
    LitOut[i]=float4(a,""")
 s=s.replace('if(!(Flags&1024)){','if((v.x>0||Mix>6)&&!(Flags&1024)){')
 s=s.replace('float cells=structureAt(float3(p*.185,.67)).y;',"""float3 patch=structureAt(float3((p+1.8*curl.xy+.78*a.xz)*float2(.155,.22),.67));
    float cells=.41*patch.y+.33*patch.x+.27*patch.z+.28*b.x+.16*a.y;""")
 s=s.replace('.018+.12*fine*smoothstep(-.01,.26,cells)', '.008+.16*fine*smoothstep(-.05,.24,cells)*smoothstep(-.32,.19,z.x+curl.y)')
 a=s.index('    if(!(Flags&16)&&!slab)stepKm')
 b=s.index('    float jitter',a)
 s=s[:a]+"""    bool adapt=!(Flags&16)&&!slab;
    if(adapt)stepKm*=1-.15*smoothstep(.86,1,mu);
    float h0=adapt?.46:1,h1=adapt?.0145:0;
    float anchor=adapt?0:start;
    """+s[b:]
 a=s.index('    float baseIndex=0;')
 b=s.index('        float s=t+jitter',a)
 s=s[:a]+"""    float baseIndex=adapt?max(0,floor((2*start/(sqrt(h0*h0+4*h1*start)+h0))/stepKm)):0;
    [loop]while(baseIndex<6144){
        float x=baseIndex*stepKm;
        float t=anchor+x*(h0+h1*x);
        if(t>=end)break;
        float ds=min(stepKm*(h0+h1*(2*x+stepKm)),end-t);
    """+s[b:]
 s=s.replace('baseIndex+=max(1,ceil((nextBlock-s)/stepKm));nextBlock=-1;continue;',"""float target=nextBlock-anchor;
                float idx=floor(2*target/(sqrt(h0*h0+4*h1*target)+h0)/stepKm);
                baseIndex=max(baseIndex+1,idx);nextBlock=-1;continue;""")
 return s
if __name__=='__main__':
 print(budget());patch('r13',variant())
 rows=Path('runs/r12/jobs.txt').read_text().splitlines()
 run('r13','r13',rows)
 convert('r13')
