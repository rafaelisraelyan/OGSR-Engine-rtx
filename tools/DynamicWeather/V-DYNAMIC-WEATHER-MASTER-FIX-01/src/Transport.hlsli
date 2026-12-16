// Верхний слой задан вертикальной оптической толщиной. Источник, приёмник и камера видят одно поле.
float iceTau(float3 o,float3 d,float px) {
    float ci=mode(2)+.55*mode(6)+.28*mode(16),cs=mode(21),cc=mode(22);
    float enabled=step(.00001,ci+cs+cc)*step(.00001,d.y);
    float h=max(.025,d.y);
    float2 p=advect(o.xz+d.xz*(9-o.y)/h,2.4);
    float2 q=float2(.78*p.x+.63*p.y,-.63*p.x+.78*p.y);
    float footprint=px*(9-o.y)/(h*h);
    float3 z=structureAt(float3(q*.016,.34));
    float3 curl=structureAt(float3(q*.048,.1)+.056*z);
    float2 strand=q+float2(2.42*z.y+.41*curl.y,2.1*z.x+.41*curl.x+.14*curl.z);
    float3 a=structureAt(float3(strand*float2(.036,.074),.35));
    float3 b=structureAt(float3(strand*float2(.067,.174)+a.x*.15,.69));
    float3 wisps=structureAt(float3(strand*float2(.095,.58)+.085*b.xy,.89));
    float fine=1-smoothstep(.03,.29,footprint);
    float base=1-smoothstep(.24,1.3,footprint);
    float3 streak=structureAt(float3(q*float2(.125,.21)+.05*curl.xz,.73));
    float w=.54*z.x+.4*curl.x+.17*curl.z+base*(.14*a.y+.29*a.x+.27*b.x+.14*streak.y)+fine*(.16*b.y+.17*wisps.y+.11*wisps.x+.11*streak.x);
    float cells=structureAt(float3(p*.185,.67)).y;
    float tau=ci*.082*smoothstep(-.13,.54,w)*saturate(.64+.47*b.x+fine*(.38*wisps.y+.45*streak.x))+
              cs*(.076+.065*z.x+.044*w)+cc*(.018+.12*fine*smoothstep(-.01,.26,cells));
    return enabled*max(0,tau)*smoothstep(.085,.35,h)/max(.37,h);
}
float sigmaOf(float2 a){return a.x+1.12*a.y;}
// Непрерывный вес детализации по угловому следу, расстоянию и положению источника.
float importance(float s,float cosTheta) {
    
    float footprint=s*2*tan(.5*Fov)/H;
    return (Flags&8192)?1:1-smoothstep(.55,1.9,s*.055+min(.9,footprint*8)-.32*smoothstep(.8,1,cosTheta));
}
float3 detailPosition(float3 p){
    float storm=(mode(14)+mode(16)+mode(19));
    float2 a=advect(p.xz,lerp(lerp(1,1.1-1.82*smoothstep(-1,4,p.x),storm),-1.45,step(3.35,p.y)*(mode(5)+mode(6)+mode(24))));
    return float3(a.x,p.y,a.y);
}
// Отрицательное смещение плотности на краях не рождает массу в пустом блоке.
float4 readLight(float3 uv){
    float4 v=Lit.SampleLevel(Clamp,uv,0);
    v.z*=v.z;v.z*=v.z;
    return v;
}
float4 refine(float3 p,float4 v,float k,float3 sun) {
    float3 q=detailPosition(p);
    float3 a=structureAt(q*.345+.71);
    float3 b=structureAt(q.zxy*.756+.133*a+.17);
    float3 bend=.24*a+.063*b;
    float chip=.47*b.y+.17*b.x+.45*a.z;
    [branch]if(k>.01){
        float3 c=structureAt(q.yzx*1.83+.18*b+.091*a);
        bend+=k*.021*c;
        chip+=k*(.17*c.y+.08*c.z+.06*c.x);
    }
    float4 w=Lit.SampleLevel(Clamp,uvw(p+bend),0);
    float base=lerp(v.x,w.x,.88);
    float sigma=max(0,base*(1.18+1.17*chip)-.43+chip*1.31);
    sigma*=smoothstep(0,.082,v.x);
    float2 tr=lerp(v.zw,w.zw,.85);
    if(!(Flags&16384)){
        // Предсказание поправки к локальному столбу с ограничением оптической толщины.
        tr*=exp(clamp((base-sigma)*float2(.19,.095),-.62,.47));
        [branch]if(k>.01&&!(Flags&256)){
            float3 r=p+.116*sun;
            float2 mass=Mass.SampleLevel(Clamp,uvw(r),0);
            float3 f=structureAt((q+.116*sun)*.345+.71);
            float projected=Mass.SampleLevel(Clamp,uvw(r+.43*f),0).x;
            float adj=(mass.x-max(0,projected*(1+.79*f.z)-.23))*.148;
            tr.x*=exp(k*clamp(adj,-.54,.46));
        }
    }else tr=v.zw;
    return float4(sigma,v.y,saturate(tr));
}
[numthreads(4,4,4)]
void Light(uint3 i:SV_DispatchThreadID){
    float3 p=origin+(i+.5)/Mix;
    float2 a=Mass.Load(int4(i,0));
    float3 l=lightDir();
    bool receiver=i.y<2;
    float dist=length(p-eye());
    float focus=dot(l,(p-eye())/max(.001,dist));
    float k=importance(dist,focus);
    float limit=exitDistance(p,l);
    bool exact=(Flags&4096)!=0;
    uint n=exact?96u:((Flags&32768)||receiver?48u:12u);
    float sub=exact||n==48?0:smoothstep(.12,.95,k);
    if(Flags&262144){n=10;sub=0;}
    if((Flags&256)&&!receiver&&!exact){n=12u;sub=0;}
    float zFar=0;
    float tau=0,ambient=0;
    [branch]if(mode(2)+mode(6)+mode(16)+mode(21)+mode(22)>0)tau=iceTau(p,l,0);
    [branch]if(l.y<.34&&p.y<3.12)tau+=outerTau(p,l,zFar);
    // Световой путь до выхода из области. Квадратура сгущается у начала луча.
    float prev=0;uint evaluations=0;
    [loop]for(uint j=1;j<=n;j++){
        float x=float(j)/n;
        float next=limit*x*(.45+.55*x);
        float3 r=p+l*(.5*(prev+next));
        float2 sig=Mass.SampleLevel(Clamp,uvw(r),0);evaluations++;
        [branch]if(sub>0){
            float3 offset=(next-prev)*l*.25;
            float2 two=.5*(Mass.SampleLevel(Clamp,uvw(r+offset),0)+Mass.SampleLevel(Clamp,uvw(r-offset),0));
            sig=lerp(sig,two,sub);evaluations+=2;
        }
        tau+=sigmaOf(sig)*(next-prev);prev=next;
        if(tau>48&&!(Flags&4096))break;
    }
    float top=8-p.y;
    [unroll]for(int h=0;h<6;h++){
        float x=(h+.5)/6;
        float3 r=p+float3(0,top*x*x,0);
        ambient+=sigmaOf(Mass.SampleLevel(Clamp,uvw(r),0))*(top*x/3);
    }
    LitOut[i]=float4(a,exp(-tau*.25),((Flags>>21)==14?float(evaluations):exp(-ambient*.54)));
}
float2 project(float3 d,float angle,float pitch,float fov);
bool validProjection(float3 v,out float2 q){
    float front=v.z*cos(PYaw)+v.x*sin(PYaw);
    float z=front*cos(PPitch)+v.y*sin(PPitch);
    q=project(v,PYaw,PPitch,PFov)-.5;
    return z>1e-4&&all(q>=0)&&all(q<float2(W-1,H-1));
}
// Два независимых вклада с раздельными скоростями. При конфликте виден свежий образец.
// Перистый слой добавляется после истории, без накопления его смещённого изображения.
void finish(uint2 px,SampleLT cur,float4 lo,float4 hi){
    uint id=px.y*W+px.x;
    float opacity=1-cur.lt.w;
    float spread=cur.guide.w;cur.guide.w=0;
    if((Flags&1)&&!(Flags&128)&&opacity>.002){
        float3 d=ray(px+.5), shift=eye()-float3(PX,PY,PZ);
        float3 wind=float3(1,0,.27)*Wind*Dt;
        float speed=lerp(1,1.1-1.82*smoothstep(-1,4,X+d.x*cur.guide.x),mode(14)+mode(16)+mode(19));
        float2 a,b;
        float3 lowPos=shift+d*cur.guide.x-wind*speed;
        bool low=validProjection(lowPos,a);
        float3 midPos=shift+d*cur.guide.y+wind*1.45;
        bool mid=validProjection(midPos,b);
        float2 expected=float2(length(lowPos),length(midPos));
        float f=cur.guide.z;
        if((low||f>.999)&&(mid||f<.001)){
            float2 sampleAt=f>.5?b:a;
            float conflict=min(f,1-f)*length(a-b);
            if(conflict<.53){
                float4 history=0;
                float norm=0;
                uint2 ul=uint2(sampleAt);
                float2 sub=frac(sampleAt);
                [unroll]for(uint j=0;j<4;j++){
                    uint2 off=uint2(j%2,j/2);
                    SampleLT m=Previous[(ul.y+off.y)*W+ul.x+off.x];
                    float2 weight=lerp(1-sub,sub,float2(off));
                    float dz=dot(abs(m.guide.xy-expected),float2(1-f,f));
                    float mismatch=abs(m.guide.z-f);
                    float w=weight.x*weight.y*saturate(1-dz*1.9-mismatch*5-abs(m.lt.w-cur.lt.w)*8);
                    if(m.lt.w>.999)w=0;
                    history+=m.lt*w;norm+=w;
                }
                float4 pad=float4(.009,.009,.009,.006);
                float4 prev=clamp(history/max(.00001,norm),max(lo-pad,cur.lt-pad*2),min(hi+pad,cur.lt+pad*2));
                float conf=.56*norm*saturate(1-conflict*1.9)/(1+.34*spread);
                cur.lt=lerp(cur.lt,prev,conf);
                cur.guide.w=conf;
            }
        }
    }
    History[id]=cur;
}
void march(uint2 px,bool direct){
    if(px.x>=W||px.y>=H)return;
    uint id=px.y*W+px.x;
    float3 d=ray(px+.5),o=eye(),sun=lightDir();
    float mu=dot(d,sun);
    float end=exitDistance(o,d);
    float start=0;
    bool dry=A==B&&B==C&&(A<=7||A==20||A==24);
    if(dry){
        float lower=A==5||A==24?2.45:((A==1||A==3||A==6)?.85:.11);
        float upper=(A==5||A==6||A==24)?5.32:4.08;
        if(d.y>0){start=max(0,(lower-o.y)/d.y);end=min(end,(upper-o.y)/d.y);}
        if(d.y<=0&&o.y<lower)end=0;
    }
    if(A==B&&B==C&&(A==2||A==21||A==22))end=0;
    bool slab=(Flags&64)!=0;
    if(slab){start=0;end=3;}
    uint debug=Flags>>21;
    float stepKm=(Flags&16)||slab?max(1e-6,(end-start)/Steps):20./Steps;

    // Вблизи и вокруг яркого источника шаг меньше. Решение непрерывное по направлению.
    if(!(Flags&16)&&!slab)stepKm*=lerp(.58,1,smoothstep(3.2,15,end))*(1-.18*smoothstep(.86,1,mu));
    float jitter=(Flags&16)||slab?.5: .5+.105*((float((reversebits(F)^hash(id+Seed*489u))>>9)+.5)/8388608.-.5);
    float T=1;
    float3 L=0;
    float2 moment=0,mass=0;
    float Rain=0,m2=0,fine=0;
    
    
    float3 invD=1/max(abs(d),1e-7);
    float brick=6/Mix;
    float nextBlock=-1;
    float3 sunRGB=lightColor();
    uint samples=0,refines=0,blocks=0;
    float baseIndex=0;
    [loop]while(start+baseIndex*stepKm<end&&baseIndex<6144){
        float t=start+baseIndex*stepKm;
        float ds=min(stepKm,end-t);
        float s=t+jitter*ds;
        float3 p=o+d*s;
        [branch]if(!(Flags&2048)&&s>=nextBlock&&!slab){
            float3 cell=(p-origin)/brick;
            int3 g=(int3)floor(cell);
            float3 face=lerp(frac(cell),1-frac(cell),step(0,d))*brick*invD;
            nextBlock=s+min(face.x,min(face.y,face.z));
            blocks++;
            if(Bounds.Load(int4(g,0))==0){
                baseIndex+=max(1,floor((nextBlock-s)/stepKm));continue;
            }
        }
        float4 v=Lit.SampleLevel(Clamp,uvw(p),0);
        samples++;
        float k=importance(s,mu);
        [branch]if(v.x>0&&!(Flags&1024)){
            v=refine(p,v,k,sun);refines++;fine+=k;
        }
        float sigma=sigmaOf(v.xy);
        if(slab)sigma=.37;
        [branch]if(sigma>0){
            float3 c=cloudSource(v,mu);
            float3 src=(v.x*c+v.y*1.12*(c*.49+.088*sunRGB))/max(sigma,1e-7);
            if(slab)src=float3(.28,.61,.09);
            float tr=exp(-sigma*ds),weight=T*(1-tr);
            L+=weight*src;
            float mid=step(3.35,p.y)*(mode(5)+mode(6)+mode(24));
            float2 w=weight*float2(1-mid,mid);
            moment+=w*s;mass+=w;m2+=weight*(s*s+ds*ds/12);Rain+=weight*v.y*1.12/max(sigma,1e-7);
            T*=tr;
            if(T<.00001&&!(Flags&16))break;
        }
        baseIndex++;
    }
    SampleLT m;
    if(!slab){
        float depth=(moment.x+moment.y)/max(1-T,1e-6);
        float directWeight=1;
        if((Flags&8)&&depth>0){
            directWeight=0;
            [unroll]for(int kRay=0;kRay<5;kRay++)
                directWeight+=.2*Lit.SampleLevel(Clamp,uvw(o+d*depth*((kRay+.5)/5)),0).z;
        }
        L=applyAerial(L,T,d,depth,directWeight);
    }
    m.lt=float4(L,T);
    float muD=(moment.x+moment.y)/max(1e-7,1-T);
    float sd=sqrt(max(0,m2/max(1e-7,1-T)-muD*muD));
    m.guide=float4(moment/max(mass,1e-7),mass.y/max(1e-7,1-T),sd);
    if(debug==16)m.lt=float4(muD,sd,mass);
    if(debug==1)m.lt=float4(fine/max(1u,refines),samples/255.,refines/255.,1);
    if(debug==2)m.lt=float4(blocks/64.,Rain,1-T,1);
    if(debug==12)m.lt=float4(iceTau(o,d,2*tan(.5*Fov)/H),mass,1);
    if(debug==3)m.lt=float4(airT(d,10),1);
    if(direct)finish(px,m,m.lt,m.lt);else Raw[id]=m;
}
[numthreads(8,8,1)]
void Trace(uint3 i:SV_DispatchThreadID){march(i.xy,false);}
[numthreads(8,8,1)]
void TraceDirect(uint3 i:SV_DispatchThreadID){march(i.xy,true);}
[numthreads(8,8,1)]
void Resolve(uint3 i:SV_DispatchThreadID){
    if(i.x>=W||i.y>=H)return;
    uint id=i.y*W+i.x;
    SampleLT m=Raw[id];
    float4 lo=m.lt,hi=m.lt;
    float4 sum=0;float norm=0;
    [unroll]for(int j=0;j<4;j++){
        int2 off=int2((j==0)-(j==1),(j==2)-(j==3));
        int2 p=clamp(int2(i.xy)+off,0,int2(W,H)-1);
        SampleLT a=Raw[p.y*W+p.x];
        float w=saturate(1-abs(m.lt.w-a.lt.w)*24-abs(m.guide.z-a.guide.z)*9-length(m.guide.xy-a.guide.xy)*3);
        if(w>0){
            lo=min(lo,a.lt);hi=max(hi,a.lt);
            sum+=w*a.lt;norm+=w;
        }
    }
    if((Flags&65536)&&m.lt.w<.99)m.lt=(m.lt+.09*sum)/(1+.09*norm);
    finish(i.xy,m,lo,hi);
}