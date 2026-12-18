import numpy as np, cv2, json, math, sys
from PIL import Image, ImageDraw, ImageFont
OUT=sys.argv[1] if len(sys.argv)>1 else '.'
SS=8
FB='/usr/share/fonts/opentype/inter/Inter-ExtraBoldItalic.otf'   # ฟอนต์ Inter (SIL OFL) — ใช้ตอนสร้างภาพเท่านั้น
FK='/usr/share/fonts/opentype/inter/Inter-BlackItalic.otf'

def rgb565(a):  # a: HxWx3 uint8
    r=(a[...,0].astype(np.uint16)>>3)<<11; g=(a[...,1].astype(np.uint16)>>2)<<5; b=(a[...,2].astype(np.uint16)>>3)
    return (r|g|b).astype(np.uint16)
BAYER=np.array([[0,8,2,10],[12,4,14,6],[3,11,1,9],[15,7,13,5]],np.float32)/16.0-0.47
def rgb565_dither(a):
    h,w=a.shape[:2]
    d=np.tile(BAYER,(h//4+1,w//4+1))[:h,:w,None]
    f=a.astype(np.float32)+d*np.array([8,4,8],np.float32)
    return rgb565(np.clip(f+0.0,0,255).astype(np.uint8))

def arr(name,a,typ,per=12,fmt='0x%04X'):
    s='static const %s %s[%d] PROGMEM = {\n'%(typ,name,a.size)
    f=a.flatten().tolist()
    for i in range(0,len(f),per):
        s+=','.join(fmt%v for v in f[i:i+per])+',\n'
    return s+'};\n'

def grad_img(w,h,top,bot):
    t=np.linspace(0,1,h).reshape(-1,1,1)
    return (np.array(top)*(1-t)+np.array(bot)*t)*np.ones((1,w,1))

def glyph_pack(alpha,top,bot,outline=None):
    """alpha float HxW 0..1 -> (rgb565, a8)"""
    h,w=alpha.shape
    col=grad_img(w,h,top,bot)
    a=alpha.copy()
    if outline is not None:
        k=cv2.dilate((alpha*255).astype(np.uint8),np.ones((3,3),np.uint8)).astype(np.float32)/255
        ring=np.clip(k-alpha,0,1)[...,None]
        col=col*(1-ring)+np.array(outline)*ring
        a=np.maximum(alpha,k*0.85)
    return rgb565(np.clip(col,0,255).astype(np.uint8)),(np.clip(a,0,1)*255+0.5).astype(np.uint8)

def render_text_alpha(font,ch,cw,chh,bl,xorg):
    im=Image.new('L',(cw*SS,chh*SS),0)
    d=ImageDraw.Draw(im); d.text((xorg*SS,bl*SS),ch,font=font,fill=255,anchor='ls')
    a=np.asarray(im.resize((cw,chh),Image.BOX)).astype(np.float32)/255
    return a

hdr='#pragma once\n// สร้างอัตโนมัติจาก tools/gen_timing_assets.py — ห้ามแก้มือ\n#include <stdint.h>\n#ifndef PROGMEM\n#define PROGMEM\n#endif\n'
hdr+='struct TGlyphSet { const char* chars; uint8_t n, cw, ch, bl, pad; const uint8_t* adv; const uint16_t* col; const uint8_t* alp; };\n'
hdr+='struct TImg { uint8_t w, h; const uint16_t* col; const uint8_t* alp; };\n'
body=''; sets=[]

def make_set(name,fontfile,cap,chars,style,fixed_digits=True,gap=0.0,hscale=1.0):
    f0=ImageFont.truetype(fontfile,200)
    bb=f0.getbbox('H',anchor='ls'); capH=-bb[1]/200
    size=cap/capH*SS
    f=ImageFont.truetype(fontfile,int(round(size)))
    f.size
    adv_raw={c:f.getlength(c)/SS*hscale for c in chars}
    dw=max(adv_raw[c] for c in chars if c.isdigit()) if any(c.isdigit() for c in chars) else 0
    adv={}
    for c in chars:
        adv[c]=(dw if (c.isdigit() and fixed_digits) else adv_raw[c])+gap
    pad=3
    cw=int(math.ceil(max(adv.values())))+2*pad+2
    ch=int(math.ceil(cap*1.55))+2
    bl=int(math.ceil(cap*1.12))+1
    cols=[];alps=[]
    top,bot,outl=style
    for c in chars:
        xorg=pad+(adv[c]-gap-adv_raw[c])/2
        if hscale!=1.0:
            # วาดแล้วบีบแนวนอน
            wn=int(round(cw/hscale))
            a=render_text_alpha(f,c,wn,ch,bl,xorg/hscale)
            a=cv2.resize(a,(cw,ch),interpolation=cv2.INTER_LINEAR)
        else:
            a=render_text_alpha(f,c,cw,ch,bl,xorg)
        cc,aa=glyph_pack(a,top,bot,outl)
        cols.append(cc);alps.append(aa)
    advl=[int(round(adv[c])) for c in chars]
    for i,c in enumerate(chars):
        if c=='.': advl[i]=max(6,int(round(adv[c]*0.78)))
    return dict(name=name,chars=chars,cw=cw,ch=ch,bl=bl,pad=pad,adv=advl,cols=cols,alps=alps)

WHITE=((255,255,255),(226,233,248),(10,20,60))
YEL=((255,238,40),(255,180,0),(90,50,0))
sets.append(make_set('WL',FB,17.6,'0123456789.-',WHITE))
sets.append(make_set('WA',FB,15.3,'0123456789.-',WHITE,hscale=1.12))
sets.append(make_set('WM',FB,20.0,'0123456789.-',WHITE))
sets.append(make_set('WS',FB,6.4,'0123456789',WHITE))
sets.append(make_set('TB',FB,9.6,'0123456789m',WHITE,gap=0.3))
sets.append(make_set('YU',FB,8.6,'m',YEL))   # หน่วย 'm' สีเหลือง (ใช้ cap เท่า x-height)

# ---------------- 7-segment (จับเวลา) ----------------
def seg_set():
    cw,ch=32,46; W,H,t=27.0,38.5,6.3; X0,Y0=2.5,3.0
    def sh(x,y,l): return [(x,y+t/2),(x+t/2,y),(x+l-t/2,y),(x+l,y+t/2),(x+l-t/2,y+t),(x+t/2,y+t)]
    def sv(x,y,l): return [(x+t/2,y),(x+t,y+t/2),(x+t,y+l-t/2),(x+t/2,y+l),(x,y+l-t/2),(x,y+t/2)]
    g=0.55
    segs={'a':sh(X0+g+1,Y0,W-2*g-2),'g':sh(X0+g+1,Y0+(H-t)/2,W-2*g-2),'d':sh(X0+g+1,Y0+H-t,W-2*g-2),
          'f':sv(X0,Y0+g+1,H/2-2*g),'b':sv(X0+W-t,Y0+g+1,H/2-2*g),'e':sv(X0,Y0+H/2+g,H/2-2*g-1),'c':sv(X0+W-t,Y0+H/2+g,H/2-2*g-1)}
    code={'0':'abcdef','1':'bc','2':'abdeg','3':'abcdg','4':'bcfg','5':'acdfg','6':'acdefg','7':'abc','8':'abcdefg','9':'abcdfg'}
    cols=[];alps=[];chars='0123456789. '
    for c in chars:
        im=Image.new('L',(cw*SS,ch*SS),0); d=ImageDraw.Draw(im)
        if c in code:
            for s in code[c]:
                d.polygon([(x*SS,y*SS) for x,y in segs[s]],fill=255)
        elif c=='.':
            d.rectangle([2.0*SS,(Y0+H-t)*SS,(2.0+6.3)*SS,(Y0+H)*SS],fill=255)
        a=np.asarray(im.resize((cw,ch),Image.BOX)).astype(np.float32)/255
        # ไล่สีเหลือง->ส้ม + เงา/ขอบ
        cc,aa=glyph_pack(a,(255,244,60),(255,176,0),(150,80,0))
        cols.append(cc);alps.append(aa)
    adv=[32]*10+[9,9]
    return dict(name='SEG',chars=chars,cw=cw,ch=ch,bl=ch-4,pad=0,adv=adv,cols=cols,alps=alps)
sets.append(seg_set())

for s in sets:
    n=len(s['chars'])
    body+=arr('AT_%s_C'%s['name'],np.concatenate([c.flatten() for c in s['cols']]),'uint16_t')
    body+=arr('AT_%s_A'%s['name'],np.concatenate([a.flatten() for a in s['alps']]),'uint8_t',24,'%d')
    body+='static const uint8_t AT_%s_ADV[%d] = {%s};\n'%(s['name'],n,','.join(map(str,s['adv'])))
    body+='static const TGlyphSet AT_%s = { "%s", %d, %d, %d, %d, %d, AT_%s_ADV, AT_%s_C, AT_%s_A };\n'%(s['name'],s['chars'],n,s['cw'],s['ch'],s['bl'],s['pad'],s['name'],s['name'],s['name'])

# ---------------- ป้ายปุ่ม ----------------
def label(word,cap,top,bot,outl,spacing=0.6,tw=44):
    f0=ImageFont.truetype(FK,200); capH=-f0.getbbox('H',anchor='ls')[1]/200
    f=ImageFont.truetype(FK,int(round(cap/capH*SS)))
    w=int(sum(f.getlength(c)/SS+spacing for c in word))+6; h=int(cap*1.3)+4
    im=Image.new('L',(w*SS,h*SS),0); d=ImageDraw.Draw(im)
    x=2.0
    for c in word:
        d.text((x*SS,(h-3)*SS),c,font=f,fill=255,anchor='ls'); x+=f.getlength(c)/SS+spacing
    a=np.asarray(im.resize((w,h),Image.BOX)).astype(np.float32)/255
    # บีบแนวนอนให้ตัวอักษรแคบแบบภาพต้นฉบับ
    ys,xs=np.nonzero(a>0.05); a=a[:,xs.min():xs.max()+1]
    a=cv2.resize(a,(tw,h),interpolation=cv2.INTER_AREA); w=tw
    cc,aa=glyph_pack(a,top,bot,outl)
    return w,h,cc,aa
imgs=[]
imgs.append(('BTN_START',)+label('START',13.0,(120,255,120),(0,190,40),(0,50,10),tw=42))
imgs.append(('BTN_READY',)+label('READY',13.0,(255,235,90),(255,160,0),(70,40,0),tw=42))
imgs.append(('BTN_STOP',)+label('STOP',13.0,(255,140,120),(235,30,30),(70,0,0),tw=34))
# สไปรต์แท็บที่เลือก
sp=cv2.imread('sel_sprite.png'); al=cv2.imread('sel_alpha.png',0)
spc=rgb565_dither(cv2.cvtColor(sp,cv2.COLOR_BGR2RGB))
imgs.append(('TAB_SEL',al.shape[1],al.shape[0],spc,al))
for name,w,h,cc,aa in imgs:
    body+=arr('IM_%s_C'%name,cc,'uint16_t')+arr('IM_%s_A'%name,aa,'uint8_t',24,'%d')
    body+='static const TImg IM_%s = { %d, %d, IM_%s_C, IM_%s_A };\n'%(name,w,h,name,name)
open(OUT+'/timing_atlas.h','w').write(hdr+body)

# ---------------- พื้นหลัง ----------------
bg=cv2.cvtColor(cv2.imread('bg320.png'),cv2.COLOR_BGR2RGB)
b565=rgb565_dither(bg)
open(OUT+'/timing_bg.h','w').write('#pragma once\n// พื้นหลังหน้าจับเวลา 320x240 RGB565 (สร้างอัตโนมัติจาก tools/gen_timing_assets.py)\n#include <stdint.h>\n#ifndef PROGMEM\n#define PROGMEM\n#endif\n'+arr('TIMING_BG',b565,'uint16_t',16))
print({s['name']:(s['cw'],s['ch'],s['bl'],s['adv']) for s in sets})
print([(n,w,h) for n,w,h,_,_ in imgs])
