const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { displayByte, writePng } = require('./png.cjs');

const run = process.argv[2];
assert(/^[a-z0-9_-]+$/.test(run));
const out = path.join(__dirname, 'runs', run), raw = path.join(out, 'raw');
const read = name => fs.readFileSync(path.join(raw, name));
const [header, ...lines] = read('celestial.csv').toString().trim().split(/\r?\n/);
const keys = header.split(','), channels = [0,1,2];
const cases = [], portraits = [], failures = [];
const check = (condition, label) => { if (!condition) failures.push(label); };

for (const line of lines) {
    const cells = line.split(',');
    const row = Object.fromEntries(keys.map((key, index) => [key, cells[index]]));
    const w = +row.width, h = +row.height, n = w*h;
    const bytes = read(row.case+'.celestial.f32');
    assert.equal(bytes.length, (5*n+2+4096)*64, row.case);
    const packed = read(row.case+'.input.f32');
    const moonTOA = channels.map(c => packed.readFloatLE((2*28+24+c)*4));
    const pixel = (index, component) => bytes.readFloatLE((index*16+component)*4);
    const energy = [0,0,0], clearEnergy = [0,0,0];
    let finite = true, visible = 0, maxScatter = 0, consistent = true;
    for (let i = 0; i < bytes.length; i += 4) {
        const x = bytes.readFloatLE(i);
        finite &&= Number.isFinite(x) && x >= 0;
    }
    for (let y = 0; y < h; ++y) {
        const top = Math.PI*(.5-y/h*.75), bottom = top-Math.PI*.75/h;
        const omega = (Math.sin(top)-Math.sin(bottom))*2*Math.PI/w;
        const el = (top+bottom)/2;
        for (let x = 0; x < w; ++x) {
            const p = y*w+x, az = ((x+.5)/w-.5)*2*Math.PI;
            const cos = Math.cos(el)*(Math.cos(az)*row.moon_x+Math.sin(az)*row.moon_z)+Math.sin(el)*row.moon_y;
            visible += pixel(4*n+p, 3);
            for (const c of channels) {
                const lunar = pixel(4*n+p,c), clear = pixel(4*n+p,8+c);
                const atmosphere = pixel(2*n+p,12+c);
                const sunOnly = Math.fround(pixel(2*n+p,c)+pixel(n+p,c));
                const expected = Math.fround(sunOnly+Math.fround(atmosphere+lunar));
                consistent &&= pixel(2*n+p,8+c) === expected && lunar <= clear+1e-8;
                maxScatter = Math.max(maxScatter, atmosphere);
                energy[c] += lunar*omega*cos;
                clearEnergy[c] += clear*omega*cos;
            }
        }
    }
    const landmark = +row.pick_y*w + +row.pick_x;
    const reference = channels.map(c => pixel(5*n+1,c));
    const sky = channels.map(c => pixel(3*n+landmark,c)+pixel(3*n+landmark,8+c));
    check(finite && consistent, `${row.case} linear sum and extinction`);
    check(channels.every(c => Math.abs(reference[c]-sky[c]) <= 5e-10+.025*reference[c]), `${row.case} lunar sky/AP`);
    if (row.case.startsWith('lunar_phase_')) {
        check(maxScatter === 0, `${row.case} vacuum scattering`);
        check(channels.every(c => Math.abs(energy[c]-moonTOA[c]) <= 2e-9+.025*moonTOA[c]), `${row.case} reflected lunar irradiance`);
        const phase = +row.case.at(-1), image = bytes.subarray((5*n+2)*64);
        let side = 0, total = 0;
        for (let y = 0; y < 64; ++y) for (let x = 0; x < 64; ++x) {
            const l = image.readFloatLE((y*64+x)*64);
            side += (x-31.5)*l;
            total += l;
        }
        if (phase === 0) check(total < 1e-10, 'new moon is dark');
        if (phase === 2 || phase === 6) check(side*(phase === 2 ? 1 : -1) > 0, `${row.case} terminator orientation`);
        portraits.push(image);
    } else if (+row.moon_y < -Math.sin(+row.moon_radius+.002)) {
        check(visible === 0 && energy.every(v => v === 0), `${row.case} planetary disk occlusion`);
    }
    const ms = key => Number(BigInt(row[key+'_end'])-BigInt(row[key+'_start']))*1000/Number(row.frequency);
    cases.push({ case: row.case, moonElevation: Math.asin(+row.moon_y)*180/Math.PI, sunElevation: +row.elevation_deg,
        fraction: +row.moon_fraction, lambert: +row.moon_lambert, visible, maxScatter, energy, clearEnergy, moonTOA,
        lunarBakeMs: ms('moon_bake'), lunarLookupMs: ms('moon_lookup'), lunarDiskMs: ms('moon_disk') });
}
check(cases.some(x => x.case.startsWith('lunar_time_') && x.sunElevation > 0 && x.moonElevation > 0 && x.visible > .99),
    'time sequence contains simultaneous Sun and Moon');
assert.equal(portraits.length, 8);
writePng(path.join(out, 'lunar-phases.png'), 256, 128, (x,y) => {
    const image = portraits[Math.floor(y/64)*4+Math.floor(x/64)];
    const i = (y%64*64+x%64)*64;
    const l = displayByte(image.readFloatLE(i+4),12);
    return [l,l,l];
});
fs.writeFileSync(path.join(out, 'lunar-gpu-metrics.json'), JSON.stringify({ failures, cases }, null, 2)+'\n', { flag: 'wx' });
assert.equal(failures.length, 0, failures.join('\n'));
console.log(`PASS ${cases.length} lunar GPU frames`);
