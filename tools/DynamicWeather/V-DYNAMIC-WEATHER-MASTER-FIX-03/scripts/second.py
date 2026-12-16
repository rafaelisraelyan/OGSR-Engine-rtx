from phaseb import *
hull=2097152
def follow():
 for s in (1,6,14):
  trial('b'+str(s),[item(t,s,base=opts,k=n,f=f) for t,opts,n,f in [('fine',settings(s)|quality,320,0),('safe',settings(s)|quality|hull,320,0),('fast',settings(s)|16384|hull,320,0),('far',settings(s)|16384|hull|1048576|4194304,320,0)]],stage=3)
def trajectory():
 for s in (1,6,14):
  for tag,n,opts,f in [('work',320,quality|hull,0),('q',1536,0,2064),('r',3072,0,2064),('cheap',320,16384|hull,0)]:
   trial(tag+str(s),[item('series',s,base=settings(s)|opts,k=n,f=f,n=8)],stage=4)
def bands():
 for s in (1,6,14):
  rows=[item('km'+str(n),s,band=n,base=settings(s)|quality|hull|4194304) for n in (1,2,3,0)]
  rows+=[item('b'+str(n),s,base=(settings(s)|quality|hull|4194304)^n) for n in (1,4096,4097)]
  trial('band'+str(s),rows,stage=4)
def gbv():
 trial('gbv',[item('fix',s=1,n=2,w=80,h=45,k=80,route=8),item('change',s=14,n=4,w=80,h=45,k=80,route=3)],mode='gbv',stage=4)
def compare():
 for k in ('sparse','partly','mixed','side','storms','clear'):
  a=(old/'runs'/('p7'+('match' if k in ('side','sparse','storms') else 'hd')+k)/'jobs.txt').read_text().split()
  s=int(a[5])
  a[7]='320';a[22]=str(settings(s)|quality|hull if s else 0)
  trial('hd'+k,[' '.join(a)],stage=1)
def medium():
 for k,w in enumerate((320,640,960,1280)):
  trial('ramp'+str(w),[item('test',1,w=w,h=w*9//16,cap=3)],stage=1)
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
