    Result[id]=float4(max(0,color)*Exposure,shade);
    uint dbg=Flags>>21;
    if((dbg>=1&&dbg<=3)||dbg==12||dbg==16)Result[id]=m.lt;
    if(dbg==4||dbg==5||dbg==6||dbg==7||dbg==8||dbg==9){
        float3 u=float3(pixel.x/W,1-pixel.y/H,.52);
        if(dbg==5||dbg==7||dbg==8||dbg==9)u=float3(pixel.x/W,.012,pixel.y/H);
        float4 v=Lit.SampleLevel(Clamp,u,0);
        float3 p=origin+extent*u;
        float3 l=lightDir();
        float k=importance(length(p-eye()),dot(normalize(p-eye()),l));
        float a=Bounds.Load(int4(int3(u*extent*Mix/6),0));
        if(dbg==4)Result[id]=float4(v.x,v.y,v.z,v.w);
        if(dbg==5)Result[id]=float4(v.z,v.y,Field.SampleLevel(Clamp,u,0).w,v.w);
        if(dbg==6)Result[id]=float4(k,a*.1,saturate(v.x),1);
        if(dbg==7)Result[id]=float4(k,1-k,saturate(1-v.z),v.z);
        if(dbg==8){
            float df=0;float len=exitDistance(p,l),tau=iceTau(p,l,0)+outerTau(p,l,df),beyond=0;
            [loop]for(uint j=0;j<96;j++){
                float s=len*(j+.5)/96;
                float2 coeff=Mass.SampleLevel(Clamp,uvw(p+l*s),0);
                float dt=sigmaOf(coeff)*(len/96);
                tau+=dt;if(s>7.968)beyond+=dt;
            }
            Result[id]=float4(v.z,exp(-tau),beyond,exp(beyond-tau));
        }
        if(dbg==9)Result[id]=float4(v.z,v.y,iceTau(p,l,0),m.guide.w);
    }
    if(dbg==10)Result[id]=float4(m.guide.w,m.guide.z,1-m.lt.w,m.lt.w);
    if(dbg==11)Result[id]=Field.SampleLevel(Clamp,float3(pixel.x/W,.5,pixel.y/H),0);

    if(dbg==13||dbg==14){
        float3 u=float3(pixel.x/W,(.5+F)/(8*Mix),pixel.y/H);
        float4 v=readLight(u);
        float3 p=origin+extent*u;
        float4 fine=v;
        if(v.x>0)fine=refine(p,v,importance(length(p-eye()),dot(d,lightDir())),lightDir());
        Result[id]=dbg==14?float4(v.w,v.x,v.y,v.z):float4(v.x,fine.x,v.z,fine.z);
    }
    if(dbg==15){
        float3 p=eye()+d*min(exitDistance(eye(),d),15);
        float3 border=abs(p-origin-extent*.5)/(extent*.5);
        Result[id]=float4(max(border.x,border.z),saturate(1-m.lt.w),float((F>0&&Dt==0)?F:0)/24,1);
    }
