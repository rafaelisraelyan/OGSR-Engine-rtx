from pathlib import Path
import os,json,time,subprocess,hashlib,sys,datetime,shutil,csv
def sha(f): return hashlib.sha256(f.read_bytes()).hexdigest()
def now():return datetime.datetime.now().astimezone().isoformat()
root=Path(__file__).resolve().parents[1]
def budget():
    free=[shutil.disk_usage(d).free for d in ('C:/','D:/')]
    used=sum(i.stat().st_size for i in root.rglob('*') if i.is_file())
    if free[0]<65*2**30 or free[1]<100*2**30 or used>1.5*2**30: raise RuntimeError((free,used))
    return dict(free=free,used=used)
def job(name,scene,w=160,h=90,n=1,warm=0,scale=1,steps=144,flags=1,seed=71,route=0,cap=1,sun=28,wind=16,dt=.08,pitch=.29,yaw=0,fov=1.04,exp=.72,lighting=1):
    return ' '.join(map(str,(name,w,h,n,warm,scene,scale,steps,flags,seed,route,cap,sun,wind,dt,pitch,yaw,fov,exp,lighting)))
def run(version,name,rows,mode='normal',limit=60,grid=6,lit=None):
    lit=grid if lit==None else lit
    if mode not in ('normal','gbv','debug') or grid not in (6,9,12) or lit not in (6,9,12):raise ValueError('scope')
    if version!='r18' and (bfile:=root/'build'/version/'Weather.hlsl').read_text(encoding='utf8').startswith('#define PACKED 1') and grid!=lit:raise ValueError('packed')
    os.environ['TEMP']=os.environ['TMP']=str(root/'tmp')
    b=root/'build'/version
    r=root/'runs'/name
    before=budget()
    (root/'tmp').mkdir(exist_ok=True)
    if version in ('p3','p4','p5','p6b','p7') and grid!=6:raise RuntimeError('requires grid 6')
    if version in ('p5','p6b','p7') and any(int(line.split()[8])&1 for line in rows):raise RuntimeError('raw only')
    if any((root/i).is_symlink() or getattr((root/i).stat(),'st_file_attributes',0)&1024 for i in ['.', 'tmp','runs','build','build/'+version]):raise RuntimeError('link')
    if not name.replace('_','').isalnum() or not version.isalnum():raise ValueError(name)
    if mode=='pix' and before['used']>1.6*2**30:raise RuntimeError('PIX budget')
    predicted=sum(int(x[1])*int(x[2])*(48 if int(x[11])<3 else 3)*(int(x[3]) if x[11] in ("2","4") else min(1,int(x[11]))) for x in map(str.split,rows))
    if before['used']+predicted>=1.02*2**30 or before['free'][1]-predicted<=100*2**30:
        raise RuntimeError('storage')
    # После термоостановки проверяем запас до запуска и все наблюдения, включая последнее.
    # После timed1 допустимы только короткие проверки с паузой, нагрузочная матрица запрещена.
    if mode=='pix':raise RuntimeError('Profiling on thermal hold')
    samples=0
    for row in rows:
        a=row.split()
        w,h,n,warm=int(a[1]),int(a[2]),int(a[3]),int(a[4])
        if n<=0 or warm or int(a[11]) not in (1,2,3,4) or int(a[7])>6144 or (int(a[7])>1536 and w*h>160*90):raise ValueError('Stress tests on hold')
        if w*h>320*180 and max(grid,lit)!=6:raise ValueError('Dense grid only for small tests')
        if w*h>320*180 and int(a[7])>320:raise ValueError('Large reference on hold')
        samples+=n*max(1,(w*h/57600))
    if not rows or samples>44 or sum(int(q.split()[3]) for q in rows)>(4 if max(grid,lit)>6 else 24):raise ValueError('Short verification only')
    if (root/'runs').exists():
        for receipt in (root/'runs').glob('*/receipt.json'):
            previous=json.loads(receipt.read_text())
            if previous['state']!='PASS':
                # Проверенные остановки по времени после всех fence и GPU idle.
                if (previous.get('error')=='timeout' and previous['peakC']=={'p4gf':61.31,'p4gf2':60.41}.get(previous['run'],-1) and
                    'renderer shutdown: GPU idle' in (receipt.parent/'console.log').read_text()):continue
                raise RuntimeError('queue hold')
    if mode=='gbv':limit=125  # штатный предел FIX-01, включая холодную инструментализацию
    idle=[]
    still=0
    for attempt in range(96):
        sample=subprocess.check_output(['nvidia-smi','--query-gpu=temperature.gpu,utilization.gpu,power.draw','--format=csv,noheader,nounits'],text=True,timeout=10)
        values=list(map(float,sample.splitlines()[0].split(',')))
        idle.append([now(),*values])
        still=still+1 if values[0]<61 and values[1]<15 and values[2]<27 else 0
        if still>=4:break
        time.sleep(.65 if still else 2)
    else: raise RuntimeError(('GPU busy or hot',idle[-1]))
    temperatures=subprocess.check_output(['nvidia-smi','--query-gpu=temperature.gpu','--format=csv,noheader,nounits'],text=True,timeout=10)
    if max(map(float,temperatures.splitlines()))>=61:
        raise RuntimeError('GPU needs cooling')
    r.mkdir(parents=True,exist_ok=False)
    (r/'jobs.txt').write_text('\n'.join(rows)+'\n')
    hashes={}
    for ext in ['*.exe','*.dxbc']:
        for f in b.glob(ext):
            assert f.stat().st_nlink==1 and not f.is_symlink()
            hashes[f.name]=sha(f)
    cmd=[str(b/'Weather.exe'),'run','jobs.txt',mode,str(grid)]+([] if version=='r18' else [str(lit)])
    meta=dict(start=now(),idle=idle,run=name,cmd=cmd,build=version,products=hashes,state='RUNNING',budget=before,estimate=predicted,path=str(r),input=sha(r/'jobs.txt'))
    def save(): (r/'receipt.json').write_text(json.dumps(meta,indent=2))
    save()
    query=['nvidia-smi','--query-gpu=timestamp,name,driver_version,pstate,clocks.gr,clocks.mem,temperature.gpu,power.draw,utilization.gpu,memory.used','--format=csv,nounits']
    with (r/'telemetry.csv').open('w') as tm,(r/'console.log').open('w') as log:
        telemetry=subprocess.Popen(query+['-lms','20'],stdout=tm,stderr=subprocess.STDOUT)
        try:
            p=subprocess.Popen(cmd,cwd=r,stdout=log,stderr=subprocess.STDOUT)
            meta['pid']=p.pid;save()
            last_seen=time.monotonic()
            last_size=-1
            while p.poll() is None:
                try:p.wait(timeout=.025)
                except subprocess.TimeoutExpired:
                    if time.time()-(r/'jobs.txt').stat().st_mtime>limit:raise RuntimeError('timeout')
                    tm.flush()
                    size=(r/'telemetry.csv').stat().st_size
                    if size>last_size:last_seen=time.monotonic();last_size=size
                    if telemetry.poll()!=None or time.monotonic()-last_seen>1:raise RuntimeError('lost telemetry')
                    for row in (r/'telemetry.csv').read_text(errors='replace').splitlines()[-10:]:
                        fields=row.split(', ')
                        if len(fields)==10 and fields[6].replace('.','').isdigit() and float(fields[6])>=74:raise RuntimeError('temperature')
            meta.update(exit=p.returncode,state='PASS' if not p.returncode else 'FAIL')
        except Exception as e:
            if 'p' in locals() and p.poll() is None:p.kill();p.wait()
            meta.update(state='INCOMPLETE',error=str(e))
        finally:
            telemetry.terminate();telemetry.wait()
            temps=[]
            for row in (r/'telemetry.csv').read_text(errors='replace').splitlines():
                fields=row.split(', ')
                if len(fields)==10 and fields[6].replace('.','').isdigit():temps.append(float(fields[6]))
            if not temps or max(temps)>=74:meta.update(state='INCOMPLETE',error='temperature or telemetry')
            meta['peakC']=max(temps,default=None)
            meta['end']=now();save()
    print(name,meta['state'],meta.get('peakC'),meta.get('error',''),(r/'console.log').read_text(errors='replace')[-165:],flush=True)
    if meta['state']!='PASS':raise RuntimeError('run failed')
    budget()
if __name__=='__main__':run(sys.argv[1],sys.argv[2],Path(sys.argv[3]).read_text().splitlines(),sys.argv[4] if len(sys.argv)>4 else 'normal')
