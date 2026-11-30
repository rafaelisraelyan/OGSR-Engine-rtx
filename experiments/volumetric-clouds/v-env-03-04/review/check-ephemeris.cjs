const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const directory = path.join(__dirname, 'runs', process.argv[2] || 'c-ephemeris');
const rad = Math.PI/180;
const vec = (az, el) => [Math.cos(el*rad)*Math.sin(az*rad), Math.sin(el*rad), Math.cos(el*rad)*Math.cos(az*rad)];
const dot = (a, b) => a.reduce((s, x, i) => s+x*b[i], 0);
const subtract = (a, b, scale = 1) => a.map((x, i) => x-b[i]*scale);
const unit = a => a.map(x => x/Math.hypot(...a));
const angle = (a, b) => Math.acos(Math.max(-1, Math.min(1, dot(a, b))))/rad;
const tangent = (light, center) => unit(subtract(light, center, dot(center, light)));
const limits = { angleDeg: .6, rangeFraction: .02, phaseFraction: .015, limbDeg: 3, riseSetMinutes: 8 };
const reference = name => {
    const json = JSON.parse(fs.readFileSync(path.join(__dirname, 'reference', name+'.json'), 'utf8'));
    assert(json.result.includes('$$SOE') && !json.error, name);
    return json.result.split('$$SOE')[1].split('$$EOE')[0].trim().split('\n').map(line => line.trim().split(',').map(cell => cell.trim()));
};
const rows = fs.readFileSync(path.join(directory, 'lunar_ephemeris_test.csv'), 'utf8').trim().split(/\r?\n/).slice(1)
    .map(line => { const [sample, ...v] = line.split(','); return { sample, v: v.map(Number) }; });
const solar = reference('sun-cycle');
const maximum = { angleDeg: 0, rangeFraction: 0, phaseFraction: 0, limbDeg: 0, riseSetMinutes: 0 };
const crossings = [];
const phaseBins = new Set();
const failures = [];
const observations = [];
for (const sample of ['cycle', 'day']) {
    const jpl = reference('moon-'+sample);
    const ours = rows.filter(row => row.sample === sample).map(row => row.v);
    assert.equal(ours.length, jpl.length);
    let previous;
    for (let i = 0; i < jpl.length; ++i) {
        const [offset, x, y, z, sx, sy, sz, range, fraction, elongation, gameFraction] = ours[i];
        const [az, el, illum, km] = jpl[i].slice(3, 7).map(Number);
        const moon = vec(az, el), model = [x, y, z];
        const errors = { angleDeg: angle(moon, model), rangeFraction: Math.abs(range/km-1), phaseFraction: Math.abs(fraction-illum/100) };
        if (sample === 'cycle') {
            assert.equal(jpl[i][0], solar[i][0]);
            const [sa, se, sr] = solar[i].slice(3, 6).map(Number);
            const sun = vec(sa, se);
            const sunAtMoon = unit(subtract(sun, moon, km/sr));
            if (illum >= 2 && illum <= 98) errors.limbDeg = angle(tangent(sunAtMoon, moon), tangent([sx,sy,sz], model));
            phaseBins.add((Math.round(elongation/(Math.PI/4))+8)%8);
        } else if (previous && Math.sign(previous.el) !== Math.sign(el)) {
            const referenceMinute = offset-10+10*(-previous.el)/(el-previous.el);
            const interpolated = offset-10+10*(-previous.y)/(y-previous.y);
            crossings.push({ type: el > previous.el ? 'rise' : 'set', referenceMinute, interpolated });
            errors.riseSetMinutes = Math.abs(referenceMinute-interpolated);
        }
        previous = { el, y };
        for (const [key, value] of Object.entries(errors)) {
            maximum[key] = Math.max(maximum[key], value);
            if (!(value <= limits[key])) failures.push(`${sample} ${i} ${key} ${value}`);
        }
        observations.push({ sample, offset, timestamp: jpl[i][0], az, el, illum, ...errors, gameFraction });
    }
}
assert.equal(phaseBins.size, 8);
assert.deepEqual(crossings.map(x => x.type).sort(), ['rise', 'set']);
fs.writeFileSync(path.join(directory, 'lunar-reference-metrics.json'), JSON.stringify({ maximum, limits, crossings, failures, observations }, null, 2)+'\n', { flag: 'wx' });
assert.equal(failures.length, 0, failures.join('\n'));
console.log(`PASS ${observations.length} Horizons observations, 8 phases and 2 horizon crossings`);
