from run import *
import numpy as np
src=root/'src'
def mask():
 # Независимая реализация пространственно-временной энергии Wolfe et al.
 # Взаимодействуют лишь точки одного среза XY или одной временной цепочки.
 t,y,x=np.indices((16,16,16))
 d=lambda a:np.minimum(a,16-a)**2
 kernel=(t==0)*np.exp(-(d(x)+d(y))/(2*1.6**2))
 kernel+=((x==0)&(y==0))*np.exp(-d(t)/(2*1.45**2))
 N=t.size; gen=np.random.default_rng(8149)
 buf=np.zeros(t.shape,bool);buf.flat[gen.permutation(N)[:N//10]]=True
 def offset(i):return np.roll(kernel,np.unravel_index(i,buf.shape),axis=(0,1,2))
 e=sum(offset(i) for i in np.flatnonzero(buf))
 def dense():return np.argmax(np.where(buf,e,-np.inf))
 def sparse():return np.argmin(np.where(buf,np.inf,e))
 for _ in range(N):
  i=dense();e-=offset(i);buf.flat[i]=False
  j=sparse();e+=offset(j);buf.flat[j]=True
  if i==j:break
 save=(buf.copy(),e.copy());rank=np.zeros(t.shape,int)
 for r in range(buf.sum()-1,-1,-1):
  i=dense();rank.flat[i]=r;buf.flat[i]=False;e-=offset(i)
 buf,e=save
 for r in range(buf.sum(),N//2):
  i=sparse();rank.flat[i]=r;buf.flat[i]=True;e+=offset(i)
 buf=~buf;e=kernel.sum()-e
 for r in range(N//2,N):
  i=dense();rank.flat[i]=r;buf.flat[i]=False;e-=offset(i)
 assert np.array_equal(np.sort(rank.ravel()),np.arange(N))
 a=(rank>>4).astype('u1')
 def spectrum(a):
  xy=abs(np.fft.fft2(a-a.mean(axis=(1,2),keepdims=True)))**2
  tm=abs(np.fft.fft(a-a.mean(axis=0),axis=0))**2
  return [float(xy[(d(x)+d(y)<=4)&(d(x)+d(y)>0)].mean()/xy.mean()),float(tm[1:3].mean()/tm.mean())]
 (root/'data/mask.json').write_text(json.dumps(dict(stbn=spectrum(a),white=spectrum(gen.permutation(a.ravel()).reshape(a.shape)))))
 values=','.join(str(v)+'u' for v in a.view('<u4').ravel())
 return 'static const uint ranks[1024]={'+values+'};\n'+"""
float blue(uint2 p){
    uint i=(p.x&15)+16*(p.y&15)+256*(F&15);
    return (((ranks[i>>2]>>((i&3)*8))&255)+.5)/256.;
}
"""
def probe():
 s=(src/'p7.hlsl').read_text(encoding='utf8')
 def sub(a,b):
  nonlocal s
  assert s.count(a)==1,a
  s=s.replace(a,b)
 sub('void march(uint2 px,bool direct){',mask()+'void march(uint2 px,bool direct){')
 sub('float anchor=adapt?0:start;', '''if(adapt&&(Options&65536)){h0=1;h1=0;stepKm=20./Steps;}
    if(adapt&&(Options&131072)){h0=.38;h1=.0045;stepKm=20./Steps;}
    float anchor=adapt?0:start;''')
 sub('    float T=1;\n    float3 L=0;', '''    if(adapt&&(Options&4096))jitter=.5;
    if(adapt&&(Options&49152))jitter=.5+((Options&32768)?.95:.24)*(blue(px)-.5);
    float T=1;
    float3 L=0;''')
 sub('float s=t+jitter*ds;', '''float s=t+jitter*ds;
        if(adapt&&(Options&524288))s=t+ds*(.5+.24*(frac(blue(px)+baseIndex*.618033989)-.5));''')
 sub('if(T<.00045&&!(Flags&16))break;', 'if(T<.00045&&!(Flags&16)&&!(Options&8192))break;')
 sub('if(blend<.9999&&v.x>0)', 'if(blend<.9999&&v.x>0&&!(Flags&1024))')
 sub('float sigma=sigmaOf(v.xy);','''samples++;
        counts+=float3(s<7,s>=7&&s<14,s>=14);
        float sigma=sigmaOf(v.xy);''')
 sub('    m.guide=0;', '    m.guide=float4(counts,blocks);')
 return s
if __name__=='__main__': (src/'probe.hlsl').write_text(probe(),encoding='utf8')

