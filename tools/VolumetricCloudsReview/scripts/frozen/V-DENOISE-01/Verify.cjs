'use strict';

const fs = require('node:fs');
const path = require('node:path');
const invariant = (condition,message) => { if (!condition) throw new Error(message); };
const readJson = file => JSON.parse(fs.readFileSync(file,'utf8'));
const asFloat = buffer => new Float32Array(buffer.buffer,buffer.byteOffset,buffer.length/4);
const asUint = buffer => new Uint32Array(buffer.buffer,buffer.byteOffset,buffer.length/4);

function csv(file) {
    const [header,...records] = fs.readFileSync(file,'utf8').trim().split(/\r?\n/);
    const keys = header.split(',');
    invariant(records.length > 0,'Пустой CSV '+file);
    return records.map(line => {
        const fields = line.split(',');
        invariant(fields.length === keys.length,'Повреждённая строка CSV '+file);
        return Object.fromEntries(keys.map((key,index)=>[key,fields[index]]));
    });
}

function loadRun(run, allowFailed = false) {
    const manifest = readJson(path.join(run,'command.json'));
    const exit = readJson(path.join(run,'exit.json'));
    invariant(allowFailed || exit.code === 0,'Нет успешного завершения '+run);
    const frames = path.join(run,'frames');
    const progress = csv(path.join(frames,'denoise.csv'));
    const shared = csv(path.join(frames,'earth_ground.shared.csv'));
    invariant(progress.length === shared.length,'CSV имеют разное число строк');
    return {run,manifest,progress,shared,frames};
}

function loadFrame(run, row, suffix, words, count) {
    const file = path.join(run.frames,row.name+suffix);
    const binary = fs.readFileSync(file);
    invariant(binary.length === 4*words*count,'Недопустимый размер '+file);
    return {data:asFloat(binary),flags:asUint(binary)};
}

function close(a,b,tolerance = 4e-7) {
    return Math.abs(a-b) <= tolerance + Math.abs(b)*8e-7;
}

function checkT(value, label, pixel) {
    invariant(Number.isFinite(value) && value>=0 && value<=1,label+' T за пределами [0,1] @'+pixel);
}

function checkL(value, label, pixel) {
    invariant(Number.isFinite(value) && value>=0,label+' L за пределами допустимого @'+pixel);
}

function verify(directory) {
    const run = loadRun(directory);
    const native = ['fix','hybrid'].includes(run.manifest.arm);
    const timing = run.manifest.kind === 'timing';
    const debug = fs.readFileSync(path.join(directory,'debug.log'),'utf8');
    invariant(/selected device: .*hardware/.test(debug),'Аппаратный адаптер не подтверждён');
    invariant(!/\[d3d12 ERROR\]|debug message totals: [1-9]/.test(debug),'D3D12 Debug Layer нашёл ошибку');
    if (run.manifest.kind.startsWith('gbv'))
        invariant(/GBV full shader patch mode/.test(debug) && /GBV readback mapped/.test(debug),'Неполный GBV');
    let pixels = 0, readbacks = 0, resets = 0, temporalChecks = 0;
    let maximumOracleError = 0, maximumLayerTauError = 0;
    let previousFence = 0n;
    let prior;
    for (let index=0; index<run.progress.length; ++index) {
        const row = run.progress[index], shared = run.shared[index];
        const nativeFrame = native || (/^earth_ground_rainsf_static_d\d+$/.test(row.name) && row.generation==='0');
        invariant(row.name===shared.name && Number(row.step)>0,'Не совпала идентичность кадра');
        const count = Number(shared.width)*Number(shared.height);
        invariant(Number.isSafeInteger(count) && count>0,'Некорректный размер кадра');
        const readback = row.readback === '1';
        const expect = !timing && (run.manifest.kind.endsWith('reset') || count<=576 ||
            [1,4,8,16,32,run.manifest.count].includes(Number(row.step)));
        invariant(readback===expect,'Отсутствует обязательный readback '+row.name);
        const fence = BigInt(row.fence);
        invariant(fence>previousFence,'Не подтверждён новый fence '+row.name);
        previousFence=fence;
        invariant(BigInt(row.total_end)>BigInt(row.total_start) && BigInt(row.frequency)>0n,'Отсутствуют GPU ticks');
        if (!nativeFrame)
            invariant(BigInt(row.temporal_end)>BigInt(row.temporal_start) &&
                BigInt(row.resolved_end)>BigInt(row.resolved_start),'Отсутствует выполнение resolve');
        if (!readback) { prior=undefined; continue; }
        ++readbacks;
        if (run.manifest.kind==='preview') {
            const preview=loadFrame(run,row,'.preview.rgb.f32',3,count).data;
            for (const value of preview) checkL(value,row.name,0);
            pixels+=count;
            continue;
        }
        if (nativeFrame) {
            const raw = loadFrame(run,row,'.native-view.f32',16,count).data;
            const color = loadFrame(run,row,'.native-color.f32',16,count).data;
            for (let pixel=0; pixel<count; ++pixel) {
                const at=pixel*16;
                for (let channel=0;channel<3;++channel) {
                    checkT(raw[at+4+channel],row.name,pixel);
                    checkL(raw[at+channel]+raw[at+8+channel],row.name,pixel);
                    checkL(color[at+channel],row.name,pixel);
                }
            }
            pixels += count;
            continue;
        }
        const raw = loadFrame(run,row,'.raw-medium.f32',16,count).data;
        const {data:resolved,flags} = loadFrame(run,row,'.resolved.f32',20,count);
        const generation = Number(row.generation), mode = Number(row.mode), fault = Number(row.fault);
        const rejectHistory = fault===1 || fault===2;
        const reset = row.reset==='1';
        invariant(generation>0 && (reset ? Number(row.sequence)===0 : Number(row.sequence)>0),'Ошибка epoch/sequence '+row.name);
        if (reset || fault || mode<2) ++resets;
        const canAccumulate = !reset && !rejectHistory && mode>=2 && prior &&
            prior.count===count && prior.generation===generation && prior.sequence+1===Number(row.sequence);
        const oracle = new Float64Array(count*8);
        const ages = new Uint32Array(count);
        for (let pixel=0; pixel<count; ++pixel) {
            const a=pixel*16, b=pixel*20, c=pixel*8;
            invariant(flags[b+17]===generation,'Ошибочный GPU generation @'+pixel);
            if (fault===3 && pixel===Math.floor(count/2)) {
                invariant(Number.isNaN(raw[a]) && flags[b+16]===0 && flags[b+18]===0 && flags[b+19]===1,
                    'NaN должен инвалидировать историю');
                continue;
            }
            invariant(flags[b+18]===1 && flags[b+16]>0 && flags[b+19]<=1,'Невалидная история @'+pixel);
            if (reset || rejectHistory || mode<2)
                invariant(flags[b+16]===1 && flags[b+19]===1,'Предыдущая история пережила reset @'+pixel);
            const age = ages[pixel] = canAccumulate && prior.ages[pixel] ? prior.ages[pixel]+1 : 1;
            const alpha = 1 / (mode===2 ? age : Math.min(age,8));
            if (canAccumulate) invariant(flags[b+16]===age,'CPU/GPU возраст истории разошёлся @'+pixel);
            for (let channel=0;channel<3;++channel) {
                checkL(raw[a+channel],row.name,pixel);
                checkT(raw[a+4+channel],row.name,pixel);
                checkL(resolved[b+channel],row.name,pixel);
                checkT(resolved[b+4+channel],row.name,pixel);
                checkL(resolved[b+8+channel],row.name,pixel);
                if (run.manifest.view==='perspective') {
                    const result = resolved[b+channel]+resolved[b+4+channel]*raw[a+12+channel];
                    invariant(close(resolved[b+8+channel],result),'Неверная композиция среды @'+pixel);
                }
            }
            invariant(raw[a+3]>=0 && Number.isFinite(raw[a+3]) && raw[a+7]===resolved[b+7] &&
                resolved[b+12]>=0 && resolved[b+13]>=0,'Неверный tau или guides @'+pixel);
            checkT(resolved[b+3],row.name,pixel);
            maximumLayerTauError=Math.max(maximumLayerTauError,Math.abs(raw[a+3]-raw[a+10]-raw[a+11]));
            for (let channel=0; channel<7; ++channel) {
                const current = channel===3 ? Math.exp(-raw[a+3]) : raw[a+channel];
                const expected = age>1 ? prior.oracle[c+channel]+alpha*(current-prior.oracle[c+channel]) : current;
                oracle[c+channel]=expected;
                if ([0,2,3].includes(mode) && (reset || canAccumulate || rejectHistory || mode===0)) {
                    maximumOracleError=Math.max(maximumOracleError,Math.abs(resolved[b+channel]-expected));
                    invariant(close(resolved[b+channel],expected),'CPU/GPU среднее L/T разошлось @'+pixel);
                    ++temporalChecks;
                }
            }
        }
        prior={generation,count,sequence:Number(row.sequence),ages,oracle};
        pixels += count;
    }
    invariant(timing || readbacks>0,'Нет сохранённых readback');
    return {label:run.manifest.label,frames:run.progress.length,pixels,readbacks,resets,temporalChecks,
        maximumOracleError,maximumLayerTauError};
}

if (require.main === module) {
    const args = process.argv.slice(2);
    invariant(args.length>0,'node Verify.cjs runs/<label> ...');
    for (const arg of args) {
        try { console.log(JSON.stringify(verify(path.resolve(arg)))); }
        catch (error) { console.error(arg+': '+error.message); process.exitCode=1; }
    }
}

module.exports = {csv,loadRun,loadFrame,invariant,verify};
