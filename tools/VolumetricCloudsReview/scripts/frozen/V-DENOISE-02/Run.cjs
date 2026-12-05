'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');
const {spawnSync} = require('node:child_process');

const [label, arm, scene, fixtureText, extent, framesText, view, kind = 'capture', version = 'r1',
    rateText = '60', mutationText = '0'] = process.argv.slice(2);
const dimensions = /^(\d+)x(\d+)$/.exec(extent ?? '');
const number = (text, min, max) => /^\d+$/.test(text ?? '') && Number(text) >= min && Number(text) <= max;
const candidate = /^r([123])h([012])(?:s([12]))?(f)?$/.exec(arm ?? '');
const dense = /^q(1536|3072|6144|12288)$/.exec(arm ?? '');
const native = arm === 'fix' || arm === 'hybrid';
if (!/^[a-z0-9][a-z0-9-]*$/.test(label ?? '') || !/^[a-z][a-z_0-9]*$/.test(scene ?? '') ||
    !dimensions || !number(dimensions[1], 16, 1600) || !number(dimensions[2], 16, 900) ||
    !number(fixtureText, 0, 14) || !number(framesText, 1, 96) || !number(rateText, 15, 240) ||
    !number(mutationText, 0, 3) || !['perspective', 'panorama'].includes(view) ||
    !['capture', 'checkpoints', 'timing', 'preview', 'preview-all', 'gbv', 'physical', 'upper2', 'upper4'].includes(kind) || !/^r\d+$/.test(version) ||
    (!candidate && !dense && !native && !['legacy', 's0'].includes(arm))) {
    throw new Error('node Run.cjs ID ARM SCENE FIXTURE WIDTHxHEIGHT FRAMES perspective|panorama capture|checkpoints|timing|preview|gbv rN [HZ] [MUTATION]');
}
const [, width, height] = dimensions;
const fixture = Number(fixtureText);
const transition = [9, 10].includes(fixture) || ['two_state', 'three_state'].includes(scene);
const perspective = view === 'perspective';
if ((fixture === 9 && scene !== 'two_state') || (fixture === 10 && scene !== 'three_state'))
    throw new Error('Для fixture 9/10 обязательны сцены two_state/three_state');
if (kind === 'gbv' && (!perspective || transition || !candidate)) throw new Error('GBV только для fixed perspective');
if (kind === 'physical' && (!perspective || arm !== 'legacy' || !/^(cap_|sun_|empty_layer$)/.test(scene)))
    throw new Error('Physical требует legacy resolve и специальный fixture');

const build = path.join(__dirname, 'build', version);
const buildRuntime = path.join(build, 'runtime');
const runParent = path.join(__dirname, 'runs');
const run = path.join(runParent, label);
const runtime = path.join(run, 'runtime');
const frames = path.join(run, 'frames');
const exe = path.join(runtime, 'OGSRAtmosphereTransportProbe-denoise.exe');
const argv = [frames, '--shared-cloud'];
const read = file => fs.readFileSync(file, 'utf8');
const hash = file => createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const write = (file, content) => fs.writeFileSync(path.join(run, file), content, {flag: 'wx'});
const save = (file, value) => write(file, JSON.stringify(value, null, 2) + '\n');
const products = new Map(read(path.join(build, 'products.sha256')).trim().split(/\r?\n/)
    .map(line => line.split('  ').reverse()));

const flags = {OGSR_DISK_GATE: '1', OGSR_DISK_CANDIDATE: '1', OGSR_DIVERSITY_MODE: '3',
    OGSR_DIVERSITY_CAPTURE: '7', OGSR_VISUAL_SMOKE: perspective ? '2' : '1', OGSR_CLOUD_FORM_CAPTURE: '2',
    OGSR_DENOISE_SCENE: scene, OGSR_DENOISE_FIXTURE: fixtureText, OGSR_DENOISE_RATE: rateText,
    OGSR_DENOISE_WIDTH: width, OGSR_DENOISE_HEIGHT: height, OGSR_DENOISE_FRAMES: framesText,
    OGSR_DENOISE_PRIMARY: dense?.[1] ?? '96', OGSR_DENOISE_MODE: dense || native || arm === 's0' ? '0' : '2',
    OGSR_DENOISE_SAMPLING: dense || native || arm === 's0' ? '0' : candidate?.[3] ?? '1',
    OGSR_DENOISE_REPROJECT: candidate?.[1] ?? '0', OGSR_DENOISE_POLICY: candidate?.[2] ?? '0',
    OGSR_DENOISE_SPATIAL: candidate?.[4] ? '1' : '0', OGSR_DENOISE_MUTATION: mutationText};
if (native) flags.OGSR_DENOISE_CONTROL = '1';
else flags.OGSR_DENOISE = '1';
if (!transition) flags.OGSR_DIVERSITY_FIXED_ONLY = '1';
if (perspective) Object.assign(flags, {OGSR_VIEW_FRONTEND: '1', OGSR_VIEW_FIXTURES: '1',
    OGSR_VIEW_PROJECTION: '1', OGSR_GROUND_SHADOW: kind === 'gbv' ? '3' : '1', OGSR_GROUND_STEPS: '96'});
if (kind === 'timing') flags.OGSR_DENOISE_TIMING = '1';
if (kind.startsWith('preview')) flags.OGSR_DENOISE_COMPACT = '1';
if (['capture', 'gbv', 'preview-all'].includes(kind)) flags.OGSR_DENOISE_CAPTURE_ALL = '1';
if (kind === 'gbv') Object.assign(flags, {OGSR_DISK_GBV: '1', OGSR_DIVERSITY_GBV: '1'});
if (kind === 'physical') Object.assign(flags, {OGSR_DIVERSITY_CAPTURE:'6',
    OGSR_DIVERSITY_HOMOGENEOUS: scene === 'empty_layer' ? '0' : '1'});
if (kind === 'upper2') flags.OGSR_DIVERSITY_DOUBLE_HIGH = '1';
if (kind === 'upper4') flags.OGSR_DIVERSITY_REFERENCE = '1';

const shellEnv = Object.fromEntries(Object.entries(process.env).filter(([name]) =>
    !/^OGSR_(DENOISE|DISK|VIEW|GROUND|DIVERSITY|CLOUD_FORM|VISUAL_SMOKE|VOPT01|PRIMARY_EXPERIMENT)/.test(name)));
const stem = (transition ? 'SharedAtmosphereCloudTransition' : 'SharedAtmosphereCloud') + (perspective ? '-v07' : '') + '-diversity';
const transport = `RenderSharedCloud-${stem}${native ? '' : '-denoise'}.dxbc`;
const resolve = candidate ? 'DynamicCloudResolve' : 'CloudResolve';
const expected = [transport, ...(!native ? ['ResolveTemporal', 'ResolveSpatial', 'ComposeResolved']
    .map(entry => `${entry}-${resolve}-denoise.dxbc`) : [])];

const storage = Object.fromEntries([...new Set([(process.env.SystemDrive ?? 'C:')[0], run[0]])].map(drive => {
    const {bavail, bsize} = fs.statfsSync(`${drive}:\\`);
    return [drive, bavail * bsize];
}));
const fullFrame = Number(width) * Number(height) * (kind.startsWith('preview') ? 16 : 384);
const captured = kind === 'timing' ? 0 : flags.OGSR_DENOISE_CAPTURE_ALL ? Number(framesText) : 6;
const peak = 64 * 1024 * 1024 + fullFrame * captured;
if (Object.values(storage).some(bytes => bytes < peak)) throw new Error('Недостаточно места для capture');

fs.mkdirSync(runParent, {recursive: true});
fs.mkdirSync(run);
save('command.json', {task: 'V-DENOISE-02', label, arm, scene, fixture, extent, count: Number(framesText), view, kind,
    buildLabel: version, rate: Number(rateText), flags, exe, argv, workingDirectory: runtime, storage, peak,
    operator: 'Codex', owner: 'GR', category: 'Active', reviewDate: '2026-12-06',
    buildManifest: path.join(build, 'manifest.json'), recordedAt: new Date().toISOString()});
fs.cpSync(buildRuntime, runtime, {recursive: true, errorOnExist: true,
    filter: file => !/\.(pdb|log)$/i.test(file) && !file.endsWith('-fix.exe')});
for (const [file, digest] of products) {
    if (file.endsWith('-fix.exe')) continue;
    if (hash(path.join(runtime, file)) !== digest) throw new Error(`Повреждён ${file}`);
}
if (arm === 'hybrid') {
    const control = path.resolve(__dirname, '../V-DENOISE-01/controls/hybrid');
    for (const reference of fs.readdirSync(control).filter(name => name.endsWith('.sha256'))) {
        const name = reference.replace(/\.sha256$/, '.dxbc');
        const file = path.join(control, name);
        const sha = read(path.join(control, reference)).split(/\s/)[0];
        if (hash(file) !== sha) throw new Error(`Не совпал HYBRID ${name}`);
        fs.copyFileSync(file, path.join(runtime, name));
        products.set(name, sha);
    }
    if (hash(path.join(runtime, transport)) !== products.get(transport)) throw new Error(`Нет HYBRID ${transport}`);
}

const stdout = fs.openSync(path.join(run, 'stdout.log'), 'wx');
const stderr = fs.openSync(path.join(run, 'stderr.log'), 'wx');
const result = spawnSync(exe, argv, {env: {...shellEnv, ...flags, TEMP: run, TMP: run}, cwd: runtime,
    stdio: ['ignore', stdout, stderr], windowsHide: true, timeout: kind === 'gbv' ? 300000 : 480000});
fs.closeSync(stdout);
fs.closeSync(stderr);
save('exit.json', {code: result.status, signal: result.signal, error: result.error?.message, exeSha256: hash(exe)});
const log = path.join(runtime, 'clouds_v0.log');
if (fs.existsSync(log)) fs.renameSync(log, path.join(run, 'debug.log'));
if (result.status !== 0) throw new Error(`${label}: ${result.error?.message ?? result.status}`);
const debug = read(path.join(run, 'debug.log'));
const loaded = new Map([...debug.matchAll(/standalone FXC product: ([^\r\n]+\.dxbc)/g)].map(([, file]) =>
    [path.basename(file), hash(file)]));
write('loaded.sha256', [...loaded].map(([name, sha]) => `${sha}  ${name}`).join('\n') + '\n');
if (expected.some(name => !loaded.has(name) || loaded.get(name) !== products.get(name)))
    throw new Error(`${label}: не доказана загрузка нужных DXBC (${expected.join(', ')})`);
if (!/selected device: .*hardware/.test(debug) || /\[d3d12 ERROR\]|debug message totals: [1-9]/.test(debug) ||
    fs.statSync(path.join(frames, 'denoise.csv')).size < 200) throw new Error(`${label}: GPU validation/CSV`);
if (kind === 'gbv' && (!/GBV full shader patch mode/.test(debug) || !/GBV readback mapped/.test(debug)))
    throw new Error(`${label}: GBV не дошёл до readback`);
console.log(`${label} OK`);
