"""Строгий пересчёт по readback FIX-03. Измеряемый результат не равен допуску."""
from verify import BASE, RUN, QA, Y, np, req, decode, params, pct, csvrows, sha, loadrun
import argparse, json, math


def inputs(a,b,allowed=()):
    req(a.shape==b.shape,"Размер матрицы параметров")
    changed = np.flatnonzero(np.any(a!=b,axis=0)).tolist()
    req(set(changed)<=set(allowed),"Несопоставимые DWORD "+str(changed))
    return changed


def metric(x,ref,prev=None,err_prev=None):
    diff = x[:,:,:3]-ref[:,:,:3]
    y = diff@Y
    t,T = x[:,:,3],ref[:,:,3]
    req(np.isfinite(y).all() and np.isfinite(t).all() and np.isfinite(T).all(),"Нет конечного результата")
    req(np.min(t)>=0 and np.max(t)<=1 and np.min(T)>=0 and np.max(T)<=1,"T вне диапазона")
    dt = abs(t-T)
    a = 1-T
    active = a>.01
    thin = (a>=.01)&(a<=.10)
    dx = abs(T[:,1:]-T[:,:-1])>.05
    dz = abs(T[1:,:]-T[:-1,:])>.05
    edge = np.zeros_like(active)
    edge[:,1:] |= dx
    edge[:,:-1] |= dx
    edge[1:] |= dz
    edge[:-1] |= dz
    tau = abs(np.log(np.maximum(1e-12,T))-np.log(np.maximum(1e-12,t)))
    row = dict(T95=pct(dt),Y95=pct(abs(y)),Tmae=float(dt.mean()),Ymae=float(abs(y).mean()),
               Tmax=float(dt.max()),Ymax=float(abs(y).max()),tau95=pct(tau[T>.1]),
               activeT=pct(dt[active]),activeY=pct(abs(y)[active]),edgeT=pct(dt[edge]),
               coverage=float(np.mean(t<.99)),refCoverage=float(active.mean()),
               thinN=int(thin.sum()),edgeN=int(edge.sum()),activeN=int(active.sum()),
               recall=float(np.mean(1-t[thin]>.005)) if thin.any() else None)
    if prev is not None:
        mask = (prev[:,:,3]<.9)&(T>.995)
        row.update(ghostN=int(mask.sum()),ghostA=pct(np.maximum(T-t,0)[mask]),
                   ghostY=pct(abs(y)[mask]),flicker=pct(abs(y-err_prev)))
    limits = dict(T95=.02,Y95=.015,tau95=.1,activeT=.04,activeY=.03,edgeT=.05,
                  ghostA=.01,ghostY=.015,flicker=.02)
    row["over"] = [k for k,lim in limits.items() if row.get(k) is not None and row[k]>lim]
    if row["recall"] is not None and row["recall"]<.95:
        row["over"].append("recall")
    return row,y


def sequence(first,second,allowed=(),dense=False):
    a,b = params(*first),params(*second)
    changed = inputs(a,b,allowed)
    if dense:
        req((a[:,5]*2==b[:,5]).all() and (a[:,7]&17==16).all(),"Нарушена пара эталонов")
    prev,err,rows,events = None,None,[],[]
    for i in range(len(a)):
        v,r = decode(*first,i)[1],decode(*second,i)[1]
        q,err = metric(v,r,prev,err)
        q["meanSamples"] = v[:,:,4:7].mean(axis=(0,1)).tolist()
        samples=v[:,:,4:7].sum(axis=-1)
        q["samples95Max"] = [pct(samples),float(samples.max())]
        q["blockMean"] = v[:,:,7].mean()
        rows.append(q)
        if prev is not None:
            dry = r[:,:,3]>.995
            lost = (prev[:,:,3]<.9)&dry
            if lost.any():
                events.append([i,lost,None])
            for e in events:
                if e[2] is not None:
                    continue
                e[1] &= dry
                mask = e[1]
                if not mask.any():
                    e[2] = "нет прежних сухих пикселей"
                elif (pct(np.maximum(r[:,:,3]-v[:,:,3],0)[mask])<=.01 and pct(abs(err[mask]))<=.015):
                    e[2] = i-e[0]
        prev = r
    return dict(first=list(first),second=list(second),changed=changed,frames=rows,
                converged=sum(max(f["T95"],f["Y95"])<=.005 for f in rows) if dense else None,
                withinAvailable=sum(not f["over"] for f in rows),
                meanFlicker=float(np.mean([f["flicker"] for f in rows[1:]])) if len(rows)>1 else None,
                recovery=[dict(start=i,delay=n) for i,_,n in events])


def selftest():
    v = np.zeros((2,6,8))
    v[:,:,3] = .94
    good,y = metric(v,v)
    req(not good["over"] and good["recall"]==1,"Совпадающие")
    broken = v.copy()
    broken[:,:,:3] = .2
    broken[:,:,3] = 1
    bad,_ = metric(broken,v,v,y)
    req({"T95","Y95","recall","flicker"}<=set(bad["over"]),"Нет чувствительности к исчезновению")
    caught = 0
    for test in (lambda:inputs(v[0],broken[0]),lambda:metric(v*np.nan,v),lambda:metric(v*2,v)):
        try:
            test()
        except ValueError:
            caught += 1
    req(caught==3,"Не отклонены плохие входы")
    return "positive=1 negative=4"


def serialize(data,path,save):
    if save:
        with path.open("x",encoding="utf-8",newline="\n") as f:
            json.dump(data,f,ensure_ascii=False,allow_nan=False,indent=2)
    req(data==json.loads(path.read_text(encoding="utf-8")),"Расхождение "+str(path))
    print("OK",sha(path))
