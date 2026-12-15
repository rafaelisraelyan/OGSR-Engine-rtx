"""Верификация сохранённых артефактов GPU на CPU. Не запускает рендерер."""
import os
os.environ.update(OPENBLAS_NUM_THREADS="1", MKL_NUM_THREADS="1", OMP_NUM_THREADS="1")
import argparse, csv, hashlib, json, math, re
from pathlib import Path
from datetime import datetime
import numpy as np

QA = Path(__file__).resolve().parent
BASE = QA.parent
RUN = BASE/"runs"
BUILD = BASE/"build"
R18 = "bddd92c5d7047619952292a002b848dbbf4e09d162d6f90fa6c75f37ced9b144"
PROTOCOL = "85815f1bbeaf25bb619865b6a0cd22845ee54b645ee8c4aeafebf5346400b278"
Y = np.array([.2126,.7152,.0722])


def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def req(ok,what):
    if not ok:
        raise ValueError(what)


def csvrows(p):
    with p.open(encoding="utf-8-sig",newline="") as s:
        return list(csv.DictReader(s,skipinitialspace=True))


def pct(a,k=95):
    return float(np.percentile(a,k,method="linear")) if a.size else None


def loadrun(run):
    p = RUN/run
    receipts = json.loads((p/"receipt.json").read_text(encoding="utf-8-sig"))
    jobs = [line.split() for line in (p/"jobs.txt").read_text().splitlines() if line.strip()]
    return receipts,jobs


def params(run,name):
    n = 36
    return np.fromfile(RUN/run/(name+".params"),dtype="<u4").reshape(-1,n)


def decode(run,name,i=0):
    p = params(run,name)
    w,h = map(int,p[i,:2])
    a = np.fromfile(RUN/run/f"{name}-{i}.bin",dtype="<f4")
    n = w*h
    req(a.size==12*n and np.isfinite(a).all(),f"readback {run}/{name}-{i}")
    x = a[4*n:].reshape(h,w,8)
    if not int(p[i,7])>>21 and p[i,24:27].any():
        req(np.all(x[:,:,:3]>=0) and np.all(x[:,:,3]>=0) and np.all(x[:,:,3]<=1),
            f"L/T {run}/{name}-{i}")
    return a[:4*n].reshape(h,w,4).astype(float),x.astype(float)


def check_params(run,r,job):
    name = job[0]
    w,h,n,warm,scene,scale,steps,flags,seed,route,capture = map(int,job[1:12])
    p = params(run,name)
    req(len(p)==n and warm==0 and 1<=capture<=4 and scale==1,"Число кадров или масштаб "+run)
    req(all((p[:,j]==v).all() for j,v in [(0,w),(1,h),(3,scale),(5,steps),(6,seed)]),"Входы "+run)
    req((p[:,2]==np.arange(n)).all() and (p[:,4]==p[:,24]).all(),"Порядок или сцена "+run)
    if route not in (3,5,6,7,10):
        req((p[:,4]==scene).all(),"Изменение сцены "+run)
    req((p[:,7]&0xffffff7f==flags&0xffffff7f).all() and p[0,7]&128,"Флаги и сброс "+run)
    f = p.view("<f4")
    req(np.isfinite(f[:,8:24]).all() and np.isfinite(f[:,27:32]).all(),"Нечисловые входы")
    req(np.array_equal(p[1:,16:20],p[:-1,12:16]) and np.array_equal(p[1:,30],p[:-1,29]) and
        np.array_equal(p[1:,23],p[:-1,22]),"Камера предыдущего кадра "+run)
    req((f[:,21]==np.float32(job[18])).all() and (f[:,31]==np.float32(job[19])).all(),"Экспозиция или свет")
    req((f[:,20]==int(r["cmd"][4])).all(),"Сетка Mass "+run)
    if p.shape[1]==36:
        req(len(job)==24 and (p[:,32:]==list(map(int,job[20:]))).all(),"Хвост 144 байт "+run)
    if route==2 and n>=5:
        req(p[4,7]&128 and abs(f[4,14]-f[3,14])>.24,"Разрыв "+run)
    return p


def check_csv(run,job,previous):
    name = job[0]
    rows = csvrows(RUN/run/(name+".csv"))
    req(len(rows)==int(job[3]),"Число временных отметок")
    total,trace,inner,pre,nested,noise = [],[],[],[],[],[]
    for idx,row in enumerate(rows):
        req(int(row["frame"])==idx and int(row["warm"])==0,"Порядок CSV")
        values = [int(row[f"q{k}"]) for k in range(8)]
        freq = int(row["frequency"])
        req(freq>0 and values==sorted(values),"Сырые отметки")
        fence = int(row["fence"])
        req(0<=previous<fence<2**64-1,"Fence "+run)
        previous = fence
        def duration(a,b,k):
            ms = (b-a)*1000/freq
            req(b>=a and abs(ms-float(row[k]))<=1e-6,f"Метка {run}/{name}/{k}")
            return ms
        for a,b,k in zip(values,values[1:],"sky field density light trace resolve compose".split()):
            duration(a,b,k)
        total.append(duration(values[0],values[7],"total"))
        req(values[2]<=int(row["q9"])<=values[3],"Позиция occupancy")
        occ = int(row["q9"])
        if "q12" in row:
            duration(occ,int(row["q12"]),"nested_ms")
            occ = int(row["q12"])
        duration(occ,values[3],"occupancy_ms")
        t0 = values[4]
        if "q11" in row:
            a,b = int(row["q10"]),int(row["q11"])
            pre.append(duration(t0,a,"prefilter_ms"))
            inner.append(duration(a,b,"interior_ms"))
            t0 = b
        nested.append(float(row.get("nested_ms",0.)))
        noise.append(float(row["noise_ms"]))
        trace.append((values[5]-t0)*1000/freq)
        req(trace[-1]>=0,"Отрицательный trace")
    return previous,dict(total=total,traceOnly=trace,interior=inner,prefilter=pre,nested=nested,noise=noise)


def audit(run,products):
    p = RUN/run
    r,jobs = loadrun(run)
    req(r["state"]=="PASS" and int(r["exit"])==0 and r["run"]==run,"Незавершённый "+run)
    req(r["input"]==sha(p/"jobs.txt") and len({j[0] for j in jobs})==len(jobs),"Входы "+run)
    variant = r["build"]
    req(variant.isalnum(),"Имя сборки")
    build = BUILD/variant
    if variant not in products:
        files = {f.name:sha(f) for f in build.iterdir() if f.suffix.lower() in (".dxbc",".exe",".lut",".hlsl")}
        products[variant] = dict(hlsl=sha(build/"Weather.hlsl"),files=files)
        req(products[variant]["hlsl"]==sha(BASE/"src"/(variant+".hlsl")),"Копия HLSL "+run)
        receipt=BASE/"data"/f"build-{variant}.json"
        compile_data=json.loads(receipt.read_text(encoding="utf-8-sig"))
        req(compile_data["exit"]==0 and compile_data["product"]==files,"Продукция "+variant)
        for f,d in compile_data["source"].items():
            req(sha(BASE/f)==d,"Хеш исходника "+f)
        if "slab.lut" in files:
            req(sha(BASE/"light/slab.bin")==files["slab.lut"] and "Nested.dxbc" in files,"LUT или локальный уровень")
        products[variant]["buildReceipt"]=sha(receipt)
    req(products[variant]["files"]==r["products"] and all(n in r["products"] for n in
        ("Weather.exe","Density.dxbc","Trace.dxbc","TraceDirect.dxbc","Resolve.dxbc","Composite.dxbc")),
        "Продукты "+run)
    if variant=="r18":
        req(products[variant]["hlsl"]==R18,"Другая версия R18")
    else:
        req(all(k in r["products"] for k in ("Prefilter.dxbc","Interior.dxbc")),"Неполная сборка")
    mode = r["cmd"][3]
    req(mode in ("normal","debug","gbv"),"Тепловой HOLD")
    grid = list(map(int,r["cmd"][4:]))
    if len(grid)==1:
        grid *= 2
    req(len(grid)==2 and set(grid)<={6,9,12},"Сетки")
    n = sum(int(j[3]) for j in jobs)
    req(0<n<=(24 if max(grid)==6 else 4) and
        sum(int(j[3])*max(1,int(j[1])*int(j[2])/57600) for j in jobs)<=44,"Объём запуска")
    for j in jobs:
        area = int(j[1])*int(j[2])
        req(int(j[7])<=(6144 if area<=14400 else 1536 if area<=57600 else 320),"Число шагов")
        req(area<=57600 or max(grid)==6,"Плотная сетка")
    req(len(r["idle"])>=4 and all(t<61 and u<15 and w<27 for _,t,u,w in r["idle"][-4:]),"Охлаждение "+run)
    samples = csvrows(p/"telemetry.csv")
    temps = [float(t["temperature.gpu"]) for t in samples if (t.get("temperature.gpu") or "").replace(".","").isdigit()]
    req(temps and max(temps)==r["peakC"] and max(temps)<74,"Термометр "+run)
    log = (p/"console.log").read_text(errors="replace")
    req("selected device: NVIDIA GeForce RTX 5070 Laptop GPU" in log and "renderer shutdown complete" in log,
        "Устройство или shutdown "+run)
    msg="SUBMITTED -> SIGNALLED -> COMPLETION CONFIRMED"
    count=int("slab.lut" in r["products"])
    req(log.count(msg)==n+count and log.count("'weather': "+msg)==n and
        log.count("'slab-upload': "+msg)==count and "renderer shutdown: GPU idle" in log,"Число завершений "+run)
    req("debug message totals: 0 errors, 0 warnings" in log,"Диагностика "+run)
    if mode=="gbv":
        req("D3D12 debug layer enabled (GPU-based validation ON)" in log and
            "GPU-Based Validation is enabled" in log,"Подтверждение GBV")
    req(f"shutdown debug={int(mode!='normal')} gbv={int(mode=='gbv')} errors=0" in log,"Режим диагностики")
    device = "warnings=1 liveNonDevice=0" in log
    if device:
        warn = "[d3d12 WARNING][live objects/274] Live ID3D12Device at"
        req(log.count("[d3d12 WARNING]")==1 and warn in log and
            log.index(warn)<log.index("renderer shutdown: releasing device") and
            "live-object messages emitted: 1 (non-device objects: 0)" in log,"Live objects")
    else:
        req("warnings=0 liveNonDevice=0" in log and "[d3d12 WARNING]" not in log,"Предупреждения")
    digest = hashlib.sha256()
    def add(file):
        digest.update(file.name.encode("utf-8")+bytes.fromhex(sha(file)))
    for f in ("jobs.txt","telemetry.csv","receipt.json","console.log"):
        add(p/f)
    last = 0
    tasks = {}
    for job in jobs:
        name = job[0]
        req(re.fullmatch(r"[a-zA-Z0-9_-]+",name),"Имя задачи")
        x = check_params(run,r,job)
        last,time = check_csv(run,job,last)
        req(re.search(rf"dispatch readback {re.escape(name)} first=\S+ fence={last}\b",log),"Readback "+run)
        add(p/(name+".params"))
        add(p/(name+".csv"))
        capture = int(job[11])
        saved = range(len(x)) if capture in (2,4) else [len(x)-1]
        if capture<3:
            for i in saved:
                add(p/f"{name}-{i}.bin")
                _,v = decode(run,name,i)
                if variant in ("probe","q1","q2","q3") and not (int(x[i,34])&8388608) and x[i,24:27].any():
                    req(not x[i,7]&1,"Неожиданная история")
                    req((v[:,:,4:]>=0).all() and (v[:,:,4:]==np.fix(v[:,:,4:])).all(),f"Счётчики {run}/{name}/{i}")
        tasks[name] = time
    return dict(build=variant,mode=mode,grid=grid,n=n,tasks=tasks,deviceWarning=device,
                sampleCount=len(temps),partialLines=len(samples)-len(temps),peakC=max(temps),
                start=r["start"],end=r["end"],digest=digest.hexdigest())


def excluded_run(name):
    p = RUN/name
    r,jobs = loadrun(name)
    log = (p/"console.log").read_text(errors="replace") if (p/"console.log").is_file() else ""
    readbacks={f.name:sha(f) for f in p.iterdir() if f.suffix in (".params",".bin",".rgb")}
    if name=="q1hdside":
        req((p/"side.params").stat().st_size==0 and (p/"side.csv").stat().st_size==0 and
            (p/"side-0.rgb").stat().st_size==6217728 and r["peakC"]==75.22 and
            r["state"]=="INCOMPLETE" and "dispatch readback" not in log,"Состояние HOLD")
    idle="renderer shutdown: GPU idle" in log
    if r["state"]!="RUNNING":
        req(r["input"]==sha(p/"jobs.txt"),"Входы остановленного запуска")
        observed=csvrows(p/"telemetry.csv")
        values=[float(s["temperature.gpu"]) for s in observed if (s.get("temperature.gpu") or "").replace(".","").isdigit()]
        req(values and max(values)==r["peakC"],"Температура остановленного запуска")
        req(all(sha(BUILD/r["build"]/f)==v for f,v in r["products"].items()),"Продукты неполной серии")
    return dict(state=r["state"],reason=r.get("error"),exit=r.get("exit"),start=r.get("start"),
        end=r.get("end"),target=sum(int(j[3]) for j in jobs),receipt=sha(p/"receipt.json"),
        input=r["input"],readbacks=readbacks,idle=idle,log=sha(p/"console.log") if log else None,
        observed=log.count("'weather': SUBMITTED -> SIGNALLED -> COMPLETION CONFIRMED"),
        shutdown="renderer shutdown complete" in log,peakC=r.get("peakC"),
        deviceWarning="Live ID3D12Device at" in log,
        lines=log.splitlines()[-1:] if log else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--save",action="store_true")
    parser.add_argument("--preview",action="store_true")
    args = parser.parse_args()
    req(sha(QA/"PROTOCOL.md")==PROTOCOL,"Изменён протокол")
    req(sha(BASE/"src/R18.hlsl")==R18,"Версия эталона")
    out = QA/"runs.json"
    names = sorted(p.name for p in RUN.iterdir() if (p/"receipt.json").is_file())
    builds,runs,excluded = {},{},{}
    for name in names:
        receipt,_ = loadrun(name)
        if receipt["state"]=="PASS":
            runs[name] = audit(name,builds)
        else:
            excluded[name] = excluded_run(name)
    times = sorted((datetime.fromisoformat(r["start"]),datetime.fromisoformat(r["end"]))
                   for r in [*runs.values(),*excluded.values()] if r.get("start") and r.get("end"))
    req(all(a<=b for a,b in times) and all(t[1]<=u[0] for t,u in zip(times,times[1:])),"Пересечение запусков")
    result = dict(protocol=PROTOCOL,builds=builds,runs=runs,excluded=excluded)
    print("runs",len(runs),"frames",sum(r["n"] for r in runs.values()),"peak",max(r["peakC"] for r in runs.values()),"excluded",excluded)
    if args.preview:
        return
    req(not any(r["state"]=="RUNNING" for r in excluded.values()),"Открытый запуск")
    print("fullhd",sum(int(j[3]) for k in runs for j in loadrun(k)[1] if j[1:3]==["1920","1080"]))
    if args.save:
        with out.open("x",encoding="utf-8",newline="\n") as f:
            json.dump(result,f,ensure_ascii=False,allow_nan=False,indent=2)
    req(json.loads(out.read_text(encoding="utf-8"))==result,"Различие с сохранённым отчётом")
    print("OK",sha(out))


if __name__=="__main__":
    main()
