#!/usr/bin/env python3
"""Lossless export of EXISTING celestial GPU captures. No build/GPU/git writes.

Python 3.10+. Export input files are read-only; output must be a NEW directory.
The expected byte hashes come from the published 9247612... review indexes.
This program DOES NOT qualify the renderer or replace independent analysis.
"""
from __future__ import annotations
import argparse
import base64
import csv
import gzip
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import sys

PIN = '9247612b6a8d483cc178c314b6a1423f4b830f4f'
INDEX_BLOBS = {
    'MANIFEST.tsv': 'c1f0908e567a03d45932311a232656e9b7489212',
    'NOT_PUBLISHED.tsv': '0d77a62a9215e6342773453bc8f543f0c2acee33',
    'RAW_ALIASES.csv': '07d00d4ce72e6d4b75beb8a6979ec0d70a167d61',
}
CHUNK = 24 * 1024  # bytes of compressed data; each text file stays small

def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()

def git_blob(data: bytes) -> str:
    return hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()

def safe(root: Path, relative: str) -> Path:
    p = PurePosixPath(relative.replace('\\', '/'))
    if p.is_absolute() or '..' in p.parts or not p.parts:
        raise ValueError(f'Unsafe relative path: {relative}')
    candidate = (root / str(p)).resolve()
    if not candidate.is_relative_to(root.resolve()):
        raise ValueError(f'Path escapes source root: {relative}')
    return candidate

def rows(data: bytes, delimiter: str = ',') -> list[dict[str, str]]:
    return list(csv.DictReader(io.StringIO(data.decode('utf-8-sig')), delimiter=delimiter))

class Evidence:
    def __init__(self, root: Path, index: Path):
        self.root = root.resolve()
        self.expected: dict[str, tuple[int, str]] = {}
        self.aliases: dict[str, str] = {}
        tables = {}
        for name, blob in INDEX_BLOBS.items():
            b = (index / name).read_bytes()
            if git_blob(b) != blob:
                raise ValueError(f'{name}: not the exact index from commit {PIN}')
            tables[name] = b
        for row in rows(tables['MANIFEST.tsv'], '\t'):
            path = row['git_path_relative_to_checkpoint']
            if path.startswith('review/'):
                self._put(path[7:], int(row['bytes']), row['sha256'])
        marker = 'V-ENV-03-04-CELESTIAL-BATCH/'
        for row in rows(tables['NOT_PUBLISHED.tsv'], '\t'):
            p = row['local_path'].replace('\\', '/')
            if marker in p:
                key = p.split(marker, 1)[1]
                # PATH_ADAPTED scripts are not exported by this task.
                if key not in self.expected:
                    self._put(key, int(row['bytes']), row['sha256'])
        for row in rows(tables['RAW_ALIASES.csv']):
            p, c = row['Path'], row['Canonical']
            self.aliases[p] = c
            self._put(p, int(row['Bytes']), row['SHA256'])

    def _put(self, name: str, size: int, digest: str) -> None:
        value = (size, digest.lower())
        if name in self.expected and self.expected[name] != value:
            raise ValueError(f'Conflicting pinned hashes: {name}')
        self.expected[name] = value

    def read(self, name: str) -> bytes:
        if name not in self.expected:
            raise ValueError(f'No pinned hash: {name}')
        physical, seen = name, set()
        while not safe(self.root, physical).is_file():
            if physical in seen or physical not in self.aliases:
                raise FileNotFoundError(f'Missing existing payload: {name} (resolved {physical})')
            seen.add(physical)
            physical = self.aliases[physical]
        b = safe(self.root, physical).read_bytes()
        size, digest = self.expected[name]
        if len(b) != size or sha(b) != digest:
            raise ValueError(f'Original bytes do not match pinned publication: {name}')
        return b

def select_frames(e: Evidence) -> dict[str, list[dict[str, str]]]:
    selected = {}
    def choose(run: str, names: list[str]) -> list[dict[str,str]]:
        table = rows(e.read(f'runs/{run}/raw/celestial.csv'))
        lookup = {r['case']: r for r in table}
        if len(lookup) != len(table):
            raise ValueError(f'{run}: duplicate frame IDs')
        missing = [n for n in names if n not in lookup]
        if missing:
            raise ValueError(f'{run}: unknown requested captures: {missing}')
        return [lookup[n] for n in names]
    selected['b-solar-buildfix'] = choose('b-solar-buildfix', [
        'vacuum_clear_disk_160', 'vacuum_clear_disk_320',
        'vacuum_half_160', 'vacuum_half_320', 'vacuum_hidden_160',
        'earth_ground_half_160',
    ])
    selected['c-lunar'] = choose('c-lunar', [f'lunar_phase_{i}' for i in range(8)])
    table = rows(e.read('runs/c-lunar/raw/celestial.csv'))
    real = [r for r in table if r['case'].startswith('lunar_time_')]
    tests = [lambda r: float(r['sun_y']) > 0 and float(r['moon_y']) > 0,
             lambda r: float(r['sun_y']) < 0 and float(r['moon_y']) > 0]
    for test in tests:
        match = next((r for r in real if test(r)), None)
        if match is None:
            raise ValueError('Missing pre-existing simultaneous/day-night lunar fixture')
        if match not in selected['c-lunar']:
            selected['c-lunar'].append(match)
    selected['d-unified'] = choose('d-unified', [
        'stars_vacuum_160', 'stars_vacuum_320', 'stars_seek_160',
        'stars_masked_160', 'stars_occulted_160', 'unified_840',
        'deep_night', 'moonlit_twilight',
    ])
    return selected

def add_bytes(prepared: dict[str,bytes], entries: list[dict], name: str, raw: bytes) -> None:
    compressed = gzip.compress(raw, compresslevel=9, mtime=0)
    assert gzip.decompress(compressed) == raw
    key = f'{len(entries):03d}'
    parts = []
    for i, start in enumerate(range(0, len(compressed), CHUNK)):
        path = f'payload/{key}-{i:03d}.b64'
        encoded = base64.encodebytes(compressed[start:start+CHUNK])
        prepared[path] = encoded
        parts.append({'path':path, 'bytes':len(encoded), 'sha256':sha(encoded)})
    entries.append({'original_path':name, 'bytes':len(raw), 'sha256':sha(raw),
                    'git_blob':git_blob(raw), 'gzip_bytes':len(compressed),
                    'gzip_sha256':sha(compressed), 'chunks':parts})

def export(args: argparse.Namespace) -> None:
    if args.out.exists():
        raise FileExistsError('Output exists; refuse to overwrite')
    evidence = Evidence(args.root, args.index_dir)
    selection = select_frames(evidence)
    prepared: dict[str,bytes] = {}
    entries: list[dict] = []
    frame_index = []
    for run, frames in selection.items():
        add_bytes(prepared, entries, f'runs/{run}/raw/celestial.csv', evidence.read(f'runs/{run}/raw/celestial.csv'))
        for r in frames:
            prefix = f"runs/{run}/raw/{r['case']}"
            raw = evidence.read(prefix+'.celestial.f32')
            n = int(r['width'])*int(r['height'])
            groups, tail, inputs = (3,1,224) if run.startswith('b-') else ((5,4098,448) if run=='c-lunar' else (6,4098,448))
            if len(raw) != (groups*n+tail)*64:
                raise ValueError(f'Unexpected record layout: {prefix}')
            inp = evidence.read(prefix+'.input.f32')
            if len(inp) != inputs:
                raise ValueError(f'Unexpected input ABI: {prefix}')
            add_bytes(prepared,entries,prefix+'.celestial.f32',raw)
            add_bytes(prepared,entries,prefix+'.input.f32',inp)
            frame_index.append({'run':run,'case':r['case'],'width':int(r['width']),'height':int(r['height'])})
    manifest={'source_commit':PIN,'operation':'byte-preserving repack of existing captures; NO GPU rerun',
              'status':'INDEPENDENT GPU REVIEW PENDING','frames':frame_index,'entries':entries}
    prepared['MANIFEST.json'] = (json.dumps(manifest,ensure_ascii=False,indent=2)+'\n').encode()
    total = sum(map(len,prepared.values()))
    if total > args.max_output_mib*1024*1024:
        raise ValueError(f'Repacked text is {total} bytes, above requested cap; no output written')
    args.out.mkdir(parents=True,exist_ok=False)
    for name,b in prepared.items():
        p=safe(args.out,name);p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b)
    verify(args.out)
    print(f'EXPORT: {len(frame_index)} captures; {len(entries)} original files; {total} text bytes.')

def verify(root: Path) -> None:
    manifest=json.loads((root/'MANIFEST.json').read_text(encoding='utf-8'))
    if manifest.get('source_commit') != PIN:
        raise ValueError('Unexpected source commit')
    seen=set()
    for entry in manifest['entries']:
        name=entry['original_path']
        if name in seen: raise ValueError(f'Duplicate entry: {name}')
        seen.add(name)
        chunks=[]
        for part in entry['chunks']:
            b=safe(root,part['path']).read_bytes()
            if len(b)!=part['bytes'] or sha(b)!=part['sha256']:
                raise ValueError(f'Corrupt text chunk: {part["path"]}')
            chunks.append(base64.b64decode(b''.join(b.split()),validate=True))
        compressed=b''.join(chunks)
        if len(compressed)!=entry['gzip_bytes'] or sha(compressed)!=entry['gzip_sha256']:
            raise ValueError(f'Corrupt gzip stream: {name}')
        b=gzip.decompress(compressed)
        if len(b)!=entry['bytes'] or sha(b)!=entry['sha256'] or git_blob(b)!=entry['git_blob']:
            raise ValueError(f'Round-trip changed source bytes: {name}')
    print(f'VERIFIED {len(seen)} complete byte-identical payloads. This is packaging validation, not a rendering PASS.')

def main() -> None:
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest='command',required=True)
    e=sub.add_parser('export');e.add_argument('--root',type=Path,required=True,help='Existing full original celestial evidence directory')
    e.add_argument('--index-dir',type=Path,required=True,help='review/ metadata from exact published commit')
    e.add_argument('--out',type=Path,required=True,help='NEW output directory')
    e.add_argument('--max-output-mib',type=float,default=8.0,help='Safety cap only, not a storage-policy exemption')
    v=sub.add_parser('verify');v.add_argument('directory',type=Path)
    args=p.parse_args()
    try:
        if args.command=='export': export(args)
        else: verify(args.directory)
    except (OSError,ValueError,KeyError,AssertionError) as err:
        print(f'ERROR: {err}',file=sys.stderr);raise SystemExit(1)
if __name__=='__main__': main()
