from PIL import Image
import io,struct
def chunk(tag,data):
    return tag+struct.pack('<I',len(data))+data+(b'\0' if len(data)%2 else b'')
def video(path,images):
    # RIFF AVI/MJPEG и индекс каждого кадра. PNG остаётся без потерь.
    frames=[]
    for im in images:
        b=io.BytesIO();im.save(b,'JPEG',quality=96,subsampling=0);frames.append(b.getvalue())
    w,h=images[0].size;count=len(images);size=max(map(len,frames));fps=12
    main=struct.pack('<14I',round(1000000/fps),size*fps,0,16,count,0,1,size,w,h,0,0,0,0)
    head=struct.pack('<4s4sIHH8I4h',b'vids',b'MJPG',0,0,0,0,1,fps,0,count,size,0xffffffff,0,0,0,w,h)
    fmt=struct.pack('<IiiHH4sIiiII',40,w,h,1,24,b'MJPG',w*h*3,0,0,0,0)
    hdrl=chunk(b'LIST',b'hdrl'+chunk(b'avih',main)+chunk(b'LIST',b'strl'+chunk(b'strh',head)+chunk(b'strf',fmt)))
    movie=b'movi';idx=b''
    for f in frames:
        idx+=struct.pack('<4sIII',b'00dc',16,len(movie),len(f))
        movie+=chunk(b'00dc',f)
    path.write_bytes(chunk(b'RIFF',b'AVI '+hdrl+chunk(b'LIST',movie)+chunk(b'idx1',idx)))
    buf=path.read_bytes()
    assert len(buf)==struct.unpack_from('<I',buf,4)[0]+8
    for i in range(count):
        tag,fl,off,n=struct.unpack_from('<4sIII',buf,len(buf)-len(idx)+i*16)
        start=buf.index(b'movi')+off+8
        assert buf[start:start+n]==frames[i]
        Image.open(io.BytesIO(buf[start:start+n])).verify()
