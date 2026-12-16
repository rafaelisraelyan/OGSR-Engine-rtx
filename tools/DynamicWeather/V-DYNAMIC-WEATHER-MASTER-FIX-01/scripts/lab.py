from run import *
from data import frames,display
from PIL import Image
import numpy as np
def convert(tag):
    folder=Path('runs')/tag
    for line in (folder/'jobs.txt').read_text().splitlines():
        p=line.split();name=p[0]
        for f in folder.glob(name+'-*.rgb'):
            im=Image.frombytes('RGB',tuple(map(int,p[1:3])),f.read_bytes())
            im.save('media/'+tag+name+('-'+f.stem.split('-')[-1] if p[11]=='4' else '')+'.png')
def test(build,name,g=6,s=224):
    rows=[job('s'+str(i),i,768,432,steps=s,flags=512,pitch=.34,yaw=0,sun=(19 if i==14 else 41),cap=3) for i in [1,3,6,13,14,23]]
    rows+=[job('p',14,960,540,steps=160,n=12,warm=4,flags=513,route=1,cap=0)]
    run(build,name,rows,grid=g)
    convert(name)
    print((Path('runs')/name/'p.csv').read_text().splitlines()[-1])
