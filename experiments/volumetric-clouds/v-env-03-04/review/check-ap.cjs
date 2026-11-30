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
function csv(buffer) {
    const [header, ...rows] = buffer.toString().replace(/^\uFEFF/, "").trim().split(/\r?\n/);
    const columns = header.split(",");
    return rows.map((row) => Object.fromEntries(row.split(",").map((value,i) => [columns[i],value])));
}
const earthControl = csv(fs.readFileSync(path.join(directory, "cpu-ap-reference.csv")));
const limits = { atlasRadianceAbsolute: .015, atlasTransmissionAbsolute: .011,
    compositionRadiance: 1e-5, compositionTransmission: 1e-5, tauRelativeShort: 1e-4,
    earthLongTauAbsolute: .001, homogeneousAbsolute: 4e-6 };
const channels = ["r", "g", "b"];
const vec = (row, stem) => channels.map((c) => Number(row[stem+"_"+c]));
const norm = (x) => Math.max(...x.map(Math.abs));
const counts = [];
const rows = csv(read("ap.csv"));
for (const row of rows) {
    const name = row.case;
    const w = +row.width, h = +row.height, n = w*h, queries = +row.query_count;
    const rb = read(name + ".ap-rays.f32");
    const tb = read(name + ".ap.rgba32f");
    const params = read(name + ".ap-inputs.f32");
    assert.equal(rb.length, (2*n+queries+2)*64);
    assert.equal(tb.length, +row.atlas_bytes);
    const readRay = (i) => Array.from({length:16},(_,c) => rb.readFloatLE(i*64+c*4));
    const a = (i,c) => tb.readFloatLE(i*16+4*c);
    const atlasPixels = +row.slices * +row.directions;
    for (let dir = 0; dir < +row.directions; ++dir) {
        for (let k = 0; k < +row.slices; ++k) {
            const i = dir*(+row.slices)+k;
            assert.equal(a(atlasPixels+i,3), 1);
            for (let c = 0; c < 3; ++c) {
                assert(Number.isFinite(a(i,c)) && a(i,c) >= 0);
                assert(a(atlasPixels+i,c) >= 0 && (k === 0 || a(atlasPixels+i,c) >= a(atlasPixels+i-1,c)));
            }
        }
    }
    let cl = 0, ct = 0, background = 0;
    for (let i = 0; i < n; ++i) {
        const d = readRay(i), l = readRay(i+n+queries);
        assert(d.every(Number.isFinite) && l.every(Number.isFinite));
        assert(d[15] === 1 && l[15] === 1 && d[7] === l[7]);
        cl = Math.max(cl, norm(d.slice(0,3).map((x,c) => x-l[c])));
        ct = Math.max(ct, norm(d.slice(4,7).map((x,c) => x-l[4+c])));
        if (i < n/4)
            background = Math.max(background, norm(d.map((x,c) => x-l[c])));
    }
    assert.equal(background, 0, name + " sky is applied once");
    const fog = vec(row,"sigma"), fogSource = vec(row,"j"), baseSource = vec(row,"base_j");
    const homogeneous = name.startsWith("dense") || name.startsWith("vacuum");
    const baseExt = name.startsWith("dense") ? [2,2.5,3.25] : [0,0,0];
    function analytic(s) {
        const tau = baseExt.map((v,c) => (v+fog[c])*s);
        const loss = tau.map((v) => -Math.expm1(-v));
        const l = tau.map((v,c) => (baseSource[c]+fogSource[c])*s*(v === 0 ? 1 : loss[c]/v));
        return { l, tau, loss, T: tau.map((v) => Math.exp(-v)) };
    }
    const finite = [];
    let analyticError = 0, shortRelativeTau = 0, analyticLongTau = 0, singleDeficit = 0;
    for (let i = 0; i < queries; ++i) {
        const gpu = readRay(n+i), d = params.readFloatLE(112*(i+1)+12);
        assert(gpu.every(Number.isFinite));
        if (i === queries-1) {
            assert(gpu[15] === 2 && gpu[7] === 0);
            continue;
        }
        assert(gpu[15] === 1 && gpu[7] === (i === 8 ? 0 : 1));
        const exit = i === 8 ? params.readFloatLE(112*(i+1)+8) : d;
        assert(Math.abs(gpu[3]-exit) < 5e-5);
        const entry = { lengthKm: d, exitKm: gpu[3], T: gpu.slice(4,7), tau: gpu.slice(8,11),
            loss: gpu.slice(12,15), radiance: gpu.slice(0,3), geometryVisible: gpu[7] === 1 };
        finite.push(entry);
        if (homogeneous) {
            const ideal = analytic(exit);
            analyticError = Math.max(analyticError,
                norm(ideal.T.map((x,c) => x-entry.T[c])),
                norm(ideal.loss.map((x,c) => x-entry.loss[c])),
                norm(ideal.l.map((x,c) => x-entry.radiance[c])));
            if (i >= 1 && i <= 3)
                shortRelativeTau = Math.max(shortRelativeTau,
                    norm(ideal.tau.map((x,c) => x === 0 ? entry.tau[c] : 1-entry.tau[c]/x)));
        } else if (name === "earth_ground_clear") {
            const reference = earthControl[i], refT = vec(reference,"t"), refL = vec(reference,"l");
            const refTau = refT.map((v) => -Math.log(v));
            const tauError = refTau.map((v,c) => Math.abs(v-entry.tau[c]));
            if (i >= 1 && i <= 3)
                shortRelativeTau = Math.max(shortRelativeTau,...tauError.map((v,c) => v/refTau[c]));
            else
                analyticLongTau = Math.max(analyticLongTau,...tauError);
            singleDeficit = Math.max(singleDeficit,...refL.map((v,c) => v-entry.radiance[c]));
        }
    }
    const ordered = readRay(2*n+queries), blended = readRay(2*n+queries+1);
    const orderedL = norm(ordered.slice(0,3).map((x,c) => x-ordered[8+c]));
    const orderedT = norm(ordered.slice(4,7).map((x,c) => x-ordered[12+c]));
    let overlapWrongSerialError = 0, blendedAnalyticError = 0;
    if (homogeneous) {
        const front = analytic(2), back = analytic(3), full = analytic(5);
        const B = [.23,.31,.43], P = [.7,.2,.09], E = [.11,.05,.13];
        for (let c = 0; c < 3; ++c) {
            const bg = full.l[c]+full.T[c]*B[c];
            const behind = back.l[c]+back.T[c]*B[c];
            const expectedBlend = front.l[c]+front.T[c]*(.35*P[c]+.65*behind);
            const expectedAdd = bg+front.T[c]*E[c];
            blendedAnalyticError = Math.max(blendedAnalyticError, Math.abs(blended[c]-expectedBlend),
                Math.abs(blended[4+c]-expectedAdd), Math.abs(blended[8+c]-bg),Math.abs(blended[12+c]-behind));
            const lossBase = -Math.expm1(-5*baseExt[c]);
            const lossFog = -Math.expm1(-5*fog[c]);
            const serial = (baseExt[c] ? baseSource[c]*lossBase/baseExt[c] : 5*baseSource[c]) +
                Math.exp(-5*baseExt[c])*(fog[c] ? fogSource[c]*lossFog/fog[c] : 5*fogSource[c]);
            overlapWrongSerialError = Math.max(overlapWrongSerialError,Math.abs(serial-full.l[c]));
        }
    }
    if (name === "dense_fog")
        assert(overlapWrongSerialError > .001 && finite[7].T.every((x) => x === 0));
    if (name === "earth_ground_clear") {
        assert(finite[2].loss.every((v) => v > 0));
        assert(finite[1].loss.every((v) => v > 0));
    }
    const time = (s,e) => Number(BigInt(row[e])-BigInt(row[s]))/Number(row.frequency)*1000;
    counts.push({
        name, atlasBytes: +row.atlas_bytes, atlasAllocated: +row.atlas_allocation,
        atlasSha256: hash(tb), rawSha256: hash(rb), finite, orderedL, orderedT, blendedAnalyticError,
        analyticError, shortRelativeTau, analyticLongTau, singleDeficit, overlapWrongSerialError,
        atlasL:cl, atlasT:ct, background,
        bakeMs: time("bake_start","bake_end"), directMs: time("direct_start","direct_end"),
        lookupMs: time("lookup_start","lookup_end"),
    });
    if (name === "earth_ground_clear" || name === "earth_ground_fog" || name === "dense_fog")
        writePng(path.join(directory,name+".png"),3*w,h,(x,y) => {
            const pane = Math.floor(x/w), i = y*w+x%w;
            const d = readRay(i), l = readRay(i+n+queries);
            return [0,1,2].map((c) => displayByte(pane === 0 ? d[c] : pane === 1 ? l[c]
                : 64*Math.abs(d[c]-l[c])));
        });
}
assert.equal(counts.length,6);
fs.writeFileSync(path.join(directory,"ap-evidence.json"),
    JSON.stringify({limits, cases: counts},null,2)+"\n",{flag:"wx"});
for (const c of counts) {
    assert(c.atlasL < limits.atlasRadianceAbsolute && c.atlasT < limits.atlasTransmissionAbsolute,c.name+" atlas");
    assert(c.orderedL < limits.compositionRadiance && c.orderedT < limits.compositionTransmission,c.name+" composition");
    assert(c.analyticError < limits.homogeneousAbsolute && c.blendedAnalyticError < limits.homogeneousAbsolute,c.name+" analytical");
    assert(c.shortRelativeTau < limits.tauRelativeShort && c.analyticLongTau < limits.earthLongTauAbsolute,c.name+" FP64");
    assert(c.singleDeficit < 1e-5,c.name+" combined expected single control");
}
console.log(JSON.stringify(counts.map(({finite,...rest}) => rest)));
