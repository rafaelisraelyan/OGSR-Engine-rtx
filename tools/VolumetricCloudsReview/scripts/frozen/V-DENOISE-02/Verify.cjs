'use strict';

const fs = require('node:fs');
const path = require('node:path');
const old = path.resolve(__dirname, '../V-DENOISE-01');
const {loadRun, loadFrame, invariant} = require(path.join(old, 'Verify.cjs'));
const {extract, measure, timeStats} = require(path.join(old, 'Compare.cjs'));
const components = [0.2126, 0.7152, 0.0722];
const uvTolerance = 3e-5;
const dot = (a, b) => a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
const cross = (a, b) => [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]];
const scale = (a, s) => a.slice(0, 3).map(x => x*s);
const normal = a => scale(a, 1/Math.hypot(...a.slice(0, 3)));
const runPath = label => path.join(__dirname, 'runs', label);
const open = label => loadRun(runPath(label));
const isDynamic = run => Number(run.manifest.flags.OGSR_DENOISE_REPROJECT) > 0;
const quantile = (samples, p) => {
    if (!samples.length) return null;
    const sorted = samples.slice().sort((a, b) => a - b);
    const index = (sorted.length - 1) * p;
    const lower = Math.floor(index);
    return sorted[lower] + (sorted[Math.ceil(index)] - sorted[lower]) * (index - lower);
};

function projection(relative, basis, panorama, height) {
    if (!relative.every(Number.isFinite) || Math.hypot(...relative) <= 1e-6) return null;
    if (panorama) {
        const horizontal = Math.hypot(relative[0], relative[2]);
        const azimuth = Math.atan2(relative[2], relative[0]);
        const elevation = Math.atan2(relative[1], horizontal);
        const x = azimuth / (2 * Math.PI) + .5;
        return {uv: [x - Math.floor(x), (Math.PI/2 - elevation) / (.75*Math.PI)],
            pole: horizontal <= Math.hypot(...relative) * (.25 / height)};
    }
    const [r, u, f] = basis;
    const right = scale(r, r[3]);
    const up = scale(u, u[3]);
    const depth = dot(relative, cross(right, up));
    const determinant = dot(f, cross(right, up));
    if (Math.abs(determinant) <= 1e-8 || depth / determinant <= 1e-5) return null;
    return {uv: [.5 + .5*dot(relative, cross(up, f))/depth, .5 - .5*dot(relative, cross(f, right))/depth], pole: false};
}

function analytic() {
    const basis = [[1, 0, 0, .8], [0, 1, 0, .6], [0, 0, 1, 0]];
    const at = v => projection(v, basis, false, 54)?.uv;
    const check = (v, x, y) => {
        invariant(Math.abs(v[0]-x)<1e-12 && Math.abs(v[1]-y)<1e-12, 'Аналитическая UV');
    };
    check(at([0, 0, 10]), .5, .5);
    check(at([2, -3, 10]), .625, .75);
    check(at(scale(normal([2, -3, 10]), 4)), .625, .75);
    check(at([1, 0, 10]), .5625, .5);
    check(projection([10, 0, 0], [[0, 0, -1, .8], basis[1], [1, 0, 0, 0]], false, 54).uv, .5, .5);
    check(projection([2, -3, 10], [[1, 0, 0, 1.6], [0, 1, 0, 1.2], basis[2]], false, 54).uv, .5625, .625);
    check(at([-1, 0, 10]), .4375, .5);
    invariant(!at([0, 0, -10]) && at([15, 0, 10])[0] > 1, 'Behind/off-screen');
    const a = projection([-1, 0, -1e-5], basis, true, 54).uv[0];
    const b = projection([-1, 0, 1e-5], basis, true, 54).uv[0];
    invariant(a < 1e-4 && b > 1-1e-4 && projection([0, 1, 0], basis, true, 54).pole, 'Panorama seam/pole');
    return {identity: true, normalizedRay: true, rotation: true, translation: true, previousFov: true,
        windSign: true, behindCamera: true, offScreen: true, seam: true, pole: true};
}

function binary(run, row, name, bytes) {
    const buffer = fs.readFileSync(path.join(run.frames, `${row.name}${name}`));
    invariant(buffer.length === bytes, `Неверный размер: ${row.name}${name}`);
    return buffer;
}

function imageAt(run, frame) {
    if (!isDynamic(run)) return extract(run, run.manifest.scene, frame);
    const index = run.progress.findIndex(row => Number(row.step) === frame);
    invariant(index >= 0, `Нет кадра ${run.manifest.label}/${frame}`);
    const row = run.progress[index], shared = run.shared[index];
    const width = Number(shared.width), height = Number(shared.height), count = width*height;
    const raw = loadFrame(run, row, '.raw-medium.f32', 16, count).data;
    const {data: resolved, flags} = loadFrame(run, row, '.resolved.f32', 32, count);
    const L = new Float64Array(3*count), T = new Float64Array(3*count), color = new Float64Array(3*count);
    const ground = new Uint8Array(count), Y = new Float64Array(count), cloud = new Float64Array(count);
    const out = {row, shared, width, height, count, raw, resolved, flags, L, T, color, ground, Y, cloud};
    for (let pixel = 0; pixel < count; ++pixel) {
        const a = pixel*32, b = pixel*3;
        cloud[pixel] = resolved[a+3];
        ground[pixel] = resolved[a+7];
        for (let c = 0; c < 3; ++c) {
            L[b+c] = resolved[a+c];
            T[b+c] = resolved[a+4+c];
            color[b+c] = resolved[a+8+c];
        }
        Y[pixel] = dot(L.subarray(b, b+3), components);
    }
    return out;
}

function verify(label, oracleLabel, mutation = '') {
    const run = open(label);
    const oracle = oracleLabel ? open(oracleLabel) : run;
    invariant(isDynamic(run) && isDynamic(oracle), 'Нужен dynamic readback');
    invariant(run.progress.length === run.manifest.count, 'Нет обязательного кадра');
    const debug = fs.readFileSync(path.join(runPath(label), 'debug.log'), 'utf8');
    invariant(/selected device: .*hardware/.test(debug) && !/\[d3d12 ERROR\]|debug message totals: [1-9]/.test(debug),
        'GPU/Debug Layer');
    if (run.manifest.kind === 'gbv') invariant(/GBV full shader patch mode/.test(debug) && /GBV readback mapped/.test(debug), 'GBV');
    let fence = 0n, accepted = 0, pixels = 0, checkedUV = 0, mismatchUV = 0, maxUV = 0, invalidPixels = 0, resets = 0;
    const weights = [], ages = [], perFrame = [], reasons = {};
    const panorama = run.manifest.view === 'panorama';
    for (const [i, row] of run.progress.entries()) {
        const frame = i+1, currentFence = BigInt(row.fence), shared = run.shared[i];
        invariant(frame === Number(row.step) && shared.name === row.name && currentFence > fence && BigInt(row.frequency) > 0n &&
            BigInt(row.temporal_end)>BigInt(row.temporal_start) && BigInt(row.resolved_end)>BigInt(row.resolved_start), 'GPU fence/ticks');
        fence = currentFence;
        const every = ['capture', 'gbv'].includes(run.manifest.kind);
        const expected = run.manifest.kind !== 'timing' && (every || [1, 4, 8, 16, 32, run.manifest.count].includes(frame) ||
            Number(shared.width)*Number(shared.height) <= 576);
        const recorded = row.readback === '1' && !(mutation === 'missing-readback' && frame === 1);
        invariant(recorded === expected, 'Нет обязательного readback');
        if (!expected) continue;
        const image = imageAt(run, frame), width = image.width, height = image.height;
        const options = binary(oracle, row, '.motion', 144);
        const vectors = Array.from({length: 8}, (_, slot) => Array.from({length: 4}, (_, c) => options.readFloatLE(slot*16+c*4)));
        const config = Array.from({length: 4}, (_, c) => options.readUInt32LE(128+c*4));
        const ray = loadFrame(run, row, '.rays.f32', 4, image.count).data;
        const reset = row.reset === '1', fault = Number(row.fault);
        resets += reset;
        let frameAccepted = 0;
        const frameWeights = [];
        for (let p = 0; p < image.count; ++p) {
            const f = p*32, r = p*16, v = image.resolved, s = image.flags, raw = image.raw;
            const weight = mutation === 'cut-leak' && reset && frame > 1 && p === 0 ? .25 : v[f+24];
            const age = s[f+16], reason = s[f+28];
            invariant(s[f+17] === Number(row.generation) && s[f+19] === frame && Number.isFinite(weight) && weight >= 0 && weight < 1,
                'Frame/generation/weight');
            invariant(s[f+18] <= 1 && s[f+29] <= 4 && s[f+30] <= 3, 'Неверные флаги GPU');
            for (const c of [0, 1, 2, 8, 9, 10]) invariant(Number.isFinite(v[f+c]) && v[f+c]>=0, 'Nonfinite L/RGB');
            for (const c of [3, 4, 5, 6]) invariant(Number.isFinite(v[f+c]) && v[f+c]>=0 && v[f+c]<=1, 'Nonfinite T');
            const injectedRaw = fault === 3 && p === Math.floor(image.count/2);
            if (reset || (fault !== 0 && fault !== 3) || injectedRaw || config[1] === 0) {
                invariant(weight === 0 && age <= 1, `${label}/${frame}/${p}: утечка истории после invalidation`);
            }
            if (!s[f+18]) {
                invariant(fault === 3 && p === Math.floor(image.count/2) && Number.isNaN(raw[r]) && reason === 512 &&
                    v[f+8]+v[f+9]+v[f+10]>0, 'Некорректный fallback повреждённого raw');
                ++invalidPixels;
            } else if (weight === 0 && !run.manifest.arm.endsWith('f')) {
                for (const c of [0, 1, 2, 4, 5, 6]) invariant(v[f+c] === raw[r+c], 'Нулевой вес отличается от fresh L/T');
            }
            if (weight > 0) { ++accepted; ++frameAccepted; }
            if (reason) for (let bit = 1; bit <= 512; bit <<= 1) if (reason & bit) reasons[bit] = (reasons[bit] ?? 0)+1;
            weights.push(weight);
            frameWeights.push(weight);
            ages.push(age);
            ++pixels;
            if (reset || !config[1] || !s[f+18] || !s[f+30]) continue;
            for (let layer = 0; layer < 2; ++layer) {
                if (!(s[f+30] & (1 << layer))) continue;
                const gpu = [v[f+20+layer*2], v[f+21+layer*2]];
                let expectedUV = [(p%width+.5)/width, (Math.floor(p/width)+.5)/height];
                if (!config[3]) {
                    const direction = normal([...ray.subarray(p*4,p*4+3)]);
                    const velocity = config[0] === 1 ? [0,0,0] : vectors[4+layer];
                    const relative = direction.map((x, c) => x*raw[r+8+layer] + vectors[3][c] - velocity[c]);
                    const reference = projection(relative, vectors.slice(0, 3), panorama, height);
                    if (reference?.pole) continue;
                    expectedUV = reference?.uv ?? [-1, -1];
                }
                const dx = Math.abs(gpu[0]-expectedUV[0]);
                const error = Math.max(panorama && expectedUV[0] >= 0 ? Math.min(dx, Math.abs(dx-1)) : dx,
                    Math.abs(gpu[1]-expectedUV[1]));
                ++checkedUV;
                maxUV = Math.max(maxUV, error);
                if (error > uvTolerance) ++mismatchUV;
            }
        }
        const selector = Number(shared.transition_selector);
        if ([9, 10].includes(run.manifest.fixture)) {
            const blend = [shared.source_weight, shared.target_weight, shared.outer_weight].map(Number);
            const states = run.manifest.fixture === 9 ? 2 : 3;
            invariant(shared.transition === '1' && selector === states && blend.filter(x => x > 0).length === states &&
                Math.abs(blend.reduce((a,b) => a+b)-1)<1e-6, 'Не исполнилась требуемая погодная смесь');
        }
        perFrame.push({frame, reset, fault, resolution: [width,height], fractionAccepted: frameAccepted/image.count,
            weightP50: quantile(frameWeights, .5), generation: Number(row.generation), selector});
    }
    invariant(pixels > 0 || run.manifest.kind === 'timing', 'Нет пикселей');
    if (oracleLabel) invariant(mismatchUV > 0, 'Мутация не обнаружена в previous UV');
    else invariant(mismatchUV === 0, `${label}: previous UV GPU расходится с CPU на ${mismatchUV}/${checkedUV}, максимум ${maxUV}`);
    return {label, pixels, accepted, fractionAccepted: accepted/pixels, weightP50: quantile(weights, .5), weightP95: quantile(weights, .95),
        ageP50: quantile(ages, .5), ageP95: quantile(ages, .95), reasons, resets, invalidPixels,
        projection: {checkedUV, mismatchUV, maxUV}, perFrame};
}

function matrix(prefix, arms = ['r1h0', 'r1h2', 'r2h2', 'r3h2', 'hybrid'], locations = {}) {
    const denseRun = open(`${prefix}-q3072`), lower = open(`${prefix}-q1536`);
    const frames = denseRun.progress.filter(row => row.readback === '1').map(row => Number(row.step));
    const candidates = Object.fromEntries(arms.map(arm => [arm, open(locations[arm] ?? `${prefix}-${arm}`)]));
    const metrics = [], all = {};
    for (const frame of frames) {
        const ref = imageAt(denseRun, frame), prior = frame === 1 ? null : imageAt(denseRun, frame-1);
        const uncertainty = measure(imageAt(lower, frame), ref);
        const convergence = uncertainty.signals.T.p95 <= .005 &&
            uncertainty.signals.Y?.p95 <= Math.max(1e-6, .01 * quantile([...ref.Y], .95));
        const mask = [];
        if (prior) for (let p = 0; p < ref.count; ++p) {
            if (!ref.ground[p] && prior.cloud[p] <= .95 && ref.cloud[p] >= .98 && ref.cloud[p]-prior.cloud[p] >= .04) mask.push(p);
        }
        const arms = {};
        for (const [arm, run] of Object.entries(candidates)) {
            const image = imageAt(run, frame);
            const error = measure(image, ref);
            const ghost = mask.map(p => Math.max(0, ref.cloud[p]-image.cloud[p]));
            const residual = image.cloud.map((x, p) => x-ref.cloud[p]);
            const series = all[arm] ??= {T: [], Y: [], ghost: [], residualDifference: [], previous: null};
            series.T.push(error.signals.T.p95);
            series.Y.push(error.signals.Y.p95);
            if (series.previous) {
                for (let p=0; p<ref.count; ++p) series.residualDifference.push(Math.abs(residual[p]-series.previous[p]));
            }
            series.previous = residual;
            for (const value of ghost) series.ghost.push(value);
            arms[arm] = {error, ghost: {count: ghost.length, p95: quantile(ghost,.95), max: ghost.length ? Math.max(...ghost) : null}};
        }
        metrics.push({frame, convergence, uncertainty, arms});
    }
    const summary = Object.fromEntries(Object.entries(all).map(([arm, records]) => [arm, {
        medianFrameP95T: quantile(records.T,.5), medianFrameP95Y: quantile(records.Y,.5),
        residualChangeP95: quantile(records.residualDifference,.95), ghostPixels: records.ghost.length,
        ghostP95: quantile(records.ghost,.95),
    }]));
    return {prefix, convergedFrames: metrics.filter(frame => frame.convergence).length, frames: metrics, summary};
}

if (require.main === module) {
    const [mode, ...args] = process.argv.slice(2);
    if (mode === 'analytic') console.log(JSON.stringify(analytic()));
    else if (mode === 'run') console.log(JSON.stringify(args.map(label => verify(label)), null, 2));
    else if (mode === 'mutation') console.log(JSON.stringify(verify(...args), null, 2));
    else if (mode === 'missing-readback' || mode === 'cut-leak') {
        const [label] = args;
        const pattern = mode === 'cut-leak' ? /утечка истории после invalidation/ : /Нет обязательного readback/;
        try { verify(label, undefined, mode); }
        catch (error) {
            if (!pattern.test(error.message)) throw error;
            console.log(JSON.stringify({label, mutation: mode, detected: true}));
            process.exit(0);
        }
        throw new Error(`Verifier принял мутацию ${mode}`);
    }
    else if (mode === 'timing') console.log(JSON.stringify(Object.fromEntries(args.map(label => [label, timeStats(open(label))])), null, 2));
    else if (mode === 'matrix') {
        const [file, ...prefixes] = args;
        const result = prefixes.map(prefix => matrix(prefix));
        fs.writeFileSync(file, JSON.stringify(result, null, 2)+'\n', {flag: 'wx'});
        console.log(JSON.stringify(result.map(({prefix, convergedFrames, summary}) => ({prefix, convergedFrames, summary})), null, 2));
    } else throw new Error('node Verify.cjs analytic|run|mutation|timing|matrix');
}

module.exports = {analytic, imageAt, matrix, open, quantile, verify};
