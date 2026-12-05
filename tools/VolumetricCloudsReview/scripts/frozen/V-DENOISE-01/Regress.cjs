'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {invariant,loadRun,loadFrame,verify} = require('./Verify.cjs');

function slab(sigma,source,length) {
    const T=Math.exp(-sigma*length);
    return {L:sigma===0 ? source*length : source*(-Math.expm1(-sigma*length))/sigma,T};
}

function analytical() {
    const tolerance=2e-14;
    const join=(a,b)=>({L:a.L+a.T*b.L,T:a.T*b.T});
    const empty=slab(0,0,17);
    invariant(empty.L===0 && empty.T===1,'Пустая среда');
    const whole=slab(.29,.22,3.49);
    const split=join(slab(.29,.22,2.33),slab(.29,.22,1.16));
    invariant(Math.abs(whole.L-split.L)<tolerance && Math.abs(whole.T-split.T)<tolerance,'Однородный слой');
    const upper=slab(.13,.05,.91);
    const two=join(whole,upper);
    invariant(Math.abs(two.T-Math.exp(-.29*3.49-.13*.91))<tolerance,'Пропускание двух слоёв');
    invariant(Math.abs(two.L-(.22*(1-whole.T)/.29+whole.T*.05*(1-upper.T)/.13))<tolerance,
        'Радиация двух слоёв');
    return {empty,whole,split,two,reference:'FP64 analytic, test of composition and quadrature weights'};
}

function compareStationary(aPath,bPath) {
    const a=loadRun(aPath), b=loadRun(bPath);
    let pixels=0, rainBytes=0, repeatPixels=0, tauMax=0, transMax=0, luminanceMax=0, colorMax=0;
    const maxError = (left,right)=>Math.abs(left-right);
    for (const row of a.progress) {
        const shared=a.shared.find(item=>item.name===row.name);
        const count=Number(shared.width)*Number(shared.height);
        const prefix=row.name.replace(/_d1$/,'');
        const raw=loadFrame(a,row,'.native-view.f32',16,count).data;
        const first=b.progress.find(item=>item.name===prefix+'_d1');
        const last=b.progress.find(item=>item.name===prefix+'_d4');
        invariant(first && last,'Не найдены парные кадры');
        if (prefix.endsWith('_rainsf_static')) {
            const expected=Buffer.from(raw.buffer,raw.byteOffset,raw.byteLength);
            for (const frame of [first,last]) {
                const source=fs.readFileSync(path.join(b.frames,frame.name+'.native-view.f32'));
                invariant(expected.equals(source),'Изменился Original RainSF');
                rainBytes+=source.length;
            }
            continue;
        }
        const estimate=loadFrame(b,first,'.raw-medium.f32',16,count).data;
        const final=loadFrame(b,first,'.resolved.f32',20,count).data;
        const exactAgain=fs.readFileSync(path.join(b.frames,last.name+'.raw-medium.f32')).equals(
            fs.readFileSync(path.join(b.frames,first.name+'.raw-medium.f32')));
        invariant(exactAgain,'Сырые midpoint-кадры различаются');
        repeatPixels+=count;
        for (let i=0;i<count;++i) {
            const x=i*16,y=i*20;
            tauMax=Math.max(tauMax,maxError(raw[x+11],estimate[x+3]));
            invariant(raw[x+7]===estimate[x+7],'Изменилась граница поверхности');
            for (let channel=0;channel<3;++channel) {
                const t=raw[x+4+channel], next=estimate[x+4+channel];
                const original=raw[x+channel]+raw[x+8+channel];
                transMax=Math.max(transMax,maxError(t,next));
                colorMax=Math.max(colorMax,maxError(original,final[y+8+channel]));
                if (!raw[x+7]) luminanceMax=Math.max(luminanceMax,maxError(original,estimate[x+channel]));
            }
        }
        pixels+=count;
    }
    return {pixels,rainBytes,repeatPixels,tauMax,transMax,luminanceMax,colorMax};
}

function phaseEvidence(run) {
    const {progress,shared}=run;
    invariant(progress.length>=4,'Требуются последовательные аппаратные кадры');
    const size=Number(shared[0].width)*Number(shared[0].height);
    const first=loadFrame(run,progress[0],'.raw-medium.f32',16,size).data;
    let differentLow=0, highMax=0;
    const lowSequences=[];
    for (const row of progress) {
        const raw=loadFrame(run,row,'.raw-medium.f32',16,size).data;
        const low=new Float64Array(size);
        for (let i=0;i<size;++i) {
            low[i]=Math.exp(-raw[i*16+10]);
            if (raw[i*16+10]!==first[i*16+10]) ++differentLow;
            highMax=Math.max(highMax,Math.abs(raw[i*16+11]-first[i*16+11]));
        }
        lowSequences.push(low);
    }
    invariant(differentLow>0,'Фаза не изменяет low sampling');
    invariant(highMax===0,'Фаза изменила high quadrature');
    return {pixels:size,phases:progress.length,differentLow,highMax};
}

function negatives(run, output) {
    const names = ['mean-tau','stale-generation','metadata','missing-readback'];
    const statuses = {};
    const dimensions=run.shared.at(-1);
    const size=Number(dimensions.width)*Number(dimensions.height);
    const frame = run.progress.at(-1);
    for (const name of names) {
        const folder=path.join(output,name);
        fs.mkdirSync(folder);
        const target=path.join(folder,'frames');
        fs.mkdirSync(target);
        for (const file of ['command.json','exit.json','debug.log'])
            fs.copyFileSync(path.join(run.run,file),path.join(folder,file));
        for (const file of fs.readdirSync(run.frames).filter(file=>/\.csv$|\.(raw-medium|resolved)\.f32$/.test(file))) {
            if (name==='missing-readback' && file===frame.name+'.raw-medium.f32') continue;
            fs.copyFileSync(path.join(run.frames,file),path.join(target,file));
        }
        const binary=path.join(target,frame.name+'.resolved.f32');
        const data=fs.readFileSync(binary);
        if (name==='stale-generation') data.writeUInt32LE(0,17*4);
        if (name==='metadata') data.writeUInt32LE(4294967295,16*4);
        if (name==='mean-tau') {
            const accum=new Float64Array(size);
            for (const row of run.progress) {
                const raw=loadFrame(run,row,'.raw-medium.f32',16,size).data;
                for (let i=0;i<size;++i) accum[i]+=raw[i*16+3];
            }
            for (let i=0;i<size;++i) data.writeFloatLE(Math.exp(-accum[i]/run.progress.length),(i*20+3)*4);
        }
        fs.writeFileSync(binary,data);
        try { verify(folder); }
        catch (error) { statuses[name]=error.message; }
        invariant(Object.hasOwn(statuses,name),'Verifier пропустил '+name);
    }
    return statuses;
}

if (require.main===module) {
    const [output,audit,fix,midpoint]=process.argv.slice(2).map(x=>path.resolve(x));
    fs.mkdirSync(output,{recursive:true});
    const audited=loadRun(audit);
    const result={analytical:analytical(),phase:phaseEvidence(audited),
        negatives:negatives(audited,output),parity:compareStationary(fix,midpoint)};
    fs.writeFileSync(path.join(output,'regression.json'),JSON.stringify(result,null,2)+'\n',{flag:'wx'});
    console.log(JSON.stringify(result));
}
