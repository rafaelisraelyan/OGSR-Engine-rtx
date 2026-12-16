"""Подстановка независимых вариантов форм в исходный текст Crest с LF."""


_FUNCTIONS = """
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
    float occupied=smoothstep(-.031,.153,cut);
    float rate=clamp(1+1.23*head+.21*fine.x+.59*tips.y+.21*vigor,.35,1.76);
    return 5.27*h*occupied*rate;
}

float rainVeil02(float2 q, float2 fall, float y, float bottom, float3 wet,
                 float moisture, float storm) {
    // Вертикально связные ленты следуют сносу. Ширина, зазоры и кривизна
    // зависят от отдельного поля с более крупным горизонтальным масштабом.
    float3 drift=structureAt(float3(q.x*.094,y*.039,q.y*.106)+.466);
    float drop=saturate((bottom-y)/max(.18,bottom));
    float2 w=fall+(.24+.67*drop)*drift.xy+.15*wet.yz;
    float2 r=float2(.87*w.x+.49*w.y,.87*w.y-.49*w.x);
    float3 strands=structureAt(float3(r.x*.263,y*.047,r.y*.135)+.028*drift.yzx+.693);
    float gap=.59*drift.y+.42*strands.x+.38*wet.x+.21*strands.y;
    float band=smoothstep(-.23,.14,gap+.22*(moisture-.42));
    float patch=lerp(1,.17+1.08*band,.35+.65*storm);
    float intensity=clamp(.96+.87*wet.x+.41*wet.z+.90*strands.y+.34*drift.x,.09,2.1);
    return patch*intensity;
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
"""


def _sub(source, before, after):
    if source.count(before) != 1:
        raise ValueError(f"В Crest не найден единственный фрагмент {before!r}")
    return source.replace(before, after, 1)


def apply(s):
    """Shape приходит от ведущего модуля, биты 1 Cu, 2 дождь, 4 Ci."""
    marker = "float2 morph(float3 pos,float4 f){"
    s = _sub(s, marker, _FUNCTIONS + marker)
    cu = "cloud=lerp(cloud,puff,saturate(mode(1)+mode(3)+mode(6)));"
    s = _sub(s, cu, """[branch] if((Shape&1u)!=0 && (mode(1)+mode(3)+mode(6))>0)
            puff=cuSigma02(p,bottom,cap,cover,mode(1),bend,lobe,fine,head);
        """ + cu)
    rain = "rain=f.z*rainCover*intensity*evaporation*(1-smoothstep(bottom,bottom+.32,y));"
    s = _sub(s, rain, """[branch] if((Shape&2u)!=0) {
            intensity=rainVeil02(q,fall,y,bottom,wet,f.z,storm);
            rainCover=1;
        }
        """ + rain)
    ci = ("float tau=ci*.082*smoothstep(-.13,.54,w)*saturate(.64+.47*b.x+"
          "fine*(.38*wisps.y+.45*streak.x))+")
    s = _sub(s, ci, """float ice02=ci*.082*smoothstep(-.13,.54,w)*saturate(.64+.47*b.x+fine*(.38*wisps.y+.45*streak.x));
    [branch] if((Shape&4u)!=0 && ci>0)
        ice02=cirrus02(strand,a,b,curl,z,footprint,ice02,ci);
    float tau=ice02+""")
    return s
