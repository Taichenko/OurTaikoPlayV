"""Regression: host and Vita3K must sample the undistorted original strip at 1:1."""
from pathlib import Path
import cv2 as cv
import numpy as np
from zipfile import ZipFile
root = Path(__file__).resolve().parents[2]
with ZipFile(root/'dist/OurTaikoPlayV.vpk') as package:
    strip = cv.imdecode(np.frombuffer(package.read('data/skin/song_select/box/background/0.png'),np.uint8),cv.IMREAD_COLOR)
assert strip.shape == (540,1440,3)
assert cv.absdiff(strip[:,480:],strip[:,:-480]).mean() < .01
phase={}
for name in ('select','select_diff','v_select','v_scroll','v_diff'):
    frame=cv.imread(str(root/'docs/pc23'/(name+'.png')))
    assert frame.shape == (544,960,3)
    roi=frame[320:530,800:955]
    err,_,(x,y),_=cv.minMaxLoc(cv.matchTemplate(strip,roi,cv.TM_SQDIFF_NORMED))
    phase[name]=(x-800)%480
    print(name,phase[name],y,err)
    assert y==318 and err<1e-5
assert 55 <= (phase['v_scroll']-phase['v_select'])%480 <= 80
