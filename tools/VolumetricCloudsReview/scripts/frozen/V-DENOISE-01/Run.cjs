'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');
const {spawnSync} = require('node:child_process');
const root = __dirname;
const [label, arm, scene = 'partly_a', extent = '320x180', count = '32', view = 'perspective',
    kind = 'capture', buildLabel = 'r10', repeatSeed = '0', control = 'ordinary'] = process.argv.slice(2);
const variants = {
    fix: [0,0], hybrid: [0,0], s0: [0,0], s1: [1,0], s2: [2,0],
    s1d0: [1,1], s1d1: [1,2], s1d2: [1,3], s1d3: [1,4],
    s2d0: [2,1], s2d1: [2,2], s2d2: [2,3], s2d3: [2,4],
    q192: [0,0,192], q384: [0,0,384], q768: [0,0,768], q1536: [0,0,1536], q3072: [0,0,3072],
    q6144: [0,0,6144], q12288: [0,0,12288]
};
const size = /^(\d+)x(\d+)$/.exec(extent);
if (!/^[a-z0-9_-]+$/.test(label ?? '') || !Object.hasOwn(variants,arm) ||
    !/^[a-z][a-z0-9_]*$/.test(scene) || !size || !/^[0-9]+$/.test(count) ||
    !['perspective','panorama'].includes(view) || !['capture','timing','gbv','reset','gbv-reset','preview'].includes(kind) ||
    !/^r\d+$/.test(buildLabel) || !/^\d+$/.test(repeatSeed) || !['ordinary','homogeneous'].includes(control))
    throw new Error('node Run.cjs LABEL ARM SCENE|all WIDTHxHEIGHT FRAMES perspective|panorama capture|timing|gbv|reset|gbv-reset|preview rN [SEED] [ordinary|homogeneous]');
const [sampling,mode,primary] = variants[arm];
const native = arm === 'fix' || arm === 'hybrid';
const hash = file => createHash('sha256').update(fs.readFileSync(file)).digest('hex');
const build = path.join(root,'build',buildLabel);
const runRoot = path.join(root,'runs');
const run = path.join(runRoot,label);
const runtime = path.join(run,'runtime');
const frames = path.join(run,'frames');
const hybrid = path.resolve(root,'../V-CLOUD-DIVERSITY-01-HYBRID/work/hybrid');
const bundledHybrid = path.join(root,'controls','hybrid');
const fixed = !['legacy_interrupted','two_state','three_state'].includes(scene);
const perspective = view === 'perspective';
const gbv = kind.startsWith('gbv');
if (gbv && (!fixed || !perspective || native))
    throw new Error('GBV в этой задаче проверяет новые fixed passes в перспективе');
const exeName = 'OGSRAtmosphereTransportProbe-denoise.exe';
const stem = (fixed ? 'SharedAtmosphereCloud' : 'SharedAtmosphereCloudTransition')+(perspective ? '-v07' : '')+'-diversity';
const renderName = 'RenderSharedCloud-'+stem+(native ? '' : '-denoise')+'.dxbc';
const write = (name,data) => fs.writeFileSync(path.join(run,name),data,{flag:'wx'});
const asJson = data => JSON.stringify(data,null,2)+'\n';
const exe = path.join(runtime,exeName);
const manifest = path.join(build,'products.sha256');
const products = fs.existsSync(manifest) ? new Map(fs.readFileSync(manifest,'utf8').trim().split(/\r?\n/).map(line => {
    const [sha,name] = line.split('  ');
    return [name,sha];
})) : new Map();
if (!products.size && fixed) {
    // Фиксированная сборка может пройти smoke до окончания FXC для переходов.
    const ready = new Map([
        [exeName,'MSVC'], ['stbn.bin','STBN'],
        ...['ResolveTemporal','ResolveSpatial','ComposeResolved'].map(name=>[name+'-CloudResolve-denoise.dxbc',name]),
        ...['RenderSharedCloud-SharedAtmosphereCloud-diversity','RenderSharedCloud-SharedAtmosphereCloud-v07-diversity']
            .map(name=>[name+'-denoise.dxbc',name+'-denoise'])
    ]);
    for (const name of fs.readdirSync(path.join(build,'runtime')).filter(file=>/\.(exe|dxbc|bin)$/.test(file))) {
        if (ready.has(name)) {
            const exit = path.join(build,'logs',ready.get(name)+'.exit.json');
            if (!fs.existsSync(exit) || JSON.parse(fs.readFileSync(exit)).code !== 0) continue;
        } else if (name.endsWith('-denoise.dxbc')) continue;
        products.set(name,hash(path.join(build,'runtime',name)));
    }
}
if (!products.has(renderName) || !products.has(exeName))
    throw new Error('В сборке отсутствует выбранный продукт');
fs.mkdirSync(runRoot,{recursive:true});
fs.mkdirSync(run);
const flags = {
    OGSR_DISK_GATE:'1', OGSR_DISK_CANDIDATE:'1', OGSR_DIVERSITY_MODE:'3',
    OGSR_DIVERSITY_CAPTURE:/^(cap_|sun_|empty_layer$)/.test(scene) ? '6' : '7',
    OGSR_VISUAL_SMOKE:perspective?'2':'1', OGSR_CLOUD_FORM_CAPTURE:'2',
    OGSR_DENOISE_SAMPLING:String(sampling), OGSR_DENOISE_MODE:String(mode), OGSR_DENOISE_PRIMARY:String(primary??96),
    OGSR_DENOISE_WIDTH:size[1], OGSR_DENOISE_HEIGHT:size[2], OGSR_DENOISE_FRAMES:count,
    OGSR_DENOISE_SEED:repeatSeed
};
if (native) flags.OGSR_DENOISE_CONTROL = '1';
else flags.OGSR_DENOISE = '1';
if (scene !== 'all') flags.OGSR_DENOISE_SCENE = scene;
if (fixed) flags.OGSR_DIVERSITY_FIXED_ONLY = '1';
if (perspective) Object.assign(flags,{OGSR_VIEW_FRONTEND:'1',OGSR_VIEW_FIXTURES:'1',
    OGSR_VIEW_PROJECTION:'1',OGSR_GROUND_SHADOW:gbv?'3':'1',OGSR_GROUND_STEPS:'96'});
if (kind === 'timing') flags.OGSR_DENOISE_TIMING = '1';
if (kind === 'preview') flags.OGSR_DENOISE_COMPACT = '1';
if (control==='homogeneous') flags.OGSR_DIVERSITY_HOMOGENEOUS='1';
if (kind.endsWith('reset')) flags.OGSR_DENOISE_RESET_TEST = '1';
if (gbv) Object.assign(flags,{OGSR_DISK_GBV:'1',OGSR_DIVERSITY_GBV:'1'});
const shellEnv = Object.fromEntries(Object.entries(process.env).filter(([name]) =>
    !/^OGSR_(DENOISE|DISK|VIEW|GROUND|DIVERSITY|CLOUD_FORM|VISUAL_SMOKE|VOPT01|PRIMARY_EXPERIMENT)/.test(name)));
const argv = [frames,'--shared-cloud'];
write('command.json',asJson({label,arm,scene,extent,count:Number(count),view,kind,buildLabel,flags,
    exe,argv,workingDirectory:runtime,recordedAt:new Date().toISOString()}));
fs.cpSync(path.join(build,'runtime'),runtime,{recursive:true,errorOnExist:true,filter:file =>
    !/\.(log|pdb)$/i.test(file) && !file.endsWith('-fix.exe') &&
    (!/\.(exe|dxbc|bin)$/i.test(file) || products.has(path.basename(file)))});
for (const [file,expected] of products) {
    if (file.endsWith('-fix.exe')) continue;
    if (hash(path.join(runtime,file)) !== expected) throw new Error('Повреждён '+file);
}
if (arm === 'hybrid') {
    const bundled=fs.existsSync(bundledHybrid);
    const dxbc=fs.readdirSync(bundled?bundledHybrid:path.join(hybrid,'logs')).filter(file=>file.endsWith('.sha256'));
    const loaded=[];
    for (const reference of dxbc) {
        const file=reference.replace(/\.sha256$/,'.dxbc');
        const from=path.join(bundled?bundledHybrid:path.join(hybrid,'runtime'),file);
        const saved=fs.readFileSync(path.join(bundled?bundledHybrid:path.join(hybrid,'logs'),reference),'utf8').split(/\s/)[0];
        if (hash(from)!==saved) throw new Error('Не совпал HYBRID '+file);
        const to=path.join(runtime,file);
        if (fs.existsSync(to) && hash(to)!==saved) fs.copyFileSync(from,to);
        loaded.push(file);
    }
    if (!loaded.includes(renderName)) throw new Error('Нет требуемого HYBRID DXBC');
}
const stdout = fs.openSync(path.join(run,'stdout.log'),'wx');
const stderr = fs.openSync(path.join(run,'stderr.log'),'wx');
const processResult = spawnSync(exe,argv,{env:{...shellEnv,...flags,TEMP:run,TMP:run},cwd:runtime,
    stdio:['ignore',stdout,stderr],windowsHide:true,timeout:gbv?300000:420000});
fs.closeSync(stdout);
fs.closeSync(stderr);
write('exit.json',asJson({code:processResult.status,signal:processResult.signal,error:processResult.error?.message}));
const appLog = path.join(runtime,'clouds_v0.log');
if (fs.existsSync(appLog)) {
    const log = fs.readFileSync(appLog,'utf8');
    fs.renameSync(appLog,path.join(run,'debug.log'));
    const loaded = [...new Set([...log.matchAll(/standalone FXC product: ([^\r\n]+\.dxbc)/g)].map(match=>match[1]))];
    write('loaded.sha256',loaded.map(file=>hash(file)+'  '+path.basename(file)).join('\n')+'\n');
    const requireProducts = native ? [renderName] : [
        renderName,'ResolveTemporal-CloudResolve-denoise.dxbc','ComposeResolved-CloudResolve-denoise.dxbc',
        'ResolveSpatial-CloudResolve-denoise.dxbc'
    ];
    if (processResult.status === 0 && requireProducts.some(file => !loaded.some(name => path.basename(name) === file)))
        throw new Error('Лог не подтверждает загрузку выбранных DXBC');
}
if (processResult.status !== 0) throw new Error(label+': '+(processResult.error?.message ?? processResult.status));
if (!fs.existsSync(path.join(run,'debug.log')) || fs.statSync(path.join(frames,'denoise.csv')).size < 200)
    throw new Error('Нет журнала GPU или readback timings');
console.log(label+' OK');
