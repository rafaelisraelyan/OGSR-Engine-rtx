// Изолированный эксперимент. Координаты и длины в км, время в секундах.
cbuffer Frame:register(b0){
    uint W,H,F,Scale;
    uint Scene,Steps,Seed,Flags;
    float Time,Dt,Sun,Wind;
    float X,Z,Yaw,Fov;
    float PX,PZ,PYaw,PFov;
    float Mix,Exposure,Pitch,PPitch;
    uint A,B,C; float Outer;
    float Inner,Y,PY,Lighting;
}
struct SampleLT{ float4 lt; float4 guide; };
Texture3D<float4> NoiseTex:register(t0);
Texture3D<float4> Field:register(t1);
Texture3D<float2> Mass:register(t2);
Texture3D<float4> Lit:register(t3);
Texture3D<float4> SkyTex:register(t4);
RWTexture3D<float4> SkyOut:register(u8);
SamplerState Wrap:register(s0);
SamplerState Clamp:register(s1);
RWTexture3D<float4> NoiseOut:register(u0);
RWTexture3D<float4> FieldOut:register(u1);
RWTexture3D<float2> MassOut:register(u2);
RWTexture3D<float4> LitOut:register(u3);
RWStructuredBuffer<SampleLT> Raw:register(u4);
RWStructuredBuffer<SampleLT> Previous:register(u5);
RWStructuredBuffer<SampleLT> History:register(u6);
RWStructuredBuffer<float4> Result:register(u7);

uint hash(uint v){
    v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;return v^(v>>16);
}
float rand01(uint v){return (hash(v)>>8)*(1.0/16777216.0);}
[numthreads(4,4,4)]
void Noise(uint3 i:SV_DispatchThreadID){
    uint key=i.x+64*(i.y+64*i.z)+Seed*4567;
    NoiseOut[i]=float4(rand01(key),rand01(key+789123),rand01(key+3456789),rand01(key+1290123));
}
static const float3 extent=float3(32,8,32);
static const float3 origin=float3(-16,0,-6);
float3 uvw(float3 p){return (p-origin)/extent;}
float noise3(float3 p){return NoiseTex.SampleLevel(Wrap,(p+.5)/64,0).x;}
float n2(float2 p){return noise3(float3(p,18));}
float2 advect(float2 p,float speed){return p-Time*Wind*float2(speed,.27*speed);}
float bell(float2 p,float2 r){float2 d=p/r;return exp(-dot(d,d));}
float mode(uint id){return lerp(lerp(float(A==id),float(B==id),Inner),float(C==id),Outer);}
float3 sunDir(){return float3(sin(.32)*cos(Sun),sin(Sun),cos(.32)*cos(Sun));}
float3 lightDir(){return Sun<-.09?normalize(float3(-.25,.39,1)):sunDir();}
float day(){return smoothstep(-.105,.14,Sun);}
float3 lightColor(){return lerp(float3(.047,.062,.105),lerp(float3(1.47,.38,.085),float3(1.15,1.12,1.07),smoothstep(.01,.36,Sun)),day());}
float3 eye(){return float3(X,Y,Z);}
float3 ray(float2 pixel){
    float2 q=(pixel-float2(W,H)*.5)*float2(2,-2)*tan(Fov*.5)/H;
    float t=cos(Pitch)-q.y*sin(Pitch);
    return normalize(float3(q.x*cos(Yaw)+t*sin(Yaw),sin(Pitch)+q.y*cos(Pitch),t*cos(Yaw)-q.x*sin(Yaw)));
}
// Ячейки с независимым переносом. Осадки привязаны к ядру, свет определяется по другому лучу.
float4 region(uint kind,float2 p,float lo,float mid){
    bool emptyRegion=kind==0||kind==2||kind==21||kind==22;
    float coverage=lo, middle=0,rain=0,tower=0;
    if(kind==1)coverage=lo-.235;
    if(kind==4)coverage=.73+.22*lo;
    if(kind==5){coverage=0;middle=mid;}
    if(kind==23)middle=.82+.17*mid;
    if(kind==6)middle=mid;
    if(kind==7||kind==8||kind==9||kind==23)coverage=.79+.23*lo;
    if(kind==8||kind==9||kind==23)rain=(kind==8?.045:kind==9?.16:.53)*smoothstep(.21,.62,lo);
    if(kind>=10&&kind<=19){
        float2 delta=advect(p,1.1);
        float2 c1=float2(-5.4,10.5),c2=float2(6.6,15.2);
        if(kind==11)c1=float2(-.65,.05);
        if(kind==12)c1=float2(-1,15);
        if(kind==13)c1=float2(0,0);
        if(kind==15)c1=float2(-1,12-Time*.18);
        if(kind==10)c1=float2(-2.2,4.2);
        float size=kind==11?1.05:kind==15?6.6:kind==13?4.7:3.75;
        float2 drift=float2(n2(delta*.52+7),n2(delta*.64+21))-.5;
        float core=bell(delta+drift*1.35-c1,float2(size,size*.76));
        if(kind==14||kind==16||kind==19)core=max(core,bell(advect(p,-.72)-drift*1.42-c2,float2(4,3.8)));
        if(kind==18)core*=1-smoothstep(0,14,Time);
        float storm=(kind==11||kind==10||kind==17)?.09:1;
        tower=saturate(core*(.43+.81*n2(delta*.91)+.72*lo))*storm;
        rain=smoothstep(.28,.65,core+.14*(lo-.5))*(.38+.62*n2(delta*2.35))*(kind==10?.23:kind==11?.32:.94);
        coverage=max(lo-(kind==16||kind==11?.235:.125),smoothstep(.07,.6,core)*.98);
        middle=mid*storm*saturate(core*3);
    }
    if(kind==20)coverage=.42+lo*.37;
    return emptyRegion?float4(0,0,0,0):float4(coverage,middle,rain,tower);
}
[numthreads(8,1,8)]
void Weather(uint3 i:SV_DispatchThreadID){
    float2 p=origin.xz+(i.xz+.5)/6;
    float2 q=advect(p,1);
    float lo=.55*n2(q*.38)+.31*n2(q*.96+15.2)+.14*n2(q*2.7+6);
    float2 m=advect(p,-1.45);
    float mid=.56*n2(m*.5)+.23*n2(m*1.6)+.21*(.5+.5*sin(m.x*3.1+m.y*1.3+3*n2(m*.48)));
    float4 v=region(A,p,lo,mid);
    if(Inner>0)v=lerp(v,region(B,p,lo,mid),Inner);
    if(Outer>0)v=lerp(v,region(C,p,lo,mid),Outer);
    float2 border=min(p-origin.xz,origin.xz+32-p);
    FieldOut[i]=v*smoothstep(.1,2.1,min(border.x,border.y));
}
float profile(float h,float lo,float hi,float base,float top){
    return smoothstep(lo,lo+base,h)*(1-smoothstep(hi-top,hi,h));
}
[numthreads(4,4,4)]
void Density(uint3 i:SV_DispatchThreadID){
    float3 pos=origin+(i+.5)/6;
    float4 f=Field.Load(int4(i.x,0,i.z,0));
    float layer=mode(4)+mode(7)+mode(8)+mode(9)+mode(23);
    float2 world=advect(pos.xz,1);
    float hNoise=n2(world*1.34)+.41*n2(world*3.1)-.705;
    float bottom=1.28-.67*layer-.48*f.w+.27*hNoise;
    bottom=lerp(bottom,.44+.06*hNoise,mode(4));
    float ceiling=bottom+.43+1.62*saturate((f.x-.35)*1.5)+4.35*f.w-.97*layer+(.81+f.w)*hNoise;
    ceiling=lerp(ceiling,1.08+.12*hNoise,mode(4))+1.68*mode(23);
    float low=profile(pos.y,bottom,ceiling,.23,.7);
    float middle=profile(pos.y,3.55,4.68,.37,.57);
    float rain=f.z*(1-smoothstep(bottom,bottom+.3,pos.y))*lerp(1,smoothstep(.23,1.15,pos.y),mode(17));
    float cloud=0;
    rain*=.48+.92*n2((world+pos.y*float2(.18,.04))*2.83);
    [branch] if((low*f.x+middle*f.y)>0){
        float3 p=pos;p.xz=advect(p.xz,1);
        p.x+=.22*p.y*f.w;
        float3 u=p*float3(1.23,1.47,1.23);
        float3 deform=NoiseTex.SampleLevel(Wrap,(p*2.15+.5)/64,0).yzw-.5;
        u+=deform*.38;
        float shape=.57*noise3(u)+.27*noise3(u*2.13)+.16*noise3(u*4.25);
        float g=f.x+.76*(shape-.5)-.54+.10*mode(1)+.04*mode(20);
        float m=saturate(6.3*(g-.28*(1-low)))*low;
        m*=smoothstep(.20,.36,f.x);
        float2 v=advect(pos.xz,-1.45);
        float cm=saturate(5*(f.y-.48+.27*(noise3(float3(v*2,pos.y))-.5)-.12*(1-middle)))*middle;
        float detail=noise3(p*3.48+deform*.76);
        cloud=max(0,(m*(3.9+2.3*f.w)+1.66*cm)*(.24+.87*shape+.62*detail)-.93*(1-detail));
    }
    MassOut[i]=float2(cloud,rain);
}
[numthreads(4,4,4)]
void Light(uint3 i:SV_DispatchThreadID){
    float3 p=origin+(i+.5)/6;
    float2 a=Mass.Load(int4(i,0));
    float3 l=lightDir();float tau=0,dist=0;
    [loop] for(uint j=0;j<12;++j){
        float stepSize=.18+.042*j+.006*j*j;
        float3 q=uvw(p+l*(dist+stepSize*.5));
        if(any(q>1)||any(q<0))break;
        float2 sig=Mass.SampleLevel(Clamp,q,0);
        tau+=dot(sig,float2(1,.4))*stepSize;
        dist+=stepSize;
    }
    float ambient=0;
    [unroll]for(int k=1;k<=4;k++)ambient+=Mass.SampleLevel(Clamp,uvw(p+float3(0,k*.46,0)),0).x;
    LitOut[i]=float4(a,exp(-tau),exp(-ambient*.21));
}

// Выход из конечного объёма. Нулевое направление обрабатывается без NaN.
float exitDistance(float3 o,float3 d){
    float3 t=lerp(o-origin,origin+extent-o,step(0,d))/max(abs(d),1e-6);
    return min(t.x,min(t.y,t.z));
}
float highCloud(float3 d){
    float ci=mode(2)+.58*mode(6)+.25*mode(16);
    float cs=mode(21),cc=mode(22);
    float enabled=step(.0001,ci+cs+cc)*step(.03,d.y);
    float2 p=advect(eye().xz+d.xz*(9-Y)/max(d.y,.03),2.4);
    float2 q=float2(.34*p.x-.21*p.y,.31*p.x+.68*p.y);
    q.y+=1.3*n2(q*.4)+.48*n2(q*1.1);
    float w=.56*n2(q*float2(.45,1.32))+.29*n2(q*float2(.78,3.8))+.15*n2(q*float2(2,7));
    float pixelFootprint=18*tan(.5*Fov)/(H*max(d.y*d.y,.002));
    w=lerp(w,.49,smoothstep(.22,1.3,pixelFootprint));
    float l=.45*n2(p*.45)+.55*n2(p*3);
    return enabled*(.18*ci*smoothstep(.46,.81,w)+cs*(.12+.18*w)+.32*cc*smoothstep(.52,.72,l))/max(.24,d.y)*smoothstep(.11,.43,d.y);
}
float phase(float cosine,float g){float a=max(.001,1+g*g-2*g*cosine);return (1-g*g)/(a*sqrt(a));}
// Таблица неба по косинусу рассеяния и высоте луча.
// Однократное рассеяние с кривизной планеты и приближённой массой света.
[numthreads(8,8,1)]
void Atmosphere(uint3 id:SV_DispatchThreadID){
    float2 uv=(id.xy+.5)/float2(192,96);
    float h=uv.y*uv.y, mu=uv.x*2-1;
    float3 betaR=float3(.0058,.0135,.0331);
    float betaM=.004;
    float3 trans=1, rad=0;
    float last=0;
    [loop]for(int k=1;k<=20;k++){
        float edge=360*k*k/400.0;
        float ds=edge-last,t=.5*(edge+last);
        float alt=Y+h*t+t*t*(1-h*h)/12742;
        if(alt>75)break;
        float2 rho=exp(-alt/float2(8,1.22));
        float3 r=betaR*rho.x,m=betaM*rho.y;
        float3 extinction=r+1.12*m;
        float sunHeight=sin(Sun)+mu*t/6371;
        float2 mass=float2(8,1.22)/sqrt(max(0,sunHeight)*max(0,sunHeight)+float2(.00091,.000145));
        float3 direct=exp(-r*mass.x-m*mass.y)*smoothstep(-.012,.012,sunHeight+sqrt(2*alt/6371));
        float3 source=r*(.75*(1+mu*mu))+m*phase(mu,.75);
        float3 tr=exp(-extinction*ds);
        rad+=trans*(1-tr)*source/max(extinction,1e-8)*(direct+.085*day());
        trans*=tr; last=edge;
    }
    SkyOut[id]=float4(rad*1.52,1);
}
float3 cloudSource(float4 v,float mu){
    float3 diffuse=lerp(float3(.018,.026,.057),float3(.14,.212,.32),day());
    float trans=v.z;
    float primary=.32+.078*phase(mu,.64)+.11*phase(mu,-.3);
    // Аппроксимация двух дополнительных порядков, без повторного затухания фона.
    float broad=Lighting*(.29*sqrt(trans)*(.56+.44*phase(mu,.33))+.11*sqrt(sqrt(trans)));
    return lightColor()*(trans*primary+broad)+diffuse*(.23+1.17*v.w);
}
float2 phaseOffset(){
    
    uint p=F%(Scale*Scale);
    return float2(p%Scale,p/Scale);
}
float2 project(float3 d,float angle,float pitch,float fov);
void Finish(uint3 i,uint id,SampleLT s,float4 low,float4 high){
    if(!(Flags&64)&&(mode(2)+mode(6)+mode(16)+mode(21)+mode(22)>0)){
        float3 dir=ray(i.xy+.5);
        float tr=exp(-highCloud(dir)),wh=s.lt.w*(1-tr);
        float hd=min(120,(9-Y)/max(dir.y,.032));
        float3 inc=cloudSource(float4(1,0,.91,.96),dot(dir,lightDir()))*.63;
        float prior=1-s.lt.w;
        float total=max(1e-7,prior+wh);
        float mean=(prior*s.guide.x+wh*hd)/total;
        s.guide.y=sqrt(max(0,(prior*dot(s.guide.xy,s.guide.xy)+wh*hd*hd)/total-mean*mean));
        s.guide.x=mean;
        s.lt=float4(s.lt.rgb+wh*inc,s.lt.w*tr);
        low=float4(low.rgb+low.w*(1-tr)*inc,low.w*tr);
        high=float4(high.rgb+high.w*(1-tr)*inc,high.w*tr);
    }
    if((Flags&1)&&!(Flags&128)){
        float3 d=ray(i.xy+.5);
        float3 prev=eye()+d*max(.1,s.guide.x)-float3(PX,PY,PZ);
        prev.xz-=Dt*Wind*float2(1,.27)*(s.guide.x*d.y>7?2.4:1);
        int2 q=(int2)floor(project(prev,PYaw,PPitch,PFov));
        if(all(q>=0)&&q.x<int(W)&&q.y<int(H)&&s.lt.w<.99999){
            SampleLT m=Previous[q.y*W+q.x];
            float delta=abs(m.lt.w-s.lt.w);
            float conf=(Scale==1?.29:.8)*exp(-6*delta-abs(m.guide.x-s.guide.x)/(.8+s.guide.y)-.12*s.guide.y);
            if(delta>.21||m.lt.w>=.99999)conf=0;
            float4 pad=Scale==1?.006:.011;
            s.lt=lerp(s.lt,clamp(m.lt,low-pad,high+pad),conf);
            s.guide.w=conf;
        }
    }
    History[id]=s;
}
void March(uint3 i,bool direct){
    uint2 dims=(uint2(W,H)+Scale-1)/Scale;
    if(any(i.xy>=dims))return;
    uint index=i.y*dims.x+i.x;
    float2 pix=min(float2(W-1,H-1),i.xy*Scale+phaseOffset());
    float3 d=ray(pix+.5),o=eye();
    float mu=dot(d,lightDir());
    float end=exitDistance(o,d);
    float start=0;
    // Вне дождя и лучей разреженный режим ограничивает интервал высотами слоя.
    float top=(Scene==5||Scene==6)?5:4.65;
    bool eligible=A==B&&B==C&&(A<=7||A==20);
    bool simple=eligible&&!(Flags&8)&&!(Flags&16);
    if(simple&&d.y>0){start=max(0,(.18-o.y)/d.y);end=min(end,(top-o.y)/d.y);}
    if(simple&&d.y<=0&&o.y<.18)end=0;
    if(A==B&&B==C&&(A==2||A==21||A==22))end=0;
    float jitter=(Flags&16)?.5:.5+.20*(frac(rand01(index+Seed*489u)+.61803399*(F/(Scale*Scale)))-.5);
    float3 L=0;float T=1,m1=0,m2=0,rain=0;
    bool slab=(Flags&64)!=0;
    if(slab){start=0;end=3;}
    // Для сухой фиксированной сцены границы учитывают поддержку трилинейного фильтра.
    // Воздух до и после облачной области интегрируется на отдельных интервалах.
    bool split=eligible&&!(Flags&16)&&!slab&&Y<.3;
    float baseAltitude=(A==4||A==7)?.18:(A==5?3.3:.87);
    float entry=split?min(end,max(start,(baseAltitude-Y)/max(d.y,1e-7))):start;
    float leave=split?min(end,max(entry,(top-Y)/max(d.y,1e-7))):end;
    uint prefix=(Flags&8)&&entry>start?12u:0u;
    uint suffix=(Flags&8)&&end>leave?6u:0u;
    uint inside=(Flags&16)||slab?Steps:min(Steps,(uint)ceil(max(0,leave-entry)*Steps/17));
    float stepA=(entry-start)/max(1u,prefix),stepB=(leave-entry)/max(1u,inside),stepC=(end-leave)/max(1u,suffix);
    uint count=prefix+inside+suffix;
    if(end>start){
        [loop] for(uint j=0;j<count;j++){
            float ds=j<prefix?stepA:(j<prefix+inside?stepB:stepC);
            float s=(j<prefix?start:(j<prefix+inside?entry:leave))+
                (jitter+(j<prefix?j:(j<prefix+inside?j-prefix:j-prefix-inside)))*ds;
            float3 p=o+d*s;
            float4 v=Lit.SampleLevel(Clamp,uvw(p),0);
            float sigmaR=v.y*1.12;
            
            if((Flags&256)&&v.x>0){
                float3 q=p;q.xz=advect(q.xz,1);
                float3 curl=NoiseTex.SampleLevel(Wrap,(q*2.22+.5)/64,0).yzw-.5;
                q+=curl*.25;
                float e=noise3(q*4.8)*.58+noise3(q*10.2)*.29+noise3(q*24.1)*.13;
                float3 offset=(curl*.23+(e-.5)*.23)*saturate(v.x*2);
                v.xzw=Lit.SampleLevel(Clamp,uvw(p+offset),0).xzw;
                v.x=max(0,v.x*(.42+1.28*e)-1.04*(1-e));
            }
            float air=(Flags&8)?.018*(1-mode(0))*exp(-p.y*.65):0;
            float sigma=v.x+sigmaR+air;
            if(slab)sigma=.37;
            if(sigma>0){
                float3 c=cloudSource(v,mu);
                float3 a=lightColor()*(.065+.38*v.z*min(3,phase(mu,.43)));
                float3 src=(v.x*c+sigmaR*(c*.34+.041*lightColor())+air*a)/sigma;
                if(slab)src=float3(.28,.61,.09);
                float tr=exp(-sigma*ds),weight=T*(1-tr);
                L+=weight*src;m1+=weight*s;m2+=weight*(s*s+ds*ds/12);
                rain+=weight*sigmaR/sigma;T*=tr;
            }
        }
    }
    // Независимый верхний слой оценивается ниже в полном разрешении.
    float mean=m1/max(1e-6,1-T);
    SampleLT dataLT;
    dataLT.lt=float4(L,T);
    dataLT.guide=float4(mean,sqrt(max(0,m2/max(1e-6,1-T)-mean*mean)),rain,0);
    if(direct)Finish(i,index,dataLT,dataLT.lt,dataLT.lt);
    else Raw[index]=dataLT;
}
[numthreads(8,8,1)]
void Trace(uint3 i:SV_DispatchThreadID){March(i,false);}
[numthreads(8,8,1)]
void TraceDirect(uint3 i:SV_DispatchThreadID){March(i,true);}
float2 project(float3 d,float angle,float pitch,float fov){
    float front=d.z*cos(angle)+d.x*sin(angle);
    float z=front*cos(pitch)+d.y*sin(pitch);
    float2 xy=float2(d.x*cos(angle)-d.z*sin(angle),front*sin(pitch)-d.y*cos(pitch));
    return float2(W,H)*.5+xy*(.5*H/tan(.5*fov))/max(z,.0001);
}
[numthreads(8,8,1)]
void Resolve(uint3 i:SV_DispatchThreadID){
    if(i.x>=W||i.y>=H)return;
    uint id=i.y*W+i.x;
    uint2 dims=(uint2(W,H)+Scale-1)/Scale;
    float2 loc=(float2(i.xy)-phaseOffset())/Scale;
    int2 base=(int2)floor(loc);
    float2 uv=frac(loc);
    SampleLT s=(SampleLT)0;
    float4 low=100,high=-100;
    [branch]if(Scale==1){s=Raw[id];low=high=s.lt;}
    else [unroll]for(int j=0;j<4;j++){
        int2 off=int2(j%2,j/2);
        int2 p=clamp(base+off,0,int2(dims)-1);
        SampleLT m=Raw[p.y*dims.x+p.x];
        float2 k=lerp(1-uv,uv,float2(off));
        s.lt+=m.lt*(k.x*k.y);
        s.guide+=m.guide*(k.x*k.y);
        low=min(low,m.lt); high=max(high,m.lt);
    }
    Finish(i,id,s,low,high);
}

// Граница стенда. Земля — плоский диагностический приёмник и не заменяет native depth.
float3 sky(float3 d){
    float h=max(0,d.y),mu=saturate(dot(d,sunDir()));
    float3 noon=lerp(float3(.63,.82,1),float3(.032,.13,.34),pow(h,.30));
    float3 dusk=lerp(float3(1.48,.46,.115),float3(.054,.084,.25),smoothstep(-.09,.61,h));
    float3 night=lerp(float3(.024,.039,.079),float3(.002,.006,.02),pow(h,.56));
    float3 atm=SkyTex.SampleLevel(Clamp,float3(.5+.5*dot(d,sunDir()),sqrt(h),.5),0).rgb;
    float3 c=lerp(night,lerp(dusk,noon,smoothstep(.03,.4,Sun))*.21+atm*.79,day());
    float3 moon=normalize(float3(-.25,.39,1));
    float a=length(d-sunDir());
    float pixelSize=2*tan(.5*Fov)/H;
    float disk=1-smoothstep(.00465-pixelSize*.6,.00465+pixelSize*.6,a);
    c+=lightColor()*day()*(35*disk+.001/(.001+a*a)+.042*exp(-a*8));
    float m=length(d-moon);
    float2 stars=d.xy/max(.03,d.z)*460;
    uint2 cell=asuint(int2(floor(stars)));
    float star=smoothstep(.997,1,rand01(cell.x*593+cell.y))*exp(-12*dot(frac(stars)-.5,frac(stars)-.5));
    c+=(1-day())*(.37*star+float3(.58,.68,.94)*(1.7*(1-smoothstep(.006,.009,m))+.00038/(m*m+.002)));
    return c;
}
float3 optics(float2 pixel,float3 d,bool clear){
    float3 l=sunDir();
    float2 center=.5*float2(W,H),q=project(l,Yaw,Pitch,Fov); // позиция диска
    bool visible=all(q>=1)&&all(q<float2(W,H)-1)&&l.y>=0&&dot(l,ray(center))>0;
    q=clamp(q,0,float2(W-1,H-1));
    float vis=0;
    [unroll]for(int j=-1;j<=1;j++){
        int2 pt=clamp(int2(q)+int2(j,0),0,int2(W,H)-1);
        vis+=clear?1:History[pt.y*W+pt.x].lt.w;
    }
    vis*=smoothstep(0,.04,min(min(q.x,W-q.x),min(q.y,H-q.y))/H)/3;
    float2 a=(q-center)/H,b=(pixel-center)/H;
    float3 ghosts=0;
    if(Flags&2){
        float r=length(b+a*.62);
        ghosts+=float3(.073,.21,.128)*(.19*(1-smoothstep(.054,.062,r))+.38*exp(-abs(r-.061)*650));
        ghosts+=float3(.16,.075,.026)*(1-smoothstep(.029,.033,length(b-a*.42)));
        ghosts+=float3(.093,.132,.24)*exp(-length(b+a*1.25)*67);
    }
    if(Flags&4)ghosts+=lightColor()*.23*exp(-27*length(b-a));
    return visible?ghosts*vis*day():0;
}
[numthreads(8,8,1)]
void Composite(uint3 i:SV_DispatchThreadID){
    if(i.x>=W||i.y>=H)return;
    uint id=i.y*W+i.x;
    float2 pixel=i.xy+.5;
    float3 d=ray(pixel);
    bool clear=A==0&&B==0&&C==0;
    SampleLT m;
    if(clear){
        m.lt=float4(0,0,0,1);m.guide=0;History[id]=m;
    }else m=History[id];
    float3 boundary=sky(d);
    float shade=1;
    if(d.y<0){
        float dist=Y/max(-d.y,1e-6);
        float3 p=eye()+d*dist;
        if(!clear&&dist<=exitDistance(eye(),d))shade=Lit.SampleLevel(Clamp,uvw(p),0).z;
        float2 gpos=p.xz*float2(7,12);
        float terrain=lerp(.53*n2(gpos)+.29*n2(gpos*5.3)+.18*n2(gpos*19),.5,smoothstep(.33,3,dist));
        float3 ground=lerp(float3(.036,.054,.03),float3(.235,.21,.115),terrain)*
            (.18+1.13*shade*saturate(lightDir().y))*lightColor();
        boundary=lerp(ground,boundary,1-exp(-dist*.078));
    }
    float3 color=m.lt.rgb+m.lt.w*boundary;
    // Ограниченное свечение HDR вокруг ярких участков среды.
    if(!clear&&(Flags&4)){
        float3 glow=0;
        [unroll]for(int k=0;k<8;k++){
            float2 dir=float2(cos(.78539816*k),sin(.78539816*k));
            uint2 pt=(uint2)clamp(pixel+dir*max(1.0,H*.006),0,float2(W-1,H-1));
            glow+=max(0,History[pt.y*W+pt.x].lt.xyz*Exposure-1.6);
        }
        color+=.012*glow/Exposure;
    }
    if(Flags&6)color+=optics(pixel,d,clear);
    Result[id]=float4(max(0,color)*Exposure,shade);
    if((Flags&32)&&!clear){
        float3 cell=float3(pixel.x/W,.5,pixel.y/H);
        float4 weather=Field.SampleLevel(Clamp,cell,0);
        float groundRain=Mass.SampleLevel(Clamp,float3(cell.x,0,cell.z),0).y;
        Result[id]=float4(weather.z,groundRain,weather.w,Lit.SampleLevel(Clamp,float3(cell.x,0,cell.z),0).z);
    }
}
