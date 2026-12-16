"""Преобразование R18. На входе текст LF. PACKED и uint Filter задаёт ведущий модуль."""
from __future__ import annotations


def apply(s: str) -> str:
    if '\r' in s:
        raise ValueError('Ожидается исходник с LF')

    def replace(before: str, after: str):
        nonlocal s
        if s.count(before) != 1:
            raise ValueError('Неоднозначный участок R18: ' + before[:90])
        s = s.replace(before, after)

    def range_patch(start: str, stop: str, body: str):
        left = s.index(start)
        right = s.index(stop, left)
        replace(s[left:right], body)

    replace('float trans=v.z;', 'float trans=exp(-max(0,v.z));')
    range_patch('    float trans=saturate(v.z),up=saturate(v.w)', '\n}\n#endif\nfloat3 cloudSource(',
'''    // В z всегда неотрицательная оптическая толщина, в w видимость неба.
    float tau=max(0,v.z),up=saturate(v.w),mult=saturate(Lighting);
    float trans=exp(-tau);
    float blocked=1-trans;
    float first=trans*co.angular.x;
    // Высшие порядки Air5 вычислены напрямую из tau, даже при exp(-tau)==0.
    float second=blocked*exp(-.5*tau)*co.angular.y;
    float diffusion=1/(1+tau/7);
    float tail=.35*blocked*blocked*(diffusion+exp(-.125*tau));
    float bounce=co.angular.z*blocked*(.26+.74*up)/(1+.31*tau);
    float3 ambient=co.dome*(.43*up+.22*sqrt(up)*mult);
    return co.sun*(first+mult*(second+tail+bounce))+ambient;''')
    replace('cloudSource(float4(1,0,exp(-tau*.41),exp(-tau*.29))',
            'cloudSource(float4(1,0,tau*.41,exp(-tau*.29))')
    replace('float t=exp(-iceTau(eye(),d,2*tan(.5*Fov)/H));',
            'float sheetTau=iceTau(eye(),d,2*tan(.5*Fov)/H);\n        float t=exp(-sheetTau);')
    replace('cloudSource(float4(1,0,sqrt(t),1)', 'cloudSource(float4(1,0,.5*sheetTau,1)')

    range_patch('float4 readLight(float3 uv){', 'float4 refine(',
'''float4 readLight(float3 uv){
    float4 v=Lit.SampleLevel(Clamp,uv,0);
#if PACKED
    // Обязательное равенство сеток. В центре хранится исходная пара плотностей.
    return v;
#else
    // Одинаковое поле Mass для всех вариантов световой сетки. Нулевой код
    // пропускания означает потерю точности FP16 и требует возврата к tau.
    float tau=max(0,v.x);
    if(Filter!=0){
        float code=Filter==1?v.y:v.z;
        if(code>0)tau=-(Filter==1?.69314718056:2.77258872224)*log2(min(code,1));
    }
    return float4(Mass.SampleLevel(Clamp,uv,0),tau,exp(-max(0,v.w)));
#endif
}
''')

    replace('tr*=exp(clamp((base-sigma)*float2(.19,.095),-.62,.47));',
            'float2 delta=clamp((base-sigma)*float2(.19,.095),-.62,.47);\n'
            '        tr.x-=delta.x;tr.y*=exp(delta.y);')
    replace('tr.x*=exp(k*clamp(adj,-.54,.46));','tr.x-=k*clamp(adj,-.54,.46);')
    replace('return float4(sigma,v.y,saturate(tr));',
            'return float4(sigma,v.y,max(0,tr.x),saturate(tr.y));')

    replace('void Light(uint3 i:SV_DispatchThreadID){\n    float3 p=origin+(i+.5)/Mix;\n    float2 a=Mass.Load(int4(i,0));',
'''void Light(uint3 i:SV_DispatchThreadID){
#if PACKED
    float3 p=origin+(i+.5)/Mix;
    float2 a=Mass.Load(int4(i,0));
#else
    uint lw,lh,ld;
    LitOut.GetDimensions(lw,lh,ld);
    float3 p=origin+(i+.5)*extent/float3(lw,lh,ld);
#endif''')
    replace('bool receiver=i.y<2;','bool receiver=p.y<1.0/3.0;')
    replace('        if(tau>48&&!(Flags&4096))break;',
            '        // Прямой свет почти исчез, но хвост рассеяния ещё чувствителен к длине пути.')
    replace('    // В сетке 6 на км warp', '#if PACKED\n    // В сетке 6 на км warp')
    replace('    LitOut[i]=float4(a,exp(-min(tau,48.)*.25),((Flags>>21)==14?float(evaluations):exp(-ambient*.54)));',
'''    LitOut[i]=float4(a,tau,((Flags>>21)==14?float(evaluations):exp(-ambient*.54)));
#else
    LitOut[i]=float4(tau,exp(-tau),exp(-tau*.25),((Flags>>21)==14?float(evaluations):ambient*.54));
#endif''')

    replace('directWeight+=.2*readLight(uvw(o+d*depth*((kRay+.5)/5))).z;',
            'directWeight+=.2*exp(-readLight(uvw(o+d*depth*((kRay+.5)/5))).z);')
    replace('shade=readLight(uvw(p)).z;', 'shade=exp(-readLight(uvw(p)).z);')
    replace('weather.w,readLight(float3(cell.x,0,cell.z)).z);',
            'weather.w,exp(-readLight(float3(cell.x,0,cell.z)).z));')
    replace('        float4 v=readLight(u);\n        float3 p=origin+extent*u;\n        float3 l=lightDir();',
            '        float4 v=readLight(u);\n        v.z=exp(-v.z);\n        float3 p=origin+extent*u;\n        float3 l=lightDir();')
    replace('        float3 u=float3(pixel.x/W,(.5+F)/(8*Mix),pixel.y/H);',
'''        uint lx,ly,lz;
        Lit.GetDimensions(lx,ly,lz);
        float3 u=float3(pixel.x/W,(.5+F)/ly,pixel.y/H);''')
    replace('        Result[id]=dbg==14?float4(v.w,v.x,v.y,v.z):float4(v.x,fine.x,v.z,fine.z);',
'''        Result[id]=dbg==14?float4(Lit.SampleLevel(Clamp,u,0).w,v.x,v.y,exp(-v.z)):
                           float4(v.x,fine.x,exp(-v.z),exp(-fine.z));''')
    return s
