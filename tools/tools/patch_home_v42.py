#!/usr/bin/env python3
"""
v42 : แก้พื้นหลังหน้า HOME (include/home_bg.h) ให้ตรงกับ UI ใหม่ โดยไม่ต้องใช้ภาพต้นฉบับ
  1) ลบป้าย "โหมด" (สีเหลือง) ออกจากภาพ -> ตอนรันวาดป้าย SPEED / ความเร็ว ทับเอง
  2) ลบไอคอนนาฬิกาออกจากภาพ         -> ตอนรันวาดสถานะดาวเทียม (GPS) แทน
ใช้ครั้งเดียว: python3 tools/patch_home_v42.py include/home_bg.h   (รันซ้ำได้ ผลเท่าเดิม)
"""
import re, sys
path = sys.argv[1]
t = open(path, encoding="utf-8").read()
m = re.search(r"(static const uint16_t HOME_BG\[\] PROGMEM = \{)(.*?)(\};)", t, re.S)
toks = re.findall(r"0x[0-9a-fA-F]+", m.group(2))
W, H = 320, 240
v = [int(x, 16) for x in toks[:W * H]]
def px(x, y): return v[y * W + x]
# 1) ป้าย "โหมด" : x 19-51, y 38-51 (เผื่อขอบ 1px) -> เติมด้วยพื้นแผงด้านล่างป้าย (carbon ดำ) แถวเดียวกัน ย้ายลง 24 px
for y in range(36, 52):
    for x in range(18, 53):
        v[y * W + x] = px(x, y + 24)
# 2) ไอคอนนาฬิกา : x 244-262, y 10-29 -> เติมด้วยพื้นแผงดำด้านขวา (ย้ายไปทางขวา 24 px)
for y in range(9, 30):
    for x in range(243, 264):
        v[y * W + x] = px(x + 24, y)
lower = bool(re.search(r"0x[0-9a-f]*[a-f]", " ".join(toks[:2000])))
fmt = "0x%04x" if lower else "0x%04X"
out = []
for i in range(0, len(v), 12):
    out.append("  " + ",".join(fmt % c for c in v[i:i + 12]) + ",")
new = m.group(1) + "\n" + "\n".join(out) + "\n" + m.group(3)
if len(toks) != W * H: raise SystemExit("unexpected size %d" % len(toks))
open(path, "w", encoding="utf-8").write(t[:m.start()] + new + t[m.end():])
print("patched", path)
