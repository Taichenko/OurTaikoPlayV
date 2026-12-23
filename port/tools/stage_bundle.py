"""Restore embedded OTAN textures from the local Windows UnityFS stage bundles."""
import io,struct,sys
from pathlib import Path
import UnityPy
from PIL import Image
src,dst=map(Path,sys.argv[1:3])
for key in sys.argv[3:]:
    env=UnityPy.load(str(src/(key+'.bundle')))
    obj=next(o for o in env.objects if o.type.name=='MonoBehaviour').read_typetree()
    data=bytes(obj['bytes'])
    assert data.startswith(b'OTAN') and data.count(b'TEXR\0\0\0\0')==1
    tex=next(o for o in env.objects if o.type.name=='Texture2D').read().image
    buf=io.BytesIO()
    tex.resize((tex.width//2,tex.height//2),Image.Resampling.LANCZOS).save(buf,'PNG')
    out=dst/(key+'.otanim');out.parent.mkdir(parents=True,exist_ok=True)
    out.write_bytes(data.replace(b'TEXR\0\0\0\0',b'TEXR'+struct.pack('<I',buf.tell())+buf.getvalue(),1))
    print(key,tex.size,buf.tell())
