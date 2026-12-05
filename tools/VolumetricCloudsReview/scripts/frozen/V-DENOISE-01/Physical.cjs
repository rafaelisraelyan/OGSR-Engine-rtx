'use strict';

const fs=require('node:fs');
const path=require('node:path');
const {loadRun,loadFrame,invariant,verify}=require('./Verify.cjs');
const tolerance=2e-6;

function length(y,dy,lower,upper,cap) {
    if (Math.abs(dy)<1e-12) return y>lower && y<upper ? cap : 0;
    const a=(lower-y)/dy, b=(upper-y)/dy;
    return Math.max(0,Math.min(Math.max(a,b),cap)-Math.max(Math.min(a,b),0));
}
function mediumTau(y,dy,cap,lowCap=cap) {
    return .00033*length(y,dy,6400,7450,cap)+.00061*length(y,dy,390,2610,lowCap);
}

function physical(run) {
    const row=run.progress[0], dims=run.shared[0];
    const count=Number(dims.width)*Number(dims.height);
    const raw=loadFrame(run,row,'.raw-medium.f32',16,count).data;
    let max=0, exceedances=0, appliedError=0, applied=0, blockedDirect=0, samples=0;
    if (run.manifest.scene.startsWith('cap_')) {
        const rays=loadFrame(run,row,'.rays.f32',3,count).data;
        for (let pixel=0;pixel<count;++pixel) {
            const at=3*pixel;
            const dy=rays[at+1]/Math.hypot(rays[at],rays[at+1],rays[at+2]);
            const expected=Math.exp(-mediumTau(Number(dims.observer_height)*1000,dy,48000,14000));
            const error=Math.abs(Math.exp(-raw[pixel*16+3])-expected);
            max=Math.max(max,error);
            if (error>tolerance) ++exceedances;
            ++samples;
        }
    } else {
        const file=path.join(run.frames,row.name+'.ground-probe.f32');
        const bytes=fs.readFileSync(file);
        invariant(bytes.length>0 && bytes.length%64===0,'Неполный ground probe');
        const probe=new Float32Array(bytes.buffer,bytes.byteOffset,bytes.length/4);
        for (let index=0;index<probe.length;index+=16) {
            const [x,y,z]=probe.subarray(index+12,index+15);
            const norm=Math.hypot(x,y,z);
            invariant(norm>.99,'Невалидный фактический луч ground probe');
            const expected=Math.exp(-mediumTau(probe[index+9],y/norm,24000));
            const error=Math.abs(probe[index+1]-expected);
            max=Math.max(max,error);
            if (error>tolerance) ++exceedances;
            ++samples;
        }
        const signal=loadFrame(run,row,'.ground-applied.f32',9,count).data;
        for (let pixel=0;pixel<count;++pixel) {
            if (!raw[pixel*16+7]) continue;
            const at=pixel*9,T=signal[at+6],mu=signal[at+8];
            if (T<1) ++applied;
            if (mu<=0 && T<1) ++blockedDirect;
            for (let channel=0;channel<3;++channel)
                appliedError=Math.max(appliedError,Math.abs(signal[at+channel]*T-signal[at+channel+3]));
        }
    }
    const pass=exceedances===0 && appliedError<=tolerance && blockedDirect===0;
    return {name:run.manifest.scene,max,exceedances,samples,appliedError,applied,blockedDirect,pass};
}

if (require.main===module) {
    const [output,...dirs]=process.argv.slice(2);
    invariant(output && dirs.length>0,'node Physical.cjs FILE RUNS...');
    const cases=dirs.map(dir=>{
        verify(dir);
        return physical(loadRun(dir));
    });
    fs.writeFileSync(output,JSON.stringify({tolerance,cases},null,2)+'\n',{flag:'wx'});
    if (cases.some(item=>!item.pass)) process.exitCode=1;
}
