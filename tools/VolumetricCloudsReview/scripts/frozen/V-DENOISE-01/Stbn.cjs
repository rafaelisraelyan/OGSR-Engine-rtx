'use strict';

const fs = require('node:fs');
const {createHash} = require('node:crypto');
const size = 32;
const volume = size ** 3;
const radius = 4;
const sigma = 1.5;
const seed = 0x1f83d9ab;

class DensityHeap {
    constructor(order, energy) {
        this.order = order;
        this.energy = energy;
        this.indices = [];
        this.positions = new Int32Array(volume).fill(-1);
    }

    before(a, b) {
        const delta = this.order * (this.energy[a] - this.energy[b]);
        return delta < 0 || (delta === 0 && a < b);
    }

    swap(a, b) {
        const items = this.indices;
        const previous = items[a];
        items[a] = items[b];
        items[b] = previous;
        this.positions[items[a]] = a;
        this.positions[items[b]] = b;
    }

    update(index) {
        const items = this.indices;
        let current = this.positions[index];
        while (current > 0) {
            const parent = (current - 1) >> 1;
            if (!this.before(items[current], items[parent])) break;
            this.swap(current, parent);
            current = parent;
        }
        for (;;) {
            const left = 2 * current + 1;
            if (left >= items.length) break;
            const right = left + 1;
            const child = right < items.length && this.before(items[right], items[left]) ? right : left;
            if (!this.before(items[child], items[current])) break;
            this.swap(current, child);
            current = child;
        }
    }

    add(index) {
        this.positions[index] = this.indices.length;
        this.indices.push(index);
        this.update(index);
    }

    remove(index) {
        const position = this.positions[index];
        const last = this.indices.pop();
        this.positions[index] = -1;
        if (last === index) return;
        this.indices[position] = last;
        this.positions[last] = position;
        this.update(last);
    }

    get top() { return this.indices[0]; }
}

function makeGenerator() {
    const energy = new Int32Array(volume);
    const occupied = new Uint8Array(volume);
    const voids = new DensityHeap(1, energy);
    const clusters = new DensityHeap(-1, energy);
    const kernel = [];
    const weight = distanceSquared => Math.round(32768 * Math.exp(-distanceSquared / (2 * sigma ** 2)));
    for (let y = -radius; y <= radius; ++y)
        for (let x = -radius; x <= radius; ++x)
            kernel.push([x, y, 0, weight(x*x + y*y)]);
    for (let z = -radius; z <= radius; ++z)
        if (z !== 0) kernel.push([0, 0, z, weight(z*z)]);
    for (let index = 0; index < volume; ++index) voids.add(index);
    const target = new Uint16Array(volume * kernel.length);
    for (let index = 0; index < volume; ++index) {
        const x = index & 31, y = (index >> 5) & 31, z = index >> 10;
        kernel.forEach(([dx, dy, dz], tap) => {
            target[index * kernel.length + tap] = ((x + dx) & 31) |
                (((y + dy) & 31) << 5) | (((z + dz) & 31) << 10);
        });
    }
    const weights = kernel.map(tap => tap[3]);
    const set = (index, value) => {
        if (occupied[index] === value) throw new Error('Повторное изменение плотности');
        (value ? voids : clusters).remove(index);
        occupied[index] = value;
        (value ? clusters : voids).add(index);
        const sign = value ? 1 : -1;
        for (let tap = 0; tap < weights.length; ++tap) {
            const neighbor = target[index * weights.length + tap];
            energy[neighbor] += sign * weights[tap];
            (occupied[neighbor] ? clusters : voids).update(neighbor);
        }
    };
    return {occupied, voids, clusters, set};
}

function ranks() {
    let random = seed;
    const advance = () => {
        random ^= random << 13;
        random ^= random >>> 17;
        random ^= random << 5;
        return random >>> 0;
    };
    const prototypeCount = Math.floor(volume / 10);
    const {occupied, voids, clusters, set} = makeGenerator();
    for (let left = prototypeCount; left > 0;) {
        const index = advance() & (volume - 1);
        if (occupied[index] === 0) {
            set(index, 1);
            --left;
        }
    }
    let swaps = 0;
    for (;;) {
        const cluster = clusters.top;
        set(cluster, 0);
        const empty = voids.top;
        set(empty, 1);
        if (cluster === empty) break;
        if (++swaps > volume * 10) throw new Error('Прототип STBN не сошёлся');
    }
    const prototype = occupied.slice();
    const result = Buffer.alloc(volume);
    const quantize = rank => Math.floor(rank * 256 / volume);
    for (let rank = prototypeCount - 1; rank >= 0; --rank) {
        const index = clusters.top;
        result[index] = quantize(rank);
        set(index, 0);
    }
    for (let index = 0; index < volume; ++index)
        if (prototype[index]) set(index, 1);
    // После половины минимальная плотность единиц равносильна максимуму
    // плотности нулей в тороидальном ядре с постоянной полной энергией.
    for (let rank = prototypeCount; rank < volume; ++rank) {
        const index = voids.top;
        result[index] = quantize(rank);
        set(index, 1);
    }
    return {result, swaps};
}

function spectrum(mask) {
    const thresholds = [64, 128, 192];
    const powers = {xy: [], time: []};
    const cosine = new Float64Array(size);
    const sine = new Float64Array(size);
    for (let i = 0; i < size; ++i) {
        cosine[i] = Math.cos(2 * Math.PI * i / size);
        sine[i] = Math.sin(2 * Math.PI * i / size);
    }
    for (const threshold of thresholds) {
        const expected = (threshold / 256) * (1 - threshold / 256);
        let xy = 0, time = 0, xyCount = 0, timeCount = 0;
        for (let z = 0; z < size; ++z) {
            for (const [kx, ky] of [[1,0],[0,1],[1,1],[1,-1],[2,0],[0,2]]) {
                let re = 0, im = 0;
                for (let y = 0; y < size; ++y) for (let x = 0; x < size; ++x) {
                    if (mask[(z * size + y) * size + x] >= threshold) continue;
                    const angle = (kx*x + ky*y) & 31;
                    re += cosine[angle]; im += sine[angle];
                }
                xy += (re*re + im*im) / (size * size * expected);
                ++xyCount;
            }
        }
        for (let pixel = 0; pixel < size * size; ++pixel) {
            for (const k of [1, 2]) {
                let re = 0, im = 0;
                for (let z = 0; z < size; ++z) {
                    if (mask[z * size * size + pixel] >= threshold) continue;
                    re += cosine[(k*z) & 31]; im += sine[(k*z) & 31];
                }
                time += (re*re + im*im) / (size * expected);
                ++timeCount;
            }
        }
        powers.xy.push(xy / xyCount);
        powers.time.push(time / timeCount);
    }
    return {thresholds, powerRelativeToWhite: powers};
}

if (require.main === module) {
    const destination = process.argv[2];
    if (!destination) throw new Error('node Stbn.cjs <stbn.bin>');
    const {result, swaps} = ranks();
    const histogram = new Uint32Array(256);
    for (const rank of result) ++histogram[rank];
    if (!histogram.every(count => count === volume/256))
        throw new Error('Нарушена равномерность распределения рангов');
    const validation = spectrum(result);
    if (![...validation.powerRelativeToWhite.xy,...validation.powerRelativeToWhite.time].every(power => power < 0.65))
        throw new Error('Маска не прошла проверку пространственного и временного спектра');
    const digest = createHash('sha256').update(result).digest('hex');
    fs.writeFileSync(destination,result,{flag:'wx'});
    fs.writeFileSync(destination+'.json',JSON.stringify({size,seed,radius,sigma,swaps,digest,...validation},null,2)+'\n',{flag:'wx'});
}
