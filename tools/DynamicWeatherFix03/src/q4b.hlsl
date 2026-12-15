#define PACKED 0
#define OLD_MORPH 0
#define OLD_LIGHT 0
#define OLD_SKY 0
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
    uint Filter,Shape,Options,Band;
}
struct SampleLT{ float4 lt; float4 guide; };
Texture3D<float4> NoiseTex:register(t0);
Texture3D<float4> Field:register(t1);
Texture3D<float2> Mass:register(t2);
Texture3D<float4> Lit:register(t3);
Texture3D<float4> TransportLUT:register(t8);
Texture3D<float2> Fine:register(t9);
RWTexture3D<float2> FineOut:register(u12);
Texture3D<float4> SkyTex:register(t4);
RWTexture3D<float4> SkyOut:register(u8);
SamplerState Wrap:register(s0);
SamplerState Clamp:register(s1);
RWTexture3D<float4> NoiseOut:register(u0);
RWTexture3D<float4> FieldOut:register(u1);
Texture3D<float2> FarField:register(t6);
Texture3D<float> NearField:register(t7);
RWTexture3D<float2> FarOut:register(u10);
RWTexture3D<float> InnerOut:register(u11);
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
static const float3 extent=float3(32,8,32);
static const float3 origin=float3(-16,0,-6);
float3 uvw(float3 p){return (p-origin)/extent;}
float noise3(float3 p){return NoiseTex.SampleLevel(Wrap,(p+.5)/64,0).x;}
float n2(float2 p){return noise3(float3(p,18));}
float2 advect(float2 p,float speed){return p-Time*Wind*float2(speed,.27*speed);}
float bell(float2 p,float2 r){float2 d=p/r;return exp(-dot(d,d));}
float mode(uint id){return lerp(lerp(float(A==id),float(B==id),Inner),float(C==id),Outer);}
float3 sunDir(){float az=(Flags&131072)?-1.24:(Flags&524288)?2.4:.32;return float3(sin(az)*cos(Sun),sin(Sun),cos(az)*cos(Sun));}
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
// Шум периодичен по всем трём осям. Частоты заданы на период, а не на километр.
float3 cellSeed(int3 cell, int period, uint salt){
    uint3 c=(uint3)(uint3(cell+period)%uint(period));
    uint bits=hash(c.x+37u*c.y+1369u*c.z+Seed*4567u+salt);
    return float3(uint3(bits,bits>>10,bits>>20)&1023u)*(1.0/1024.0)-.5;
}
float billowField(float3 x,int period,uint salt){
    float3 t=x*period;
    int3 base=(int3)floor(t);
    float d2=2;
    [loop] for(uint j=0;j<27u;j++){
        int3 offset=int3(j%3u,(j/3u)%3u,j/9u)-1;
        float3 v=offset+.5+.82*cellSeed(base+offset,period,salt)-frac(t);
        d2=min(d2,dot(v,v));
    }
    return saturate(1.09-1.18*sqrt(d2));
}
float gradientField(float3 x){
    float3 p=x*8;
    float3 u=frac(p);
    float3 s=u*u*u*(10+u*(6*u-15));
    float r=0;
    [unroll] for(int j=0;j<8;j++){
        int3 o=int3(j&1,(j>>1)&1,j>>2);
        float3 g=cellSeed((int3)floor(p)+o,8,325621u);
        float3 w=lerp(1-s,s,float3(o));
        r+=dot(u-o,g)*rsqrt(max(.001,dot(g,g)))*w.x*w.y*w.z;
    }
    return saturate(.5+1.12*r);
}
[numthreads(4,4,4)]
void Noise(uint3 i:SV_DispatchThreadID){
    uint key=i.x+64*(i.y+64*i.z)+Seed*4567;
#if OLD_MORPH
    NoiseOut[i]=float4(rand01(key),rand01(key+789123),rand01(key+3456789),rand01(key+1290123));
#else
    float3 t=(float3(i)+.5)/64;
    NoiseOut[i]=float4(rand01(key),gradientField(t),billowField(t,8,7187u),billowField(t,14,92137u));
#endif
}
float3 structureAt(float3 uv){
    return NoiseTex.SampleLevel(Wrap,uv,0).yzw-.5;
}
// Плотность в км^-1 и интенсивность осадков. Множитель 1.12 применяет потребитель.

// Уточнения выполняются при построении плотности. Положение привязано
// к уже перенесённым полям ветра, без входов от экрана или номера кадра.
float cuSigma02(float3 p, float bottom, float cap, float cover, float sparse,
                float3 bend, float3 lobe, float3 fine, float head) {
    // У одного восходящего потока меняются и высота, и очертания гребня.
    // Высоты некомпактных и тонких облаков расходятся ещё до эрозии.
    float vigor=clamp(1.13*lobe.x+.71*bend.z+.59*head,-.35,.49);
    float roof=clamp(cap+.52*vigor+.13*fine.y,bottom+.33,3.8);
    float t=saturate((p.y-bottom)/(roof-bottom));
    float h=profile(p.y,bottom,roof,.145,.69-.26*sparse);
    float3 tips=structureAt(p.yzx*float3(.299,.313,.272)+.057*lobe.zxy+.029*fine+.67);
    float rim=max(.38*fine.y+.29*tips.y,.38*tips.y+.22*tips.z-.032);
    float growth=.075*vigor+.095*(.58-t)*lobe.z;
    float cut=cover-.548+.047*sparse+head+growth-.295*(1-h);
    // Детали уменьшают края и иногда выступают над ними. Цельная сердцевина
    // не рассыпается на изолированные точки даже при большом положительном cut.
    float edge=1-smoothstep(.04,.25,cut);
    cut+=edge*(.40*rim+.055*tips.x-.026);
    // Сохраняем площадь и массу по столбцам до уточнения вблизи R18.
    float up=smoothstep(.12,.74,t);
    float ridge=.11*tips.y+.062*tips.z+.051*fine.y;
    float folded=cut+edge*(up*ridge-.047*(1-up)*rim);
    float occupied=smoothstep(-.038,.160,folded-(.043+.033*sparse));
    float rate=clamp(1+1.23*head+.21*fine.x+.59*tips.y+.21*vigor,.35,1.76);
    return 5.27*h*occupied*rate;
}

float rainVeil02(float2 q, float2 fall, float y, float bottom, float3 wet,
                 float moisture, float storm) {
    // Вертикально связные ленты следуют сносу. Ширина, зазоры и кривизна
    // зависят от отдельного поля с более крупным горизонтальным масштабом.
    float3 drift=structureAt(float3(q.x*.094,y*.039,q.y*.106)+.466);
    float drop=saturate((bottom-y)/max(.18,bottom));
    float2 w=fall+(.35+1.35*drop)*drift.xy+.27*wet.yz
                  +.68*drop*float2(drift.z,-drift.x);
    w+=float2(wet.z,-wet.x)*(.18+.43*drop)+drift.zy*(.37-.58*drop);
    float2 r=float2(.87*w.x+.49*w.y,.87*w.y-.49*w.x);
    float3 strands=structureAt(float3(r.x*.338,y*.047,r.y*.156)+.028*drift.yzx+.693);
    float gap=.44*drift.y+.46*strands.x+.34*wet.x+.22*strands.y+.22*strands.z;
    float band=smoothstep(-.23,.14,gap+.22*(moisture-.42));
    float patch=lerp(1,.17+1.08*band,.35+.65*storm);
    float intensity=clamp(.96+.87*wet.x+.41*wet.z+.90*strands.y+.34*drift.x,.09,2.1);
    // Нормировка общей вертикальной толщины на seed 71, режим 14.
    return .889*patch*intensity;
}

// Вертикальная оптическая толщина Ci. Тонкие ветви гаснут при росте
// углового следа. Общий каркас, Cs и Cc остаются независимыми.
float cirrus02(float2 strand, float3 a, float3 b, float3 curl, float3 z,
               float footprint, float original, float amount) {
    float k=1-smoothstep(.025,.205,footprint);
    float3 fiber=0;
    [branch] if(k>0) {
        float2 s=strand+float2(.33*a.x+.18*b.y,.12*curl.x+.081*a.y+.045*b.y);
        fiber=structureAt(float3(s*float2(.044,.69),.546));
    }
    float along=.54*z.x+.36*curl.x+.09*curl.z+.18*a.x+.19*b.x;
    float material=smoothstep(-.118,.27,along+.09*a.y);
    float thread=smoothstep(-.15,.27,fiber.x+.56*fiber.y+.24*b.x);
    float wisps=material*(.022+.033*thread+.021*fiber.y);
    return lerp(original,.51*original+.49*amount*max(0,wisps),k);
}
float2 morph(float3 pos,float4 f,out float layer){
    layer=0;
    float y=pos.y;
    float ns=mode(23),st=mode(4),sc=mode(20),asLayer=mode(24);
    float sheet=st+mode(7)+mode(8)+mode(9)+ns;
    float storm=mode(12)+mode(13)+mode(14)+mode(15)+mode(16)+mode(18)+mode(19);
    float pair=mode(14)+mode(16)+mode(19);
    float right=pair*smoothstep(-1,4,pos.x);
    float speed=lerp(1,1.1-1.82*right,storm);
    float2 q=advect(pos.xz,speed);
    float baseRipple=n2(q*.83+53)-.5;
    float bottom=1.27-.62*sheet-.19*st-.32*sc-.38*saturate(f.w*2)+
                 (.25+.54*storm-.12*sheet+.38*ns)*baseRipple;
    bottom+=storm*(.35*(n2(q*1.72+28)-.5)+.19*right);
    float rain=0,cloud=0;
    [branch] if(f.z>0 && y<bottom+.32){
        // Сдвиг неоднородностей к подветренной стороне у поверхности.
        float slope=clamp(23*Wind,-1.2,1.2);
        float2 fall=q+float2(1,.27)*slope*(y-bottom)*(.44+1.12*n2(q*.31+17))+float2(.17,.18)*baseRipple;
        float3 wet=structureAt(float3(fall.x*.18,y*.051,fall.y*.22)+.73);
        float filament=n2(fall*float2(3.57,2.1)+wet.xy*.81+18)-.5;
        float evaporation=lerp(1,smoothstep(.18+.21*wet.x,1.02+.32*wet.y,y),mode(17));
        float intensity=clamp(1+1.72*wet.x+.92*wet.z+1.07*filament,.09,2.25);
        float rainCover=lerp(1,.29+.74*smoothstep(.22,.91,f.z+.65*wet.y+.58*wet.x),storm);
        [branch] if((Shape&2u)!=0 && storm>0) {
            intensity=lerp(rainCover*intensity,rainVeil02(q,fall,y,bottom,wet,f.z,storm),storm);
            rainCover=1;
        }
        rain=f.z*rainCover*intensity*evaporation*(1-smoothstep(bottom,bottom+.32,y));
    }
    [branch] if(y>bottom && y<3.86 && f.x>.065 && asLayer<1){
        // Разные профили низких облаков и гряд. В ядре грозы не даём
        // насыщенной карте покрытия заполнить нижний ярус целиком.
        float3 p=float3(q.x-.14*y,y,q.y);
        float3 bend=structureAt(p*float3(.091,.067,.104)+.34);
        float3 u=p*float3(.103,.087+.072*sc,.112)+.055*bend;
        float3 lobe=structureAt(u);
        float3 fine=structureAt(u.zxy*2.39+.52);
        float form=.50*lobe.x+.48*lobe.y+.21*lobe.z+.28*bend.x+.26*fine.y+.16*fine.z;
        float cap=2.57+.82*baseRipple+.35*bend.y+.51*storm-.51*mode(1)-.69*sc;
        cap=lerp(cap,1.52+.45*baseRipple-.50*st+2.10*ns,sheet);
        float h=profile(y,bottom,cap,.18-.06*sc,.83-.43*sheet+.09*sc-.29*mode(1));
        float core=smoothstep(.21,.82,f.w);
        float cover=f.x-storm*(.19+.07*core)-.068*(mode(3)+mode(6));
        float fill=cover-.523+.047*mode(1)+.055*sc+form*(1-.46*sheet)-.37*(1-h);
        float mass=saturate(5.6*fill)*h;
        cloud=mass*(3.28-1.1*st)*clamp(1+.85*form+.61*fine.x,.35,1.64)*(1-asLayer);
        cloud*=lerp(1,.34+.21*bend.y+.17*form,ns);
        // Плотные ядра Cu с более резким переходом. Оба масштаба уже в регистрах.
        float cluster=.24*lobe.x+.71*lobe.y+.11*lobe.z+.20*bend.x+.25*fine.y+.102*fine.z;
        float head=max(cluster,.175*lobe.x+.55*lobe.y+.45*fine.y+.21*bend.x-.076);
        float compact=cover-.548+.047*mode(1)+head-.295*(1-h);
        float puff=5.27*h*smoothstep(-.025,.128,compact)*clamp(1+1.52*head+.29*fine.x,.35,1.76);
        [branch] if((Shape&1u)!=0 && (mode(1)+mode(3)+mode(6))>0)
            puff=cuSigma02(p,bottom,cap,cover,mode(1),bend,lobe,fine,head);
        cloud=lerp(cloud,puff,saturate(mode(1)+mode(3)+mode(6)));
    }
    [branch] if(y>2.65 && y<5.12 && (f.y>0 || asLayer>0)){
        float2 mid=advect(pos.xz,-1.45);
        float3 m=structureAt(float3(mid.x*.113,y*.24,mid.y*.179)+.29);
        float3 fleck=structureAt(float3(mid.x*.22,y*.27,mid.y*.34)+.046*m.zxy);
        float flat=saturate(asLayer+ns);
        float h=profile(y,3.54+.43*m.x-.61*flat,4.59+.54*m.x+.19*flat,.35,.55);
        float fill=f.y+.29*m.x+.38*fleck.y+.19*fleck.z-.51-.23*(1-h);
        float ac=saturate(6*fill);
        float middle=lerp(ac,saturate(.64+.46*m.x+.27*fleck.x)*smoothstep(0,.29,f.x),flat);
        layer=h*middle*(1.71-.62*ns-.83*asLayer);cloud+=layer;
    }
    [branch] if(storm>0 && y>bottom && y<7.86){
        // Опорная точка восходящего потока. Верхняя часть разносится быстрее.
        // Левый фронт растёт почти вертикально, на правом сильнее снос и растекание.
        float tail=smoothstep(4.72,6.92,y);
        float2 shift=lerp(float2(.076,.043),float2(.244,-.06),right)*(y-1)
                    +lerp(float2(.36,.03),float2(1.87,.42),right)*tail;
        float3 foot=uvw(pos-float3(shift.x,0,shift.y));
        float tower=Field.SampleLevel(Clamp,float3(foot.x,.5,foot.z),0).w;
        [branch] if(tower>0){
            float2 stem=q-shift;
            float3 p=float3(stem.x,y,stem.y);
            // Сначала вытянутые вверх потоки. Локальные выступы растут вокруг
            // одной основы и имеют общий масштаб деформации, но разные радиусы.
            float3 macro=structureAt(p*float3(.058,.021,.069)+.13);
            float3 shaft=structureAt(p*float3(.073,.028,.082)+.039*macro.yzx+.62);
            float3 warped=p+.42*macro.zxy+.23*shaft.yzx;
            float3 bulb=structureAt(warped*float3(.131,.114,.137)+.87);
            float3 crown=structureAt(warped.zxy*float3(.257,.294,.259)+.027*bulb.yzx+.37);
            float rise=.66*macro.x+.37*macro.y+.53*shaft.y+.21*shaft.x;
            float life=smoothstep(.06,.91,tower+.31*rise);
            float cap=clamp(4.39+2.21*life+3.06*rise+.66*shaft.z-.72*right,2.88,7.83);
            float h=profile(y,bottom,cap,.24,1.09);
            float crownAge=smoothstep(1.32,5.86,y);
            float stemMass=.54*life-.268+.54*rise+.16*shaft.z-.088*crownAge;
            float bud=.703*bulb.y+.1*bulb.z+.081*bulb.x;
            float nodules=.33*crown.y+.13*crown.z+.065*crown.x;
            float primary=stemMass+bud+nodules;
            // Большие гребни и рассеянные более мелкие головки на их границе.
            float outerRing=stemMass+.37*bud+.88*crown.y-.084;
            float potential=max(primary,outerRing)-.40*(1-h);
            float column=smoothstep(-.017,.093,potential);
            float spine=smoothstep(.40,.96,tower+.35*rise)*(1-smoothstep(2.73,5.43,y));
            column=max(column,spine*saturate(.72+.56*rise+.37*bud));
            float3 ice=structureAt(p*float3(.037,.234,.112)+.24);
            float anvil=profile(y,4.53+.67*ice.y,6.46+.47*macro.x+.56*ice.x,1.21,.55);
            float veil=anvil*right*saturate(3.7*(tower-.28+.51*macro.x+.32*ice.x+.24*ice.z));
            float support=smoothstep(.04,.31,tower);
            float body=(4.65+2.15*crownAge)*h*column;
            float heads=smoothstep(.011,.201,max(bud+nodules,.88*crown.y-.084));
            body*=1+heads*(.34+.42*crownAge);
            cloud+=support*(body+1.18*veil)*clamp(.94+1.48*bud+1.03*nodules+.44*rise,.31,1.71);
        }
    }
    return float2(cloud,rain);
}

Texture3D<float> Bounds:register(t5);
RWTexture3D<float> MaxOut:register(u9);
groupshared uint full;
// Блок 6³ плюс ореол по вокселю со всех сторон. Поле не расширяется за поддержку Mass.
[numthreads(8,8,8)]
void Occupancy(uint3 g:SV_GroupID,uint3 l:SV_GroupThreadID,uint idx:SV_GroupIndex){
    if(idx==0)full=0;
    GroupMemoryBarrierWithGroupSync();
    float mx=0;
    // Восемь центров одним чтением. Для неотрицательной плотности нуль
    // среднего возможен лишь при пустой поддержке с учётом точности фильтра.
    uint halo=(Options&1)?4u:2u;
    uint span=3u+halo;
    if(idx<span*span*span){
        uint3 offset=uint3(idx%span,(idx/span)%span,idx/(span*span));
        float3 pos=(float3(g*6+offset*2)+1.-halo)/(extent*6);
        float2 density=Mass.SampleLevel(Clamp,pos,0).xy;
        mx=dot(density,float2(1,1.12));
    }
    if(Options&32){
        int3 start=int3(g)*12-int3(96,0,84);
        [branch]if(all(start>=-12)&&all(start<=int3(192,72,192))){
            [unroll]for(uint k=idx;k<1024;k+=512){
                if(k<1000){
                    int3 c=start+2*int3(k%10,(k/10)%10,k/100)-3;
                    float2 fine=Fine.SampleLevel(Clamp,float3(c)/float3(192,72,192),0);
                    mx=max(mx,dot(fine,float2(1,1.12)));
                }
            }
        }
    }
    if(mx>0)InterlockedMax(full,asuint(mx));
    GroupMemoryBarrierWithGroupSync();
    if(idx==0)MaxOut[g]=asfloat(full);
}
float3 detailPosition(float3 p);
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
void Density(uint3 i:SV_DispatchThreadID){MassOut[i]=continuousMass(origin+(i+.5)/Mix).xy;}
// Чистые Cu занимают только высотный диапазон над общим основанием.
float beltWeight(){return saturate(mode(1)+mode(3));}
float beltStep(){return lerp(.20,.135-.030*mode(1),beltWeight());}
float beltOffset(float2 p){
    float r=n2(advect(p,1)*.83+53)-.5;
    return beltWeight()*(1.145+.25*r);
}
float beltTap(float3 p){
    p.y+=beltOffset(p.xz);
    float2 a=advect(p.xz,1);
    float lo=.55*n2(a*.38)+.31*n2(a*.96+15.2)+.14*n2(a*2.7+6);
    float2 m=advect(p.xz,-1.45);
    float mid=.56*n2(m*.5)+.23*n2(m*1.6)+.21*(.5+.5*sin(m.x*3.1+m.y*1.3+3*n2(m*.48)));
    float layer;
    float density=morph(p,float4(lo-.235*mode(1),mid*mode(6),0,0),layer).x;
    if(!(Shape&8))density*=.52+2.64*smoothstep(.22,2.7,density);
    return density;
}
[numthreads(4,4,4)]
void Interior(uint3 i:SV_DispatchThreadID){
    if(i.y>=18)return;
    float3 p=float3(-48,0,-12)+(i+.5)*float3(.5,beltStep(),.5);
    [branch]if(beltWeight()>0){
        // Пара симметричных подузлов. Диагональ постоянна на мировой колонке.
        float side=(hash(i.x+192u*i.z)&1u)?.125:-.125;
        float3 delta=float3(.125,0,side);
        float two=.5*(beltTap(p+delta)+beltTap(p-delta));
        [branch]if(beltWeight()<1)two=lerp(beltTap(p),two,beltWeight());
        InnerOut[i]=lerp(two,sqrt(max(two,0)),beltWeight());
    }else InnerOut[i]=beltTap(p);
}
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


// Среднее по восьми точкам с сохранением вклада в оптическую толщину.
// У дальнего пути нет повторного domain warp и повторной выборки света.
[numthreads(4,4,4)]
void Prefilter(uint3 i:SV_DispatchThreadID){
    float4 m=0;
    [unroll]for(uint j=0;j<8;j++){
        float3 o=float3(j&1,(j>>1)&1,j>>2);
        float3 p=origin+(i*2+o+.5)/6;
        float4 v=float4(Mass.SampleLevel(Clamp,uvw(p),0),0,0);
        float3 a=structureAt(detailPosition(p)*.345+.71);
        float chip=.45*a.z;
        v.x=max(0,v.x*(1.18+1.17*chip)-.43+chip*1.31)*smoothstep(0,.41,v.x);
        m+=v;
    }
    FarOut[i]=m.xy*.125;
}


float exitDistance(float3 o,float3 d){
    float3 t=lerp(o-origin,origin+extent-o,step(0,d))/max(abs(d),1e-6);
    return min(t.x,min(t.y,t.z));
}
float phase(float cosine,float g){float a=max(.001,1+g*g-2*g*cosine);return (1-g*g)/(a*sqrt(a));}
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
// Нормировка интеграла по телесному углу с косинусом, включая зону AA.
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
    float pixelSize=2*tan(.5*Fov)/H;
    float aa=.6*pixelSize;
    float solar=1-smoothstep(.00465-aa,.00465+aa,length(d-sunDir()));
    float moon=1-smoothstep(.00452-aa,.00452+aa,length(d-lunarDir()));
    float3 c=skyL(d);
    float flux=diskL(.00465,aa)*solar+diskL(.00452,aa)*moon*lunarGain();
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

// Только источник повторного рассеяния в единицах E/(4π).
// Фаза 0.83 HG(.76)+0.17 HG(−.27), ω=.98, без отражения от грунта.
// TransportLUT и Clamp объявляет вызывающий шейдер. Порядок [32,24,32] по XYZ.
float slabMSBlend(float tauSun,float tauDown,float sunY,float viewY,float cosScatter,float farWeight){
    float m0=clamp(sunY,.05,1.);
    float x=m0*max(tauSun,0.);
    float y=max(tauDown,0.);
    float u=clamp(viewY,-1.,1.);
    float c=clamp(cosScatter,-1.,1.);
    float2 xy=saturate(log2(1.+float2(x,y)/float2(.12,.24))/log2(float2(401.,201.)));
    float3 tc=(float3(xy,(m0-.05)/.95)*float3(31.,23.,15.)+.5)/float3(32.,24.,32.);
    float4 a=TransportLUT.SampleLevel(Clamp,tc,0);
    float h=phase(c,.5776);
    float broad=dot(a,float4(1.,u,1.5*u*u-.5,h));
    float high=0.;
    [branch]if(farWeight<1.){
        float4 b=TransportLUT.SampleLevel(Clamp,tc+float3(0.,0.,.5),0);
        float r=c-m0*u;
        float twice=2.*r*r-(1.-u*u)*(1.-m0*m0);
        high=dot(b,float4(.5*u*(5.*u*u-3.),r,u*r,twice));
    }
    // За пределом верхней оси продолжаем затухание по медленнейшей собственной моде.
    float slow=exp(-.15756095197*max(0.,x-48.));
    return max(0.,broad+(1.-saturate(farWeight))*high)*slow;
}
float slabMS(float tauSun,float tauDown,float sunY,float viewY,float cosScatter){
    return slabMSBlend(tauSun,tauDown,sunY,viewY,cosScatter,0.);
}
float slabMSFar(float tauSun,float tauDown,float sunY,float viewY,float cosScatter){
    return slabMSBlend(tauSun,tauDown,sunY,viewY,cosScatter,1.);
}
struct CloudLight{float3 sun;float3 dome;float2 angular;};
CloudLight prepareCloud(float mu){
    CloudLight c;
    c.sun=solarUnit*lightColor();
    c.dome=.5*(skyL(float3(.8,.6,0))+skyL(float3(-.8,.6,0)));
    c.angular=float2(.98*(.83*phase(mu,.76)+.17*phase(mu,-.27)),mu);
    return c;
}
// v.z — столб к Солнцу. Видимость неба и оптический путь вниз независимы.
// Изолированный тест slab не включает атмосферную и небесную подсветку.
float3 source03(float4 v,CloudLight co,float down,float viewY,float farW){
    float tau=max(0,v.z),up=saturate(v.w),mult=saturate(Lighting);
    float direct=exp(-tau)*co.angular.x;
    float higher=slabMSBlend(tau,down,lightDir().y,viewY,co.angular.y,farW);
    float3 dome=co.dome*(.43*up+.22*sqrt(up)*mult);
    return co.sun*(direct+mult*higher)+dome;
}


// Эксперимент AP-3. Подключать после Air2.hlsli.
// L — взвешенная радианс облаков и осадков, T — остаток серого пропускания.
// Участок до облаков из одного среднего расстояния не заменяет точную квадратуру.
float3 applyAerial(float3 L,float T,float3 d,float distanceKm,float directWeight){
#if OLD_SKY
    return L;
#else
    
    float t=max(0,distanceKm),h=max(Y,0);
    float dz=max(-h,t*(d.y+t*(1-d.y*d.y)/(3*planetKm)));
    float2 a=dz/heightsKm;
    float2 meanRho=(1-exp(-a))/max(.0001,abs(a))*sign(a);
    meanRho=lerp(1-.5*a,meanRho,step(.001,abs(a)))*exp(-h/heightsKm);
    float3 tauR=t*betaR_km*meanRho.x;
    float tauM=t*betaM_km*meanRho.y;
    float3 tau=tauR+tauM;
    float3 tr=exp(-tau);
    float3 factor=lerp(1-.5*tau,(1-tr)/max(.0001,tau),step(.001,tau));
    // Эффективные высоты двух разных профилей. Для заката высота особенно важна.
    float3 ld=lightDir();
    float mu=clamp(dot(ld,d),-1,1);
    float gain=Sun<-.086?lunarGain():1;
    float3 r=incoming(max(0,h+.43*dz),ld.y)*gain;
    float3 m=incoming(max(0,h+min(.42*dz,1.15)),ld.y)*gain;
    float3 rayIn=tauR*r;
    float3 mieIn=.9*tauM*m;
    float3 primary=rayIn*(.75*(1+mu*mu))+mieIn*phase(mu,.8);
    float3 f=.5*(1-exp(-1.75*(betaR_km*meanRho.x*8+.9*betaM_km*meanRho.y*1.2)));
    float3 diffuse=(rayIn+mieIn)*f/(1-f);
    float3 front=solarUnit*factor*(saturate(directWeight)*primary+diffuse);
    return tr*L+(1-T)*front;
#endif
}

// Пояс Cu за внешней границей с атмосферной кривизной и тем же генератором форм.
float borderTau(float3 o,float3 d,out float depth,bool view){
    float w=mode(1)+mode(3)+mode(6);
    float tau=0,dist=0;
    [branch]if(w>0&&o.y<3.12&&d.y>0&&d.y<.34&&!(Flags&32)){
        float start=max(exitDistance(o,d)-1.4,max(0,(.72-o.y)/d.y));
        float last=min(64,(3.12-o.y)/d.y);
        float fadeStart=start;
        float belt=(view&&(Options&2u))?beltWeight():0.;
        [branch]if(belt>0){
            float2 dh=max(0.,float2(1.,3.69-.49*mode(1))-o.y);
            float2 cuts=2.*dh/(d.y+sqrt(d.y*d.y+dh/3180.));
            float seam=max(0.,exitDistance(o,d)-1.4);
            fadeStart=lerp(start,seam,belt);
            start=lerp(start,max(seam,cuts.x),belt);
            last=lerp(last,min(54.,cuts.y),belt);
        }
        uint n=view?uint(64.+32.*belt):32u;
        float ds=max(0,last-start)/n;
        [branch]if(ds>0){
            [loop]for(uint j=0;j<n;j++){
                float s=start+(j+.5)*ds;
                float3 p=o+d*s;
                float density=0;
                if(view&&(Options&2)){
                    p.y+=s*s/12720;
                    float3 uv=(p-float3(-48,0,-12))/float3(96,4.,96);
                    uv.y=min((p.y-beltOffset(p.xz))/(20.*beltStep()),17.5/20);
                    float mask=1-smoothstep(42,47,abs(p.x));
                    mask*=smoothstep(-12,-9,p.z);
                    float root=NearField.SampleLevel(Clamp,uv,0).x;
                    // Точное обращение (1-w)*sigma + w*sqrt(sigma) в том числе в смеси погод.
                    float den=belt+sqrt(belt*belt+4.*(1.-belt)*root);
                    float mapped=2.*root/max(den,1.e-12);
                    density=mapped*mapped*mask;
                }else{
                float2 a=advect(p.xz,1);
                p.y+=s*s/12720;
                float lo=.55*n2(a*.38)+.31*n2(a*.96+15.2)+.14*n2(a*2.7+6);
                float mid=0;
                float2 m=advect(p.xz,-1.45);
                if(mode(6)>0)mid=.56*n2(m*.5)+.23*n2(m*1.6)+.21*(.5+.5*sin(m.x*3.1+m.y*1.3+3*n2(m*.48)));
                float layer;
                density=morph(p,float4(lo-.235*mode(1),mid,0,0),layer).x;
                if(!(Shape&8))density*=.52+2.64*smoothstep(.22,2.7,density);
                }
                float t=ds*density*smoothstep(fadeStart,fadeStart+2,s)*(1-smoothstep(32,54,s));
                tau+=t;dist+=s*t;
            }
        }
    }
    depth=dist/max(1e-5,tau);
    return w*tau*.68;
}
float outerTau(float3 p,float3 d,out float depth){return borderTau(p,d,depth,false);}
float3 distant(float3 d,float3 boundary){
    float depth=0;
    float tau=borderTau(eye(),d,depth,true);
    [branch]if(tau>0){
        float tr=exp(-tau);
        // Внутренний интеграл по столбу с затуханием по лучу наблюдения.
        float mu=dot(d,lightDir());
        float front=(1-exp(-1.41*tau))/(1.41*max(1e-6,1-tr));
        float back=(exp(-.41*tau)-tr)/(.59*max(1e-6,1-tr));
        float eff=tau<.001?.205*tau:-log(clamp(lerp(front,back,.58+.42*mu),1.e-10,1));
        float3 c=source03(float4(1,0,eff,exp(-min(tau,2.5)*.29)),prepareCloud(mu),.5*tau*abs(d.y),d.y,1);
        float3 through=airT(d,depth);
        boundary=boundary*tr+(1-tr)*(through*c+skyL(d)*airFraction(d,through));
    }
    return boundary;
}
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
    float3 patch=structureAt(float3((p+1.8*curl.xy+.78*a.xz)*float2(.155,.22),.67));
    float cells=.41*patch.y+.33*patch.x+.27*patch.z+.28*b.x+.16*a.y;
    float ice02=ci*.082*smoothstep(-.13,.54,w)*saturate(.64+.47*b.x+fine*(.38*wisps.y+.45*streak.x));
    [branch] if((Shape&4u)!=0 && ci>0)
        ice02=cirrus02(strand,a,b,curl,z,footprint,ice02,ci);
    float tau=ice02+
              cs*(.076+.065*z.x+.044*w)+cc*(.008+.16*fine*smoothstep(-.05,.24,cells)*smoothstep(-.32,.19,z.x+curl.y));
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
    return float4(multilevel(origin+uv*extent,Mass.SampleLevel(Clamp,uv,0)),max(0,v.x),v.w);
}
float4 refineLayer(float3 p,float4 v,float k,float3 sun,float ratio,bool layers,out float fraction,float mu) {
    float3 q=detailPosition(p);
    float3 a=structureAt(q*.345+.71);
    float3 b=structureAt(q.zxy*.756+.133*a+.17);
    float3 bend=.24*a+.063*b;
    float chip=.47*b.y+.17*b.x+.45*a.z;
    [branch]if(k>.02){
        float3 c=structureAt(q.yzx*1.83+.18*b+.091*a);
        bend+=k*.021*c;
        chip+=k*(.17*c.y+.08*c.z+.06*c.x);
    }
    float4 w=readLight(uvw(p+bend));
    float4 other=0;
    [branch]if(layers)other=massAt(p+bend);
    float base=lerp(v.x,w.x,.88);
    fraction=saturate(lerp(v.x*ratio,other.z,.88)/max(1e-6,base));
    float sigma=max(0,base*(1.18+1.17*chip)-.43+chip*1.31);
    sigma*=smoothstep(0,.41,base);
    float2 tr=lerp(v.zw,w.zw,.85);
    if(!(Flags&16384)){
        // Предсказание поправки к локальному столбу с ограничением оптической толщины.
        float2 delta=clamp((base-sigma)*float2(.19,.095),-.62,.47);
        tr.x-=delta.x;tr.y*=exp(delta.y);
        [branch]if(k>.01&&!(Flags&256)&&(!(Options&256)||mu>.925)){
            float3 r=p+.116*sun;
            float2 mass=Mass.SampleLevel(Clamp,uvw(r),0).xy;
            float3 f=structureAt((q+.116*sun)*.345+.71);
            float projected=Mass.SampleLevel(Clamp,uvw(r+.43*f),0).x;
            float adj=(mass.x-max(0,projected*(1+.79*f.z)-.23))*.148;
            tr.x-=k*clamp(adj,-.54,.46)*((Options&256)?smoothstep(.925,.99,mu):1);
        }
    }else tr=v.zw;
    return float4(sigma,v.y,max(0,tr.x),saturate(tr.y));
}
float4 refine(float3 p,float4 v,float k,float3 sun){
    float unused;
    return refineLayer(p,v,k,sun,0,false,unused,1.);
}
[numthreads(4,4,4)]
void Light(uint3 i:SV_DispatchThreadID){
    uint lw,lh,ld;
    LitOut.GetDimensions(lw,lh,ld);
    float3 p=origin+(i+.5)*extent/float3(lw,lh,ld);
    float3 l=lightDir();
    bool receiver=p.y<1.0/3.0;
    float dist=length(p-eye());
    float focus=dot(l,(p-eye())/max(.001,dist));
    float k=importance(dist,focus);
    float limit=exitDistance(p,l);
    bool exact=(Flags&4096)!=0;
    uint n=exact?96u:((Flags&32768)||receiver?48u:12u);
    if(!exact&&n==12&&l.y<.34)n=24;
    float sub=n!=12?0:smoothstep(.12,.95,k);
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
        float2 sig=0;
        [branch]if(sub<1){sig=lightMass(r);evaluations++;}
        [branch]if(sub>0){
            float3 offset=(next-prev)*l*.25;
            float2 two=.5*(lightMass(r+offset)+lightMass(r-offset));
            sig=lerp(sig,two,sub);evaluations+=2;
        }
        tau+=sigmaOf(sig)*(next-prev);prev=next;
        // Прямой свет почти исчез, но хвост рассеяния ещё чувствителен к длине пути.
    }
    float top=8-p.y;
    float below=0;
    [unroll]for(int h=0;h<8;h++){
        float x=(h+.5)/8;
        ambient+=sigmaOf(lightMass(p+float3(0,top*x*x,0)))*(top*x*.25);
        below+=sigmaOf(lightMass(p-float3(0,p.y*x*x,0)))*(p.y*x*.25);
    }
    // Индекс i описывает куб между центрами i и i+1. Сдвиг каждой оси <=0.162 км.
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
    LitOut[i]=float4(tau,below,hull,exp(-ambient*.54));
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
float farWeight(float s,float mu);
void finish(uint2 px,SampleLT cur,float4 lo,float4 hi){
    History[px.y*W+px.x]=cur;
}
// Важность независима от решения о частоте обновления света.
// Однородные участки на дальнем плане читают только кэшированные значения.
float farWeight(float s,float mu){
    float disk=smoothstep(.91,.993,mu);
    float grazing=1-smoothstep(.03,.25,lightDir().y);
    float protect=max(disk,max(.69*grazing,float((Options&128)!=0)));
    float scale=clamp(tan(Fov*.5)/.56,.57,1.22);
    return smoothstep(14.5,20.5,s*scale-min(1.,mode(14)+mode(16)+mode(19))*5.)*(1-protect);
}
float4 transport(float3 p,float s,float mu,float3 sun,float scale,float bias,float protect){
    float3 tc=uvw(p);
    float4 cache=Lit.SampleLevel(Clamp,tc,0);
    float4 v=float4(0,0,max(0,cache.x),cache.w);
    float blend=smoothstep(14.5,20.5,s*scale-bias)*(1-protect);
    if(Options&1048576)blend=smoothstep(10.,16.,s*scale-bias)*(1-protect);
    // Не опускаем вклад FarField, если ближняя поддержка пустая.
    [branch]if(blend<1){
        bool occupied=true;
        if(blend==0&&(Options&2097152)&&!(Options&16)){
            uint lw,lh,ld;
            Lit.GetDimensions(lw,lh,ld);
            int3 cell=(int3)floor((p-origin)*6-.5);
            [branch]if(lw==192&&all(cell>=0)&&all(cell<int3(191,47,191)))
                occupied=Lit.Load(int4(cell,0)).z>0;
        }
        [branch]if(occupied){
            v.xy=multilevel(p,Mass.SampleLevel(Clamp,tc,0));
            [branch]if(Options&16)v.xy=continuousMass(p).xy;
            if(blend<.9999&&!(Flags&1024)){
        float ignored;
        v=refineLayer(p,v,importance(s,mu),sun,0,false,ignored,mu);
            }
        }
    }
    [branch]if(blend>0)v.xy=lerp(v.xy,FarField.SampleLevel(Clamp,uvw(p),0).xy,blend);
    return v;
}
void march(uint2 px,bool direct){
    if(px.x>=W||px.y>=H)return;
    uint id=px.y*W+px.x;
    float3 d=ray(px+.5),o=eye(),sun=lightDir();
    if(Options&8388608){
        // Таблица независимой проверки. Выход — direct, MS near, MS far, T.
        float t=px.x%16,down=px.x/16,inc=(px.y%8+.5)/8,vy=(px.y/8+.5)/2-1;
        float z=inc*vy+.6*sqrt(saturate((1-inc*inc)*(1-vy*vy)));
        float tau=t*t*.24/inc;
        SampleLT m;
        m.lt=float4(.98*(.83*phase(z,.76)+.17*phase(z,-.27))*exp(-tau),
            slabMS(tau,down,inc,vy,z),slabMSFar(tau,down,inc,vy,z),exp(-tau));
        m.guide=float4(tau,down,inc,vy);
        if(direct)finish(px,m,m.lt,m.lt);else Raw[id]=m;
        return;
    }
    float mu=dot(d,sun);
    float end=exitDistance(o,d);
    
    if(Band>0)end=min(end,Band==1?7.:Band==2?14.:21.);
    float start=0;
    bool dry=A==B&&B==C&&(A<=7||A==20||A==24);
    if(dry){
        float lower=A==5||A==24?2.34:((A==1||A==3||A==6)?.74:0);
        float upper=(A==5||A==6||A==24)?5.43:4.19;
        if(d.y>0){start=max(0,(lower-o.y)/d.y);end=min(end,(upper-o.y)/d.y);}
        if(d.y<=0&&o.y<lower)end=0;
    }
    if(A==B&&B==C&&(A==2||A==21||A==22))end=0;
    bool slab=(Flags&64)!=0;
    if(slab){start=0;end=3;}
    uint debug=Flags>>21;
    float stepKm=(Flags&16)||slab?max(1e-6,(end-start)/Steps):20./Steps;

    // Вблизи и вокруг яркого источника шаг меньше. Решение непрерывное по направлению.
    bool adapt=!(Flags&16)&&!slab;
    if(adapt)stepKm*=1-.15*smoothstep(.86,1,mu);
    float h0=adapt?.46:1,h1=adapt?.0145:0;
    if(adapt&&(Options&4)){
        float guard=max(smoothstep(.86,1,mu),1-smoothstep(.03,.25,sun.y));
        h0=lerp(.53,.46,guard);
        h1=lerp(.029,.0145,guard);
    }
    // Поддержка уточнения меньше 30 м. Локальный шаг ограничен диапазоном.
    if(adapt&&(Options&16384)){stepKm=20./Steps;h0=.30;h1=.0022;}
    if(adapt&&(Options&65536)){stepKm=20./Steps;h0=.24;h1=.0017;}
    float anchor=adapt?0:start;
        float jitter=(Flags&16)||slab?.5: .5+.045*((float((reversebits(F)^hash(id+Seed*489u))>>9)+.5)/8388608.-.5);
    float T=1;
    float3 L=0;
    float moment=0;
    float3 invD=1/max(abs(d),1e-7);
    float scale=clamp(tan(.5*Fov)/.56,.57,1.22);
    float bias=min(1.,mode(14)+mode(16)+mode(19))*5.;
    float protect=max(smoothstep(.91,.993,mu),max(.69*(1-smoothstep(.03,.25,sun.y)),float((Options&128)!=0)));
    if(!(Options&1))protect=1;
    float brick=6/Mix;
    float nextBlock=-1;
    float3 sunRGB=lightColor();CloudLight co=prepareCloud(mu);
    uint samples=0,refines=0,blocks=0;float3 counts=0;
    float baseIndex=adapt?max(0,floor((2*start/(sqrt(h0*h0+4*h1*start)+h0))/stepKm)):0;
    [loop]while(baseIndex<6144){
        float x=baseIndex*stepKm;
        float t=anchor+x*(h0+h1*x);
        if(t>=end)break;
        float ds=min(stepKm*(h0+h1*(2*x+stepKm)),end-t);
            float s=t+jitter*ds;
        float3 p=o+d*s;
        [branch]if(!(Flags&2048)&&s>=nextBlock&&!slab){
            float3 cell=(p-origin)/brick;
            int3 g=(int3)floor(cell);
            float3 face=lerp(frac(cell),1-frac(cell),step(0,d))*brick*invD;
            nextBlock=s+min(face.x,min(face.y,face.z));
            blocks++;
            if(Bounds.Load(int4(g,0))==0){
                float target=nextBlock-anchor;
                float idx=floor(2*target/(sqrt(h0*h0+4*h1*target)+h0)/stepKm);
                baseIndex=max(baseIndex+1,idx);nextBlock=-1;continue;
            }
        }
        float4 v=transport(p,s,mu,sun,scale,bias,protect);
        counts+=float3(s<7,s>=7&&s<14,s>=14);
        if(Options&4194304){
            float dFar=(Options&1048576)?16.:20.5;
            refines+=(s*scale-bias>=dFar&&protect==0)?1u:0u;
        }
        float sigma=sigmaOf(v.xy);
        if(slab)sigma=.37;
        [branch]if(sigma>0){
            float down=Lit.SampleLevel(Clamp,uvw(p),0).y;
            float lightLOD=(Options&4096)?smoothstep(8.,13.,s*scale)*(1-protect):0.;
            float3 c=source03(v,co,down,d.y,lightLOD);
            float3 src=c+(v.y*1.12/max(sigma,1e-7))*(.088*sunRGB-.51*c);
            if(slab)src=float3(.28,.61,.09);
            float tr=exp(-sigma*ds),weight=T*(1-tr);
            L+=weight*src;

            moment+=weight*s;
            T*=tr;
            if(T<.00045&&!(Flags&16)&&!(Options&8192))break;
        }
        baseIndex++;
    }
    SampleLT m;
    if(!slab&&!(Options&64)){
        float depth=moment/max(1-T,1e-6);
        float directWeight=1;
        if((Flags&8)&&depth>0){
            directWeight=0;
            [unroll]for(int kRay=0;kRay<5;kRay++)
                directWeight+=.2*exp(-readLight(uvw(o+d*depth*((kRay+.5)/5))).z);
        }
        L=applyAerial(L,T,d,depth,directWeight);
    }
    m.lt=float4(L,T);
    m.guide=float4(counts,(Options&4194304)?refines:blocks);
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
float2 project(float3 d,float angle,float pitch,float fov){
    float front=d.z*cos(angle)+d.x*sin(angle);
    float z=front*cos(pitch)+d.y*sin(pitch);
    float2 xy=float2(d.x*cos(angle)-d.z*sin(angle),front*sin(pitch)-d.y*cos(pitch));
    return float2(W,H)*.5+xy*(.5*H/tan(.5*fov))/max(z,.0001);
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
    float fd=0;vis*=exp(-iceTau(eye(),l,0)-outerTau(eye(),l,fd));vis*=smoothstep(0,.04,min(min(q.x,W-q.x),min(q.y,H-q.y))/H)/3;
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
        if(!clear&&dist<=exitDistance(eye(),d))shade=exp(-readLight(uvw(p)).z);
        float2 gpos=p.xz*float2(7,12);
        float terrain=lerp(.53*n2(gpos)+.29*n2(gpos*5.3)+.18*n2(gpos*19),.5,smoothstep(.33,3,dist));
        float3 ground=lerp(float3(.036,.054,.03),float3(.235,.21,.115),terrain)*
            (.18+1.13*shade*saturate(lightDir().y))*lightColor();
        boundary=lerp(ground,boundary,1-exp(-dist*.078));
    }
    if(!clear&&d.y>0&&!(Flags&64)&&(mode(2)+mode(6)+mode(16)+mode(21)+mode(22)>0)){
        float sheetTau=iceTau(eye(),d,2*tan(.5*Fov)/H);
        float t=exp(-sheetTau);
        float3 Ta=airT(d,min(140,(9-Y)/max(d.y,.025)));
        float3 ice=source03(float4(1,0,.5*sheetTau,1),prepareCloud(dot(d,lightDir())),.5*sheetTau*abs(d.y),d.y,1);
        boundary=t*boundary+(1-t)*(Ta*ice+skyL(d)*airFraction(d,Ta));
    }
    if(d.y>0&&d.y<.34&&!(Flags&64))boundary=distant(d,boundary);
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
    uint dbg=Flags>>21;
    if((dbg>=1&&dbg<=3)||dbg==12||dbg==16||dbg==17||dbg==18||dbg==20)Result[id]=m.lt;
    if(dbg==4||dbg==5||dbg==6||dbg==7||dbg==8||dbg==9){
        float3 u=float3(pixel.x/W,1-pixel.y/H,.52);
        if(dbg==5||dbg==7||dbg==8||dbg==9)u=float3(pixel.x/W,.012,pixel.y/H);
        float4 v=readLight(u);
        v.z=exp(-v.z);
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
                float2 coeff=Mass.SampleLevel(Clamp,uvw(p+l*s),0).xy;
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
        uint lx,ly,lz;
        Lit.GetDimensions(lx,ly,lz);
        float3 u=float3(pixel.x/W,(.5+F)/ly,pixel.y/H);
        float4 v=readLight(u);
        float3 p=origin+extent*u;
        float4 fine=v;
        fine=refine(p,v,importance(length(p-eye()),dot(d,lightDir())),lightDir());
        Result[id]=dbg==14?float4(Lit.SampleLevel(Clamp,u,0).w,v.x,v.y,exp(-v.z)):
                           float4(v.x,fine.x,exp(-v.z),exp(-fine.z));
    }
    if(dbg==15){
        float3 p=eye()+d*min(exitDistance(eye(),d),15);
        float3 border=abs(p-origin-extent*.5)/(extent*.5);
        Result[id]=float4(max(border.x,border.z),saturate(1-m.lt.w),float((F>0&&Dt==0)?F:0)/24,1);
    }

    if((Flags&32)&&!clear){
        float3 cell=float3(pixel.x/W,.5,pixel.y/H);
        float4 weather=Field.SampleLevel(Clamp,cell,0);
        float groundRain=Mass.SampleLevel(Clamp,float3(cell.x,0,cell.z),0).y;
        Result[id]=float4(weather.z,groundRain,weather.w,exp(-readLight(float3(cell.x,0,cell.z)).z));
    }
}
