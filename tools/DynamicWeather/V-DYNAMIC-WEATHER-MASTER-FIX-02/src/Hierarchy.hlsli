// Все координаты мировые. Огибающая 16×6×16 км неподвижна на этом участке карты.
static const float3 boxLo=float3(-8,0,1),boxSize=float3(16,6,16);
float boxWeight(float3 p){
    float3 q=p-boxLo;
    float3 border=min(q,boxSize-q);
    return smoothstep(.08,.84,min(border.x,min(border.y,border.z)));
}
float4 continuousMass(float3 p){
    float3 uv=uvw(p);
    float4 f=Field.SampleLevel(Clamp,float3(uv.x,.5,uv.z),0);
    float layer;
    float2 m=morph(p,f,layer);
    float convective=saturate(mode(1)+mode(3)+mode(6)+mode(12)+mode(13)+mode(14)+mode(15)+mode(16)+mode(18)+mode(19));
    float strength=(Shape&8)?1:lerp(1, .52+2.64*smoothstep(.22,2.7,m.x),convective);
    return float4(m.x*strength,m.y,layer*strength,m.x);
}
[numthreads(4,4,4)]
void Density(uint3 i:SV_DispatchThreadID){MassOut[i]=continuousMass(origin+(i+.5)/Mix);}
[numthreads(4,4,4)]
void Interior(uint3 i:SV_DispatchThreadID){InnerOut[i]=continuousMass(boxLo+(i+.5)/12);}
float4 massAt(float3 p){
    [branch]if(Options&16)return continuousMass(p);
    float4 m=Mass.SampleLevel(Clamp,uvw(p),0);
    [branch]if(Options&2){
        float w=boxWeight(p);
        [branch]if(w>0)m=lerp(m,NearField.SampleLevel(Clamp,(p-boxLo)/boxSize,0),w);
    }
    return m;
}
// Среднее по восьми точкам с сохранением вклада в оптическую толщину.
// У дальнего пути нет повторного domain warp и повторной выборки света.
[numthreads(4,4,4)]
void Prefilter(uint3 i:SV_DispatchThreadID){
    float4 m=0;
    [unroll]for(uint j=0;j<8;j++){
        float3 o=float3(j&1,(j>>1)&1,j>>2);
        float3 p=origin+(i*2+o+.5)/6;
        float4 v=Mass.SampleLevel(Clamp,uvw(p),0);
        float3 a=structureAt(detailPosition(p)*.345+.71);
        float chip=.45*a.z;
        v.x=max(0,v.x*(1.18+1.17*chip)-.43+chip*1.31)*smoothstep(0,.41,v.x);
        m+=v;
    }
    FarOut[i]=m*.125;
}

