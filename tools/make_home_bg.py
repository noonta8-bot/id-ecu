#!/usr/bin/env python3
"""
สร้างพื้นหลังหน้า HOME สำเร็จรูปจากภาพต้นฉบับ  ->  include/home_bg.h
  python3 tools/make_home_bg.py assets/home_target.png include/home_bg.h [--dim=0.50] [--preview=out.png]

ภาพต้นฉบับ (assets/home_target.png) = ภาพ NUI SMART GAUGE รุ่นใหม่ (โหมด / ECT / เกจ RPM 0-12 / AFR / BAT / INJ / LTFT / TPS / STFT)
ภาพไม่ใช่ 4:3 พอดี (1473x1068) -> ยืดเป็น 1440x1080 ก่อน แล้วย่อเป็น 320x240 (RGB565 + ordered dithering กันแถบสี)

สิ่งที่ทำ
  1) ลบ "ค่าที่เปลี่ยนตามเวลา" ออกจากภาพ (ตัวเลข, ข้อความสถานะ, ไอคอนเครื่องยนต์, นาฬิกา) แล้วเติมพื้นหลังแผงให้เนียน
     -> ตอนรันวาดตัวเลขทับด้วยฟอนต์ anti-alias ผสมกับพื้นหลังจริง   ป้ายคงที่ (โหมด, ECT, AFR, INJ, LTFT, TPS, STFT, °C, %, ms, v ...) อยู่ในภาพเหมือนเดิมทุกพิกเซล
  2) แถบขีดวัดรอบเครื่อง : ใช้ "พิกเซลจริงจากภาพ" เป็นภาพสถานะติด (เหมือนภาพเป๊ะ) + ทำภาพสถานะดับ (หรี่แสง --dim) ฝังในพื้นหลัง
     พร้อมแผนที่ลำดับขั้น (NSTEP) ตามตำแหน่งเลข 0..12 ในภาพ -> ตอนรันแค่คัดลอกพิกเซลสว่างตามรอบเครื่อง ไม่ต้องคำนวณวงกลม
  3) ไอคอนเครื่องยนต์ (หน้าข้อความสถานะ) เก็บเป็นแผนที่ alpha เพื่อเปลี่ยนสีตามสถานะตอนรัน
"""
import sys, math
import numpy as np
import cv2
from PIL import Image

SRC, OUT = sys.argv[1], sys.argv[2]
ARG = {a.split("=")[0]: a.split("=")[1] for a in sys.argv[3:] if a.startswith("--") and "=" in a}
DIM = float(ARG.get("--dim", 0.50))          # ความสว่างของขีดที่ "ดับ" (1.0 = เท่าภาพ)
PREVIEW = ARG.get("--preview")

W, H = 320, 240
FW, FH = 1440, 1080                          # ขนาดทำงาน (4:3 พอดี = 4.5 เท่าของจอ)
F = FW / W                                   # 4.5
K = 1.0 / F
img0 = Image.open(SRC).convert("RGB").resize((FW, FH), Image.LANCZOS)

# ---------------- เรขาคณิตเกจ (พิกัดภาพ 1440x1080) ----------------
CXF, CYF = 727.0, 445.0                      # จุดศูนย์กลางวงเกจ (วัดจากภาพ)
R_IN, R_OUT, RAMP = 258.0, 334.0, 6.0        # แถบขีดวัด + ขอบไล่เฉด
A_LO, A_HI, A_RAMP = -136.0, 131.0, 4.0      # ช่วงมุมของแถบ (0 = ขึ้นบน, หมุนตามเข็ม)
# มุมของเลข 0..12 บนวงเกจ (วัดจากภาพ) -> ใช้แมปรอบเครื่อง -> ตำแหน่งขีด
ANG_K = [-130.2, -112.9, -94.2, -74.9, -54.6, -33.0, -9.5, 14.3, 36.6, 57.8, 75.7, 93.9, 113.7]
RPM_MAX_K = 12.0
NSTEP = 96                                   # จำนวนขั้นของแถบไฟ (12000/96 = 125 rpm ต่อขั้น)

# ---------------- ช่องตัวเลข (พิกัดภาพ 1440x1080) : (x0,y0,x1,y1, โหมดลบ) ----------------
CLEAN = {
    "MODE":  [((150, 252, 350, 402), "yellow")],
    "ECT":   [((200, 522, 348, 665), "yellow"), ((348, 522, 392, 648), "yellow")],   # เว้น °C (x>=350, y>=650) ไว้ในภาพ
    "RPM":   [((580, 385, 925, 532), "white")],
    "AFR":   [((1160, 258, 1392, 392), "white")],
    "BAT":   [((1236, 462, 1352, 542), "white")],
    "INJ":   [((1226, 610, 1346, 676), "white")],
    "LTFT":  [((84, 830, 420, 956), "white")],
    "TPS":   [((700, 815, 850, 968), "white")],
    "STFT":  [((1010, 826, 1396, 968), "green")],
    "CLOCK": [((1190, 46, 1392, 128), "white")],
    "STATUS":[((638, 40, 985, 112), "yellow")],
    "ENG":   [((545, 53, 628, 114), "yellow")],
}
# ช่องวาดจริงตอนรัน (พิกัด 1440) ถ้าไม่ระบุใช้ rect แรกของ CLEAN
BOX = {
    "ECT": (172, 522, 392, 660),       # ซ้ายสุดไม่ชนคลื่นน้ำของไอคอน (ECT 3 หลัก)
    "TPS": (640, 815, 850, 968),
    "LTFT": (60, 830, 420, 956),        # กว้างพอสำหรับ 1.000 ขนาดเดียวกับภาพ
    "STFT": (1000, 826, 1394, 968),       # กว้างกว่าช่องลบ เผื่อ TPS 2-3 หลัก (วาดทับพื้นหลังจริง)
    "BAT": (1190, 462, 1350, 542),     # ชิดขวาที่ปลายเลขเดิม (หน่วย v อยู่ถัดไป)
    "INJ": (1196, 610, 1347, 676),     # ชิดขวาก่อนหน่วย ms
}

def rect320(r):
    x0, y0, x1, y1 = r
    a, b = int(math.floor(x0 * K + 0.5)), int(math.floor(y0 * K + 0.5))
    c, d = int(math.floor(x1 * K + 0.5)), int(math.floor(y1 * K + 0.5))
    return a, b, c - a, d - b

def mask_of(sub, mode):
    r, g, b = sub[:, :, 0].astype(int), sub[:, :, 1].astype(int), sub[:, :, 2].astype(int)
    mn = sub.min(2).astype(int)
    if mode == "white":  return mn > 135
    if mode == "yellow": return (r > 150) & (g > 120) & (b < 120)
    if mode == "green":  return (g > 100) & (b < 120) & (g > r)
    raise ValueError(mode)

def clean_region(arr, rect, mode, dil=11):
    x0, y0, x1, y1 = rect
    sub = arr[y0:y1, x0:x1]
    m = mask_of(sub, mode)
    m = cv2.dilate(m.astype(np.uint8), np.ones((dil, dil), np.uint8)).astype(bool)
    out = sub.copy()
    fills = np.full((sub.shape[0], 3), np.nan)
    for j in range(sub.shape[0]):
        ok = ~m[j]
        if ok.sum() > 6: fills[j] = np.median(sub[j][ok], axis=0)
    good = np.where(~np.isnan(fills[:, 0]))[0]
    if len(good) == 0: fills[:] = 0
    else:
        for j in range(sub.shape[0]):
            if np.isnan(fills[j, 0]): fills[j] = fills[good[np.argmin(abs(good - j))]]
    for c in range(3): fills[:, c] = cv2.GaussianBlur(fills[:, c].reshape(-1, 1).astype(np.float32), (1, 0), 2.0).ravel()
    for j in range(sub.shape[0]): out[j][m[j]] = fills[j]
    arr[y0:y1, x0:x1] = out

# ---------------- 1) ลบค่าตัวแปรออกจากภาพ ----------------
orig = np.asarray(img0).copy()
full = orig.copy()
for name, lst in CLEAN.items():
    for rc, mode in lst:
        clean_region(full, rc, mode, dil=11)

# ไอคอนเครื่องยนต์ -> แผนที่ alpha ที่ความละเอียดจอ (พิกเซลเต็มเรียงตามกริด 320x240)
ex0, ey0, ex1, ey1 = CLEAN["ENG"][0][0]
EX, EY = int(math.floor(ex0 * K)), int(math.floor(ey0 * K))
EW, EH = int(math.ceil(ex1 * K)) - EX, int(math.ceil(ey1 * K)) - EY
sub = orig[int(EY * F):int((EY + EH) * F), int(EX * F):int((EX + EW) * F)].astype(np.float32)
ym = mask_of(sub.astype(np.uint8), "yellow").astype(np.float32)
ym = cv2.GaussianBlur(ym, (0, 0), 1.2)
eng_alpha = cv2.resize(ym, (EW, EH), interpolation=cv2.INTER_AREA)
eng_alpha = np.clip(eng_alpha * 1.15, 0, 1)
eng_a8 = (eng_alpha * 255 + 0.5).astype(np.uint8)

# ---------------- 2) แถบวงเกจ : ภาพ "ติด" = พิกเซลจริงจากภาพ, ภาพ "ดับ" = หรี่แสงเฉพาะแถบขีด ----------------
yy, xx = np.mgrid[0:FH, 0:FW]
dx, dy = xx - CXF, yy - CYF
rr = np.hypot(dx, dy)
ang = np.degrees(np.arctan2(dx, -dy))
w_r = np.clip((rr - (R_IN - RAMP)) / RAMP, 0, 1) * np.clip(((R_OUT + RAMP) - rr) / RAMP, 0, 1)
w_a = np.clip((ang - (A_LO - A_RAMP)) / A_RAMP, 0, 1) * np.clip(((A_HI + A_RAMP) - ang) / A_RAMP, 0, 1)
w = w_r * w_a
# ป้องกันเลข 0..12 (อยู่ติดขอบในของแถบ) ไม่ให้ถูกหรี่
fr = full.astype(int)
digits = (((fr.min(2) > 150) | ((fr[:, :, 0] > 180) & (fr[:, :, 1] < 110) & (fr[:, :, 2] < 110))) & (rr > 190) & (rr < 262)).astype(np.uint8)
digits = cv2.dilate(digits, np.ones((7, 7), np.uint8))
nlab, lab, st, _ = cv2.connectedComponentsWithStats(digits)
prot = np.zeros_like(digits)
for i in range(1, nlab):
    if st[i, 4] >= 350: prot[lab == i] = 1
prot = cv2.dilate(prot, np.ones((5, 5), np.uint8)).astype(bool)
w[prot] = 0
w = cv2.GaussianBlur(w.astype(np.float32), (0, 0), 1.0)

full_f = full.astype(np.float32)
lit_f = full_f.copy()                                              # ภาพติด = ภาพจริง
dim_f = full_f * (1.0 - (1.0 - DIM) * w[:, :, None])               # ภาพดับ = หรี่เฉพาะแถบ
# เพิ่มความอิ่มสีจาง ๆ ให้ขีดที่ดับยังเห็นสี (ไม่เทา)
# ---------------- 3) ย่อเป็น 320x240 ----------------
def down(a):
    return np.asarray(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((W, H), Image.LANCZOS)).astype(np.float32)
bg_f = down(dim_f)
lit_320 = down(lit_f)

BAYER = np.array([[0, 32, 8, 40, 2, 34, 10, 42], [48, 16, 56, 24, 50, 18, 58, 26], [12, 44, 4, 36, 14, 46, 6, 38], [60, 28, 52, 20, 62, 30, 54, 22],
                  [3, 35, 11, 43, 1, 33, 9, 41], [51, 19, 59, 27, 49, 17, 57, 25], [15, 47, 7, 39, 13, 45, 5, 37], [63, 31, 55, 23, 61, 29, 53, 21]], np.float32)

def to565(a):
    h, w_, _ = a.shape
    t = (np.tile(BAYER, (h // 8 + 1, w_ // 8 + 1))[:h, :w_] + 0.5) / 64.0 - 0.5
    ch = []
    for c, lv in enumerate((31.0, 63.0, 31.0)):
        v = a[:, :, c] / 255.0 * lv + t
        ch.append(np.clip(np.floor(v + 0.5), 0, lv).astype(np.uint16))
    dark = a.max(2) < 3
    for c in range(3): ch[c][dark] = 0
    return ((ch[0] << 11) | (ch[1] << 5) | ch[2]).astype(np.uint16)

bg565 = to565(bg_f)
lit565_full = to565(lit_320)

# ---------------- 4) แผนที่ลำดับขั้นของแถบ ----------------
CX, CY = CXF * K, CYF * K
R0, R1 = (R_IN - RAMP) * K, (R_OUT + RAMP) * K
xs, ys = [], []
for deg in np.linspace(A_LO - A_RAMP, A_HI + A_RAMP, 400):
    for r in (R0, R1):
        a = math.radians(deg); xs.append(CX + r * math.sin(a)); ys.append(CY - r * math.cos(a))
bx0, bx1 = int(math.floor(min(xs))) - 1, int(math.ceil(max(xs))) + 2
by0, by1 = int(math.floor(min(ys))) - 1, int(math.ceil(max(ys))) + 2
bx0, by0 = max(bx0, 0), max(by0, 0); bx1, by1 = min(bx1, W), min(by1, H)
RW, RH = bx1 - bx0, by1 - by0
idx = np.full((RH, RW), 255, np.uint8)
kx = np.arange(len(ANG_K), dtype=float)
for j in range(RH):
    for i in range(RW):
        px, py = bx0 + i + 0.5 - CX, by0 + j + 0.5 - CY
        r = math.hypot(px, py)
        if r < R0 or r > R1: continue
        a = math.degrees(math.atan2(px, -py))
        if a < A_LO - A_RAMP or a > A_HI + A_RAMP: continue
        kk = float(np.interp(a, ANG_K, kx))                      # ตำแหน่งในหน่วยพันรอบ (0..12) ตามเลขบนเกจ (ปลายเกิน 12 = ขั้นสุดท้าย)
        idx[j, i] = min(NSTEP - 1, max(0, int(kk / RPM_MAX_K * NSTEP)))
lit565 = lit565_full[by0:by1, bx0:bx1]
row_min = [int(idx[j][idx[j] != 255].min()) if (idx[j] != 255).any() else 255 for j in range(RH)]
row_max = [int(idx[j][idx[j] != 255].max()) if (idx[j] != 255).any() else 0 for j in range(RH)]

# ---------------- เขียนไฟล์ ----------------
def arr_c(name, a, per=12, typ="uint16_t", fmt="0x%04X"):
    s = "static const %s %s[] PROGMEM = {\n" % (typ, name)
    flat = [int(v) for v in a.ravel()]
    for i in range(0, len(flat), per):
        s += "  " + ",".join(fmt % v for v in flat[i:i + per]) + ",\n"
    return s + "};\n"

with open(OUT, "w") as f:
    f.write("#pragma once\n#include <Arduino.h>\n\n")
    f.write("// สร้างโดย tools/make_home_bg.py จาก assets/home_target.png  (อย่าแก้ด้วยมือ)\n")
    f.write("// ค่าสีเก็บแบบ RGB565 ใน flash : ใช้ tft.setSwapBytes(true) + pushImage()\n\n")
    f.write("#define HB_W %d\n#define HB_H %d\n" % (W, H))
    f.write("#define HB_DIAL_CX %.1ff\n#define HB_DIAL_CY %.1ff\n" % (CX, CY))
    f.write("#define HB_DIAL_NSTEP %d\n" % NSTEP)
    f.write("#define HB_DIAL_MAXK %.1ff   // สเกลสูงสุดของเกจ (พันรอบ) ที่ใช้สร้างภาพ -> ต้องตรงกับ RPM_MAX/1000\n" % RPM_MAX_K)
    f.write("#define HB_RING_X %d\n#define HB_RING_Y %d\n#define HB_RING_W %d\n#define HB_RING_H %d\n" % (bx0, by0, RW, RH))
    f.write("#define HB_ENG_X %d\n#define HB_ENG_Y %d\n#define HB_ENG_W %d\n#define HB_ENG_H %d\n" % (EX, EY, EW, EH))
    for name, lst in CLEAN.items():
        if name == "ENG": continue
        x, y, w_, h_ = rect320(BOX.get(name, lst[0][0]))
        f.write("#define HB_%s_X %d\n#define HB_%s_Y %d\n#define HB_%s_W %d\n#define HB_%s_H %d\n" % (name, x, name, y, name, w_, name, h_))
    f.write("\n")
    f.write(arr_c("HOME_BG", bg565))
    f.write(arr_c("HOME_RING_LIT", lit565))
    f.write(arr_c("HOME_RING_IDX", idx, 24, "uint8_t", "%d"))
    f.write(arr_c("HOME_RING_RMIN", np.array(row_min), 24, "uint8_t", "%d"))
    f.write(arr_c("HOME_RING_RMAX", np.array(row_max), 24, "uint8_t", "%d"))
    f.write(arr_c("HOME_ENG", eng_a8, 24, "uint8_t", "%d"))
print("ok", OUT, "bg=%d B  ring=%dx%d (%d B)  eng=%dx%d" % (W * H * 2, RW, RH, RW * RH * 3, EW, EH))

def to_rgb(v):
    r = ((v >> 11) & 31) * 255 // 31; g = ((v >> 5) & 63) * 255 // 63; b = (v & 31) * 255 // 31
    return np.stack([r, g, b], -1).astype(np.uint8)
if PREVIEW:
    Image.fromarray(to_rgb(bg565)).resize((960, 720), Image.NEAREST).save(PREVIEW)
    lit = bg565.copy(); lit[by0:by1, bx0:bx1] = np.where(idx != 255, lit565, bg565[by0:by1, bx0:bx1])
    Image.fromarray(to_rgb(lit)).resize((960, 720), Image.NEAREST).save(PREVIEW.replace(".png", "_lit.png"))
