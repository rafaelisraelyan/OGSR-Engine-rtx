// Спектральная аппроксимация в км. Узлы Земли и единицы согласованы с B0.
// Отдельные переключатели нужны для контролируемого сравнения с V6.
#ifndef OLD_LIGHT
#define OLD_LIGHT 0
#endif
#ifndef OLD_SKY
#define OLD_SKY 0
#endif
float3 legacyDir(){return Sun<-.09?normalize(float3(-.25,.39,1)):sunDir();}
float legacyDay(){return smoothstep(-.105,.14,Sun);}
float3 legacyLight(){return lerp(float3(.047,.062,.105),lerp(float3(1.47,.38,.085),float3(1.15,1.12,1.07),smoothstep(.01,.36,Sun)),legacyDay());}

static const float planetKm=6360.0;
static const float3 betaR_km=float3(.005802,.013558,.033100);
static const float betaM_km=.00444;
static const float3 betaO_km=float3(.0006497166,.0018809,.000085018);
static const float2 heightsKm=float2(8,1.2);
static const float solarUnit=1.55; // E / (4 pi), после баланса белого.
float3 lunarDir(){return normalize(float3(-.25,.39,1));}
float lunarGain(){return .011*(1-smoothstep(-.18,-.086,Sun));}
float day(){return smoothstep(-.135,.015,Sun);}
float3 lightDir(){
#if OLD_LIGHT
    return legacyDir();
#else
    return Sun<-.086?lunarDir():sunDir();
#endif
}

// Интеграл экспоненциального профиля по касательной параболе.
// Для нисходящего луча вычитаем восходящую ветку из полной хорды.
float2 airColumns(float h,float m){
    float2 z=abs(m)*sqrt(.5*planetKm/heightsKm);
    float2 u=1/(1+.3275911*z);
    float2 scaled=u*(.254829592+u*(-.284496736+u*(1.421413741+u*(-1.453152027+u*1.061405429))));
    float2 positive=exp(-h/heightsKm)*scaled;
    float2 both=2*exp(-max(0,h-.5*planetKm*m*m)/heightsKm);
    return sqrt(1.570796327*planetKm*heightsKm)*(m>=0?positive:max(0,both-positive));
}
float3 airColumnT(float h,float m){
    float2 masses=airColumns(h,m);
    // Треугольный профиль озона, интеграл по обеим ветвям параболы.
    float x=abs(planetKm*m);
    float tangent=h-.5*planetKm*m*m;
    float3 roots=sqrt(2*planetKm*max(0,float3(10,25,40)-tangent));
    float2 cut=max(x,roots.xy);
    float2 turn=roots.yz;
    float2 c=tangent+(cut*cut+cut*turn+turn*turn)/(6*planetKm);
    float oz=dot(max(0,turn-cut),saturate(float2(c.x-10,40-c.y)/15));
    if(m<0){
        float2 startO=roots.xy;
        c=tangent+(startO*startO+startO*turn+turn*turn)/(6*planetKm);
        float full=dot(turn-startO,saturate(float2(c.x-10,40-c.y)/15));
        oz=max(0,2*full-oz);
    }
    return exp(-(betaR_km*masses.x+betaM_km*masses.y+betaO_km*oz));
}
float3 incoming(float h,float m){
    return airColumnT(h,m)*smoothstep(-.00465,.00465,m+sqrt(max(0,2*h/planetKm)));
}
float3 lightColor(){
#if OLD_LIGHT
    return legacyLight();
#else
    float3 ld=lightDir();
    return incoming(2,ld.y)*(Sun<-.086?lunarGain():1);
#endif
}
float3 airInfinity(float3 d){
#if OLD_SKY
    return 1;
#else
    return airColumnT(max(Y,0),max(0,d.y));
#endif
}
float3 airT(float3 d,float distanceKm){
#if OLD_SKY
    return 1;
#else
    // Поправка на среднюю высоту вдоль хорды для дальнего наклонного пути.
    float h=max(Y,0),t=max(0,distanceKm);
    float dz=max(-h,t*(d.y+t*(1-d.y*d.y)/(3*planetKm)));
    float2 a=dz/heightsKm;
    float2 factor=(1-exp(-a))/max(.0001,abs(a))*sign(a);
    factor=lerp(1-.5*a,factor,step(.001,abs(a)));
    float2 column=exp(-h/heightsKm)*factor*max(0,distanceKm);
    return exp(-betaR_km*column.x-betaM_km*column.y);
#endif
}
float3 airFraction(float3 d,float3 segmentT){
    return saturate((1-segmentT)/max(1-airInfinity(d),1e-4));
}

#if OLD_SKY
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
        rad+=trans*(1-tr)*source/max(extinction,1e-8)*(direct+.085*legacyDay());
        trans*=tr; last=edge;
    }
    SkyOut[id]=float4(rad*1.52,1);
}
float3 skyL(float3 d){
    float h=max(0,d.y);
    float3 noon=lerp(float3(.63,.82,1),float3(.032,.13,.34),pow(h,.30));
    float3 dusk=lerp(float3(1.48,.46,.115),float3(.054,.084,.25),smoothstep(-.09,.61,h));
    float3 night=lerp(float3(.024,.039,.079),float3(.002,.006,.02),pow(h,.56));
    float3 atm=SkyTex.SampleLevel(Clamp,float3(.5+.5*dot(d,sunDir()),sqrt(h),.5),0).rgb;
    return lerp(night,lerp(dusk,noon,smoothstep(.03,.4,Sun))*.21+atm*.79,legacyDay());
}
float3 sky(float3 d){
    float h=max(0,d.y),mu=saturate(dot(d,sunDir()));
    float3 noon=lerp(float3(.63,.82,1),float3(.032,.13,.34),pow(h,.30));
    float3 dusk=lerp(float3(1.48,.46,.115),float3(.054,.084,.25),smoothstep(-.09,.61,h));
    float3 night=lerp(float3(.024,.039,.079),float3(.002,.006,.02),pow(h,.56));
    float3 atm=SkyTex.SampleLevel(Clamp,float3(.5+.5*dot(d,sunDir()),sqrt(h),.5),0).rgb;
    float3 c=lerp(night,lerp(dusk,noon,smoothstep(.03,.4,Sun))*.21+atm*.79,legacyDay());
    float3 moon=normalize(float3(-.25,.39,1));
    float a=length(d-sunDir());
    float pixelSize=2*tan(.5*Fov)/H;
    float disk=1-smoothstep(.00465-pixelSize*.6,.00465+pixelSize*.6,a);
    c+=legacyLight()*legacyDay()*(35*disk+.001/(.001+a*a)+.042*exp(-a*8));
    float m=length(d-moon);
    float2 stars=d.xy/max(.03,d.z)*460;
    uint2 cell=asuint(int2(floor(stars)));
    float star=smoothstep(.997,1,rand01(cell.x*593+cell.y))*exp(-12*dot(frac(stars)-.5,frac(stars)-.5));
    c+=(1-legacyDay())*(.37*star+float3(.58,.68,.94)*(1.7*(1-smoothstep(.006,.009,m))+.00038/(m*m+.002)));
    return c;
}
#else
// Два непересекающихся прямоугольника. Сгущение около источника и горизонта.
[numthreads(8,8,1)]
void Atmosphere(uint3 id:SV_DispatchThreadID){
    bool moon=id.x>=160;
    if(moon&&lunarGain()==0){SkyOut[id]=0;return;}
    float2 uv=float2((id.x-(moon?160:0))/(moon?31.:159.),id.y/95.);
    float h=uv.y*uv.y,mu=1-2*uv.x*uv.x;
    float m=moon?lunarDir().y:sin(Sun);
    float r=planetKm+max(Y,0),b=r*h;
    float delta=(60-max(Y,0))*(planetKm+60+r);
    float endKm=delta/(sqrt(b*b+delta)+b);
    float3 through=1,rad=0;
    float previousKm=0;
    [loop]for(int k=1;k<=32;k++){
        float edgeKm=endKm*(k*k/1024.),ds=edgeKm-previousKm,t=(edgeKm+previousKm)*.5;
        float rise=t*(2*b+t),radius=sqrt(r*r+rise);
        float alt=max(Y,0)+rise/(radius+r);
        float localMu=(m*r+mu*t)/radius;
        float2 rho=exp(-alt/heightsKm);
        float3 scatterR=betaR_km*rho.x;
        float mie=betaM_km*rho.y;
        float3 ext=scatterR+mie+betaO_km*saturate(1-abs(alt-25)/15);
        float3 direct=incoming(alt,localMu);
        // Локальное замыкание для изотропных высших порядков воздуха.
        float3 f=.5*(1-exp(-1.75*(scatterR*8+.9*mie*1.2)));
        float3 diffuse=direct*f/(1-f);
        float3 primary=scatterR*(.75*(1+mu*mu))+.9*mie*phase(mu,.8);
        float3 source=direct*primary+(scatterR+.9*mie)*diffuse;
        float3 tr=exp(-ds*ext);
        rad+=through*(1-tr)*source/max(1e-9,ext);
        through*=tr;previousKm=edgeKm;
    }
    SkyOut[id]=float4(max(0,rad)*solarUnit*(moon?lunarGain():1),1);
}
float3 skyL(float3 d){
    float x=sqrt(saturate(.5-.5*dot(d,sunDir()))),y=sqrt(saturate(d.y));
    float3 uv=float3((.5+159*x)/192,(.5+95*y)/96,.5);
    float3 c=SkyTex.SampleLevel(Clamp,uv,0).rgb;
    [branch]if(lunarGain()>0){
        uv.x=(160.5+31*sqrt(saturate(.5-.5*dot(d,lunarDir()))))/192;
        c+=SkyTex.SampleLevel(Clamp,uv,0).rgb;
    }
    return c;
}
float3 sky(float3 d){
    float pixelSize=2*tan(.5*Fov)/H;
    float aa=.6*pixelSize;
    float solar=1-smoothstep(.00465-aa,.00465+aa,length(d-sunDir()));
    float moon=1-smoothstep(.00452-aa,.00452+aa,length(d-lunarDir()));
    float3 c=skyL(d);
    float flux=12000*solar+12000*moon*lunarGain();
    [branch]if(lunarGain()>0){
        float2 uv=d.xy/max(.03,d.z)*460;
        uint2 cell=asuint(int2(floor(uv)));
        float2 shift=frac(uv)-.5;
        float star=smoothstep(.997,1,rand01(cell.x*593+cell.y))*exp(-12*dot(shift,shift));
        flux+=25*lunarGain()*star*(1-moon);
    }
    [branch]if(flux>0&&d.y>=0)c+=airInfinity(d)*flux;
    return c;
}
#endif

struct CloudLight{float3 sun;float3 dome;float3 angular;};
#if OLD_LIGHT
CloudLight prepareCloud(float mu){
    CloudLight c=(CloudLight)0;c.angular.x=mu;return c;
}
float3 cloudSource(float4 v,CloudLight co){
    float mu=co.angular.x;
    float3 diffuse=lerp(float3(.018,.026,.057),float3(.14,.212,.32),legacyDay());
    float trans=v.z;
    float primary=.32+.078*phase(mu,.64)+.11*phase(mu,-.3);
    // Аппроксимация двух дополнительных порядков, без повторного затухания фона.
    float broad=Lighting*(.29*sqrt(trans)*(.56+.44*phase(mu,.33))+.11*sqrt(sqrt(trans)));
    return legacyLight()*(trans*primary+broad)+diffuse*(.23+1.17*v.w);
}
#else
// Угловая часть и спектр постоянны вдоль луча. Не читать SkyTex в каждой точке.
CloudLight prepareCloud(float mu){
    CloudLight c;
    c.sun=solarUnit*lightColor();
    c.dome=.5*(skyL(float3(.8,.6,0))+skyL(float3(-.8,.6,0)));
    c.angular.x=.84*(.83*phase(mu,.76)+.17*phase(mu,-.27));
    c.angular.y=1.1*(.45+.55*phase(mu,.38));
    c.angular.z=1.15*(1-clamp(mu,-1,1));
    return c;
}
float3 cloudSource(float4 v,CloudLight co){
    float trans=saturate(v.z),up=saturate(v.w),mult=saturate(Lighting);
    // В прозрачном пределе дополнительные порядки стремятся к нулю.
    float blocked=1-trans;
    float first=trans*co.angular.x;
    float second=blocked*sqrt(trans)*co.angular.y;
    // Интерполяция двух приближений высших порядков на уровне локального источника.
    float tau=-.69314718056*log2(max(trans,1e-20));
    float diffusion=trans>0?1/(1+tau/7):0;
    float tail=.35*blocked*blocked*(diffusion+sqrt(sqrt(sqrt(trans))));
    // Ограниченный возврат света, поступающего со стороны освещённой поверхности.
    // 0,31 ≈ 3/4 (1-g), g=0,83*0,76−0,17*0,27. Путь к небу — оценка открытости.
    float bounce=trans>0?co.angular.z*blocked*(.26+.74*up)/(1+.31*tau):0;
    float3 ambient=co.dome*(.43*up+.22*sqrt(up)*mult);
    return co.sun*(first+mult*(second+tail+bounce))+ambient;
}
#endif
float3 cloudSource(float4 v,float mu){return cloudSource(v,prepareCloud(mu));}
