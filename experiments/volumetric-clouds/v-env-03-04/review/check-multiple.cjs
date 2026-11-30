const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const crypto = require("node:crypto");

const run = process.argv[2];
assert(run && /^[a-z0-9_-]+$/.test(run), "Expected a simple run ID");
const folder = path.join(__dirname, "runs", run);
const raw = path.join(folder, "raw");
const hash = (file) => crypto.createHash("sha256").update(fs.readFileSync(file)).digest("hex");
function csv(file) {
    const [header, ...rows] = fs.readFileSync(file, "utf8").replace(/^\uFEFF/, "").trim().split(/\r?\n/);
    const columns = header.split(",");
    return rows.map((line) => Object.fromEntries(line.split(",").map((value, index) => [columns[index], value])));
}
function floats(file, count) {
    const bytes = fs.readFileSync(file);
    assert.equal(bytes.length, 4 * count, file);
    return Array.from({ length: count }, (_, index) => bytes.readFloatLE(4 * index));
}
function sample(data, w, h, height, mu, start, stride) {
    const x = (0.5 + Math.sign(mu) * Math.sqrt(Math.abs(mu)) * 0.5) * (w - 1);
    const y = Math.sqrt(height / 60) * (h - 1);
    const ix = Math.min(Math.floor(x), w - 2);
    const iy = Math.min(Math.floor(y), h - 2);
    const mix = (a, b, t) => a + (b - a) * t;
    return [0, 1, 2].map((c) => {
        const i = (iy * w + ix) * stride + start + c;
        return mix(mix(data[i], data[i + stride], x - ix),
            mix(data[i + w * stride], data[i + (w + 1) * stride], x - ix), y - iy);
    });
}
const norm = (v) => Math.max(...v.map(Math.abs));
function difference(value, reference, key) {
    return norm(value.map((v, c) => v - Number(reference[key + "_" + ["r", "g", "b"][c]])));
}
const thresholds = {
    gpuClosure: 2e-5, cpuClosure: 0.003, cpuSeriesRemainder: 1e-11,
    transferAbsolute: 0.02, radianceAbsolutePerUnitIrradiance: 0.004,
};
const checks = [];
const series = csv(path.join(folder, "cpu-reference.csv"));
const results = csv(path.join(raw, "multiple.csv")).map((row) => {
    const w = Number(row.width), h = Number(row.height);
    const fixture = row.case.slice(0, row.case.lastIndexOf("_"));
    const msFile = path.join(raw, row.case + ".ms.rgba32f");
    const ms = floats(msFile, w * h * 4);
    const diagnostic = floats(path.join(raw, row.case + ".diag.f32"), w * h * 16);
    assert(ms.every(Number.isFinite) && diagnostic.every(Number.isFinite), row.case);
    let maxTransfer = 0, maxClosure = 0, maxIrradiated = 0;
    for (let i = 0; i < w * h; ++i) {
        const m = i * 4, d = i * 16;
        assert.equal(ms[m + 3], 1, row.case);
        assert.equal(diagnostic[d + 15], 1, row.case);
        for (let c = 0; c < 3; ++c) {
            const air = diagnostic[d + c], ground = diagnostic[d + 4 + c], transfer = diagnostic[d + 8 + c];
            assert(air >= 0 && ground >= 0 && transfer >= 0 && 1 - transfer >= Number(row.min_denominator));
            assert(Math.abs(ms[m + c] - (air + ground) / (1 - transfer)) < 1e-7);
            if (Number(row.albedo) === 0) assert.equal(ground, 0);
            if (fixture === "vacuum" || fixture === "absorption") assert.equal(ms[m + c], 0);
            maxTransfer = Math.max(transfer, maxTransfer);
        }
        maxClosure = Math.max(maxClosure, diagnostic[d + 14]);
        maxIrradiated = Math.max(maxIrradiated, diagnostic[d + 3]);
    }
    assert(maxClosure < thresholds.gpuClosure, row.case);
    if (fixture === "zero_irradiance") assert.equal(maxIrradiated, 0);
    if (fixture === "earth_ground") assert(maxIrradiated > 0);
    for (const point of series.filter((point) => point.case === fixture)) {
        const hKm = Number(point.height), mu = Number(point.mu);
        const err = {
            heightKm: hKm, mu, fixture, grid: w,
            transfer: difference(sample(diagnostic, w, h, hKm, mu, 8, 16), point, "f"),
            air: difference(sample(diagnostic, w, h, hKm, mu, 0, 16), point, "air"),
            ground: difference(sample(diagnostic, w, h, hKm, mu, 4, 16), point, "ground"),
            psi: difference(sample(ms, w, h, hKm, mu, 0, 4), point, "psi"),
        };
        checks.push(err);
    }
    const msElapsed = (a, b) => Number(BigInt(b) - BigInt(a)) / Number(row.frequency) * 1000;
    return {
        fixture, width: w, height: h, angularNodes: Number(row.zenith) * Number(row.azimuth),
        viewStepsPerSpan: Number(row.steps), bytes: Number(row.bytes), allocatedBytes: Number(row.allocation),
        sha256: hash(msFile), tauSha256: hash(path.join(raw, fixture + ".tau.rgba32f")),
        maxTransfer, maxClosure, maxIrradiated,
        tauMilliseconds: msElapsed(row.tau_start, row.tau_end), msMilliseconds: msElapsed(row.ms_start, row.ms_end),
    };
});
const earth = results.find((row) => row.fixture === "earth_ground");
assert.equal(earth.tauSha256, "35e443cf311e14d819ed0db6aa88c3db4c5dcda651351dfd942822713ebac150");
assert.equal(series.length, 36);
assert.equal(results.length, 18);
assert.equal(checks.length, 72);
const fine = checks.filter((row) => row.grid === 48);
const peak = (items, field) => Math.max(...items.map((row) => Number(row[field])));
const findings = {
    thresholds, format: "R32G32B32A32_FLOAT", tauDimensions: [512, 128], grids: results,
    checkPoints: checks,
    cpu: {
        maxClosure: peak(series, "closure"), maxSeriesRemainder: peak(series, "series_remainder"),
        peakIsotropicRayleighDifference: peak(series, "iso_delta_rayleigh"),
        peakIsotropicMieDifference: peak(series, "iso_delta_mie"),
        maxRefinementSourceDelta: peak(series, "coarse_source_delta"),
        maxRefinementTransferDelta: peak(series, "coarse_f_delta"),
    },
    fineErrors: {
        psi: peak(fine, "psi"), air: peak(fine, "air"),
        ground: peak(fine, "ground"), transfer: peak(fine, "transfer"),
    },
};
fs.writeFileSync(path.join(folder, "gpu-evidence.json"), JSON.stringify(findings, null, 2) + "\n", { flag: "wx" });
assert(findings.cpu.maxClosure < thresholds.cpuClosure);
assert(findings.cpu.maxSeriesRemainder < thresholds.cpuSeriesRemainder);
assert(findings.fineErrors.transfer < thresholds.transferAbsolute);
assert(findings.fineErrors.psi < thresholds.radianceAbsolutePerUnitIrradiance);
console.log(JSON.stringify({ cpu: findings.cpu, fineErrors: findings.fineErrors }));
