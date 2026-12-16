// Важность независима от решения о частоте обновления света.
// Однородные участки на дальнем плане читают только кэшированные значения.
float farWeight(float s,float mu){
    float disk=smoothstep(.91,.993,mu);
    float grazing=1-smoothstep(.03,.25,lightDir().y);
    float protect=max(disk,max(.69*grazing,float((Options&128)!=0)));
    float scale=clamp(tan(Fov*.5)/.56,.57,1.22);
    return smoothstep(13.5,20.5,s*scale)*(1-protect);
}
float4 transport(float3 p,float s,float mu,float3 sun,out float mid,out uint level,out float refined){
    float4 v=readLight(uvw(p));
    float4 m=0;
    bool layers=(Options&8)&&mode(5)+mode(6)+mode(24)+mode(12)+mode(13)+mode(14)+mode(15)+mode(16)+mode(18)+mode(19)>0;
    if(layers||(Options&18)){m=massAt(p);v.xy=m.xy;}
    float ratio=m.z/max(.000001,m.x);
    float blend=0;
    if(Options&1)blend=farWeight(s,mu);
    level=blend>=.9999?2u:(s<7?0u:1u);
    refined=0;
    [branch]if(blend<.9999 && !(Flags&1024) && (v.x>0||Mix>6||!PACKED||(Options&50))){
        float k=importance(s,mu);
        float fraction;
        v=refineLayer(p,v,k,sun,ratio,layers,fraction);
        ratio=fraction;
        refined=1;
    }
    [branch]if(blend>0){
        float4 distantMass=FarField.SampleLevel(Clamp,uvw(p),0);
        float medium=lerp(ratio*v.x,min(distantMass.z,distantMass.x),blend);
        v.xy=lerp(v.xy,distantMass.xy,blend);
        ratio=medium/max(.000001,v.x);
    }
    mid=layers?saturate(ratio*v.x/max(1e-6,sigmaOf(v.xy))):step(3.35,p.y)*(mode(5)+mode(6)+mode(24));
    return v;
}
// Контрольная лента. Каждая нить независимо возвращает σ, локальный источник и ds.
// CPU сворачивает сегменты в FP64. Не используются цикл march, DDA, история или AP.
SampleLT probe(uint2 px){
    uint r=px.y;
    float2 pos=float2((r*47+23)%160,(r*31+11)%90)+.5;
    float2 q=(pos-float2(80,45))*float2(2,-2)*tan(Fov*.5)/90;
    float z=cos(Pitch)-q.y*sin(Pitch);
    float3 d=normalize(float3(q.x*cos(Yaw)+z*sin(Yaw),sin(Pitch)+q.y*cos(Pitch),z*cos(Yaw)-q.x*sin(Yaw)));
    float3 l=lightDir();float mu=dot(d,l);
    float ds=exitDistance(eye(),d)/Steps;
    float s=(px.x+.5)*ds;
    float3 p=eye()+s*d;
    float mid,refined;uint level;
    float4 v=transport(p,s,mu,l,mid,level,refined);
    float extinction=sigmaOf(v.xy);
    float3 c=cloudSource(v,mu);
    float3 src=(v.x*c+v.y*1.12*(c*.49+.088*lightColor()))/max(extinction,1e-7);
    SampleLT m;
    m.lt=float4(src,extinction);
    m.guide=float4(ds,s,v.z,mid);
    return m;
}

