"""Пары кадров P4 и P5. Проверяется совпадение входов и передачи на пиксель."""
from pathlib import Path
import hashlib
import json
import numpy as np
from PIL import Image
from highlights import HOME, Y, load


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def compare(name):
    p4,a,t4,h4 = load('p4lin',name)
    p5,b,t5,h5 = load('p5lin',name)
    assert np.array_equal(p4,p5)
    assert (320,180)==tuple(p4[:2])
    diff = np.abs((a-b)@Y)
    entry = dict(sha4=h4,sha5=h5,params=hashlib.sha256(p4.tobytes()).hexdigest(),
                 tDiff=int(np.count_nonzero(t4.view('<u4')!=t5.view('<u4'))),
                 linearMAE=diff.mean(),linear95=np.quantile(diff,.95),linearMax=diff.max())
    if name in ('side','storms','sparse'):
        left,right = [HOME.parent/'media'/(tag+name+'.png') for tag in ('p4','p5')]
        pair = []
        for path in (left,right):
            with Image.open(path) as im:
                assert im.size==(1920,1080)
                pair.append(np.asarray(im.convert('RGB')))
        delta = np.max(np.abs(pair[0].astype('i2')-pair[1]),axis=-1)
        entry['png'] = dict(sha4=sha(left),sha5=sha(right),changed=float(np.mean(delta>0)),
                            mean=delta.mean(),p95=np.quantile(delta,.95),over3=float(np.mean(delta>3)))
    return entry


if __name__=='__main__':
    result = {k:compare(k) for k in ('side','storms','sparse','partly','mixed','clear','ice')}
    for k,v in result.items():
        print(k,v['tDiff'],v['linear95'],v.get('png',{}).get('over3'))
    report = dict(script=sha(Path(__file__)),highlights=sha(HOME/'highlights.py'),shots=result)
    with (HOME/'p45.json').open('x',encoding='utf-8') as fp:
        json.dump(report,fp,allow_nan=False,indent=2)
