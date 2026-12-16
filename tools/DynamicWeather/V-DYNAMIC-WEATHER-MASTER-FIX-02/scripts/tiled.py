from pathlib import Path
src=Path('src')
s=(src/'s1.hlsl').read_text(encoding="utf-8")
s=s.replace('[branch]if(Options&16)return continuousMass(p);','').replace('float4 m=Mass.SampleLevel(Clamp,uvw(p),0);','float4 m=Mass.SampleLevel(Clamp,uvw(p),0);\n    [branch]if(Options&16)m=continuousMass(p);')
s=s.replace('float ds=exitDistance(eye(),d)/Steps;', 'float ds=exitDistance(eye(),d)/(4*Steps);').replace('float s=(px.x+.5)*ds;', 'float s=(px.x+(Options>>12)*Steps+.5)*ds;')
(src/'s2.hlsl').write_text(s,encoding='utf-8')

