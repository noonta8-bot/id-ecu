#!/usr/bin/env python3
"""
บีบภาพพื้นหลังเต็มจอ (RGB565 16 บิต/พิกเซล) -> ดัชนี 256 สี + จานสี RGB565 (8 บิต/พิกเซล) ประหยัด flash ครึ่งหนึ่งต่อภาพ
ใช้กับ include/home_bg.h (HOME_BG) , include/timing_bg.h (TIMING_BG) , include/splash_custom.h (SPLASH_CUSTOM)
และบีบสีของฟอนต์/ปุ่มใน include/timing_atlas.h  — เรียก:  python3 tools/pack_pal.py   (ไฟล์ที่บีบแล้วจะถูกข้าม)
"""
import re, sys, os
import numpy as np
from PIL import Image

INC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "include")

def rd(path): return open(path, encoding="utf-8").read()
def wr(path, s): open(path, "w", encoding="utf-8").write(s)

def u16_array(text, name):
    m = re.search(r'static const uint16_t ' + name + r'(?:\[[^\]]*\])? *PROGMEM *= *\{(.*?)\};', text, re.S)
    return np.array([int(x, 16) for x in re.findall(r'0x[0-9A-Fa-f]{4}', m.group(1))], dtype=np.uint16), m

def to888(v):
    v = v.astype(np.int32)
    r = (v >> 11) & 31; g = (v >> 5) & 63; b = v & 31
    return np.stack([(r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31], -1).astype(np.uint8)

def to565(rgb):
    rgb = rgb.astype(np.int32)
    return (((rgb[..., 0] >> 3) << 11) | ((rgb[..., 1] >> 2) << 5) | (rgb[..., 2] >> 3)).astype(np.uint16)

def quant(rgb, dither=True):
    """rgb (H,W,3) uint8 -> (pal565[256], idx (H,W) uint8)"""
    im = Image.fromarray(rgb, "RGB")
    q = im.quantize(256, method=Image.Quantize.MEDIANCUT, kmeans=5)   # kmeans ช่วยจัดจานสีให้ไล่เฉดเนียน
    pal = np.array(q.getpalette()[:768], dtype=np.uint8).reshape(-1, 3)
    if len(pal) < 256: pal = np.vstack([pal, np.zeros((256 - len(pal), 3), np.uint8)])
    pal565 = to565(pal)
    palq = to888(pal565)                                   # จานสีที่จอแสดงได้จริง (หลังปัดเป็น 565)
    pim = Image.new("P", (1, 1)); pim.putpalette(palq.flatten().tolist())
    q2 = im.quantize(palette=pim, dither=Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE)
    return pal565, np.array(q2, dtype=np.uint8)

def emit_img(name, pal, idx, w, h):
    o = ["static const uint16_t %s_PAL[256] PROGMEM = {" % name]
    p = ["0x%04X" % int(x) for x in pal]
    o += ["  " + ",".join(p[i:i + 16]) + "," for i in range(0, 256, 16)]
    o.append("};")
    o.append("static const uint8_t %s_IDX[%d] PROGMEM = {" % (name, w * h))
    f = idx.flatten().tolist()
    o += ["  " + ",".join(str(x) for x in f[i:i + 32]) + "," for i in range(0, len(f), 32)]
    o.append("};")
    return "\n".join(o) + "\n"

def pack_full(path, name, w=320, h=240, src_rgb=None):
    t = rd(path)
    if name + "_IDX" in t: print(path, "บีบแล้ว ข้าม"); return
    v, m = u16_array(t, name)
    rgb = src_rgb if src_rgb is not None else to888(v).reshape(h, w, 3)
    pal, idx = quant(rgb)
    t = t[:m.start()] + emit_img(name, pal, idx, w, h) + t[m.end():]
    wr(path, t)
    out = to888(pal[idx]).reshape(h, w, 3)
    Image.fromarray(out).save("/tmp/prev_%s.png" % name)
    err = np.abs(out.astype(int) - to888(v).reshape(h, w, 3).astype(int)).mean() if src_rgb is None else -1
    print(path, "OK  mean|err|=%.2f" % err)

def pack_atlas(path):
    t = rd(path)
    if "_CI[" in t: print(path, "บีบแล้ว ข้าม"); return
    names = re.findall(r'static const uint16_t (\w+)_C\[', t)
    for n in names:
        v, m = u16_array(t, n + "_C")
        vals, inv = np.unique(v, return_inverse=True)
        if len(vals) <= 256:
            pal = np.zeros(256, np.uint16); pal[:len(vals)] = vals; idx = inv.astype(np.uint8)
        else:                                              # สีเกิน 256 (เช่นแท็บที่เลือก) -> ลดเหลือ 256 สี
            rgb = to888(v).reshape(1, -1, 3)
            pal, idx = quant(np.repeat(rgb, 2, 0)[:1], dither=False) if False else quant(rgb.reshape(-1, 1, 3), dither=False)
            idx = idx.flatten()
        o = ["static const uint16_t %s_PAL[256] PROGMEM = {" % n]
        p = ["0x%04X" % int(x) for x in pal]
        o += ["  " + ",".join(p[i:i + 16]) + "," for i in range(0, 256, 16)]
        o.append("};")
        o.append("static const uint8_t %s_CI[%d] PROGMEM = {" % (n, len(idx)))
        f = idx.tolist()
        o += ["  " + ",".join(str(x) for x in f[i:i + 32]) + "," for i in range(0, len(f), 32)]
        o.append("};")
        t = t[:m.start()] + "\n".join(o) + "\n" + t[m.end():]
        # ตรวจ ตำแหน่งต่อไปเปลี่ยนไปแล้ว -> ค้นใหม่รอบถัดไป
    # โครงสร้าง + ตัวประกาศ
    t = t.replace("struct TGlyphSet { const char* chars; uint8_t n, cw, ch, bl, pad; const uint8_t* adv; const uint16_t* col; const uint8_t* alp; };",
                  "struct TGlyphSet { const char* chars; uint8_t n, cw, ch, bl, pad; const uint8_t* adv; const uint8_t* ci; const uint16_t* pal; const uint8_t* alp; };")
    t = t.replace("struct TImg { uint8_t w, h; const uint16_t* col; const uint8_t* alp; };",
                  "struct TImg { uint8_t w, h; const uint8_t* ci; const uint16_t* pal; const uint8_t* alp; };")
    t = re.sub(r'(static const TGlyphSet \w+ = \{[^;]*?_ADV), (\w+)_C, (\w+)_A \};', r'\1, \2_CI, \2_PAL, \3_A };', t)
    t = re.sub(r'(static const TImg \w+ = \{[^;]*?), (\w+)_C, (\w+)_A \};', r'\1, \2_CI, \2_PAL, \3_A };', t)
    wr(path, t)
    print(path, "OK")

def make_splash(img_path, out_path):
    """สร้างไฟล์ภาพบูต (เช่น include/splash_1.h) จากภาพ -> 320x240 แบบดัชนี 256 สี
    ภาพสัดส่วน 4:3 เต็มจอพอดี ; สัดส่วนอื่นย่อให้พอดีทั้งภาพ (ไม่บิด) แล้วเติมขอบด้วยสีเฉลี่ยของขอบภาพ"""
    im = Image.open(img_path).convert("RGB")
    w, h = im.size
    if abs(w / h - 320 / 240) < 0.02:
        rgb = np.asarray(im.resize((320, 240), Image.LANCZOS))
    else:
        sc = min(320 / w, 240 / h); nw, nh = max(1, round(w * sc)), max(1, round(h * sc))
        a = np.asarray(im)
        edge = np.concatenate([a[0], a[-1], a[:, 0], a[:, -1]]).reshape(-1, 3).mean(0).astype(np.uint8)
        canvas = Image.new("RGB", (320, 240), tuple(int(x) for x in edge))
        canvas.paste(im.resize((nw, nh), Image.LANCZOS), ((320 - nw) // 2, (240 - nh) // 2))
        rgb = np.asarray(canvas)
    pal, idx = quant(rgb)
    hdr = ("#pragma once\n#include <Arduino.h>\n\n// ภาพหน้าบูต/รีบูต RGB565 320x240 แบบดัชนี 256 สี — สร้างด้วย tools/pack_pal.py --splash ภาพ.jpg เลข\n"
           "#define SPLASH_CUSTOM_W 320\n#define SPLASH_CUSTOM_H 240\n\n")
    wr(out_path, hdr + emit_img("SPLASH_CUSTOM", pal, idx, 320, 240))
    Image.fromarray(to888(pal[idx]).reshape(240, 320, 3)).save("/tmp/prev_" + os.path.basename(out_path).replace(".h", ".png"))
    print(out_path, "OK")

if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--splash":
        n = sys.argv[3] if len(sys.argv) > 3 else "1"       # เลขภาพ -> include/splash_<เลข>.h (เลือกใช้ด้วย SPLASH_PICK ใน config.h)
        make_splash(sys.argv[2], os.path.join(INC, "splash_%s.h" % n)); sys.exit(0)
    pack_full(os.path.join(INC, "home_bg.h"), "HOME_BG")
    pack_full(os.path.join(INC, "timing_bg.h"), "TIMING_BG")
    sp = os.path.join(INC, "splash_custom.h")
    src = sys.argv[1] if len(sys.argv) > 1 else None
    rgb = np.asarray(Image.open(src).convert("RGB").resize((320, 240), Image.LANCZOS)) if src else None
    pack_full(sp, "SPLASH_CUSTOM", src_rgb=rgb)
    pack_atlas(os.path.join(INC, "timing_atlas.h"))
