from run import *
src=root/'src'
sys.path.insert(0,str(root))
from shape import form
def read(n):return (src/n).read_text(encoding='utf8')
def assemble(name):
 s=read('p7.hlsl')
 if name!='q1':s=form.transform(s)
 def sub(a,b):
  nonlocal s
  assert s.count(a)==1,a
  s=s.replace(a,b)
 def block(a,b,v):
  nonlocal s
  i=s.index(a);j=s.index(b,i)
  s=s[:i]+v+'\n'+s[j:]
 sub('#define PACKED 1','#define PACKED 0')
 sub('Texture3D<float4> Lit:register(t3);','''Texture3D<float4> Lit:register(t3);
Texture3D<float4> TransportLUT:register(t8);
Texture3D<float2> Fine:register(t9);
RWTexture3D<float2> FineOut:register(u12);''')
 # Для мелкой сетки ореол включает фильтр, деформацию и 12 центральных вокселей блока.
 sub('    if(mx>0)InterlockedMax(full,asuint(mx));','''    if(Options&32){
        int3 start=int3(g)*12-int3(96,0,84);
        [branch]if(all(start>=-12)&&all(start<=int3(192,72,192))){
            [unroll]for(uint k=idx;k<1024;k+=512){
                if(k<1000){
                    int3 c=start+2*int3(k%10,(k/10)%10,k/100)-3;
                    float2 fine=Fine.SampleLevel(Clamp,float3(c)/float3(192,72,192),0);
                    mx=max(mx,dot(fine,float2(1,1.12)));
                }
            }
        }
    }
    if(mx>0)InterlockedMax(full,asuint(mx));''')
 block('float4 massAt(float3 p){','// Среднее по восьми',read('Local.hlsli'))
 block('struct CloudLight{','// Эксперимент AP-3.',(root/'light/slab.hlsli').read_text(encoding='utf8')+read('Radiance.hlsli'))
 sub('cloudSource(float4(1,0,eff,exp(-min(tau,2.5)*.29)),mu)', 'source03(float4(1,0,eff,exp(-min(tau,2.5)*.29)),prepareCloud(mu),.5*tau*abs(d.y),d.y,1)')
 sub('cloudSource(float4(1,0,.5*sheetTau,1),dot(d,lightDir()))','source03(float4(1,0,.5*sheetTau,1),prepareCloud(dot(d,lightDir())),.5*sheetTau*abs(d.y),d.y,1)')
 block('float4 readLight(float3 uv){','float4 refineLayer','''float4 readLight(float3 uv){
    float4 v=Lit.SampleLevel(Clamp,uv,0);
    return float4(multilevel(origin+uv*extent,Mass.SampleLevel(Clamp,uv,0)),max(0,v.x),v.w);
}''')
 block('void Light(uint3 i:SV_DispatchThreadID){','    float3 l=lightDir();','''void Light(uint3 i:SV_DispatchThreadID){
    uint lw,lh,ld;
    LitOut.GetDimensions(lw,lh,ld);
    float3 p=origin+(i+.5)*extent/float3(lw,lh,ld);''')
 block('    float top=8-p.y;', 'float2 project(float3 d,float angle,float pitch,float fov);','''    float top=8-p.y;
    float below=0;
    [unroll]for(int h=0;h<8;h++){
        float x=(h+.5)/8;
        ambient+=sigmaOf(lightMass(p+float3(0,top*x*x,0)))*(top*x*.25);
        below+=sigmaOf(lightMass(p-float3(0,p.y*x*x,0)))*(p.y*x*.25);
    }
    LitOut[i]=float4(tau,below,ambient,exp(-ambient*.54));
}''')
 sub('sig=Mass.SampleLevel(Clamp,uvw(r),0).xy','sig=lightMass(r)')
 sub('Mass.SampleLevel(Clamp,uvw(r+offset),0).xy+Mass.SampleLevel(Clamp,uvw(r-offset),0).xy','lightMass(r+offset)+lightMass(r-offset)')
 sub('float4 v=readLight(uvw(p));\n    float blend=', '''float4 v=readLight(uvw(p));
    [branch]if(Options&16)v.xy=continuousMass(p).xy;
    float blend=''')
 sub('if(blend<.9999&&v.x>0)','if(blend<.9999&&!(Flags&1024))')
 sub('float base=lerp(v.x,w.x,.88);','''float base=lerp(v.x,w.x,.88);''')
 sub('    float anchor=adapt?0:start;', '''    // Поддержка уточнения меньше 30 м. Локальный шаг ограничен диапазоном.
    if(adapt&&(Options&16384)){stepKm=20./Steps;h0=.30;h1=.0022;}
    if(adapt&&(Options&65536)){stepKm=20./Steps;h0=.24;h1=.0017;}
    float anchor=adapt?0:start;''')
 sub('if(T<.00045&&!(Flags&16))break;', 'if(T<.00045&&!(Flags&16)&&!(Options&8192))break;')
 sub('    float3 d=ray(px+.5),o=eye(),sun=lightDir();','''    float3 d=ray(px+.5),o=eye(),sun=lightDir();
    if(Options&8388608){
        // Таблица независимой проверки. Выход — direct, MS near, MS far, T.
        float t=px.x%16,down=px.x/16,inc=(px.y%8+.5)/8,vy=(px.y/8+.5)/2-1;
        float z=inc*vy+.6*sqrt(saturate((1-inc*inc)*(1-vy*vy)));
        float tau=t*t*.24/inc;
        SampleLT m;
        m.lt=float4(.98*(.83*phase(z,.76)+.17*phase(z,-.27))*exp(-tau),
            slabMS(tau,down,inc,vy,z),slabMSFar(tau,down,inc,vy,z),exp(-tau));
        m.guide=float4(tau,down,inc,vy);
        if(direct)finish(px,m,m.lt,m.lt);else Raw[id]=m;
        return;
    }''')
 sub('float sigma=sigmaOf(v.xy);','''counts+=float3(s<7,s>=7&&s<14,s>=14);
        float sigma=sigmaOf(v.xy);''')
 sub('float3 c=cloudSource(v,co);','''float down=Lit.SampleLevel(Clamp,uvw(p),0).y;
            float lightLOD=(Options&4096)?smoothstep(8.,13.,s*scale)*(1-protect):0.;
            float3 c=source03(v,co,down,d.y,lightLOD);''')
 sub('    m.guide=0;', '    m.guide=float4(counts,blocks);')
 return s
if __name__=='__main__':
 for n in sys.argv[1:]:
  with (src/(n+'.hlsl')).open('x',encoding='utf8') as f:f.write(assemble(n))

