const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { displayByte, writePng } = require('./png.cjs');

const run = process.argv[2];
assert(/^[a-z0-9_-]+$/.test(run));
const analysis = process.argv[3] || run;
assert(/^[a-z0-9_-]+$/.test(analysis));
const raw = path.join(__dirname, 'runs', run, 'raw');
const out = path.join(__dirname, 'runs', analysis);
fs.mkdirSync(out, { recursive: true });
const read = name => fs.readFileSync(path.join(raw, name));
const [header, ...lines] = read('celestial.csv').toString().trim().split(/\r?\n/);
const keys = header.split(',');
const xyz = [0, 1, 2];
const earth = [1.474, 1.8504, 1.91198];
const toWorking = [
    [.6602755581361228, -.05991479873437255, .07197782972909639],
    [-.07074159446079459, .6709877830528778, -.07182223847834913],
    [-.004557066620354298, -.07865262481501094, .6026506203810180],
];
const exposure = 12;
const rows = [];
const days = [];
const failures = [];
const check = (condition, label) => { if (!condition) failures.push(label); };

for (const line of lines) {
    const col = line.split(',');
    const row = Object.fromEntries(keys.map((key, index) => [key, col[index]]));
    const w = +row.width, h = +row.height, n = w*h;
    const bytes = read(row.case+'.celestial.f32');
    assert.equal(bytes.length, (3*n+1)*64, row.case);
    const pixel = (index, component) => bytes.readFloatLE((index*16+component)*4);
    const integrated = [0, 0, 0], aboveHorizon = [0, 0, 0];
    let covered = 0, totalCoverage = 0, maxComposeError = 0, maxSky = 0, skyTotal = 0;
    let finite = true, positive = true, diskExtinction = true;
    for (let y = 0; y < h; ++y) {
        const top = Math.PI*(.5-y/h*.75), bottom = top-Math.PI*.75/h;
        const dOmega = (Math.sin(top)-Math.sin(bottom))*2*Math.PI/w;
        const el = (top+bottom)/2;
        for (let x = 0; x < w; ++x) {
            const p = y*w+x;
            const az = ((x+.5)/w-.5)*2*Math.PI;
            const cos = Math.cos(el)*(Math.cos(az)*row.sun_x+Math.sin(az)*row.sun_z)+Math.sin(el)*row.sun_y;
            covered += pixel(n+p, 3);
            totalCoverage += pixel(n+p, 11);
            for (const c of xyz) {
                const disk = pixel(n+p, c), diskVacuum = pixel(n+p, 8+c);
                const visible = pixel(2*n+p, 8+c), sky = pixel(2*n+p, c);
                maxComposeError = Math.max(maxComposeError, Math.abs(visible-Math.fround(sky+disk)));
                diskExtinction &&= disk <= diskVacuum+2e-6;
                aboveHorizon[c] += diskVacuum*dOmega*cos;
                integrated[c] += disk*dOmega*cos;
                maxSky = Math.max(maxSky, sky);
                skyTotal += sky*dOmega;
            }
        }
    }
    for (let i = 0; i < bytes.length; i += 4) {
        const v = bytes.readFloatLE(i);
        finite &&= Number.isFinite(v);
        positive &&= v >= 0;
    }
    const ap = xyz.map(c => pixel(3*n, c));
    const landmark = Number(row.pick_y)*w+Number(row.pick_x);
    const chosenSky = xyz.map(c => pixel(landmark, c)+pixel(landmark, 8+c));
    const apError = Math.max(...xyz.map(c => Math.abs(ap[c]-chosenSky[c])));
    check(finite && positive && diskExtinction, row.case+' finite and attenuated');
    check(maxComposeError === 0, row.case+' disk On/Off FP32 equality');
    check(xyz.every(c => Math.abs(ap[c]-chosenSky[c]) <= .0002+.025*ap[c]), row.case+' sky/AP');
    check(covered >= 0 && covered <= 1.0001 && totalCoverage <= 1.0001, row.case+' coverage bounds');
    const expected = row.case.includes('_clear_disk_') || row.case.includes('_touch_low_') ? 1
        : row.case.includes('_half_') ? .5 : /_(touch_high|hidden|civil|nautical|astronomical)_/.test(row.case) ? 0 : undefined;
    if (expected !== undefined) {
        check(Math.abs(covered-expected) <= .015, row.case+' limb visibility');
        if (expected > 0)
            check(xyz.every(c => Math.abs(aboveHorizon[c]/earth[c]-expected) <= .017), row.case+' projected energy');
        else
            check(covered === 0 && integrated.every(v => v === 0), row.case+' planetary occlusion');
        if (row.medium === 'vacuum')
            check(xyz.every(c => Math.abs(integrated[c]-aboveHorizon[c]) <= 2e-6), row.case+' vacuum disk');
    }
    if (row.case.startsWith('day_')) days.push({ width: w, height: h, frame: bytes.subarray(2*n*64, 3*n*64) });
    const ms = key => Number(BigInt(row[key+'_end'])-BigInt(row[key+'_start']))*1000/Number(row.frequency);
    rows.push({ case: row.case, elevation: +row.elevation_deg, width: w, height: h, covered, totalCoverage,
        integrated, aboveHorizon, apError, maxSky, skyTotal, bakeMs: ms('bake'), lookupMs: ms('lookup'),
        diskMs: ms('disk'), composeMs: ms('compose'), apMs: ms('ap'), deviceBytes: +row.default_bytes });
}

for (const base of rows.filter(row => row.case.endsWith('_160'))) {
    const large = rows.find(row => row.case === base.case.replace(/160$/, '320'));
    if (large)
        check(xyz.every(c => Math.abs(base.integrated[c]-large.integrated[c]) <= .003*earth[c]), base.case+' resolution energy');
}
const at = label => rows.find(row => row.case === `earth_ground_${label}_160`).skyTotal;
check(at('half') > at('civil') && at('civil') > at('nautical') && at('nautical') > at('astronomical') && at('civil') > 0,
    'twilight radiance orders continuously across sample heights');

const sheet = path.join(out, 'day-night.png');
assert.equal(days.length, 12);
const width = days[0].width, height = days[0].height;
writePng(sheet, width*3, height*4, (x, y) => {
    const frame = days[Math.floor(y/height)*3+Math.floor(x/width)].frame;
    const offset = (y%height*width+x%width)*64+32;
    const s = xyz.map(c => frame.readFloatLE(offset+4*c));
    return toWorking.map(row => displayByte(Math.max(0, row.reduce((sum, value, i) => sum+value*s[i], 0)), exposure));
});
fs.writeFileSync(path.join(out, 'solar-metrics.json'), JSON.stringify({ exposure, failures, rows }, null, 2)+'\n', { flag: 'wx' });
assert.equal(failures.length, 0, failures.join('\n'));
console.log(`PASS ${rows.length} solar disk and twilight frames`);
