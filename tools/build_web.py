#!/usr/bin/env python3
"""รวม mobile/src (index.html + app.css + js/*.js) เป็นไฟล์เดียว mobile/www/index.html
แล้วสร้าง src/web_index.h (ฝังหน้าเว็บในเฟิร์มแวร์ ให้เปิด http://192.168.4.1 ได้)
รัน:  python3 tools/build_web.py     (รันซ้ำทุกครั้งที่แก้ไฟล์ใน mobile/src)"""
import os, glob, subprocess, sys
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
src = os.path.join(root, "mobile", "src")
rd = lambda p: open(p, encoding="utf-8").read()
html = rd(os.path.join(src, "index.html"))
css = rd(os.path.join(src, "app.css"))
js = "\n".join(rd(p) for p in sorted(glob.glob(os.path.join(src, "js", "*.js"))))
if "</script" in js: sys.exit("js มี </script")
out = html.replace("/*@CSS@*/", css).replace("/*@JS@*/", js)
os.makedirs(os.path.join(root, "mobile", "www"), exist_ok=True)
open(os.path.join(root, "mobile", "www", "index.html"), "w", encoding="utf-8").write(out)
print("mobile/www/index.html", len(out.encode("utf-8")), "bytes")
subprocess.check_call([sys.executable, os.path.join(root, "tools", "embed_web.py")])
