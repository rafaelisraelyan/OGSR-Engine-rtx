from pathlib import Path
import sys,hashlib,re
sys.path.insert(0,'.')
from light import split
from shape import detail
src=Path('src')
def read(n):return (src/n).read_text(encoding='utf8')
r=read('R18.hlsl')
assert hashlib.sha256((src/'R18.hlsl').read_bytes()).hexdigest()=='bddd92c5d7047619952292a002b848dbbf4e09d162d6f90fa6c75f37ced9b144'
s=detail.apply(split.apply(r))
def sub(old,new):
 global s
 assert s.count(old)==1,old
 s=s.replace(old,new)
def block(a,b,v):
 i=s.index(a);j=s.index(b,i)
 sub(s[i:j],v)
sub('float Inner,Y,PY,Lighting;','float Inner,Y,PY,Lighting;\n    uint Filter,Shape,Options,Band;')
sub('Texture3D<float2> Mass:', 'Texture3D<float4> Mass:')
sub('RWTexture3D<float2> MassOut:', '''Texture3D<float4> FarField:register(t6);
Texture3D<float4> NearField:register(t7);
RWTexture3D<float4> FarOut:register(u10);
RWTexture3D<float4> InnerOut:register(u11);
RWTexture3D<float4> MassOut:''')
s=s.replace('Mass.Load(int4(p,0));','Mass.Load(int4(p,0)).xy;').replace('Mass.Load(int4(i,0));','Mass.Load(int4(i,0)).xy;')
s=re.sub(r'Mass\.SampleLevel\(Clamp,(uvw\([^\n;]+?\)|uv),0\)(?!\.)',r'Mass.SampleLevel(Clamp,\1,0).xy',s)
sub('float2 morph(float3 pos,float4 f){','float2 morph(float3 pos,float4 f,out float layer){\n    layer=0;')
sub('cloud+=h*middle*(1.71-.62*ns-.83*asLayer);','layer=h*middle*(1.71-.62*ns-.83*asLayer);cloud+=layer;')
sub('uint halo=Mix==6?2u:3u;','uint halo=(Options&1)?uint(ceil(.42*Mix+.5)):(Mix==6?2u:3u);')
sub('if(idx==0)MaxOut[g]=asfloat(full);','''if(idx==0){
        float3 lo=origin+float3(g*6)/Mix;
        bool inner=(Options&2)&&all(lo+6/Mix>float3(-8.2,-.2,.8))&&all(lo<float3(8.2,6.2,17.2));
        MaxOut[g]=inner?max(1.,asfloat(full)):asfloat(full);
    }''')
block('[numthreads(4,4,4)]\nvoid Density','float exitDistance','float3 detailPosition(float3 p);\n'+read('Hierarchy.hlsli')+'\n')
sub('float4 refine(float3 p,float4 v,float k,float3 sun) {','float4 refineLayer(float3 p,float4 v,float k,float3 sun,float ratio,bool layers,out float fraction) {')
sub('float base=lerp(v.x,w.x,.88);','''float4 other=0;
    [branch]if(layers||(Options&18)){other=massAt(p+bend);w.xy=other.xy;}
    float base=lerp(v.x,w.x,.88);
    fraction=saturate(lerp(v.x*ratio,other.z,.88)/max(1e-6,base));''')
sub('[numthreads(4,4,4)]\nvoid Light','''float4 refine(float3 p,float4 v,float k,float3 sun){
    float unused;
    return refineLayer(p,v,k,sun,0,false,unused);
}
[numthreads(4,4,4)]
void Light''')
sub('void march(uint2 px,bool direct){',read('Transport.hlsli')+'\nvoid march(uint2 px,bool direct){')
sub('float end=exitDistance(o,d);','''float end=exitDistance(o,d);
    if((Flags>>21)==20){History[id]=probe(px);return;}
    if(Band>0)end=min(end,Band==1?7.:Band==2?14.:21.);''')
sub('float h0=adapt?.46:1,h1=adapt?.0145:0;', '''float h0=adapt?.46:1,h1=adapt?.0145:0;
    if(adapt&&(Options&4)){
        float guard=max(smoothstep(.86,1,mu),1-smoothstep(.03,.25,sun.y));
        h0=lerp(.53,.46,guard);
        h1=lerp(.029,.0145,guard);
    }''')
sub('uint samples=0,refines=0,blocks=0;','uint samples=0,refines=0,blocks=0;float3 counts=0;')
sub('if(!(Flags&2048)&&s>=nextBlock&&!slab)','if(!(Flags&2048)&&s>=nextBlock&&!slab&&!(Options&16))')
block('        float4 v=readLight(uvw(p));\n        samples++;','        float sigma=sigmaOf(v.xy);','''        float mid,refined;uint level;
        float4 v=transport(p,s,mu,sun,mid,level,refined);
        samples++;refines+=uint(refined);
        fine+=refined*importance(s,mu);
        counts+=float3(s<7,s>=7&&s<14,s>=14);
        if(debug==18)counts+=float3(level==0,level==1,level==2)-float3(s<7,s>=7&&s<14,s>=14);
''')
sub('            float mid=step(3.35,p.y)*(mode(5)+mode(6)+mode(24));','')
sub('if(!slab){\n        float depth','if(!slab&&!(Options&64)){\n        float depth')
sub('if(debug==16)m.lt=', 'if(debug==17||debug==18)m.lt=float4(counts,refines);\n    if(debug==16)m.lt=')
sub('if((dbg>=1&&dbg<=3)||dbg==12||dbg==16)','if((dbg>=1&&dbg<=3)||dbg==12||dbg==16||dbg==17||dbg==18||dbg==20)')
sub('float conf=.56*norm*saturate(1-conflict*1.9)/(1+.34*spread);','''float conf=.56*norm*saturate(1-conflict*1.9)/(1+.34*spread);
                if(Options&8){
                    // Сходимость проверяется на независимой последовательности.
                    // При конфликте ярусов, быстром движении и у границ LOD доверие убывает.
                    float drift=length(sampleAt-px);
                    float lodJump=abs(farWeight(expected.x,dot(d,lightDir()))-farWeight(cur.guide.x,dot(d,lightDir())));
                    float4 limit=.025*abs(cur.lt)+.001;
                    prev=clamp(prev,max(lo,cur.lt-limit),min(hi,cur.lt+limit));
                    conf*=saturate(1-drift*.28)*saturate(1-lodJump*6)*saturate(1-spread*.34);
                }''')
# Новое продолжение за пределы домена читает ту же морфологию Cu.
block('                float2 a=advect(p.xz,1);','                float t=ds*density*','''                float2 a=advect(p.xz,1);
                p.y+=s*s/12720;
                float lo=.55*n2(a*.38)+.31*n2(a*.96+15.2)+.14*n2(a*2.7+6);
                float mid=0;
                float2 m=advect(p.xz,-1.45);
                if(mode(6)>0)mid=.56*n2(m*.5)+.23*n2(m*1.6)+.21*(.5+.5*sin(m.x*3.1+m.y*1.3+3*n2(m*.48)));
                float layer;
                float density=morph(p,float4(lo-.235*mode(1),mid,0,0),layer).x;
                if(!(Shape&8))density*=.52+2.64*smoothstep(.22,2.7,density);
''')
sub('// Пояс за внешней границей. Та же адвекция, упрощённые большие массы.', '// Пояс Cu за внешней границей с атмосферной кривизной и тем же генератором форм.')
# Для раздельных измерений одно и то же расстояние до горизонта.
sub('void finish(uint2 px,','float farWeight(float s,float mu);\nvoid finish(uint2 px,')
sub('float3 c=cloudSource(v,co);','float3 c=cloudSource(v,co);if(Options&2048)c=float3(.28,.61,.09);')
sub('float3 src=(v.x*c+v.y*1.12*(c*.49+.088*sunRGB))/max(sigma,1e-7);','float3 src=(Options&2048)?c:(v.x*c+v.y*1.12*(c*.49+.088*sunRGB))/max(sigma,1e-7);')
if __name__=='__main__':
 for name,packed in [('s1',0),('p2',1)]:
  f=src/(name+'.hlsl')
  code='#define PACKED '+str(packed)+'\n'+s
  if f.exists():assert read(f.name)==code
  else:f.write_text(code,encoding='utf8')

