#!/usr/bin/env python3
"""สร้าง src/web_index.h จาก mobile/www/index.html (ฝังหน้าเว็บแบบบีบอัด gzip ไว้ในเฟิร์มแวร์ ให้เปิด http://192.168.4.1 ได้ — ใช้กับ iPhone/Android ผ่าน Wi-Fi ของเกจ)
รัน:  python tools/embed_web.py    (รันซ้ำทุกครั้งที่แก้ index.html ; build_web.py เรียกให้เอง)"""
import os, gzip
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
raw = open(os.path.join(root, "mobile", "www", "index.html"), "rb").read()
gz = gzip.compress(raw, 9, mtime=0)
out = ["// สร้างอัตโนมัติจาก tools/embed_web.py — อย่าแก้ไฟล์นี้ตรง ๆ", "#pragma once", "#include <pgmspace.h>", "#include <stddef.h>", "#include <stdint.h>",
       "static const size_t INDEX_GZ_LEN = %d;  // ต้นฉบับ %d ไบต์" % (len(gz), len(raw)), "static const uint8_t INDEX_GZ[] PROGMEM = {"]
for i in range(0, len(gz), 24): out.append(",".join(str(b) for b in gz[i:i + 24]) + ",")
out.append("};")
open(os.path.join(root, "src", "web_index.h"), "w", encoding="utf-8").write("\n".join(out) + "\n")
print("web_index.h gzip", len(gz), "bytes (ต้นฉบับ", len(raw), ")")
