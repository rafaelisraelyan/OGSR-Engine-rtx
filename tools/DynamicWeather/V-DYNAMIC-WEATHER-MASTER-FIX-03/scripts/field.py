from plan import *
fine=32;sunfield=512;lift=4096;quality=65536
def settings(s):
 return fine|sunfield|lift|(261 if s==14 else 263)
def smoke(v):
 batch(v,'smoke',[row('table',1,8388608,w=128,h=32,base=0),row('first',6,quality,base=settings(6),k=320),row('storm',14,quality,base=settings(14),k=320)],mode='debug')
def space(v):
 # Все измерения на одной геометрии, неизменная освещенность, отключены процедурный warp, DDA, ранний обрыв, дальний фильтр и AP.
 for s in (1,6,14):
  pack=[]
  for key,extra in [('coarse',0),('local',32),('full',262176),('truth',16)]:
   for n in (768,1536):
    pack.append(row(key+str(n),s,k=n,w=96,h=54,base=64|extra,f=3088,seed=277))
  batch(v,'space'+str(s),pack)
def lit(v):
 for l in (6,9,12):
  batch(v,'lit'+str(l),[row('s'+str(s),s,k=1536,w=96,h=54,base=64|32|512,f=3088,seed=277) for s in (1,6,14)],lit=l)
def raw(v):
 for s in (1,6,14):
  for key,n in [('q',1536),('r',3072),('w',320)]:
   batch(v,key+str(s),[row(key,s,k=n,n=8,base=settings(s)|(quality if key=='w' else 0),f=2064 if key!='w' else 0)])
def linear(v):
 batch(v,'lin',[row('s'+str(s),s,k=320,base=settings(s)|quality,w=320,h=180,route=0,seed=71) for s in [1,3,6,14]])
if __name__=='__main__':
 for i in sys.argv[2:]:globals()[i](sys.argv[1])
