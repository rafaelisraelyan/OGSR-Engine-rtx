from phasec import *
hull=2097152
def pilot():trial('pilot',[item('short',w=96,h=54,k=160)])
def restart():trial('restart',[item('short',w=96,h=54,k=160)])
def outer():
 for v in ('q4b','q4'):
  a=(root/'phaseB'/'hdsparse/jobs.txt').read_text().strip()
  trial(v+'sparse',[a],version=v)
def wind():
 for n,stage in [(8,4),(16,5),(24,6)]:
  trial('drift'+str(n),[item('flight',6,n=n,route=11,wind=36,seed=919)],stage=stage)
def profile():
 for n,stage,keys in [(2,2,['sparse']),(4,3,['sparse']),(8,4,['clear','sparse','partly','mixed','storms'])]:
  for k in keys:
   a=(root/'phaseB'/('hd'+k)/'jobs.txt').read_text().split()
   a[3]=str(n)
   trial('perf'+str(n)+k,[' '.join(a)],stage=stage)
def cost():
 # Пары одинаковых физических входов с одинаковыми границами кэша и количеством шагов.
 for key in ('sparse','storms'):
  a=(root/'phaseB'/('hd'+key)/'jobs.txt').read_text().split()
  a[1:3]=['960','540'];a[3]='3'
  pack=[]
  for name,bit in [('hull',2097152),('all',0)]:
   a[0]=name;a[22]=str(settings(int(a[5]))|quality|bit)
   pack.append(' '.join(a))
  trial('cost'+key,pack,stage=4)
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
