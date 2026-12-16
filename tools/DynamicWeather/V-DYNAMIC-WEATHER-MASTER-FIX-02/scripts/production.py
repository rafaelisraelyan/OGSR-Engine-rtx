from pathlib import Path
src=Path('src')
from pathlib import Path
import sys
sys.path.insert(0,'.')
from shape import detail2
import compose as base
# Повторяем сборку, заменяя исключительно модуль форм Cu.
d={'__name__':'production'}
exec(Path('scripts/compose.py').read_text(encoding='utf8').replace('from shape import detail','from shape import detail2 as detail'),d)
sub=d['sub'];block=d['block']
# Промышленная гипотеза P3. Только равные Mass и Lit, 6/км.
block('float4 massAt(float3 p){','// Среднее по восьми','''float4 massAt(float3 p){return Mass.SampleLevel(Clamp,uvw(p),0);}
''')
# Внешний объём радиусом до 48 км, шаг 500×200×500 м, вместо повторного morph на каждом луче.
block('void Interior(uint3 i:SV_DispatchThreadID)','float4 massAt','''void Interior(uint3 i:SV_DispatchThreadID){
    if(i.y>=18)return;
    float3 p=float3(-48,0,-12)+(i+.5)*float3(.5,.2,.5);
    float2 a=advect(p.xz,1);
    float lo=.55*n2(a*.38)+.31*n2(a*.96+15.2)+.14*n2(a*2.7+6);
    float2 m=advect(p.xz,-1.45);
    float mid=.56*n2(m*.5)+.23*n2(m*1.6)+.21*(.5+.5*sin(m.x*3.1+m.y*1.3+3*n2(m*.48)));
    float layer;
    float density=morph(p,float4(lo-.235*mode(1),mid*mode(6),0,0),layer).x;
    if(!(Shape&8))density*=.52+2.64*smoothstep(.22,2.7,density);
    InnerOut[i]=float4(density,0,0,0);
}
''')
sub('float outerTau(float3 o,float3 d,out float depth){','float borderTau(float3 o,float3 d,out float depth,bool view){')
sub('float ds=max(0,last-start)/32;', 'uint n=view?64u:32u;\n        float ds=max(0,last-start)/n;')
sub('[loop]for(uint j=0;j<32;j++){','[loop]for(uint j=0;j<n;j++){')
sub('                float2 a=advect(p.xz,1);','''                float density=0;
                if(view&&(Options&2)){
                    p.y+=s*s/12720;
                    float3 uv=(p-float3(-48,0,-12))/float3(96,14.4,96);
                    uv.y=min(uv.y,17.5/72);
                    float mask=1-smoothstep(42,47,abs(p.x));
                    mask*=smoothstep(-12,-9,p.z);
                    density=NearField.SampleLevel(Clamp,uv,0).x*mask;
                }else{
                float2 a=advect(p.xz,1);''')
sub('float density=morph(p,float4(lo-.235*mode(1),mid,0,0),layer).x;', 'density=morph(p,float4(lo-.235*mode(1),mid,0,0),layer).x;')
sub('                float t=ds*density*','                }\n                float t=ds*density*')
sub('float3 distant(float3 d,float3 boundary){','''float outerTau(float3 p,float3 d,out float depth){return borderTau(p,d,depth,false);}
float3 distant(float3 d,float3 boundary){''')
sub('float tau=outerTau(eye(),d,depth);','float tau=borderTau(eye(),d,depth,true);')
sub('float3 c=cloudSource(float4(1,0,tau*.41,exp(-tau*.29)),dot(d,lightDir()));','''// Внутренний интеграл по столбу с затуханием по лучу наблюдения.
        float mu=dot(d,lightDir());
        float front=(1-exp(-1.41*tau))/(1.41*max(1e-6,1-tr));
        float back=(exp(-.41*tau)-tr)/(.59*max(1e-6,1-tr));
        float eff=tau<.001?.205*tau:-log(clamp(lerp(front,back,.5+.5*mu),1.e-10,1));
        float3 c=cloudSource(float4(1,0,eff,exp(-min(tau,2.5)*.29)),mu);''')
block('    uint halo=', '    if(mx>0)', '''    // Восемь центров одним чтением. Для неотрицательной плотности нуль
    // среднего возможен лишь при пустой поддержке с учётом точности фильтра.
    uint halo=(Options&1)?4u:2u;
    uint span=3u+halo;
    if(idx<span*span*span){
        uint3 offset=uint3(idx%span,(idx/span)%span,idx/(span*span));
        float3 pos=(float3(g*6+offset*2)+1.-halo)/(extent*6);
        float2 density=Mass.SampleLevel(Clamp,pos,0).xy;
        mx=dot(density,float2(1,1.12));
    }
''')
block('    if(idx==0){\n        float3 lo=', 'float3 detailPosition(float3 p);','    if(idx==0)MaxOut[g]=asfloat(full);\n}\n')
sub('bool layers=(Options&8)&&mode(5)+mode(6)+mode(24)+mode(12)+mode(13)+mode(14)+mode(15)+mode(16)+mode(18)+mode(19)>0;', 'bool layers=(Options&8)!=0;')
sub('if(layers||(Options&18)){m=massAt(p);v.xy=m.xy;}','if(layers)m=massAt(p);')
sub('[branch]if(layers||(Options&18)){other=massAt(p+bend);w.xy=other.xy;}','[branch]if(layers)other=massAt(p+bend);')
sub('(v.x>0||Mix>6||!PACKED||(Options&50))','v.x>0')
sub('smoothstep(13.5,20.5,s*scale)','smoothstep(14.5,20.5,s*scale-min(1.,mode(14)+mode(16)+mode(19))*5.)')
sub('if(k>.01&&!(Flags&256)){','if(k>.01&&!(Flags&256)&&(!(Options&256)||k>.73)){')
sub('if(T<.00001&&!(Flags&16))break;', 'if(T<.0003&&!(Flags&16))break;')
sub('if((Flags>>21)==20){History[id]=probe(px);return;}','')
sub('float2 sig=Mass.SampleLevel(Clamp,uvw(r),0).xy;evaluations++;','float2 sig=0;\n        if(sub<1){sig=Mass.SampleLevel(Clamp,uvw(r),0).xy;evaluations++;}')
sub('float sub=exact||n==48?0:smoothstep(.12,.95,k);','if(!exact&&n==12&&l.y<.34)n=24;\n    float sub=n!=12?0:smoothstep(.12,.95,k);')
# Отключаем произвольное учебное поле и режим контрольных проб в быстрых PSO.
block('// Контрольная лента.', 'void march(','')
sub('if(Options&2048)c=float3(.28,.61,.09);','')
sub('float3 src=(Options&2048)?c:', 'float3 src=')
s='#define PACKED 1\n'+d['s']
(src/'p3.hlsl').write_text(s,encoding='utf8')

