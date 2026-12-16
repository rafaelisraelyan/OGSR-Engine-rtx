from pathlib import Path
src=Path('src')
def edit(n,*pairs):
    p=src/n
    s=p.read_text()
    for a,b in pairs:
        assert a in s,a
        s=s.replace(a,b)
    p.write_text(s)
edit('Transport.hlsli',('if(ci+cs+cc==0||d.y<=0)return 0;','float enabled=step(.00001,ci+cs+cc)*step(.00001,d.y);'),('return max(0,tau)*','return enabled*max(0,tau)*'),('if(Flags&8192)return 1;',''),('return 1-smoothstep(.55,1.9','return (Flags&8192)?1:1-smoothstep(.55,1.9'),('tau>14','tau>48'),('float4(a,exp(-tau),','float4(a,exp(-tau*.25),'),('float4 refine(','''float4 readLight(float3 uv){
    float4 v=Lit.SampleLevel(Clamp,uv,0);
    v.z*=v.z;v.z*=v.z;
    return v;
}
float4 refine('''))
edit('Aerial.hlsli',('[branch]if(T>=1||distanceKm<=0)return L;',''))
edit('Morph4.hlsli',('((cell+period)%period)','(uint3(cell+period)%uint(period))'),('for(int j=0;j<27;j++)','for(uint j=0;j<27u;j++)'),('int3(j%3,(j/3)%3,j/9)','int3(j%3u,(j/3u)%3u,j/9u)'))
p=Path('scripts/variants.py')
s=p.read_text().replace('    return body', '''        body=body.replace("Lit.SampleLevel(Clamp,","readLight(").replace("float4 v=readLight(uv,0);","float4 v=Lit.SampleLevel(Clamp,uv,0);")
        import re
        body=re.sub(r"readLight\\\\((.*?)\\\\,0\\\\)",r"readLight(\\\\1)",body)
    return body'''.replace('\\\\','\\'))
p.write_text(s)
