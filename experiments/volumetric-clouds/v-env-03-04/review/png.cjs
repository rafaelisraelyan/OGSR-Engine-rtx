const fs = require("node:fs");
const { deflateSync } = require("node:zlib");

function crc32(bytes) {
    let crc = 0xffffffff;
    for (const byte of bytes) {
        crc ^= byte;
        for (let i = 0; i < 8; ++i)
            crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
    }
    return (crc ^ 0xffffffff) >>> 0;
}

function chunk(type, bytes) {
    const data = Buffer.concat([Buffer.from(type), bytes]);
    const header = Buffer.alloc(4), footer = Buffer.alloc(4);
    header.writeUInt32BE(bytes.length);
    footer.writeUInt32BE(crc32(data));
    return Buffer.concat([header, data, footer]);
}

function writePng(file, width, height, pixel) {
    const header = Buffer.alloc(13);
    header.writeUInt32BE(width);
    header.writeUInt32BE(height, 4);
    header[8] = 8;
    header[9] = 2;
    const stride = 1+width*3;
    const rgb = Buffer.alloc(stride*height);
    for (let y = 0; y < height; ++y)
        for (let x = 0; x < width; ++x)
            rgb.set(pixel(x, y), stride*y+1+x*3);
    fs.writeFileSync(file, Buffer.concat([
        Buffer.from("89504e470d0a1a0a", "hex"), chunk("IHDR", header),
        chunk("sRGB", Buffer.of(0)), chunk("IDAT", deflateSync(rgb)), chunk("IEND", Buffer.alloc(0)),
    ]), { flag: "wx" });
}

function displayByte(linear, exposure = 12) {
    const v = linear * exposure / (1 + linear * exposure);
    const srgb = v <= 0.0031308 ? 12.92 * v : 1.055 * Math.pow(v, 1/2.4) - 0.055;
    return Math.round(255 * Math.max(0, Math.min(1, srgb)));
}

module.exports = { writePng, displayByte };
