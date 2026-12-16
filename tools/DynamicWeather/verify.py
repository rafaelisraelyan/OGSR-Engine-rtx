"""Проверка экспорта без создания устройства D3D12."""
import ast, csv, hashlib, re
from pathlib import Path
root=Path(__file__).resolve().parent
f=root/'V-DYNAMIC-WEATHER-MASTER-FIX-03'
def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
def check(condition, message):
    if not condition: raise ValueError(str(message))
files={}
for row in (root/'SHA256SUMS').read_text(encoding='utf8').splitlines():
    h,name=row.split('  ',1)
    p=root/name
    check(p.resolve().is_relative_to(root) and sha(p)==h,p)
    files[p]=h
    if p.suffix=='.py':ast.parse(p.read_bytes(),filename=name)
    if p.suffix in ('.h','.cpp','.hlsl','.hlsli'):
        for inc in re.findall(r'^\s*#include\s+"([^"]+)"',p.read_text(encoding='utf-8-sig'),re.M):
            check(any((folder/inc).is_file() for folder in (p.parent,p.parent/'stand')),inc)
    if p.suffix=='.md':
        for link in re.findall(r'\]\(([^)]+)\)',p.read_text(encoding='utf-8-sig')):
            if not link.startswith(('http','#')):check((p.parent/link.split('#')[0]).exists(),(name,link))
for row in csv.DictReader((f/'data/products.csv').open(encoding='utf-8-sig')):
    if row['kind']=='source':check(files[f/row['file']]==row['SHA256'],row)
check(sha(f/'light/slab.bin')=='558f9e2999d504bb3c39693f1a0b27c44b8021ed47193dd8dba401304f9ae68d','LUT')
print(len(files),'OK')
