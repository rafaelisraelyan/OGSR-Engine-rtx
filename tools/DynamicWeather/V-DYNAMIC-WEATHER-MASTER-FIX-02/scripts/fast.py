from pathlib import Path
src=Path('src')
s=(src/'p4.hlsl').read_text(encoding="utf-8")
def sub(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
def block(a,b,v):
 i=s.index(a);j=s.index(b,i)
 sub(s[i:j],v)
# Полноразмерный путь без накопления и без расчёта неиспользуемых моментов.
# Сохраняем скалярный центр массы для AP. Это отдельная PSO только для raw.
block('void finish(uint2 px,','// Важность независима','''void finish(uint2 px,SampleLT cur,float4 lo,float4 hi){
    History[px.y*W+px.x]=cur;
}
''')
block('float4 transport(', 'void march(','''float4 transport(float3 p,float s,float mu,float3 sun,float scale,float bias,float protect){
    float4 v=readLight(uvw(p));
    float blend=smoothstep(14.5,20.5,s*scale-bias)*(1-protect);
    [branch]if(blend<.9999&&v.x>0){
        float ignored;
        v=refineLayer(p,v,importance(s,mu),sun,0,false,ignored);
    }
    [branch]if(blend>0)v.xy=lerp(v.xy,FarField.SampleLevel(Clamp,uvw(p),0).xy,blend);
    return v;
}
''')
sub('float footprintScale=2*tan(.5*Fov)/H;', '''float scale=clamp(tan(.5*Fov)/.56,.57,1.22);
    float bias=min(1.,mode(14)+mode(16)+mode(19))*5.;
    float protect=max(smoothstep(.91,.993,mu),max(.69*(1-smoothstep(.03,.25,sun.y)),float((Options&128)!=0)));
    if(!(Options&1))protect=1;''')
block('    float2 moment=0,mass=0;', '    float3 invD=', '    float moment=0;\n')
block('        float mid,refined;uint level;', '        float sigma=sigmaOf(v.xy);','        float4 v=transport(p,s,mu,sun,scale,bias,protect);\n')
block('            float2 w=weight*float2(1-mid,mid);', '            T*=tr;', '            moment+=weight*s;\n')
sub('float depth=(moment.x+moment.y)/max(1-T,1e-6);','float depth=moment/max(1-T,1e-6);')
block('    float muD=(moment.x+moment.y)', '    if(direct)finish(', '    m.guide=0;\n')
# Без изменения высоты выборки исключаем лишнюю выборку проекции вне окрестности диска.
sub('if(k>.01&&!(Flags&256)&&(!(Options&256)||(k>.73&&tr.x<4.2&&sigma>.01))){','if(k>.01&&!(Flags&256)&&(!(Options&256)||dot(sun,normalize(p-eye()))>.925)){')
sub('tr.x-=k*clamp(adj,-.54,.46)*((Options&256)?smoothstep(.73,.97,k)*(1-smoothstep(2.4,4.2,tr.x))*smoothstep(.01,.13,sigma):1);','tr.x-=k*clamp(adj,-.54,.46)*((Options&256)?smoothstep(.925,.99,dot(sun,normalize(p-eye()))):1);')
# При одинаковой системе координат дешевле передать постоянный для луча cosθ.
sub('bool layers,out float fraction)', 'bool layers,out float fraction,float mu)')
sub('refineLayer(p,v,k,sun,0,false,unused);','refineLayer(p,v,k,sun,0,false,unused,1.);')
sub('refineLayer(p,v,importance(s,mu),sun,0,false,ignored);','refineLayer(p,v,importance(s,mu),sun,0,false,ignored,mu);')
s=s.replace('dot(sun,normalize(p-eye()))','mu')
# Фиксируем оптимизированный путь для обычного неба. Пропуски не зависят от tau и T.
sub('if(!(Flags&2048)&&s>=nextBlock&&!slab&&!(Options&16))','if(!(Flags&2048)&&s>=nextBlock&&!slab)')
(src/'p5.hlsl').write_text(s,encoding='utf-8')

