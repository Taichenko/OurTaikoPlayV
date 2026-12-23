"""Bake isolated sprites from the supplied PC build's captured frames, not full backgrounds."""
from pathlib import Path
import cv2 as cv
import numpy as np
root=Path(__file__).resolve().parents[2]
out=root/'port/app/assets/select_nijiiro'
for name,source,rect in [('don','select',(87,685,278,229)),('drum','entry',(52,67,230,191)),('drum_idle','select',(86,68,162,188))]:
    x,y,w,h=rect
    frame=cv.imread(str(root/'docs/pc22'/(source+'.png')))
    assert frame.shape[:2]==(1080,1920)
    roi=frame[y:y+h,x:x+w]
    edge=cv.inRange(roi,(0,0,0),(90,90,90))
    contours,_=cv.findContours(cv.morphologyEx(edge,cv.MORPH_CLOSE,cv.getStructuringElement(cv.MORPH_ELLIPSE,(5,5))),cv.RETR_EXTERNAL,cv.CHAIN_APPROX_SIMPLE)
    alpha=np.zeros_like(edge)
    cv.drawContours(alpha,[max(contours,key=cv.contourArea)],-1,255,-1)
    assert 0.48 < alpha.mean()/255 < .96
    if name=='don':
        b,g,r=cv.split(roi.astype(np.int16))
        alpha[(r>163)&(g>155)&(b<g-24)&(abs(r-g)<55)]=0
    sprite=cv.resize(np.dstack((roi,alpha)),(w//2,h//2),interpolation=cv.INTER_AREA)
    assert cv.imwrite(str(out/('pc_'+name+'.png')),sprite)
