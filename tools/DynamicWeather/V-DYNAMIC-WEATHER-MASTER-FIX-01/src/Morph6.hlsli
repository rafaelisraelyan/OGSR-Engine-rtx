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
float2 morph(float3 pos,float4 f){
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
        cloud+=h*middle*(1.71-.62*ns-.83*asLayer);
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
