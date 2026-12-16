from pathlib import Path
src=Path('src')
d={}
code=Path('scripts/production.py').read_text(encoding='utf8')
exec(code[:code.index("s='#define PACKED")].replace('detail2 as detail','detail3 as detail'),d)
sub=d['sub'];block=d['block']
sub('.5+.105*', '.5+.045*')
sub('tr.x-=k*clamp(adj,-.54,.46);','tr.x-=k*clamp(adj,-.54,.46)*((Options&256)?smoothstep(.73,.97,k):1);')
sub('if(T<.0003&&!(Flags&16))break;', 'if(T<.00045&&!(Flags&16))break;')
sub('float t=ds*density*smoothstep(start,start+2,s)*(1-smoothstep(42,64,s));','float t=ds*density*smoothstep(start,start+2,s)*(1-smoothstep(32,54,s));')
sub('float eff=tau<.001?.205*tau:-log(clamp(lerp(front,back,.5+.5*mu),1.e-10,1));','float eff=tau<.001?.205*tau:-log(clamp(lerp(front,back,.58+.42*mu),1.e-10,1));')
sub('if(k>.01&&!(Flags&256)&&(!(Options&256)||k>.73)){','if(k>.01&&!(Flags&256)&&(!(Options&256)||(k>.73&&tr.x<4.2&&sigma>.01))){')
sub('smoothstep(.73,.97,k):1);','smoothstep(.73,.97,k)*(1-smoothstep(2.4,4.2,tr.x))*smoothstep(.01,.13,sigma):1);')
sub('float3 invD=1/max(abs(d),1e-7);','''float3 invD=1/max(abs(d),1e-7);
    float footprintScale=2*tan(.5*Fov)/H;''')
sub('if(k>.01){', 'if(k>.02){')
sub('float3 src=(v.x*c+v.y*1.12*(c*.49+.088*sunRGB))/max(sigma,1e-7);','float3 src=c+(v.y*1.12/max(sigma,1e-7))*(.088*sunRGB-.51*c);')
sub('if(sub<1){sig=', '[branch]if(sub<1){sig=')
s='#define PACKED 1\n'+d['d']['s']
(src/'p4.hlsl').write_text(s,encoding='utf8')

