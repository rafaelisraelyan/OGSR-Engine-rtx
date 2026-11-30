const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { createHash } = require("node:crypto");
const { writePng, displayByte } = require("./png.cjs");

const run = process.argv[2];
assert(run && /^[a-z0-9_-]+$/.test(run), "Expected simple run ID");
const directory = path.join(__dirname, "runs", run), raw = path.join(directory, "raw");
const read = (name) => fs.readFileSync(path.join(raw, name));
const hash = (b) => createHash("sha256").update(b).digest("hex");
const [header, ...rows] = read("sky.csv").toString().trim().split(/\r?\n/);
const columns = header.split(",");
const frames = new Map();
const maxAbs = (values) => Math.max(...values.map(Math.abs));
const rgb = [0, 1, 2];
const lCombined = (value, c) => value[c] + value[8+c] + value[12+c];
const readRay = (b, r) => Array.from({length: 16}, (_, i) => b.readFloatLE(64*r+4*i));
const rayDifference = (a, b, extract) => maxAbs(rgb.map((c) => extract(a, c) - extract(b, c)));
const limits = { panoramaRelativePeak: 0.035, horizonRelativePeak: 0.06, transmissionAbsolute: 0.012 };
const findings = [];
for (const row of rows) {
    const data = Object.fromEntries(row.split(",").map((v, i) => [columns[i], v]));
    const name = data.case;
    const n = +data.rays, w = +data.lut_width, h = +data.lut_height;
    const iw = +data.image_width, ih = +data.image_height;
    const rayBytes = read(name + ".rays.f32"), lut = read(name + ".sky.rgba32f");
    assert.equal(rayBytes.length, 128*n, name);
    assert.equal(lut.length, 128*w*h, name);
    for (let layer = 0; layer < 8; ++layer) {
        for (let i = 0; i < w*h; ++i) {
            const off = 16*(layer*w*h+i);
            for (let c = 0; c < 4; ++c)
                assert(Number.isFinite(lut.readFloatLE(off+4*c)), name);
            if (layer === 3 || layer === 7)
                assert.equal(lut.readFloatLE(off+12), 1, name + " wrong baked branch");
        }
    }
    const errors = { single: 0, multiple: 0, ground: 0, combined: 0, transmission: 0 };
    let peak = 0, squareError = 0, horizonError = 0, sunError = 0, wrapError = 0, horizonT = 0;
    for (let i = 0; i < n; ++i) {
        const direct = readRay(rayBytes, i), lookup = readRay(rayBytes, i+n);
        assert(direct.every(Number.isFinite) && lookup.every(Number.isFinite), name);
        assert(Math.abs(direct[7]-lookup[7]) < 2e-6, name + " ground branch");
        assert(Math.abs(lookup[15] - 1) < 2e-6, name + " validity");
        for (const value of [direct, lookup]) {
            assert(rgb.every((c) => value[c] >= 0 && value[8+c] >= 0 && value[12+c] >= 0));
            assert(rgb.every((c) => value[4+c] >= 0 && value[4+c] <= 1.000001));
        }
        const delta = rayDifference(direct, lookup, lCombined);
        if (i < iw*ih) {
            peak = Math.max(peak, ...rgb.map((c) => lCombined(direct, c)));
            errors.single = Math.max(errors.single, rayDifference(direct, lookup, (v,c) => v[c]));
            errors.multiple = Math.max(errors.multiple, rayDifference(direct, lookup, (v,c) => v[8+c]));
            errors.ground = Math.max(errors.ground, rayDifference(direct, lookup, (v,c) => v[12+c]));
            errors.combined = Math.max(errors.combined, delta);
            errors.transmission = Math.max(errors.transmission, rayDifference(direct, lookup, (v,c) => v[4+c]));
            squareError += delta * delta;
        } else if (i < iw*ih+12) {
            const expectedGround = (i-iw*ih) % 2 === 0 ? 1 : 0;
            assert.equal(direct[7], expectedGround);
            horizonError = Math.max(horizonError, delta);
            horizonT = Math.max(horizonT, rayDifference(direct, lookup, (v,c) => v[4+c]));
        } else if (i < iw*ih+18) {
            sunError = Math.max(sunError, delta);
        } else {
            wrapError = Math.max(wrapError, delta);
        }
    }
    const pair = (start, end) => Number(BigInt(data[end]) - BigInt(data[start]))/Number(data.frequency)*1e3;
    const seam = rayDifference(readRay(rayBytes, 2*n-2), readRay(rayBytes, 2*n-1), lCombined);
    assert(seam < 2e-6, name + " azimuth seam");
    const finding = {
        name, medium: data.medium, heightKm: +data.height_km, sunDegrees: +data.sun_degrees,
        dimensions: [w,h,8], bytes: +data.bytes, allocation: +data.allocation,
        sha256: hash(lut), raySha256: hash(rayBytes), peak, errors,
        panoramaRelativePeak: errors.combined/peak, horizonRelativePeak: horizonError/peak,
        rmseMaxChannel: Math.sqrt(squareError/(iw*ih)), horizonT, sunError, wrapError, seam,
        bakeMs: pair("bake_start", "bake_end"), directMs: pair("direct_start", "direct_end"),
        lookupMs: pair("lookup_start", "lookup_end"),
    };
    findings.push(finding);
    if (w === 192) frames.set(name, { rayBytes, iw, ih, n });
}
const temporal = [];
for (const name of ["twilight_step_sun_192", "twilight_step_height_192"]) {
    const from = frames.get("twilight_192"), to = frames.get(name);
    let peakDelta = 0, lookupDelta = 0, deltaError = 0;
    for (let i = 0; i < from.iw*from.ih; ++i) {
        const a = readRay(from.rayBytes, i), b = readRay(to.rayBytes, i);
        const x = readRay(from.rayBytes, i+from.n), y = readRay(to.rayBytes, i+to.n);
        for (const c of rgb) {
            const direct = lCombined(b,c)-lCombined(a,c);
            const lookup = lCombined(y,c)-lCombined(x,c);
            peakDelta = Math.max(peakDelta, Math.abs(direct));
            lookupDelta = Math.max(lookupDelta, Math.abs(lookup));
            deltaError = Math.max(deltaError, Math.abs(lookup-direct));
        }
    }
    temporal.push({ name, peakDelta, lookupDelta, deltaError });
}
const dependencies = {};
for (const medium of ["earth_ground", "aerosol3"]) {
    const tau = hash(read(medium + ".tau.rgba32f"));
    const multiple = hash(read(medium + "_48.ms.rgba32f"));
    const accepted = require("./reference/accepted-02b2-sha256.json")[medium];
    assert.equal(tau, accepted.tau);
    assert.equal(multiple, accepted.multiple);
    dependencies[medium] = { tau, multiple };
}
assert.notEqual(dependencies.earth_ground.tau, dependencies.aerosol3.tau);
assert.notEqual(dependencies.earth_ground.multiple, dependencies.aerosol3.multiple);
assert.equal(findings.length, 14);
fs.writeFileSync(path.join(directory, "sky-evidence.json"),
    JSON.stringify({ limits, findings, temporal, dependencies }, null, 2) + "\n", { flag: "wx" });
for (const [name, {rayBytes, iw, ih, n}] of frames) {
    if (name.includes("_step_")) continue;
    writePng(path.join(directory, name + ".png"), 5*iw, ih, (x,y) => {
        const panel = Math.floor(x/iw), index = y*iw+x%iw;
        const v = readRay(rayBytes, index+(panel === 3 ? n : 0));
        return rgb.map((c) => displayByte(panel === 0 ? v[c] : panel === 1 ? v[8+c]
            : panel === 4 ? v[4+c] : lCombined(v,c), panel === 4 ? 1 : 12));
    });
}
for (const frame of findings.filter((v) => v.dimensions[0] === 192)) {
    assert(frame.panoramaRelativePeak < limits.panoramaRelativePeak, frame.name + " panorama error");
    assert(frame.horizonRelativePeak < limits.horizonRelativePeak, frame.name + " horizon error");
    assert(frame.errors.transmission < limits.transmissionAbsolute && frame.horizonT < limits.transmissionAbsolute,
        frame.name + " transmission error");
}
console.log(JSON.stringify({ findings, temporal, dependencies }));
