from measure import *
from avi import video
from PIL import ImageChops
media=root/'media'
crops={'side':(395,330),'sparse':(530,658),'storms':(170,380)}
def frames():
 records=[];coord=[]
 checked={r['file']:r['sha256'] for r in csv.DictReader(open(old/'FILES.csv',encoding='utf-8-sig'))}
 for k,(x,y0) in crops.items():
  n='q2hd'+k
  b=root/'runs'/n
  a=np.fromfile(b/(k+'.params'),'<u4')[:32]
  raw=(b/(k+'-0.rgb')).read_bytes()
  for tag in ['r18','p7match','q2hd']:
   dest=media/(tag+k+'.png')
   if tag=='q2hd':
    im=Image.frombytes("RGB",(1920,1080),raw)
    assert np.array_equal(np.asarray(im),np.asarray(Image.open(dest)))
    src=b/(k+'-0.rgb');par=b/(k+'.params')
   else:
    src=old/'media'/dest.name
    par=old/('media/r18'+k+'.params' if tag=='r18' else 'runs/p7match'+k+'/'+k+'.params')
    assert all(sha(p)==checked[p.relative_to(old).as_posix()] for p in (src,par))
    if not dest.exists():shutil.copyfile(src,dest)
    assert sha(dest)==sha(src)
    im=Image.open(dest).convert('RGB')
   p=np.fromfile(par,'<u4')[:32];assert set(np.flatnonzero(p!=a))<={5}
   assert im.size==(1920,1080)
   crop=im.crop((x,y0,x+640,y0+360))
   file=media/('crop-'+dest.name)
   crop.save(file)
   assert ImageChops.difference(Image.open(file),crop).getbbox()==None
   records.append(dict(image=dest.name,sha=sha(dest),source=str(src),sourceSHA=sha(src),parameters=str(par),paramSHA=sha(par),steps=p[5],x=x,y=y0,w=640,h=360,crop=file.name,cropSHA=sha(file)))
 write('frames.csv',records)
def to_png(a):
 v=np.maximum(a[...,:3].astype('f4'),0)
 x=np.clip(v*(2.51*v+.03)/(v*(2.43*v+.59)+.14),0,1)
 return Image.fromarray(np.floor(.5+255*np.where(x<.0031308,12.92*x,1.055*x**(1/2.4)-.055)).astype('u1'))
def clips():
 rows=[]
 for s in ('1','6','14'):
  for key in ('w','r'):
   tag='q1'+key+s
   seq8=[to_png(a) for a in seq(tag,key)]
   f=media/(tag+'.png')
   seq8[0].save(f,save_all=True,append_images=seq8[1:],loop=0,duration=125,disposal=0,blend=0)
   movie=Image.open(f);assert movie.n_frames==8
   video(media/(tag+'.avi'),seq8)
   for i,im in enumerate(seq8):
    movie.seek(i)
    assert np.array_equal(np.asarray(im),np.asarray(movie))
    rows.append(dict(run=tag,frame=i,sourceSHA=sha(root/'runs'/tag/f'{key}-{i}.bin'),pixelSHA=hashlib.sha256(im.tobytes()).hexdigest(),apngSHA=sha(f)))
 write('clips.csv',rows)
if __name__=='__main__':frames();clips()

