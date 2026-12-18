# สร้างพื้นหลัง 320x240 (ลบส่วนที่ขยับสดออก) + สไปรต์แท็บที่เลือก
import cv2, numpy as np, sys, json
SRC=sys.argv[1] if len(sys.argv)>1 else 'mock_timing.jpg'
im=cv2.imread(SRC); H,W=im.shape[:2]
S=320/W
b,g,r=[im[:,:,i].astype(int) for i in range(3)]
white=(r>150)&(g>150)&(b>150)
yellow=(r>170)&(g>120)&(b<110)
green=(g>150)&(r<170)&(b<170)&(g>r+40)
red=(r>150)&(g<110)&(b<110)
mask=np.zeros((H,W),np.uint8)
def box(m,x0,y0,x1,y1,sel,dil=0):
    t=np.zeros((H,W),bool); t[y0:y1,x0:x1]=sel[y0:y1,x0:x1]
    t=t.astype(np.uint8)*255
    if dil: t=cv2.dilate(t,np.ones((dil,dil),np.uint8))
    return cv2.bitwise_or(m,t)
# ---- เข็ม RPM (วัดจากภาพ: จุดศูนย์กลาง 274.3,397.3)
CX,CY=274.3,397.3
ang=np.radians(42.4)
ux,uy=np.sin(ang),-np.cos(ang)
# เข็มในภาพวิ่งจาก (330,351) ถึง (443,227)
p0=np.array([330,351.]); p1=np.array([443.5,227.])
d=(p1-p0); L=np.hypot(*d); d/=L; n=np.array([-d[1],d[0]])
poly=np.array([p0+n*22-d*6,p0-n*22-d*6,p1-n*6+d*8,p1+n*6+d*8],np.int32)
t=np.zeros((H,W),np.uint8); cv2.fillConvexPoly(t,poly,255)
needle_sel=(red|((r>200)&(g>60)&(g<200)&(b<200)&(r>g+60)))
t=cv2.bitwise_and(t,(needle_sel*255).astype(np.uint8))
t=cv2.dilate(t,np.ones((9,9),np.uint8))
mask=cv2.bitwise_or(mask,t)
# ---- ตัวเลขต่าง ๆ
mask=box(mask,140,382,450,492,white,7)            # RPM 8500
mask=box(mask,605,372,1435,570,yellow|white,13)    # จับเวลา 00.000
mask=box(mask,515,648,775,752,white,9)             # ระยะ digits
mask=box(mask,780,690,870,752,yellow,9)            # m
mask=box(mask,1040,648,1264,752,white,9)           # speed digits
mask=box(mask,150,838,414,920,white,9)             # TPS
mask=box(mask,600,838,950,920,white,9)             # AF
mask=box(mask,1205,74,1275,118,white,7)            # GPS sats count
mask=box(mask,1340,30,1440,122,green,9)            # GPS bars
mask=box(mask,1100,880,1440,978,green|white,9)     # START icon+text
# แท็บ: ข้อความขาว
for k in range(4):
    x0=522+233*k
    mask=box(mask,x0+30,170,x0+205,245,white,9)
# เส้น marker AF
bg=im.copy()
# ลบ marker AF: ใช้แถบข้างเคียงทดแทน
mx0,mx1=913,927
bg[940:992,mx0:mx1]=bg[940:992,mx0-(mx1-mx0):mx0]
res=cv2.inpaint(bg,mask,6,cv2.INPAINT_TELEA)
# ถนน: เติมกล่องตัวเลขด้วยการไล่สีแนวตั้งจากแถวบน/ล่าง (สะอาดกว่า inpaint บนภาพถนน)
def vfill(img,x0,x1,y0,y1,ya,yb,feather=9):
    a=bg[ya,x0:x1].astype(np.float32); c=bg[yb,x0:x1].astype(np.float32)
    t=np.clip((np.arange(y0,y1)-ya)/(yb-ya),0,1).reshape(-1,1,1)
    fill=a[None,:,:]*(1-t)+c[None,:,:]*t
    fill=cv2.GaussianBlur(fill,(0,0),sigmaX=6,sigmaY=0.1)
    m=np.zeros((y1-y0,x1-x0),np.float32); m[feather:-feather,feather:-feather]=1
    m=cv2.GaussianBlur(m,(0,0),feather/2.0)[:,:,None]
    img[y0:y1,x0:x1]=(img[y0:y1,x0:x1]*(1-m)+fill*m).astype(np.uint8)
vfill(res,515,872,646,756,644,750,6)
vfill(res,1040,1266,646,756,644,750,6)
# ---- สไปรต์แท็บ: ใช้แท็บ 2 (ไม่ถูกเลือก) เป็นกรอบมาตรฐาน คัดลอกไปทุกช่อง
PITCH=233
TX0,TX1,TY0,TY1=752,988,146,268     # ช่วงแท็บ 2 ใน src
tab_un=res[TY0:TY1,TX0:TX1].copy()
# แท็บ 1 (ถูกเลือก) ในภาพต้นฉบับ -> สไปรต์สีน้ำเงิน (ลบตัวอักษรแล้ว)
sel=res[TY0:TY1,TX0-PITCH:TX1-PITCH].copy()
res2=res.copy()
for k in range(4):
    x0=TX0+(k-1)*PITCH
    x1=x0+(TX1-TX0)
    xa,xb=max(x0,0),min(x1,W)
    res2[TY0:TY1,xa:xb]=tab_un[:,xa-x0:xb-x0]
# ---- พื้นหลังสุดท้าย -> 320x240
small=cv2.resize(res2,(320,240),interpolation=cv2.INTER_AREA)
cv2.imwrite('bg_full.png',res2)
cv2.imwrite('bg320.png',small)
# ---- สไปรต์ "เลือก" ขนาด 320 + alpha รูปหกเหลี่ยม
sw=int(round((TX1-TX0)*S)); sh=int(round((TY1-TY0)*S))
sel_small=cv2.resize(sel,(sw,sh),interpolation=cv2.INTER_AREA)
# หน้ากากหกเหลี่ยมจากภาพแท็บเลือก (ขอบสว่างน้ำเงิน): ใช้ความสว่างน้ำเงิน
hexm=np.zeros((TY1-TY0,TX1-TX0),np.uint8)
bb=sel[:,:,0].astype(int); rr=sel[:,:,2].astype(int); gg=sel[:,:,1].astype(int)
blue=((bb>110)&(rr<110)).astype(np.uint8)*255
blue=cv2.morphologyEx(blue,cv2.MORPH_CLOSE,np.ones((15,15),np.uint8))
cnts,_=cv2.findContours(blue,cv2.RETR_EXTERNAL,cv2.CHAIN_APPROX_SIMPLE)
c=max(cnts,key=cv2.contourArea)
hull=cv2.convexHull(c)
cv2.fillConvexPoly(hexm,hull,255)
hexm=cv2.dilate(hexm,np.ones((5,5),np.uint8))
alpha=cv2.resize(hexm,(sw,sh),interpolation=cv2.INTER_AREA)
cv2.imwrite('sel_sprite.png',sel_small); cv2.imwrite('sel_alpha.png',alpha)
meta=dict(sw=sw,sh=sh,tab_x0=[round((TX0+(k-1)*PITCH)*S) for k in range(4)],tab_y0=round(TY0*S))
json.dump(meta,open('bg_meta.json','w'))
print(meta)
