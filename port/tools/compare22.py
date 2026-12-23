from PIL import Image, ImageChops, ImageStat
from pathlib import Path
import sys
root=Path(__file__).resolve().parents[2]/'docs'/'pc22'
for pc,host in [('entry','credit'),('select','select'),('select_diff','select_diff'),('play4','play'),('result','result')]:
    base=Image.open(root/(pc+'.png')).convert('RGB')
    assert base.size==(1920,1080)
    sheet=Image.new('RGB',(960,544))
    sheet.paste(base.resize((960,540),Image.Resampling.LANCZOS),(0,2))
    frames=[sheet]+[Image.open(Path(p)/(host+'.png')).convert('RGB') for p in sys.argv[1:]]
    panel=Image.new('RGB',(640,364*len(frames)))
    for i,f in enumerate(frames):
        assert f.size==(960,544)
        panel.paste(f.resize((640,363),Image.Resampling.LANCZOS),(0,i*364))
    print(host, 'RGB MAE:', *[round(sum(ImageStat.Stat(ImageChops.difference(sheet, f).crop((0,2,960,542))).mean)/3,2) for f in frames[1:]])
    panel.save(root/('compare_'+host+'.png'))
