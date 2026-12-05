'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');
const root = path.resolve(__dirname, '..');
const read = file => JSON.parse(fs.readFileSync(path.join(root, file), 'utf8'));
const provenance = read('SOURCE-PROVENANCE.json');
const layout = read('source-layout.json');
const files = new Set();
for (const item of provenance) {
    const bytes = fs.readFileSync(path.join(root, item.path));
    const actual = createHash('sha256').update(bytes).digest('hex');
    if (actual !== item.sha256) throw new Error(`Повреждён исходник ${item.path}`);
    files.add(item.path);
}
let includes = 0;
for (const [variant, entries] of Object.entries(layout.variants)) {
    for (const [entry, physical] of Object.entries(entries)) {
        if (!files.has(physical)) throw new Error(`Вариант ${variant}: ${physical}`);
        const source = fs.readFileSync(path.join(root, physical), 'utf8');
        for (const [, include] of source.matchAll(/^\s*#\s*include\s*"([^"]+)"/gm)) {
            const relative = path.posix.normalize(path.posix.join(path.posix.dirname(entry), include));
            if (!entries[relative] && !entries[include] && !layout.variants.foundation[include])
                throw new Error(`Нет include ${include} (${variant}/${entry})`);
            ++includes;
        }
    }
}
const cppDirectories = ['source/host', 'source/headers', 'source/modules'];
let cppIncludes = 0;
for (const filename of files) {
    if (!cppDirectories.some(dir => filename.startsWith(dir + '/'))) continue;
    const source = fs.readFileSync(path.join(root, filename), 'utf8');
    for (const [, include] of source.matchAll(/^\s*#\s*include\s*"([^"]+)"/gm)) {
        const candidates = [path.posix.dirname(filename), ...cppDirectories].map(dir => path.posix.normalize(`${dir}/${include}`));
        if (!candidates.some(candidate => files.has(candidate))) throw new Error(`Нет include ${include} (${filename})`);
        ++cppIncludes;
    }
}
console.log(JSON.stringify({logicalSourceEntries: provenance.length, files: files.size,
    archiveManifestMatches: provenance.filter(item => item.entry).length, shaderIncludeDirectives: includes, cppIncludeDirectives: cppIncludes}));
