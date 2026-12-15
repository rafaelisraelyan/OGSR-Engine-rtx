// Мировой объём 16×6×16 км, шаг 83 м. Узлы не переезжают при движении камеры.
// Мелкий уровень хранит остаток только там, где он меняет потенциальное поглощение.
[numthreads(4,4,4)]
void Nested(uint3 i:SV_DispatchThreadID){
    float3 p=boxLo+(i+.5)/12;
    float2 parent=Mass.SampleLevel(Clamp,uvw(p),0);
    float2 fine=continuousMass(p).xy;
    float2 deficit=abs(fine-parent);
    float3 h=float3(1./12,0,0);
    float2 slope=abs(Mass.SampleLevel(Clamp,uvw(p+h.xyz),0)-Mass.SampleLevel(Clamp,uvw(p-h.xyz),0));
    slope+=abs(Mass.SampleLevel(Clamp,uvw(p+h.yxz),0)-Mass.SampleLevel(Clamp,uvw(p-h.yxz),0));
    slope+=abs(Mass.SampleLevel(Clamp,uvw(p+h.yzx),0)-Mass.SampleLevel(Clamp,uvw(p-h.yzx),0));
    float change=dot(deficit+.125*slope,float2(1,1.12))/12.;
    float gate=(Options&262144)?1:smoothstep(.0001,.001,change);
    FineOut[i]=lerp(parent,fine,gate);
}
float2 multilevel(float3 p,float2 base){
    [branch]if(Options&32){
        float w=boxWeight(p);
        [branch]if(w>0)base=lerp(base,Fine.SampleLevel(Clamp,(p-boxLo)/boxSize,0),w);
    }
    return base;
}
float2 lightMass(float3 p){
    float2 base=Mass.SampleLevel(Clamp,uvw(p),0);
    [branch]if(Options&512)base=multilevel(p,base);
    return base;
}
float4 massAt(float3 p){
    float2 base=Mass.SampleLevel(Clamp,uvw(p),0);
    return float4(multilevel(p,base),0,0);
}

