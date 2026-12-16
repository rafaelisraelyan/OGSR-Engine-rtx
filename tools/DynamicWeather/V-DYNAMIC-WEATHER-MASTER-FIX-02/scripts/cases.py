from run import *
old=root.parent/'V-DYNAMIC-WEATHER-MASTER-FIX-01'
shots=dict(side=(14,.38,-.48,.68,131592,34,320),storms=(14,.235,.02,1.04,520,19,224),sparse=(1,.42,-.48,1.04,131592,37,288),mixed=(6,.3,0,1.04,520,28,192),partly=(3,.3,0,1.04,520,28,192),clear=(0,.3,0,1.04,520,28,192),ice=(2,.37,0,1.04,520,28,192))
def shot(k,w=320,cap=1,steps=None,extra=0,tag='',seed=71,route=0,n=1):
 a,b,c,d,e,f,g=shots[k]
 return job(k+tag,a,w,w*9//16,n=n,steps=steps or g,pitch=b,yaw=c,fov=d,flags=e+extra,cap=cap,sun=f,seed=seed,route=route)
def go(ver,tag,rows,*a,**kw):
 name=ver+tag
 p=root/'runs'/name
 if p.exists():
  assert json.loads((p/'receipt.json').read_text())['state']=='PASS' and (p/'jobs.txt').read_text().splitlines()==rows
  return
 run(ver,name,rows,*a,**kw)
if __name__=='__main__':
 go('r18','lin',[shot(k) for k in shots])
 go('r18','mult',[job('cu',1,steps=320,flags=520),job('cb',14,steps=320,flags=520),job('mix',6,steps=320,flags=520)])
 print(budget())
