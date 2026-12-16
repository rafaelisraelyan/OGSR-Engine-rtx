from analysis_b import *
from gallery import media,crops,to_png
from avi import video
def make():
 entries=[];movies=[]
 for k in ('clear','partly','mixed','sparse','side','storms'):
  path=B/('hd'+k)
  pix=(path/(k+'-0.rgb')).read_bytes()
  im=Image.frombytes("RGB",(1920,1080),pix)
  dst=media/('q3b'+k+'.png')
  assert im.size==Image.open(dst).size and Image.open(dst).tobytes()==pix and json.loads((path/'receipt.json').read_bytes())['state']=='PASS'
  x,y0=crops.get(k,(590,230))
  f=media/('crop-'+dst.name);im.crop((x,y0,x+640,y0+360)).save(f)
  assert Image.open(f).tobytes()==im.crop((x,y0,x+640,y0+360)).tobytes()
  entries.append(dict(id=path.name,image=dst.name,crop=f.name,x=x,y=y0,fullSHA=sha(dst),pixelSHA=sha(path/(k+'-0.rgb')),cropSHA=sha(f),paramSHA=sha(path/(k+'.params')),ms=times(path.name,k)[0]['total']))
 for s in ('1','6','14'):
  for key in ('work','r'):
   r=key+s
   seq8=[to_png(get(r,'series',i)) for i in range(8)]
   f=media/('q3b'+r+'.png')
   seq8[0].save(f,save_all=True,append_images=seq8[1:],loop=0,duration=80,disposal=0,blend=0)
   movie=Image.open(f);assert movie.n_frames==8
   video(media/('q3b'+r+'.avi'),seq8)
   for i,im in enumerate(seq8):
    movie.seek(i)
    assert np.array_equal(np.asarray(im),np.asarray(movie))
    movies.append(dict(run=r,frame=i,sourceSHA=sha(B/r/f'series-{i}.bin'),pixelSHA=hashlib.sha256(im.tobytes()).hexdigest(),apngSHA=sha(f)))
 write('frames-b.csv',entries);write('clips-b.csv',movies)
if __name__=='__main__':make()
