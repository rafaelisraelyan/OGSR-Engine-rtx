// Пояс за внешней границей. Та же адвекция, упрощённые большие массы.
float outerTau(float3 o,float3 d,out float depth){
    float w=mode(1)+mode(3)+mode(6);
    float tau=0,dist=0;
    [branch]if(w>0&&o.y<3.12&&d.y>0&&d.y<.34&&!(Flags&32)){
        float start=max(exitDistance(o,d)-1.4,max(0,(.72-o.y)/d.y));
        float last=min(64,(3.12-o.y)/d.y);
        float ds=max(0,last-start)/32;
        [branch]if(ds>0){
            [loop]for(uint j=0;j<32;j++){
                float s=start+(j+.5)*ds;
                float3 p=o+d*s;
                float2 a=advect(p.xz,1);
                float y=p.y+s*s/12720;
                float3 shape=structureAt(float3(a.x*.047,y*.13,a.y*.047));
                float3 puffs=structureAt(float3(a.x*.112,y*.17,a.y*.112)+.051*shape.zxy);
                float mass=shape.x+.58*shape.y+.42*puffs.y+.21*puffs.x-.18-.151*mode(1);
                float h=profile(y,1.08+shape.z*.31,2.38+.71*shape.y-.34*mode(1),.24,.65);
                float density=h*smoothstep(-.05,.34,mass-.23*(1-h));
                float t=ds*density*smoothstep(start,start+2,s)*(1-smoothstep(42,64,s));
                tau+=t;dist+=s*t;
            }
        }
    }
    depth=dist/max(1e-5,tau);
    return w*tau*.68;
}
float3 distant(float3 d,float3 boundary){
    float depth=0;
    float tau=outerTau(eye(),d,depth);
    [branch]if(tau>0){
        float tr=exp(-tau);
        float3 c=cloudSource(float4(1,0,exp(-tau*.41),exp(-tau*.29)),dot(d,lightDir()));
        float3 through=airT(d,depth);
        boundary=boundary*tr+(1-tr)*(through*c+skyL(d)*airFraction(d,through));
    }
    return boundary;
}