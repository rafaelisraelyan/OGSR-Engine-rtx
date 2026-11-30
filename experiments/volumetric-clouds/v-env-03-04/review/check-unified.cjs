const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { displayByte, writePng } = require('./png.cjs');

const run = process.argv[2];
assert(/^[a-z0-9_-]+$/.test(run));
const out = path.join(__dirname, 'runs', process.argv[3] || run), raw = path.join(__dirname, 'runs', run, 'raw');
fs.mkdirSync(out, { recursive: true });
const read = name => fs.readFileSync(path.join(raw, name));
const [header, ...lines] = read('celestial.csv').toString().trim().split(/\r?\n/);
const keys = header.split(','), xyz = [0, 1, 2];
const effects = ['bake', 'lookup', 'disk', 'moon_bake', 'moon_lookup','moon_disk','stars','compose','ap','moon_ap','portrait'];
const working = [
    [.6602755581361228, -.05991479873437255, .07197782972909639],
    [-.07074159446079459, .6709877830528778, -.07182223847834913],
    [-.004557066620354298, -.07865262481501094, .6026506203810180],
];
const failures = [], rows = [], captures = new Map();
const check = (predicate, label) => { if (!predicate) failures.push(label); };
const fixedExposure = 12, nightExposure = 22000000;
const visual = (s, exposure) => working.map(r => displayByte(Math.max(0, r.reduce((v,x,i) => v+x*s[i],0)), exposure));
const zero = xyz.map(i => 3.631e-23*299792458*1e9/[680,550,440][i]**2);

for (const line of lines) {
    const data = line.split(',');
    const row = Object.fromEntries(keys.map((key,i) => [key,data[i]]));
    const w = +row.width, h = +row.height, n = w*h;
    const bytes = read(row.case+'.celestial.f32');
    assert.equal(bytes.length, (6*n+2+4096)*64, row.case);
    const f = (index,c) => bytes.readFloatLE((index*16+c)*4);
    let numerics = true, exactCompose = true, extinction = true, visibleFlux = 0, blockedFlux = 0;
    let fixedDifferences = 0, adaptedDifferences = 0, adaptedWithoutMoon = 0, maxContrast = 0, peakStar = 0;
    const energy = [0,0,0], vacuum = [0,0,0];
    for (let i=0; i<bytes.length; i+=4) {
        const x = bytes.readFloatLE(i);
        numerics &&= Number.isFinite(x) && x >= 0;
    }
    for (let y=0; y<h; ++y) {
        const top = Math.PI*(.5-y/h*.75), bottom = top-Math.PI*.75/h;
        const solidAngle = (Math.sin(top)-Math.sin(bottom))*2*Math.PI/w;
        for (let x=0; x<w; ++x) {
            const p = y*w+x;
            visibleFlux += f(5*n+p,3);
            blockedFlux += f(5*n+p,11);
            const before = [], after = [], noMoon = [], starsWithoutMoon = [];
            for (const c of xyz) {
                const star = f(5*n+p,c), clear = f(5*n+p,8+c);
                const sunOnly = Math.fround(f(2*n+p,c)+f(n+p,c));
                const withMoon = Math.fround(sunOnly+Math.fround(f(2*n+p,12+c)+f(4*n+p,c)));
                before[c] = withMoon;
                after[c] = f(2*n+p,8+c);
                noMoon[c] = sunOnly;
                starsWithoutMoon[c] = Math.fround(sunOnly+star);
                exactCompose &&= after[c] === Math.fround(withMoon+star);
                extinction &&= star <= clear+1e-11;
                energy[c] += star*solidAngle;
                vacuum[c] += clear*solidAngle;
                peakStar = Math.max(peakStar, star);
                maxContrast = Math.max(maxContrast, star/Math.max(withMoon, 1e-13));
            }
            const changed = (first, second, exposure) => {
                const afterDisplay = visual(second, exposure);
                return visual(first, exposure).some((v,c) => afterDisplay[c] !== v);
            };
            fixedDifferences += changed(before,after,fixedExposure);
            adaptedDifferences += changed(before,after,nightExposure);
            adaptedWithoutMoon += changed(noMoon,starsWithoutMoon,nightExposure);
        }
    }
    check(numerics && exactCompose && extinction, row.case+' finite additive transport');
    check(Math.abs(visibleFlux/Number(row.visible_flux)-1) < .002, row.case+' visible catalogue strength');
    if (row.medium === 'vacuum') {
        for (const c of xyz) {
            check(Math.abs(vacuum[c]/(zero[c]*visibleFlux)-1) < .002, row.case+' integrated stellar flux');
            check(Math.abs(energy[c]-vacuum[c]*Number(row.visibility)) <= 1e-7*vacuum[c], row.case+' visibility');
        }
    }
    const ms = key => Number(BigInt(row[key+'_end'])-BigInt(row[key+'_start']))*1000/Number(row.frequency);
    const gpu = Object.fromEntries(effects.map(key => [key, ms(key)]));
    check(Object.values(gpu).every(x => x >= 0), row.case+' timestamp order');
    rows.push({ name: row.case, elevation: +row.elevation_deg, moonElevation: Math.asin(+row.moon_y)*180/Math.PI,
        sampledMs: row.sampled_ms, size: [w,h], starSamples: +row.star_samples, visibleFlux, blockedFlux, energy, vacuum,
        fixedDifferences, adaptedDifferences, adaptedWithoutMoon, peakStar, maxContrast, gpu,
        cpu: { celestial_us: +row.celestial_us, bin_us: +row.bin_us },
        defaultBytes: +row.default_bytes, cpuVisibleBytes: +row.cpu_visible_bytes });
    captures.set(row.case,{ bytes,w,h,n });
}

const byName = name => rows.find(x => x.name === name);
const small = byName('stars_vacuum_160'), big = byName('stars_vacuum_320');
for (const c of xyz) check(Math.abs(big.energy[c]/small.energy[c]-1) < .002, 'resolution energy '+c);
check(byName('stars_occulted_160').blockedFlux > small.blockedFlux, 'Moon masks aligned star');
check(byName('stars_masked_160').energy.every(x => x === 0), 'synthetic visibility mask');
check(captures.get('stars_vacuum_160').bytes.equals(captures.get('stars_seek_160').bytes), 'bitwise GPU seek replay');
check(byName('unified_840').fixedDifferences === 0 && byName('unified_840').peakStar > 0, 'daylight display suppression');
check(byName('deep_night').adaptedDifferences > 0, 'display-only star visibility when dark-adapted');
check(byName('moonlit_twilight').adaptedDifferences < byName('moonlit_twilight').adaptedWithoutMoon,
    'Moonlight reduces stellar contrast in the same frame');

function draw(capture, x, y, exposure, addStars = true) {
    const i = (y*capture.w+x+2*capture.n)*64;
    const star = (y*capture.w+x+5*capture.n)*64;
    const spectrum = xyz.map(c => capture.bytes.readFloatLE(i+32+c*4) - (addStars ? 0 : capture.bytes.readFloatLE(star+c*4)));
    return visual(spectrum, exposure);
}
const timeline = [...captures.keys()].filter(name => name.startsWith('unified_'));
const sheet = [...timeline, 'deep_night'];
writePng(path.join(out,'day-night-contact.png'),640,288,(x,y) =>
    draw(captures.get(sheet[Math.floor(y/72)*4+Math.floor(x/160)]),x%160,y%72,fixedExposure));
const night = ['unified_1440','unified_1570','deep_night','moonlit_twilight'];
writePng(path.join(out,'night-adaptation.png'),640,144,(x,y) =>
    draw(captures.get(night[Math.floor(x/160)]),x%160,y%72,nightExposure,y>=72));
const selected = ['unified_345','unified_361','unified_840','unified_1327','unified_1380','unified_1570','unified_1801'];
fs.mkdirSync(path.join(out,'sequence'),{recursive:true});
for (const [index,name] of selected.entries()) {
    const c = captures.get(name);
    writePng(path.join(out,'sequence',`${index+1}-${name}.png`),c.w,c.h,(x,y) => draw(c,x,y,fixedExposure));
}
fs.writeFileSync(path.join(out,'unified-metrics.json'),JSON.stringify({fixedExposure,nightExposure,failures,rows,sheet,night,selected},null,2)+'\n',{flag:'wx'});
assert.equal(failures.length,0,failures.join('\n'));
console.log(`PASS ${rows.length} unified frames, energy, day visibility and sidereal replay`);
