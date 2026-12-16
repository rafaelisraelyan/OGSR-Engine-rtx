"""Опыт Q3b. Координата высоты внешних Cu следует рельефу их основания."""
from form import _one


def transform(hlsl):
    pre='[numthreads(4,4,4)]\nvoid Interior(uint3 i:SV_DispatchThreadID){'
    old=hlsl[hlsl.index(pre):]
    old=old[:old.index('\n}')+2]
    body=old[old.index('    float2 a=advect'):old.index('    InnerOut[i]')]
    new='''// Чистые Cu занимают только высотный диапазон над общим основанием.
float beltWeight(){return saturate(mode(1)+mode(3));}
float beltStep(){return lerp(.20,.135-.030*mode(1),beltWeight());}
float beltOffset(float2 p){
    float r=n2(advect(p,1)*.83+53)-.5;
    return beltWeight()*(1.145+.25*r);
}
float beltTap(float3 p){
    p.y+=beltOffset(p.xz);
'''+body+'''    return density;
}
'''+pre+'''
    if(i.y>=18)return;
    float3 p=float3(-48,0,-12)+(i+.5)*float3(.5,beltStep(),.5);
    [branch]if(beltWeight()>0){
        // Пара симметричных подузлов. Диагональ постоянна на мировой колонке.
        float side=(hash(i.x+192u*i.z)&1u)?.125:-.125;
        float3 delta=float3(.125,0,side);
        float two=.5*(beltTap(p+delta)+beltTap(p-delta));
        [branch]if(beltWeight()<1)two=lerp(beltTap(p),two,beltWeight());
        InnerOut[i]=two;
    }else InnerOut[i]=beltTap(p);
}'''
    hlsl=_one(hlsl,old,new)
    hlsl=_one(hlsl,'        uint n=view?64u:32u;', '''        float fadeStart=start;
        float belt=(view&&(Options&2u))?beltWeight():0.;
        [branch]if(belt>0){
            float2 dh=max(0.,float2(1.,3.69-.49*mode(1))-o.y);
            float2 cuts=2.*dh/(d.y+sqrt(d.y*d.y+dh/3180.));
            float seam=max(0.,exitDistance(o,d)-1.4);
            fadeStart=lerp(start,seam,belt);
            start=lerp(start,max(seam,cuts.x),belt);
            last=lerp(last,min(54.,cuts.y),belt);
        }
        uint n=view?uint(64.+32.*belt):32u;''')
    hlsl=_one(hlsl,'                    uv.y=min(uv.y,17.5/20);',
        '''                    uv.y=min((p.y-beltOffset(p.xz))/(20.*beltStep()),17.5/20);''')
    return _one(hlsl,'float t=ds*density*smoothstep(start,start+2,s)',
                'float t=ds*density*smoothstep(fadeStart,fadeStart+2,s)')
