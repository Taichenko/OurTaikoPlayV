"""Compares the frames of port/app/tests/curtain_test.c with what Unity makes of SongTransition at 960x544.

The reference is worked out here from the skin's own files, not from anything baked for the port: uGUI
quads read bilinearly without mipmaps, mixed in linear light (ProjectSettings: m_ActiveColorSpace 1), and
TextMesh Pro's mobile SDF shader over exact distances to the glyphs' outlines.

  curtain_check.py <frames dir> <title> <subtitle> <title font> <subtitle font> [--save <dir>]
"""
import os
import re
import sys
import numpy as np
from PIL import Image,ImageDraw,ImageFont
import curtain_bake as cb  # its decode, encode and bilinear read
R='ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics/global/rainbow_transition/'
L=lambda n:cb.load(R+n)
bg,top,sheet,cl,cr,hint=[L(n+'.png') for n in('rainbow_bg','rainbow_bg_top','rainbow_bg_bottom','chara_left','chara_right','chara_center')]
T={}
txt=open('ref/OurTaikoPlay/Assets/OurTaiko/Animations/loading_song.txt').read()
for m in re.finditer(r'\["([^"]+)"\] = \{\n((?:\s*\{[^}]*\},?\n)+)',txt):
    T[m[1]]=np.array([[float(v) for v in r.split(',')] for r in re.findall(r'\{([^}]*)\}',m[2])])
F=dict(tx=1,ty=2,sx=3,sy=4,a=5)
get=lambda t,f,k:float(np.interp(f,T[t][:,0],T[t][:,F[k]]))
W,H=960,544
def quad(dst,tex,cx,cy,w,h,a,add=False):
    if a<=.002: return
    x,y,w,h=cx/2-w/4,cy/2-h/4+2,w/2,h/2
    p=cb.place(tex,x,y,w,h,0,0,W,H); al=p[...,3:]*a
    dst[:]=np.minimum(1,dst+p[...,:3]*al) if add else dst*(1-al)+p[...,:3]*al
def text(dst,s,cy,size,a,font,asc,desc):
    if a<=.002 or not s: return
    from fontTools.ttLib import TTFont
    K=16; em=size/2*K
    ft=ImageFont.truetype(font,int(round(em)),layout_engine=ImageFont.Layout.BASIC)
    tt=TTFont(font); cm=tt.getBestCmap(); hm=tt['hmtx']; up=tt['head'].unitsPerEm
    adv=[hm[cm[ord(c)]][0]/up*size/2 for c in s]; pen=480-sum(adv)/2
    base=cy/2+2+(asc+desc)/2/64*size/2
    for c,ad in zip(s,adv):
        m=8; x0=int(np.floor(pen))-m; y0=int(np.floor(base-size*.6))-m; w=int(size)+2*m; h=int(size)+2*m
        im=Image.new('L',(w*K,h*K)); ImageDraw.Draw(im).text(((pen-x0)*K,(base-y0)*K),c,fill=255,font=ft,anchor='ls')
        ins=np.asarray(im)>127
        if ins.any():
            # distance at pixel centres to the edge, brute force over edge points
            e=ins^np.roll(ins,1,0)|ins^np.roll(ins,1,1); ey,ex=np.nonzero(e); ey=(ey)/K; ex=(ex)/K
            gy,gx=np.mgrid[0:h,0:w]+.5
            d=np.sqrt(((gx.reshape(-1,1)-ex)**2+(gy.reshape(-1,1)-ey)**2).min(1)).reshape(h,w)
            sg=ins[K//2::K,K//2::K]; d=np.where(sg,-d,d)
            o=np.clip(.5+.70710678*(size/2*.125-d),0,1); f=np.clip(.5-.70710678*d,0,1)
            for y in range(h):
                for x in range(w):
                    if o[y,x]>0 and 0<=x0+x<W and 0<=y0+y<H:
                        q=o[y,x]*a; dst[y0+y,x0+x]=dst[y0+y,x0+x]*(1-q)+f[y,x]*q
        pen+=ad
def frame(t,opening,under,title,sub,faces):
    t=min(.532,max(0,t)); f=60+49*t/.532 if opening else 5+50*t/.532
    info=np.clip(1-t/.133,0,1) if opening else np.clip((t-.266)/.266,0,1)
    d=cb.decode(under.astype(float)) if under is not None else np.zeros((H,W,3))
    if 35<=f<=78: quad(d,bg,960,540,1920,1080,1)
    else:
        for k,x0 in(('#47@0',0),('#49@1',960)): quad(d,top[:,x0:x0+960],get(k,f,'tx'),540,960*get(k,f,'sx'),1080,1)
    quad(d,sheet[288:800],960,824,1920,512,get('#55@3',f,'a'),True)
    for x,y,s in cb.STARS: quad(d,sheet[832:960,0:128],x,y,128*s,128*s,get('#3@4',f,'a'))
    quad(d,cl,get('don',f,'tx'),get('don',f,'ty'),560,560,get('don',f,'a'))
    quad(d,cr,get('katsu',f,'tx'),get('katsu',f,'ty'),560,560,get('katsu',f,'a'))
    bw=1600*(1.5-.5*info if opening else .25+.75*info); bh=256*(.1+.9*info if opening else 1)
    quad(d,sheet[0:256],960,400,bw,bh,info); quad(d,hint,960,824,1920,512,info)
    text(d,title,382,64,info,*faces[0]); text(d,sub,462,40,info,*faces[1])
    return (cb.encode(d)+.5).astype(np.uint8),f

FACES={'ui':('ResourceHanRoundedCN-Heavy.ttf',74.24,-18.432),'title':('大江户勘亭流.otf',56.32,-7.68),'zh':('方正胖娃GBK.ttf',65.5,-16.25)}
def main():
    shots,title,sub,f1,f2=sys.argv[1:6]; save=sys.argv[7] if len(sys.argv)>7 else None
    fonts='ref/OurTaikoPlay/Assets/OurTaiko/Fonts/'
    faces=[(fonts+FACES[f][0],)+FACES[f][1:] for f in(f1,f2)]
    under=np.full((H,W,3),(60,120,200),np.uint8); worst=0
    if save: os.makedirs(save,exist_ok=True)
    print('frame        clip   mean   >8     >32    max')
    for opening in(0,1):
        for i in range(33):
            want,f=frame(i/60,opening,under,title,sub,faces)
            name='%s%02d.png'%('open' if opening else 'close',i)
            got=np.asarray(Image.open(os.path.join(shots,name)).convert('RGB'))
            if save: Image.fromarray(want).save(os.path.join(save,name))
            d=np.abs(want.astype(int)-got).max(2)[2:-2]  # the layout's rows; the port repeats its edges in the others
            worst=max(worst,d.mean())
            print('%-11s %5.1f  %5.2f  %5.2f%%  %5.2f%%  %3d'%(name[:-4],f,d.mean(),100*(d>8).mean(),100*(d>32).mean(),d.max()))
    print('worst mean %.2f'%worst)
if __name__=='__main__': main()
