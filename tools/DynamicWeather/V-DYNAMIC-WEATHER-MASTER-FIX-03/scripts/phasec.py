from field import *
import ctypes as c
B=root/'phaseC'
monitor='thermal04'
gpuKeys='timestamp,name,driver_version,pstate,clocks.gr,clocks.mem,temperature.gpu,power.draw,utilization.gpu,memory.used,temperature.gpu.tlimit,temperature.memory,temperature.gpu_max,clocks_event_reasons.sw_thermal_slowdown,clocks_event_reasons.hw_thermal_slowdown,clocks_event_reasons.hw_power_brake_slowdown,clocks_event_reasons.sw_power_cap,clocks_event_reasons.active,power.draw.instant,utilization.memory,clocks_event_reasons_counters.sw_thermal_slowdown,clocks_event_reasons_counters.hw_thermal_slowdown'
query=['nvidia-smi','--query-gpu='+gpuKeys,'--format=csv,nounits']
def hardware():
 a=c.CDLL(str(Path(os.environ['SystemRoot'])/'System32/nvml.dll'))
 assert a.nvmlInit_v2()==0
 try:
  dev=c.c_void_p()
  assert a.nvmlDeviceGetHandleByIndex_v2(0,c.byref(dev))==0
  th={}
  for k,key in enumerate(['shutdown','slowdown','memory','maxOperating']):
   t=c.c_uint()
   err=a.nvmlDeviceGetTemperatureThreshold(dev,k,c.byref(t))
   th[key]=None if err else t.value
 finally:a.nvmlShutdown()
 table=subprocess.check_output(['nvidia-smi','-q','-d','TEMPERATURE,POWER,PERFORMANCE'],text=True,timeout=8)
 sample=subprocess.check_output(query,text=True,timeout=8)
 assert 'RTX 5070 Laptop GPU' in sample and '621.24' in sample
 target=next((float(x.split(':')[1].split()[0]) for x in table.splitlines() if 'GPU Target Temperature Specification' in x),None)
 limit=min(85,min(th['maxOperating'],target)-5) if target and th['maxOperating'] else 80
 info=dict(at=now(),model='MECHREVO JIAOLONG Series-X6xR55xK-B2',cpu='AMD Ryzen 9 7845HX',threshold=th,cap=limit,target=target,marginStop=5,thermal=table,probe=sample,budget=budget())
 print(th,limit,sample)
 with (B/'limits.json').open('x') as out:json.dump(info,out,indent=2)
def cpu():
 a=(B/(monitor+'.csv')).read_bytes().split(b'\n')[-2].decode().strip().split(',')
 stamp,z1,z2,c1,c2,mhz,load,limit,flags,game=map(int,a)
 if game:raise RuntimeError("owner game")
 age=time.time()-stamp*.001
 if age>3.5 or age<-.2 or not (2900<z1<4000 and 2900<z2<4000 and mhz>0):raise RuntimeError(('CPU telemetry',age,a))
 if max(z1,z2)>=3712 or c1 or c2 or limit<100 or flags:raise RuntimeError(('ACPI thermal or CPU limit',a))
 return [stamp,z1,z2,load]
def parse(line):
 a=[v.strip() for v in line.strip().split(',')]
 if len(a)!=len(gpuKeys.split(',')) or 'RTX 5070 Laptop GPU' not in a[1] or a[2]!='621.24':raise RuntimeError('GPU telemetry')
 for i in [4,5,6,7,8,9,10,18,19,20,21]:
  if not (0<=float(a[i])<1e18):raise RuntimeError('lost sensor')
 for i in [11,12]:
  if a[i] not in ('N/A','[N/A]') and float(a[i])>=80:raise RuntimeError('optional sensor')
 if any(s!='Not Active' for s in a[13:16]):raise RuntimeError('thermal or brake')
 return list(map(float,[a[i] for i in (6,10,8,7,20,21)]))
def trial(tag,rows,version='q3b',mode='normal',stage=1):
 assert mode=='normal' and tag.isalnum() and version in ('q3b','q2','q4','q4b')
 path=B/tag
 if path.exists():
  assert json.loads((path/'receipt.json').read_text())['state']=='PASS' and (path/'jobs.txt').read_text().splitlines()==rows
  return
 for f in B.glob('*/receipt.json'):
  assert json.loads(f.read_text())['state']=='PASS','phaseB stop'
 limit=json.loads((root/'phaseB/limits.json').read_bytes())['cap']
 assert limit<=82
 b=root/'build'/version
 product=json.loads((root/'data'/('build-'+version+'.json')).read_bytes())['product']
 assert all(sha(b/f)==h and (b/f).stat().st_nlink==1 and not (b/f).stat().st_file_attributes&1024 for f,h in product.items())
 assert all(not x.stat().st_file_attributes&1024 for x in [B,b,root/'build',root])
 expected=0
 count=0
 for line in rows:
  p=line.split();w,h,n,warm=map(int,p[1:5]);steps=int(p[7]);cap=int(p[11])
  assert p[0].isalnum() and not warm and cap in (1,2,3,4) and 1<=n<=24 and 4<=steps<=3072 and w*h<=1920*1080 and (steps<=320 or w*h<=14400)
  count+=n
  expected+=w*h*(3 if cap>=3 else 48)*(n if cap in (2,4) else 1)
 assert count and count<=[0,1,2,4,8,16,24][stage]
 with (root/'tmp/queue.lock').open('a+b') as handle:
  handle.seek(0);msvcrt.locking(handle.fileno(),msvcrt.LK_NBLCK,1)
  idle=[];good=0
  for _ in range(32):
   z=cpu()
   a=parse(subprocess.check_output(query,text=True,timeout=5).splitlines()[1])
   if a[0]>=limit or a[1]<=5:raise RuntimeError('GPU hot')
   idle.append([now(),*a,*z])
   cold=(max(z[1:3])< (3705 if stage<=4 else 3662) and z[3]<(65 if stage<=4 else 45) and a[0]<61 and a[2]<15 and a[3]<27)
   good=good+1 if cold else 0
   if good>=(12 if tag in ('pilot','restart') else 4):break
   time.sleep(.8 if cold else 1.6)
  else:raise RuntimeError(('wait for cooling',idle[-1]))
  before=budget()
  assert before['used']+expected<900*2**20 and before['free'][1]>75.38*2**30+expected and before['free'][0]>35.03*2**30
  path.mkdir()
  (path/'jobs.txt').write_text('\n'.join(rows)+'\n')
  cmd=[str(b/'Weather.exe'),'run','jobs.txt',mode,'6','6']
  rec=dict(start=now(),idle=idle,run=tag,cmd=cmd,build=version,products=product,state='RUNNING',budget=before,estimate=expected,path=str(path),input=sha(path/'jobs.txt'),stage=stage,cpuFile=monitor,cap=limit)
  def save():(path/'receipt.json').write_text(json.dumps(rec,indent=2))
  save()
  temps=[];margins=[];zones=[];p=None;counter=idle[-1][5:7];tail=None
  with (path/'telemetry.csv').open('wb') as tm,(path/'console.log').open('wb') as log:
   t=subprocess.Popen(query+['-lms','40'],stdout=tm,stderr=subprocess.STDOUT)
   start=last=lastFile=time.monotonic();index=1
   try:
    while True:
     tick=time.monotonic()
     if tick-start>(180 if mode=='gbv' else 55):raise RuntimeError('timeout')
     if t.poll()!=None or tick-last>1.3:raise RuntimeError('lost GPU telemetry')
     if tick-lastFile>.45:
      if shutil.disk_usage('C:/').free<35*2**30 or shutil.disk_usage('D:/').free<75*2**30:raise RuntimeError('disk')
      lastFile=tick
     z=cpu();zones.append(max(z[1:3]))
     lines=(path/'telemetry.csv').read_bytes().split(b'\n')[:-1]
     for sample in lines[index:]:
      val=parse(sample.decode())
      temps.append(val[0]);margins.append(val[1])
      if val[0]>=limit or val[1]<=5:raise RuntimeError('GPU limit')
      # SW растёт в покое с неактивным флагом (idle.csv), не заменяет мгновенные SW/HW в parse().
      if val[5]!=counter[1]:raise RuntimeError('HW thermal counter')
      index+=1;last=tick
     if p is None and temps:
      p=subprocess.Popen(cmd,cwd=path,stdout=log,stderr=subprocess.STDOUT)
      rec['pid']=p.pid;rec['launch']=now();save()
     if p is not None and p.poll()!=None:
      if p.returncode:raise RuntimeError('renderer exit '+str(p.returncode))
      if tail==None:tail=tick;rec['done']=now()
      if tick-tail>1.7:break
     time.sleep(.017)
    assert 'errors=0' in (path/'console.log').read_text(errors='replace')
    rec.update(exit=p.returncode,state='PASS')
   except BaseException as e:
    if p!=None and p.poll()==None:p.kill();p.wait()
    rec.update(state='INCOMPLETE',error=str(e))
   finally:
    t.terminate();t.wait()
    # Последнее полное наблюдение могло поступить при завершении nvidia-smi.
    try:
     for sample in (path/'telemetry.csv').read_bytes().split(b'\n')[:-1][index:]:
      val=parse(sample.decode())
      temps.append(val[0]);margins.append(val[1])
      if val[0]>=limit or val[1]<=5 or val[5]!=counter[1]:raise RuntimeError('postflight')
    except Exception as e:rec.update(state='INCOMPLETE',error=str(e))
    rec.update(peakC=max(temps,default=None),minMargin=min(margins,default=None),zoneMaxdK=max(zones,default=None),end=now(),samples=len(temps));save()
  print(tag,rec['state'],rec['peakC'],rec['minMargin'],rec['zoneMaxdK'],rec.get('error',''),flush=True)
  if rec['state']!='PASS':raise RuntimeError('stop')
def item(name,s=6,**kw):
 return row(name,s,base=kw.pop('base',settings(s)|quality|2097152),k=kw.pop('k',320),**kw)
def ramp():
 trial('start',[item('short',w=96,h=54,k=160)],mode='debug')
 trial('pair',[item('base',base=settings(6)|quality),item('hull')],stage=2)
 trial('move',[item('turn',n=4)],stage=3)
if __name__=='__main__':
 for i in sys.argv[1:]:globals()[i]()
