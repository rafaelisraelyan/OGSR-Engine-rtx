from pathlib import Path
import numpy as np
from PIL import Image
def frames(folder,name):
    f=Path(folder)
    row=next(x.split() for x in (f/'jobs.txt').read_text().splitlines() if x.split()[0]==name)
    w,h=map(int,row[1:3])
    for bin in sorted(f.glob(name+'-*.bin'),key=lambda x:int(x.stem.split('-')[-1])):
        buf=np.fromfile(bin,'<f4')
        assert len(buf)==w*h*12 and np.isfinite(buf).all()
        yield bin,buf[:4*w*h].reshape(h,w,4),buf[4*w*h:].reshape(h,w,8)
def display(c):
    v=np.maximum(c[...,:3],0)
    # Отображение линейного RGB. Один оператор для всей матрицы.
    t=np.clip((v*(2.51*v+.03))/(v*(2.43*v+.59)+.14),0,1)
    return Image.fromarray(np.rint(255*np.where(t<=.0031308,12.92*t,1.055*t**(1/2.4)-.055)).astype('uint8'))
if __name__=='__main__':
    import sys
    for name in sys.argv[2:]:
        for f,c,m in frames(sys.argv[1],name):
            print(f,c[:,:,:3].mean((0,1)),np.percentile(m[:,:,3],[0,10,50,90,100]),m[:,:,6].max())
            display(c).save(f.with_suffix('.png'))
