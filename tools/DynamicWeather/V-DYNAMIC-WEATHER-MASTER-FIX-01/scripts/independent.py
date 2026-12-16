"""Независимая сверка readback, протокола и GPU timestamps. Без запуска рендерера."""
import os
os.environ.update(OPENBLAS_NUM_THREADS="1", MKL_NUM_THREADS="1", OMP_NUM_THREADS="1")
import argparse, csv, hashlib, json, re
from datetime import datetime
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
RUN = ROOT / "runs"
PROTOCOL = "e8913fdbfe042ea6c4ab46212b5d2a81b61aa9cf04f1c24b653c0ee385a4a12e"
Y = np.array([.2126, .7152, .0722])
ROLES = ("raw", "res", "ref", "dbl")


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def read_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream, skipinitialspace=True))


def pct(a, p=95):
    return float(np.percentile(a, p, method="linear")) if a.size else None


def channel(a):
    return dict(mae=float(np.mean(abs(a))), rmse=float(np.sqrt((a*a).mean())), p95=pct(abs(a)))


def validate_image(x):
    require(np.isfinite(x).all(), "Нечисловые значения readback")
    require((x[..., :3] >= 0).all() and (x[..., 4:7] >= 0).all(), "Отрицательная радиация")
    for j in (3, 7, 11):
        require((x[..., j] >= 0).all() and (x[..., j] <= 1).all(), f"Диапазон канала {j}")


def decode(file, w, h):
    # Два последовательных блока, не единый массив по 12 смежных float на пиксель.
    a = np.fromfile(file, dtype="<f4")
    n = w*h
    require(a.size == 12*n, f"Неверный размер {file.name}")
    x = np.concatenate((a[:4*n].reshape(h, w, 4), a[4*n:].reshape(h, w, 8)), axis=2)
    validate_image(x)
    return x.astype(np.float64)


def match(u, v):
    for j in range(32):
        if j in (5, 7):   # разрешены число шагов и отдельные управляющие биты
            continue
        require(np.array_equal(u[:, j], v[:, j]), f"Несовместимый DWORD {j}")


def check_params(d, scene):
    rows = {}
    for key in ROLES:
        a = np.fromfile(d / f"s{scene}{key}.params", dtype="<u4").reshape(-1,32)
        a = a[-8:]
        require(len(a)==8 and (a[:,2]==np.arange(8)).all(), "Окно кадров")
        require((a[:,3]==1).all() and (a[:,4]==scene).all() and (a[:,6]==193).all(), "Входы held-out")
        require((a[:,0]>=160).all() and (a[:,1]>=90).all(), "Размер held-out")
        require(np.isfinite(a.view("<f4")[:,8:24]).all(), "Камера или время")
        require((a[1:,16:20]==a[:-1,12:16]).all() and (a[1:,30]==a[:-1,29]).all() and
                (a[1:,23]==a[:-1,22]).all(), "Previous не совпадает с текущим состоянием предыдущего кадра")
        rows[key] = a
    for role, a in rows.items():
        match(a, rows["raw"])
        if role in ("dbl", "ref"):
            require((a[:,5] == (768 if role=="dbl" else 384)).all(), "Шаги эталона")
            require(((a[:,7] & 17) == 16).all(), "Эталон с историей или без центрирования")
        else:
            require((a[:,5]==rows["raw"][:,5]).all(), "Разные шаги raw и resolved")
            require(((a[:,7]&1)==int(role=="res")).all(), "Режим истории")
    require((rows["ref"][:,7]==rows["dbl"][:,7]).all(), "Разные флаги эталона")
    require(((rows["ref"][:,7]^rows["raw"][:,7])==16).all(),"Эталон изменил физические входы")
    require(((rows["res"][:,7]^rows["raw"][:,7])==1).all(),"Изменение помимо истории")
    return rows


def edge_strength(t):
    grad = np.zeros_like(t)
    for axis in (0, 1):
        diff = abs(np.diff(t, axis=axis))
        for side in (0,1):
            pads = [(0,0),(0,0)]
            pads[axis] = (side,1-side)
            grad = np.maximum(grad, np.pad(diff, pads))
    return grad


def compare(x, ref, prev=None, prev_err=None):
    t = x[...,7]
    T = ref[...,7]
    err = x[...,4:7] - ref[...,4:7]
    dy = err @ Y
    a = 1 - T
    active = a > .01
    thin = (a >= .01) & (a <= .10)
    edge = edge_strength(T) > .05
    tau = abs(np.log(np.maximum(t, 1e-12)) - np.log(np.maximum(T, 1e-12)))
    r = dict(T=channel(t-T), Y=channel(dy), rgb=channel(err),
             tau95=pct(tau[T>.10]), coverage=float(np.mean(t<.99)), refCoverage=float(active.mean()),
             edgeN=int(edge.sum()), edgeT95=pct(abs(t-T)[edge]),
             edgeContrast=pct(edge_strength(t)[edge],50), refContrast=pct(edge_strength(T)[edge],50),
             activeN=int(active.sum()), activeT95=pct(abs(t-T)[active]), activeY95=pct(abs(dy)[active]),
             thinN=int(thin.sum()), recall=float(np.mean((1-t[thin])>.005)) if thin.any() else None,
             maxHistory=float(x[...,11].max()), avgHistory=float(x[...,11].mean()))
    if prev is not None:
        empty = (prev[...,7]<.9)&(T>.995)
        r.update(ghostN=int(empty.sum()), ghostA95=pct(np.maximum(T-t,0)[empty]),
                 ghostY95=pct(abs(dy)[empty]), flicker95=pct(abs(dy-prev_err)))
    return r,dy


def failures(v):
    caps = {"activeT95":.04, "activeY95":.03, "tau95":.1, "edgeT95":.05, "ghostA95":.01,
            "ghostY95":.015, "flicker95":.02}
    bad = [k for k in ("T","Y") if v[k]["p95"] > (.02 if k=="T" else .015)]
    bad += [k for k,limit in caps.items() if v.get(k) is not None and v[k] > limit]
    if v["recall"] is not None and v["recall"] < .95:
        bad.append("recall")
    return bad


def quality(run, scene, cut):
    d = RUN/run
    rows = check_params(d,scene)
    hashes = hashlib.sha256()
    frames, prev, prev_err = [], None, {}
    reset = []
    disappear = []
    for frame in range(8):
        w,h = map(int, rows["res"][frame,:2])
        flags = int(rows["res"][frame,7])
        raw_files = {k:d/f"s{scene}{k}-{frame}.bin" for k in ROLES}
        x = {}
        for role, file in raw_files.items():
            hashes.update(bytes.fromhex(sha(file)))
            x[role] = decode(file,w,h)
        ref = x["dbl"]
        conv = compare(x["ref"],ref)[0]
        record = {"i":frame,"refT95":conv["T"]["p95"],"refY95":conv["Y"]["p95"]}
        if flags & 128:
            reset.append(frame)
            require((x["res"][...,11]==0).all(), "Ненулевой вес после сброса")
        if prev is not None:
            mask = (prev[...,7]<.9) & (ref[...,7]>.995)
            if mask.any():
                disappear.append([frame, mask, None])
            for lost in disappear:
                if lost[2] is not None:
                    continue
                lost[1] &= ref[...,7]>.995
                m = lost[1]
                if not m.any():
                    lost[2] = "нет прежних сухих пикселей"
                elif (pct(np.maximum(ref[...,7]-x["res"][...,7],0)[m]) <= .01 and
                      pct(abs((x["res"][...,4:7]-ref[...,4:7])@Y)[m])<=.015):
                    lost[2] = frame-lost[0]
        for k in ("raw","res"):
            record[k],prev_err[k] = compare(x[k],ref,prev,prev_err.get(k))
            record[k]["exceeded"] = failures(record[k])
        frames.append(record)
        prev = ref
    require(0 in reset, "Первый кадр без сброса")
    if cut:
        require(4 in reset, "Разрыв без сброса")
        yaw = rows["res"].view("<f4")[:,14]
        require(abs(yaw[4]-yaw[3])>.24,"Нет разрыва")
    temporal = {k:float(np.mean([f[k]["flicker95"] for f in frames[1:]])) for k in ("raw","res")}
    return dict(run=run,scene=scene,reset=reset,w=w,h=h,frameCount=len(frames),
                flags={k:int(a[1,7]) for k,a in rows.items()},steps={k:int(a[0,5]) for k,a in rows.items()},
                binaryDigest=hashes.hexdigest(), referenceConverged=sum(max(f["refT95"],f["refY95"])<=.005 for f in frames),
                meetingAllAvailable={k:sum(not f[k]["exceeded"] for f in frames) for k in ("raw","res")},
                temporal=temporal, noGrowth=temporal["res"]<=temporal["raw"],
                recovery=[{"start":a,"recoveryFrames":b} for a,_,b in disappear],frames=frames)


def timing(run, job):
    path = RUN/run/(job[0]+".csv")
    all_rows = read_csv(path)
    measured = [r for r in all_rows if int(r["warm"])==0]
    w,h,n,warm,scene,scale,steps,flags = map(int,job[1:9])
    require(len(measured)==n and len(all_rows)==n+warm, "Потеря кадров")
    previous, duration = 0, []
    for i, row in enumerate(all_rows):
        require(int(row["warm"])==int(i<warm), "Переставлен прогрев")
        fence = int(row["fence"])
        require(previous < fence < 2**64-1,"Fence не монотонен")
        previous = fence
        ts = [int(row[f"q{k}"]) for k in range(8)]
        require(all(a<=b for a,b in zip(ts,ts[1:])), "Порядок отметок")
        freq = int(row["frequency"])
        t = 1000*(ts[-1]-ts[0])/freq
        require(abs(t-float(row["total"]))<1e-6, "Несовпадение полного времени")
        for a,b,k in zip(ts,ts[1:],"sky field density light trace resolve compose".split()):
            require(abs((b-a)*1000/freq-float(row[k]))<1e-6,"Время "+k)
        if "q9" in row:
            q = int(row["q9"])
            require(ts[2]<=q<=ts[3] and abs(1000*(ts[3]-q)/freq-float(row["occupancy_ms"]))<1e-6,"Occupancy")
        if i>=warm:
            duration.append(t)
    ms = np.array(duration)
    return dict(job=job[0],w=w,h=h,n=n,warm=warm,scene=scene,scale=scale,flags=flags,steps=steps,
                firstEndMs=int(measured[0]["utc_ms"]), lastEndMs=int(measured[-1]["utc_ms"]),
                ms=[pct(ms,p) for p in (50,95,99,100)], maxBytes=max(int(r["bytes"]) for r in all_rows))


def baseline():
    # Только воспроизводимые в распакованном пакете контроли.
    originals = json.loads((ROOT/"BASELINES.json").read_text(encoding="utf-8-sig"))
    checks = []
    for role in ("v6","shape1"):
        for file in sorted((ROOT/"build"/role).iterdir()):
            if file.suffix.lower() not in (".dxbc",".exe"):
                continue
            name = file.relative_to(ROOT).as_posix()
            require(sha(file)==originals[name],"Изменён контроль "+name)
            checks.append(name)
    require(len(checks)==20,"Число EXE и шейдеров V6 и Shape1")
    require(sha(ROOT/"src/V6.hlsl")==originals["src/Weather.hlsl"],"Изменён исходный V6")
    for file in (ROOT/"src/stand").iterdir():
        if file.suffix.lower() in (".h",".cpp"):
            name = file.relative_to(ROOT).as_posix()
            require(sha(file)==originals[name],"Изменён стенд "+name)
            checks.append(name)
    return checks


def receipt(run):
    p = RUN/run
    obj = json.loads((p/"receipt.json").read_text(encoding="utf-8-sig"))
    build = ROOT/"build"/obj["build"]
    require(obj["state"]=="PASS" and int(obj["exit"])==0, f"Запуск не завершён {run}")
    products = obj["products"]
    require({"Weather.exe","Trace.dxbc","Composite.dxbc","Resolve.dxbc","TraceDirect.dxbc"} <= set(products), "Неполный список")
    for name,digest in products.items():
        require(sha(build/name)==digest,name+" изменён")
    require(sha(p/"jobs.txt")==obj["input"],"jobs.txt изменён")
    jobs = [line.split() for line in (p/"jobs.txt").read_text().splitlines() if line.strip()]
    require(len(jobs)==len({j[0] for j in jobs}),"Имена заданий повторяются")
    log = (p/"console.log").read_text(errors="replace")
    require("selected device: NVIDIA GeForce RTX 5070 Laptop GPU" in log,"GPU")
    device_warning = "errors=0 warnings=1 liveNonDevice=0" in log
    if device_warning:
        warning = "[d3d12 WARNING][live objects/274] Live ID3D12Device at"
        require(log.count("[d3d12 WARNING]")==1 and warning in log and
                log.index(warning)<log.index("renderer shutdown: releasing device") and
                "debug message totals: 0 errors, 0 warnings" in log and
                "live-object messages emitted: 1 (non-device objects: 0)" in log,
                "Неразобранное предупреждение")
    else:
        require("errors=0 warnings=0 liveNonDevice=0" in log, "Диагностика")
    require("renderer shutdown complete" in log, "Завершение")
    if "gbv" in obj["cmd"]:
        require("debug=1 gbv=1" in log,"GBV")
    counts = sum(int(job[3])+int(job[4]) for job in jobs)
    require(log.count("SUBMITTED -> SIGNALLED -> COMPLETION CONFIRMED")==counts,"Число завершений")
    for job in jobs:
        require(f"dispatch readback {job[0]} " in log,"Нет readback "+job[0])
    data = read_csv(p/"telemetry.csv")
    temps = [float(r["temperature.gpu"]) for r in data if r.get("temperature.gpu") and r["temperature.gpu"][0].isdigit()]
    require(temps and max(temps)<82 and max(temps)==obj["peakC"],"Температура")
    source = build/"Weather.hlsl"
    if obj["build"]=="v6":
        source = ROOT/"src/V6.hlsl"
    if obj["build"]=="shape1":
        source = build/"Storm.hlsl"
    if obj["build"]=="final":
        require(sha(source)==sha(ROOT/"src/Weather.hlsl"),"Различается исходник FINAL")
    timings = [timing(run,job) for job in jobs]
    zone = datetime.fromisoformat(obj["start"]).tzinfo
    gpu = {}
    for sample in data:
        try:
            t = datetime.strptime(sample["timestamp"],"%Y/%m/%d %H:%M:%S.%f").replace(tzinfo=zone)
            gpu[round(t.timestamp()*1000)] = [int(sample["clocks.current.graphics [MHz]"]),sample["pstate"]]
        except (TypeError,KeyError,ValueError):
            continue
    for t in timings:
        stamps = [s for ms,s in gpu.items() if t["firstEndMs"]<=ms<=t["lastEndMs"]]
        t["telemetryN"] = len(stamps)
        if stamps:
            mhz = np.array([s[0] for s in stamps])
            t["mhz"] = [pct(mhz,p) for p in (0,50,100)]
            t["states"] = sorted(set(s[1] for s in stamps))
            t["driftOver10"] = bool(mhz.max()>1.1*mhz.min())
    return dict(run=run, mode=obj["cmd"][3],build=build.name, receipt=sha(p/"receipt.json"),
                gpu=counts,peakC=max(temps), telemetrySamples=len(temps),products=len(products),deviceWarning=device_warning,
                hlsl=sha(source) if source.exists() else None,timings=timings)


def selfcheck():
    x = np.zeros((3,4,12))
    x[...,7] = .94
    require(not failures(compare(x,x)[0]),"Ложный отрицательный")
    bad = x.copy()
    bad[...,7] = 1
    bad[...,4:7] = .1
    require({"T","Y","recall"}<=set(failures(compare(bad,x)[0])),"Ложный положительный")
    rejected = 0
    a = np.zeros((1,32),dtype="<u4")
    for helper in (lambda: match(a,a+1),lambda:validate_image(x*np.nan),lambda:validate_image(x*2)):
        try:
            helper()
        except ValueError:
            rejected += 1
    require(rejected==3,"Несовместимые входы не отклонены")
    return "positive=1 negative=4"


def r14_exclusion():
    # Оборванный прогон не передаётся в receipt() и timing(). Только границы и журнал.
    p = RUN/"timed1"
    obj = json.loads((p/"receipt.json").read_text(encoding="utf-8-sig"))
    require(obj["state"]=="INCOMPLETE" and obj["error"]=="temperature or telemetry" and
            obj["build"]=="r14" and obj["input"]==sha(p/"jobs.txt"),"Статус timed1")
    for name,digest in obj["products"].items():
        require(sha(ROOT/"build/r14"/name)==digest,"Другая сборка timed1")
    log = (p/"console.log").read_text(errors="replace")
    idle = re.search(r"\[([\d:.]+)\]\[info\] renderer shutdown: GPU idle", log)
    require(idle and "renderer shutdown complete" not in log,"Неожиданное завершение timed1")
    stamps = [[d["timestamp"], float(d["temperature.gpu"])] for d in read_csv(p/"telemetry.csv")]
    hot = [row for row in stamps if row[1]>=82]
    require(hot and max(t for _,t in stamps)==obj["peakC"]==83.62 and
            hot[0][0].split()[1]>idle[1],"Тепловой предел timed1")
    return dict(run="timed1",state=obj["state"],reason=obj["error"],limitC=82,peakC=obj["peakC"],
                idle=idle[1],samples=hot,hashes={f:sha(p/f) for f in ("receipt.json","telemetry.csv","console.log")})


def r14_captures():
    from PIL import Image
    crops = dict(sparse=(510,380,530,320), side=(1290,180,405,350), moon=(904,220,470,440))
    captures = {}
    for run in ("r12","r13","r14"):
        for line in (RUN/run/"jobs.txt").read_text().splitlines():
            job = line.split()
            name = run+job[0]
            w,h,n = map(int, job[1:4])
            require(int(job[6])==1,"Масштаб trace")
            p = RUN/run/(job[0]+".params")
            with Image.open(ROOT/"media"/(name+".png")) as image:
                require(image.mode=="RGB" and image.size==(w,h),"Размер и формат "+name)
                rgb = hashlib.sha256(image.tobytes()).hexdigest()
                binary = RUN/run/f"{job[0]}-{n-1}.rgb"
                if binary.is_file():
                    require(sha(binary)==rgb,"Несовпадение PNG с RGB "+name)
                captures[name] = dict(w=w,h=h,rgb=rgb,params=sha(p))
                if job[0] in crops:
                    require(sha(p)==sha(RUN/"r14"/p.name),"Не совпали параметры "+name)
                    x,y,cw,ch = crops[job[0]]
                    with Image.open(ROOT/"media"/(name+"-crop.png")) as crop:
                        require(crop.mode=="RGB" and crop.size==(cw,ch) and
                                image.crop((x,y,x+cw,y+ch)).tobytes()==crop.tobytes(),"Фрагмент "+name)
                    captures[name]["xywh"] = list(crops[job[0]])
    require(len(captures)==11,"Неполная серия R12–R14")
    return captures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--held",default="held")
    parser.add_argument("--cut",default="cut")
    parser.add_argument("--extra",nargs="*",default=[])
    parser.add_argument("--save",action="store_true")
    parser.add_argument("--check",action="store_true")
    parser.add_argument("--receipt-only",action="store_true")
    args = parser.parse_args()
    result = dict(selfcheck=selfcheck(), protocol=PROTOCOL, originals=baseline(), tests=[], receipts=[])
    require(hashlib.sha256((ROOT/"INDEPENDENT-QA.md").read_bytes().split(b"\n<!-- RESULTS -->")[0]).hexdigest()==PROTOCOL,
            "Изменён зафиксированный протокол")
    names = list(args.extra)
    if not args.receipt_only:
        for scene in (1,6,14):
            result["tests"].append(quality(args.held,scene,False))
        result["tests"].append(quality(args.cut,14,True))
        names.extend((args.held,args.cut))
    for name in sorted(set(names)):
        require(re.fullmatch(r"[a-zA-Z0-9_-]+",name),"Имя запуска")
        result["receipts"].append(receipt(name))
    for item in result["tests"]:
        print(item["run"],item["scene"],item["referenceConverged"],item["meetingAllAvailable"],
              item["temporal"],item["recovery"])
    print(result["selfcheck"],"receipts",len(result["receipts"]))
    target = ROOT/"independent.json"
    if args.held=="held14":
        require(args.cut=="cut14" and not args.receipt_only and
                set(args.extra)=={"gf14","gm14","r12","r13","r14"},"Неполный комплект R14")
        for r in result["receipts"]:
            expected = r["run"] if r["run"] in ("r12","r13") else "r14"
            require(r["build"]==expected and (expected!="r14" or
                    r["hlsl"]=="8f66f89a36c4a98929f2d1459fd29b20eb61495abf87a8f6a358d3a22f7716ba"),"Подмена ревизии")
            if r["run"] in ("gf14","gm14"):
                require(r["mode"]=="gbv","GBV не включён")
        for case in result["tests"]:
            for role in ROLES:
                p = RUN/case["run"]/f"s{case['scene']}{role}.params"
                require(sha(p)==sha(RUN/case["run"][:-2]/p.name),"Изменился вход "+p.name)
        result["excluded"] = r14_exclusion()
        result["captures"] = r14_captures()
        target = ROOT/"independent14.json"
    if args.check:
        require(json.loads(target.read_text(encoding="utf-8"))==result,"Различие с сохранённым отчётом")
    if args.save:
        with target.open("x",encoding="utf-8",newline="\n") as out:
            json.dump(result,out,ensure_ascii=False,allow_nan=False,indent=2)


if __name__=="__main__":
    main()
