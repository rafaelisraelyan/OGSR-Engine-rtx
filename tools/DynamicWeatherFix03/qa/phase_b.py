"""Вторая фаза FIX-03. Автономная проверка исходных локальных журналов и readback."""
import verify
from metric import *
from verify import check_csv,check_params
import sys,re,hashlib
from datetime import datetime
from pathlib import Path

B=BASE/'phaseB'
verify.RUN=B
PREVIEW='--preview' in sys.argv
STAGE=(0,1,2,4,8,16,24)
LIMITS=json.loads((B/'limits.json').read_text())
BUDGET_A={'start','pair','move'}
MS=lambda s:datetime.fromisoformat(s).timestamp()*1000
keys={'sw':'clocks_event_reasons.sw_thermal_slowdown',
      'hw':'clocks_event_reasons.hw_thermal_slowdown',
      'brake':'clocks_event_reasons.hw_power_brake_slowdown',
      'power':'clocks_event_reasons.sw_power_cap',
      'cSW':'clocks_event_reasons_counters.sw_thermal_slowdown [us]',
      'cHW':'clocks_event_reasons_counters.hw_thermal_slowdown [us]'}


def read_gpu(path):
    stamp=lambda s:datetime.strptime(s,'%Y/%m/%d %H:%M:%S.%f').replace(tzinfo=datetime.fromisoformat(LIMITS['at']).tzinfo).timestamp()*1000
    values=[]
    invalid=[]
    for i,r in enumerate(csvrows(path)):
        if not r.get(keys['cHW']):
            invalid.append(i)
            continue
        req('RTX 5070 Laptop GPU' in r['name'] and r['driver_version']=='621.24','Устройство')
        data={k:r[key] for k,key in keys.items()}
        for name in ('temperature.memory','temperature.gpu_max'):
            req(r[name] in ['N/A','[N/A]'] or 0<=float(r[name])<80,'Необязательный датчик')
        status=[k for k in ('sw','hw','brake') if data[k]!='Not Active']
        values.append(dict(ms=stamp(r['timestamp']),gpu=float(r['temperature.gpu']),margin=float(r['temperature.gpu.tlimit']),
                           hw=int(data['cHW']),sw=int(data['cSW']),status=status,power=int(data['power']=='Active'),
                           watt=float(r['power.draw.instant [W]']),load=float(r['utilization.gpu [%]'])))
    req(invalid in ([],[len(values)]),'Неполная строка')
    req(all(a['ms']<=b['ms'] for a,b in zip(values,values[1:])),'Время датчика')
    return values,invalid


def sensors(name,rec):
    rows,invalid=read_gpu(B/name/'telemetry.csv')
    stage=rec['stage']
    launch,done,start,end=[MS(rec[k]) for k in ('launch','done','start','end')]
    req(start<=launch<=done<=end and end-done>=1690,'Хвост телеметрии')
    req(rows and rows[0]['ms']<=launch+2 and rows[-1]['ms']>=done+1500,'Покрытие GPU')
    gaps=np.diff([r['ms'] for r in rows])
    req(gaps.max()<1300 and all(not r['status'] for r in rows),'Пропуск или текущий флаг защиты')
    hw={r['hw'] for r in rows}
    req(hw=={int(rec['idle'][-1][6])},'Прирост HW')
    peak=max(r['gpu'] for r in rows)
    margin=min(r['margin'] for r in rows)
    req(0<=peak<rec['cap']==LIMITS['cap'] and margin>LIMITS['marginStop'],'Ограничение GPU')
    n=rec['samples']
    req(len(rows)>=n>0 and max(r['gpu'] for r in rows[:n])==rec['peakC'] and
        min(r['margin'] for r in rows[:n])==rec['minMargin'],'Сводка и сырые показания')
    cpu=csvrows(B/(rec['cpuFile']+'.csv'))
    dictionary={int(line['unixMs']):[int(line[key]) for key in ('tz01dK','ectzdK','tz01Throttle','ectzThrottle','cpuMHz','loadPct','performanceLimitPct','limitFlags')] for line in cpu if line.get('limitFlags')}
    req(len(rec['idle'])>=4,'Число исходных измерений')
    for ts,t,m,u,w,_,hw0,stamp,z1,z2,load in rec['idle'][-4:]:
        data=dictionary[stamp]
        req(data[:2]==[z1,z2] and data[5]==load and -.2<=(MS(ts)-stamp)*.001<4,'Проверка охлаждения')
        early=name in BUDGET_A or re.fullmatch(r'(?:b|work|q|r|cheap)(?:1|6|14)',name)
        req(0<=t<(61 if early else 62) and m>5 and u<15 and w<27 and max(z1,z2)<(3705 if stage<=4 else 3662)
            and load<((55 if early else 70) if stage<=4 else 35),'Отсутствует запас при старте '+name)
    t0=max(t for t in dictionary if t<=start)
    stamps=sorted(t for t in dictionary if t0<=t<=end)
    actual=[]
    for t in stamps:
        z1,z2,r1,r2,mhz,load,limit,flags=dictionary[t]
        req(min(z1,z2)>2900 and max(z1,z2)<3712 and not(r1 or r2 or flags) and limit>=100 and mhz>0,'Состояние ACPI')
        actual.append(max(z1,z2))
    age=max(np.diff([*stamps,end]))
    req(age<3500 and rec['zoneMaxdK'] in actual,'Свежесть ACPI или сводка')
    return dict(observed=len(rows),unparsedTail=invalid,unseenTail=len(rows)-n,maxGapMs=gaps.max(),
                peak=peak,minMargin=margin,maxPower=max(r['watt'] for r in rows),
                powerCap=sum(r['power'] for r in rows),hwGrowth=rows[-1]['hw']-rows[0]['hw'],
                swGrowth=rows[-1]['sw']-rows[0]['sw'],postMs=rows[-1]['ms']-done,
                zoneMax=max(actual),zoneSampleGapMs=age,zoneCount=len(actual))


def environment():
    data=LIMITS
    t=data['threshold']
    req(data['cap']==min(85,min(data['target'],t['maxOperating'])-5)==82 and data['marginStop']==5,'Порог')
    idle,invalid=read_gpu(B/'idle.csv')
    req(not invalid and all(not r['status'] for r in idle),'Текущее состояние защиты')
    return dict(sha256=sha(B/'limits.json'),idle=sha(B/'idle.csv'),minT=min(r['gpu'] for r in idle),
                maxT=max(r['gpu'] for r in idle),spanUs=1000*(idle[-1]['ms']-idle[0]['ms']),
                growthUs=idle[-1]['sw']-idle[0]['sw'],hwGrowthUs=idle[-1]['hw']-idle[0]['hw'])


def scan(name,rec,jobs):
    stage=rec['stage']
    n=sum(int(job[3]) for job in jobs)
    req(0<n<=STAGE[stage] and not rec['exit'] and rec['run']==name,'Объём запуска')
    c,d=rec['budget']['free']
    req(c>=(42 if name in BUDGET_A else 39)*2**30 and d>=(95 if name in BUDGET_A else 90)*2**30,'Место')
    p=B/name
    req(rec['input']==sha(p/'jobs.txt') and len({j[0] for j in jobs})==len(jobs),'Вход')
    build=rec['build']
    out=BASE/'build'/build
    meta=json.loads((BASE/'data'/('build-'+build+'.json')).read_text())
    req(meta['product']==rec['products'] and all(sha(out/f)==h for f,h in rec['products'].items()),'Продукты')
    req(all(sha(BASE/f)==h for f,h in meta['source'].items()),'Исходники')
    req(rec['cmd'][4:]==['6','6'],'Сетка')
    mode=rec['cmd'][3]
    log=(p/'console.log').read_text(errors='replace')
    msg="SUBMITTED -> SIGNALLED -> COMPLETION CONFIRMED"
    req(log.count("'weather': "+msg)==n and log.count("'slab-upload': "+msg)==1,'Завершения')
    req("renderer shutdown: GPU idle" in log and "renderer shutdown complete" in log and
        "debug message totals: 0 errors, 0 warnings" in log and
        "selected device: NVIDIA GeForce RTX 5070 Laptop GPU" in log,'Завершение')
    req(f"shutdown debug={int(mode!='normal')} gbv={int(mode=='gbv')} errors=0" in log,'Настройки диагностики')
    if mode=='gbv':
        req("D3D12 debug layer enabled (GPU-based validation ON)" in log and
            "GPU-Based Validation is enabled" in log,'GBV')
    warned='warnings=1 liveNonDevice=0' in log
    if warned:
        marker='[d3d12 WARNING][live objects/274] Live ID3D12Device at'
        req(log.count('[d3d12 WARNING]')==1 and marker in log and
            log.index(marker)<log.index('renderer shutdown: releasing device'),'Live device')
    else:
        req('warnings=0 liveNonDevice=0' in log and '[d3d12 WARNING]' not in log,'Диагностика')
    digest=hashlib.sha256()
    def add(f):
        digest.update(f.name.encode()+bytes.fromhex(sha(f)))
    for f in ('console.log','telemetry.csv','jobs.txt','receipt.json'):
        add(p/f)
    tasks={}
    fence=0
    expected=0
    for job in jobs:
        key=job[0]
        x=check_params(name,rec,job)
        req(int(job[7])<=3072 and int(job[1])*int(job[2])<=1920*1080 and
            (int(job[7])<=320 or int(job[1])*int(job[2])<=14400),'Объём одного прохода')
        fence,t=check_csv(name,job,fence)
        req(re.search(rf"dispatch readback {key} first=\S+ fence={fence}\b",log),'Fence readback')
        add(p/(key+'.csv'))
        add(p/(key+'.params'))
        cap=int(job[11])
        saved=range(len(x)) if cap in (2,4) else [len(x)-1]
        for i in saved:
            pixel=int(x[i,0])*int(x[i,1])
            file=p/(f'{key}-{i}.'+('bin' if cap<3 else 'rgb'))
            expected+=pixel*(48 if cap<3 else 3)
            req(file.stat().st_size==pixel*(48 if cap<3 else 3),'Размер readback')
            add(file)
            if cap<3:
                v=decode(name,key,i)[1]
                req(not(x[i,7]&1) and (v[:,:,4:]>=0).all() and (v[:,:,4:]==np.fix(v[:,:,4:])).all(),'Счётчики')
        tasks[key]=dict(t,w=int(x[0,0]),h=int(x[0,1]),steps=int(x[0,5]))
    req(expected==rec['estimate'],'Размер сохранённых кадров')
    return dict(stage=stage,n=n,mode=mode,build=build,deviceWarning=warned,environment=sensors(name,rec),
                tasks=tasks,digest=digest.hexdigest())


def gbv_stop(rec,jobs):
    p=B/'gbv'
    row=verify.excluded_run('gbv')
    log=(p/'console.log').read_text(errors='replace')
    req(rec['cmd'][3]=='gbv' and 'GPU-Based Validation is enabled' in log,'Режим GBV')
    req(row['state']=='INCOMPLETE' and row['idle'] and not row['shutdown'] and
        row['exit'] is None and 'done' not in rec and row['observed']==row['target']==6,'Статус GBV')
    req('debug message totals: 0 errors, 0 warnings' in log and
        log.count('[d3d12 WARNING]')==1 and row['deviceWarning'] and
        'non-device objects: 0' in log and 'renderer shutdown: releasing device' in log.splitlines()[-1],'Журнал GBV')
    fence=0
    scenes={}
    for job in jobs:
        frames=check_params('gbv',rec,job)
        name=job[0]
        fence,_=check_csv('gbv',job,fence)
        req(re.search(rf"dispatch readback {name} first=\S+ fence={fence}\b",log),'Чтение GBV')
        scenes[name]=dict(layers=frames[:,24:27].tolist(),mix=frames.view('<f4')[:,27:29].tolist())
        if name=='change':
            req((frames[:,24:27]==[3,16,1]).all() and
                np.allclose(frames.view('<f4')[:,27:29],[[0,0],[0,8/15],[1/9,1],[1,1]]),'Смена профиля GBV')
        for i in range(len(frames)):
            decode('gbv',name,i)
    rows,invalid=read_gpu(p/'telemetry.csv')
    release=MS(rec['launch'][:11]+log.splitlines()[-1][1:13]+rec['launch'][-6:])
    critical=[r for r in rows if r['margin']<=LIMITS['marginStop']]
    req(not invalid and critical and critical[0]['ms']>release and not any(r['status'] for r in rows)
        and max(r['hw'] for r in rows)==0 and max(r['gpu'] for r in rows)<LIMITS['cap'],'Защита GBV')
    req(min(r['margin'] for r in rows)==rec['minMargin'] and rows[-1]['ms']<=MS(rec['end']),'Сводка GBV')
    pre=[r for r in rows if r['ms']<=release]
    row['details']=dict(telemetry=sha(p/'telemetry.csv'),checked=len(rows),summaryCount=rec['samples'],
        lowMarginCount=len(critical),peakPreRelease=max(r['gpu'] for r in pre),minMarginPreRelease=min(r['margin'] for r in pre),
        firstLowMargin=critical[0],criticalMsAfterRelease=critical[0]['ms']-release,
        peak=max(rows,key=lambda r:r['gpu']),scenes=scenes)
    return row


def all_runs():
    runs={}
    rejected={}
    stageA=json.loads((QA/'runs.json').read_text(encoding="utf-8"))
    last=max(MS(r['end']) for k in ['runs','excluded'] for r in stageA[k].values())
    names=sorted((f.parent.name for f in B.glob('*/receipt.json')),key=lambda s:loadrun(s)[0]['start'])
    for name in names:
        rec,jobs=loadrun(name)
        req(last<MS(rec['start']),'Пересечение запусков')
        if rec['state']=='RUNNING' and PREVIEW:
            break
        req('end' in rec and MS(rec['end'])>MS(rec['start']),'Недописанный запуск')
        last=MS(rec['end'])
        if rec['state']=='PASS':
            runs[name]=scan(name,rec,jobs)
        else:
            rejected[name]=gbv_stop(rec,jobs) if name=='gbv' else verify.excluded_run(name)
    return dict(environment=environment(),runs=runs,excluded=rejected)


if __name__=='__main__':
    data=all_runs()
    values=[v['environment'] for v in data['runs'].values()]
    print(data['environment'])
    print('runs',len(values),'frames',sum(v['n'] for v in data['runs'].values()),'failed',list(data['excluded']))
    print('peak',max(r['peak'] for r in values),'min margin',min(r['minMargin'] for r in values),
          'ACPI',max(r['zoneMax'] for r in values),'max gap',max(r['maxGapMs'] for r in values),
          'tail',sum(r['unseenTail'] for r in values))
    if not PREVIEW:
        serialize(data,QA/'phase-b.json','--save' in sys.argv)
