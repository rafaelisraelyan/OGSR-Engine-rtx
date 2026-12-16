from run import *
src=root/'src'
s=(src/'q2.hlsl').read_text(encoding='utf8')
def sub(a,b):
 global s
 assert s.count(a)==1,a
 s=s.replace(a,b)
sub('float3 sky(float3 d){\n    float pixelSize=', '''// Нормировка интеграла по телесному углу с косинусом, включая зону AA.
// Использовать FP32 до общей предэкспозиции. Белую точку и экспозицию кадра не менять.
float diskL(float R,float a){
    float r2=R*R,a2=a*a,b=R+a,b2=b*b;
    float m2=r2+.2*a2,m4=r2*r2+1.2*r2*a2+(3./35.)*a2*a2;
    if(a>R){
        m2=3*b2*b2/(16*a*a2)*((a-R)/3+b/5);
        m4=3*b2*b2*b2/(24*a*a2)*((a-R)/5+b/7);
    }
    return 4*solarUnit/max(1e-10,m2-.25*m4);
}
float3 sky(float3 d){
    float pixelSize=''')
sub('float flux=12000*solar+12000*moon*lunarGain();','float flux=diskL(.00465,aa)*solar+diskL(.00452,aa)*moon*lunarGain();')
# Верхняя оценка поддержки вейвлетов. Результат в свободном Z сетки Lit.
sub('    LitOut[i]=float4(tau,below,ambient,exp(-ambient*.54));','''    // Индекс i описывает куб между центрами i и i+1. Сдвиг каждой оси <=0.162 км.
    float hull=1;
    if((Options&2097152)&&lw==192){
        hull=0;
        [unroll]for(uint j=0;j<8;j++){
            float3 q=float3(j&1,(j>>1)&1,j>>2);
            hull=max(hull,sigmaOf(Mass.SampleLevel(Clamp,(i+2*q)/(6*extent),0)));
        }
        int3 a0=(int3(i)-int3(48,0,42))*2;
        [branch]if((Options&32)&&hull==0&&all(a0>=-6)&&all(a0<=int3(196,76,196))){
            [loop]for(uint k=0;k<64;k++){
                float3 uv=(a0-1+2*float3(k&3,(k>>2)&3,k>>4))/float3(192,72,192);
                hull=max(hull,sigmaOf(Fine.SampleLevel(Clamp,uv,0)));
                if(hull>0)break;
            }
        }
        hull=hull>0?1:0;
    }
    LitOut[i]=float4(tau,below,hull,exp(-ambient*.54));''')
sub('    float4 v=readLight(uvw(p));\n    [branch]if(Options&16)v.xy=continuousMass(p).xy;', '''    float3 tc=uvw(p);
    float4 cache=Lit.SampleLevel(Clamp,tc,0);
    float4 v=float4(0,0,max(0,cache.x),cache.w);''')
sub('    [branch]if(blend<.9999&&!(Flags&1024)){','''    // Не опускаем вклад FarField, если ближняя поддержка пустая.
    [branch]if(blend<.9999){
        bool occupied=true;
        if((Options&2097152)&&!(Options&16)){
            uint lw,lh,ld;
            Lit.GetDimensions(lw,lh,ld);
            int3 cell=(int3)floor((p-origin)*6-.5);
            [branch]if(lw==192&&all(cell>=0)&&all(cell<int3(191,47,191)))
                occupied=Lit.Load(int4(cell,0)).z>0;
        }
        [branch]if(occupied){
            v.xy=multilevel(p,Mass.SampleLevel(Clamp,tc,0));
            [branch]if(Options&16)v.xy=continuousMass(p).xy;
            if(!(Flags&1024)){''')
sub('        v=refineLayer(p,v,importance(s,mu),sun,0,false,ignored,mu);','''        v=refineLayer(p,v,importance(s,mu),sun,0,false,ignored,mu);
            }
        }''')
# При полном far-пути не читать плотность повторно. Узкое поле зрения и яркие источники сохраняют приоритет.
sub('    float blend=smoothstep(14.5,20.5,s*scale-bias)*(1-protect);','''    float blend=smoothstep(14.5,20.5,s*scale-bias)*(1-protect);
    if(Options&1048576)blend=smoothstep(10.,16.,s*scale-bias)*(1-protect);''')
sub('        counts+=float3(s<7,s>=7&&s<14,s>=14);','''        counts+=float3(s<7,s>=7&&s<14,s>=14);
        if(Options&4194304){
            float dFar=(Options&1048576)?16.:20.5;
            refines+=(s*scale-bias>=dFar&&protect==0)?1u:0u;
        }''')
sub('    m.guide=float4(counts,blocks);','    m.guide=float4(counts,(Options&4194304)?refines:blocks);')
with (src/'q3.hlsl').open('x',encoding='utf8') as f:f.write(s)
