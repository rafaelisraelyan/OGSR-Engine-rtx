'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {loadRun,loadFrame,invariant} = require('./Verify.cjs');
const luma = (r,g,b) => 0.2126*r+0.7152*g+0.0722*b;
const scenes = ['clear_a','partly_a','partly_b','stratocumulus','overcast','horizon','zenith','sunset'];
const phaseFrames = [1,4,8,16,32];

function quantile(list,p) {
    invariant(list.length>0,'Пустое распределение');
    const sorted = list.slice().sort((a,b)=>a-b);
    const index=(sorted.length-1)*p;
    const before=Math.floor(index);
    return sorted[before]+(index-before)*(sorted[Math.ceil(index)]-sorted[before]);
}

function errors(list) {
    if (!list.length) return null;
    let sum=0, abs=0, squares=0, max=0;
    const magnitudes = [];
    for (const value of list) {
        invariant(Number.isFinite(value),'Нечисловая ошибка');
        const magnitude=Math.abs(value);
        magnitudes.push(magnitude);
        sum+=value; abs+=magnitude; squares+=value*value; max=Math.max(max,magnitude);
    }
    return {samples:list.length,bias:sum/list.length,mae:abs/list.length,
        rmse:Math.sqrt(squares/list.length),p95:quantile(magnitudes,.95),max};
}

function extract(run, scene, step, kind='normal') {
    const name='earth_ground_'+scene+'_d'+step;
    const index=run.progress.findIndex(row=>row.name===name);
    invariant(index>=0,'Отсутствует кадр '+name+' в '+run.manifest.label);
    const row=run.progress[index], shared=run.shared[index];
    const width=Number(shared.width), height=Number(shared.height), count=width*height;
    const native = ['fix','hybrid'].includes(run.manifest.arm) || row.generation==='0';
    const load = (suffix,words) => loadFrame(run,row,suffix,words,count);
    const image = {width,height,count,row,native,
        L:new Float64Array(3*count), T:new Float64Array(3*count), cloud:new Float64Array(count),
        ground:new Uint8Array(count), Y:new Float64Array(count), color:new Float64Array(3*count),
        raw:null,resolved:null};
    const raw = image.raw = load(native?'.native-view.f32':'.raw-medium.f32',16).data;
    const resolved = image.resolved = native || kind==='raw' ? null : load('.resolved.f32',20).data;
    const nativeColor = native && run.manifest.view==='panorama' ? load('.native-color.f32',16).data : null;
    for (let pixel=0;pixel<count;++pixel) {
        const start=pixel*16, end=pixel*20, colorAt=pixel*3;
        image.ground[pixel]=raw[start+7];
        image.cloud[pixel]=native ? Math.exp(-raw[start+11]) : resolved ? resolved[end+3] : Math.exp(-raw[start+3]);
        for (let channel=0;channel<3;++channel) {
            const L=native ? raw[start+channel]+raw[start+8+channel] :
                resolved ? resolved[end+channel] : raw[start+channel];
            const T=resolved ? resolved[end+channel+4] : raw[start+channel+4];
            image.L[colorAt+channel]=L;
            image.T[colorAt+channel]=T;
            image.color[colorAt+channel]=nativeColor ? nativeColor[start+channel] :
                native ? L : resolved ? resolved[end+8+channel] : L+T*raw[start+12+channel];
        }
        image.Y[pixel]=luma(...image.L.subarray(colorAt,colorAt+3));
    }
    return image;
}

function gradient(values,pixel,width,height) {
    const x=pixel%width, y=Math.floor(pixel/width);
    if (x===0 || y===0 || x===width-1 || y===height-1) return 0;
    return Math.hypot((values[pixel+1]-values[pixel-1])*0.5,
        (values[pixel+width]-values[pixel-width])*0.5);
}

function measure(image,ref) {
    invariant(image.width===ref.width && image.height===ref.height,'Сравнение разных лучей');
    const {width,height,count}=ref;
    const signal = {T:[], L:[], Y:[], cloud:[], activeT:[], activeL:[], edgeT:[], ripple:[]};
    let sky=0, thin=0, thinKept=0, covered=0, referenceCoverage=0, contrast=0, referenceContrast=0;
    for (let pixel=0;pixel<count;++pixel) {
        invariant(image.ground[pixel]===ref.ground[pixel],'Различается пересечение геометрии');
        const offset=3*pixel;
        const active=ref.cloud[pixel]<.99;
        const edge=gradient(ref.cloud,pixel,width,height);
        for (let channel=0;channel<3;++channel) {
            const errT=image.T[offset+channel]-ref.T[offset+channel];
            signal.T.push(errT);
            if (active) signal.activeT.push(errT);
            if (!ref.ground[pixel]) {
                const errL=image.L[offset+channel]-ref.L[offset+channel];
                signal.L.push(errL);
                if (active) signal.activeL.push(errL);
            }
        }
        if (ref.ground[pixel]) continue;
        ++sky;
        signal.Y.push(image.Y[pixel]-ref.Y[pixel]);
        const err=image.cloud[pixel]-ref.cloud[pixel];
        signal.cloud.push(err);
        if (ref.cloud[pixel]<.95) ++referenceCoverage;
        if (image.cloud[pixel]<.95) ++covered;
        if (ref.cloud[pixel]>=.90 && ref.cloud[pixel]<.98) {
            ++thin;
            if (image.cloud[pixel]<.98 && image.cloud[pixel]>=.88) ++thinKept;
        }
        if (edge>.015 && ref.cloud[pixel]<.995) {
            signal.edgeT.push(err);
            referenceContrast+=edge;
            contrast+=gradient(image.cloud,pixel,width,height);
        }
        const x=pixel%width,y=Math.floor(pixel/width);
        if (x>0 && y>0 && x<width-1 && y<height-1 &&
            !ref.ground[pixel-1] && !ref.ground[pixel+1] && !ref.ground[pixel-width] && !ref.ground[pixel+width]) {
            const T = image.cloud;
            signal.ripple.push(4*T[pixel]-T[pixel-1]-T[pixel+1]-T[pixel-width]-T[pixel+width]);
        }
    }
    return {signals:Object.fromEntries(Object.entries(signal).map(([name,list])=>[name,errors(list)])),
        edgeContrastRatio:referenceContrast ? contrast/referenceContrast : null,
        thinRecall:thin ? thinKept/thin : null, thinPixels:thin,
        coverage:sky ? covered/sky : null, referenceCoverage:sky ? referenceCoverage/sky : null};
}

function timeStats(run) {
    const timing = run.progress.filter(row=>Number(row.step)>8);
    const sample = timing.length ? timing : run.progress;
    const ticks = (row,from,to) => Number(BigInt(row[to])-BigInt(row[from]))*1000/Number(row.frequency);
    const groups = {total:['total_start','total_end'],temporal:['temporal_start','temporal_end'],
        spatial:['spatial_start','spatial_end'],resolved:['resolved_start','resolved_end']};
    const result = Object.fromEntries(Object.entries(groups).map(([name,[from,to]])=>{
        const values=sample.map(row=>ticks(row,from,to));
        return [name,{count:values.length,p50:quantile(values,.5),p95:quantile(values,.95)}];
    }));
    const viewByName = new Map(run.shared.map(row=>[row.name,row]));
    const view = sample.map(row=>ticks(viewByName.get(row.name),'view_start','view_end'));
    result.view={count:view.length,p50:quantile(view,.5),p95:quantile(view,.95)};
    return result;
}

function pairedVariance(first,second) {
    const vector = first.cloud.map((value,pixel)=>(value-second.cloud[pixel])/Math.SQRT2);
    const estimate = errors(vector);
    return {pairedCloudStandardDeviation:estimate.rmse,p95:estimate.p95};
}

function compare(runs) {
    const references=runs.filter(run=>/^q\d+$/.test(run.manifest.arm)).sort((a,b)=>
        Number(b.manifest.arm.slice(1))-Number(a.manifest.arm.slice(1)));
    const [base,lower]=references.filter(run=>run.manifest.scene==='all');
    invariant(base && lower,'Нужны два уровня контрольной сетки');
    const report={primaryReference:[lower.manifest.arm,base.manifest.arm],scenes:{},timing:{},pairedSeeds:{}};
    const availableScenes = base.manifest.scene==='all' ? scenes : [base.manifest.scene];
    for (const scene of availableScenes) {
        const referenceChain=references.filter(run=>['all',scene].includes(run.manifest.scene));
        const [highest,check]=referenceChain;
        const ref=extract(highest,scene,1);
        const convergence = measure(extract(check,scene,1),ref);
        const scale = quantile([...ref.Y].filter(Number.isFinite),.95);
        const pass = convergence.signals.T.p95<=.005 &&
            (convergence.signals.Y?.p95 ?? Infinity)<=Math.max(scale*.01,1e-6);
        const perScene=report.scenes[scene]={reference:{convergence,pass,levels:[check.manifest.arm,highest.manifest.arm],
            LThreshold:Math.max(scale*.01,1e-6)},modes:{}};
        for (const run of runs) {
            if (references.includes(run) || run.manifest.kind!=='capture' ||
                (run.manifest.scene!=='all' && run.manifest.scene!==scene) || run.manifest.extent!==base.manifest.extent) continue;
            const numFrames = run.manifest.count;
            const result = perScene.modes[run.manifest.label]={};
            for (const step of phaseFrames.filter(step=>step<=numFrames)) {
                const image=extract(run,scene,step);
                result[step]=measure(image,ref);
                if (!image.native) result[step].raw=measure(extract(run,scene,step,'raw'),ref);
            }
        }
    }
    for (const run of runs) if (run.manifest.kind==='timing') report.timing[run.manifest.label]=timeStats(run);
    for (const arm of ['s1d1','s2d1']) {
        const one=runs.find(run=>run.manifest.arm===arm && run.manifest.count>=32 && run.manifest.extent===base.manifest.extent);
        const two=runs.find(run=>run.manifest.arm===arm && run.manifest.count>=32 &&
            run.manifest.extent===base.manifest.extent && run.manifest.flags.OGSR_DENOISE_SEED!==one?.manifest.flags.OGSR_DENOISE_SEED);
        if (!one || !two) continue;
        const scene=two.manifest.scene;
        report.pairedSeeds[arm]=Object.fromEntries(phaseFrames.map(step=>
            [step,pairedVariance(extract(one,scene,step),extract(two,scene,step))]));
    }
    for (const partial of Object.values(report.scenes))
        invariant(Object.keys(partial.modes).length>1,'Нет сравнимых режимов');
    return report;
}

if (require.main===module) {
    const [destination,...locations]=process.argv.slice(2);
    invariant(destination && locations.length>=4,'node Compare.cjs OUTPUT.json RUNS...');
    const runs=locations.map(file=>loadRun(path.resolve(file),process.env.OGSR_COMPARE_PARTIAL==='1'));
    const report=compare(runs);
    fs.writeFileSync(destination,JSON.stringify(report,null,2)+'\n',{flag:'wx'});
}

module.exports={extract,measure,timeStats,pairedVariance};
