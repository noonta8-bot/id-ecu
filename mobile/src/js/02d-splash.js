/* ============================================================
   ภาพหน้าบูตของเกจ : เลือกรูปในมือถือ -> แอปแปลงเป็น "โค้ด C" ความละเอียดเต็มจอ 320x240 (RGB565)
   -> ดาวน์โหลด/คัดลอกเป็นไฟล์ splash_custom.h -> วางไว้ที่ include/ แล้ว Build เฟิร์มแวร์
   (ไม่ส่งภาพผ่านบลูทูธอีกแล้ว : ภาพไม่แตก ไม่ค้าง และได้เต็มความละเอียดจอ)
   รูปแบบโค้ดเหมือน tools/img2splash.py : ปัดสีเป็น RGB565 แบบใกล้สุด + Floyd-Steinberg แบบ serpentine
   ============================================================ */
const LG = { W: 320, H: 240, fit: "cover", dither: true, name: "", url: "", code: "", vals: null, src: null, msg: "", wait: null, busy: false };
const LG_FILE = "splash_custom.h";

/* ย่อรูปทีละครึ่ง (คมกว่าย่อทีเดียวมาก ๆ) แล้วคืน canvas ขนาด tw x th */
function lgScale(src, tw, th) {
  let cur = src, cw = src.naturalWidth || src.width, ch = src.naturalHeight || src.height;
  tw = Math.max(1, Math.round(tw)); th = Math.max(1, Math.round(th));
  while (cw >= tw * 2 || ch >= th * 2) {
    const nw = cw >= tw * 2 ? Math.max(tw, cw >> 1) : cw, nh = ch >= th * 2 ? Math.max(th, ch >> 1) : ch;
    const t = document.createElement("canvas"); t.width = nw; t.height = nh;
    const x = t.getContext("2d"); x.imageSmoothingEnabled = true; x.imageSmoothingQuality = "high"; x.drawImage(cur, 0, 0, nw, nh);
    cur = t; cw = nw; ch = nh;
  }
  if (cw === tw && ch === th && cur !== src) return cur;
  const o = document.createElement("canvas"); o.width = tw; o.height = th;
  const c = o.getContext("2d"); c.imageSmoothingEnabled = true; c.imageSmoothingQuality = "high"; c.drawImage(cur, 0, 0, tw, th);
  return o;
}

/* RGBA (W*H*4) -> RGB565 (Uint16Array) : ปัดเศษใกล้สุด + Floyd-Steinberg serpentine (dither=false = ไม่กระจายสี เหมาะโลโก้สีเรียบ) */
function lgTo565(rgba, W, H, dither) {
  const a = new Float32Array(W * H * 3), out = new Uint16Array(W * H), mx = [31, 63, 31], q = [0, 0, 0];
  for (let i = 0; i < W * H; i++) { a[i * 3] = rgba[i * 4]; a[i * 3 + 1] = rgba[i * 4 + 1]; a[i * 3 + 2] = rgba[i * 4 + 2]; }
  for (let y = 0; y < H; y++) {
    const rev = dither && (y & 1), d = rev ? -1 : 1;
    for (let k = 0; k < W; k++) {
      const x = rev ? W - 1 - k : k, p = (y * W + x) * 3;
      for (let c = 0; c < 3; c++) {
        const old = a[p + c]; let v = Math.round(old / 255 * mx[c]); v = v < 0 ? 0 : v > mx[c] ? mx[c] : v; q[c] = v;
        if (dither) {
          const err = old - v / mx[c] * 255, xn = x + d, xb = x - d;
          if (xn >= 0 && xn < W) a[p + d * 3 + c] += err * 7 / 16;
          if (y + 1 < H) {
            const pn = p + W * 3;
            if (xb >= 0 && xb < W) a[pn - d * 3 + c] += err * 3 / 16;
            a[pn + c] += err * 5 / 16;
            if (xn >= 0 && xn < W) a[pn + d * 3 + c] += err * 1 / 16;
          }
        }
      }
      out[y * W + x] = (q[0] << 11) | (q[1] << 5) | q[2];
    }
  }
  return out;
}

/* ข้อความโค้ด C (ไฟล์ splash_custom.h) */
function lgToCode(vals, W, H, name) {
  const hx = v => "0x" + (v + 0x10000).toString(16).slice(1).toUpperCase();
  const L = ["#pragma once", "#include <Arduino.h>", "",
    "// ภาพหน้าบูต/รีบูตที่ตั้งเอง RGB565 " + W + "x" + H + " (เต็มความละเอียดจอ) — สร้างจากแอป จากรูป: " + String(name || "").replace(/[^\w.\- ]/g, "_"),
    "// วางไฟล์นี้ไว้ที่ include/" + LG_FILE + " แล้ว Build เฟิร์มแวร์ใหม่ (เฟิร์มแวร์จะใช้ภาพนี้แทนภาพมาตรฐานอัตโนมัติ)",
    "#define SPLASH_CUSTOM_W " + W, "#define SPLASH_CUSTOM_H " + H, "",
    "// เก็บใน flash (PROGMEM) ใช้ tft.pushImage() โดยเปิด setSwapBytes(true)",
    "static const uint16_t SPLASH_CUSTOM[SPLASH_CUSTOM_W * SPLASH_CUSTOM_H] PROGMEM = {"];
  for (let i = 0; i < vals.length; i += 16) {
    const r = []; for (let j = i; j < i + 16 && j < vals.length; j++) r.push(hx(vals[j]));
    L.push("  " + r.join(",") + ",");
  }
  L.push("};", "");
  return L.join("\n");
}

function lgBuild() {                                         // วาดรูปลง 320x240 -> แปลง RGB565 -> สร้างโค้ด + ภาพตัวอย่าง
  if (!LG.src) return;
  const iw = LG.src.naturalWidth || LG.src.width, ih = LG.src.naturalHeight || LG.src.height;
  const k = LG.fit === "cover" ? Math.max(LG.W / iw, LG.H / ih) : LG.fit === "stretch" ? 0 : Math.min(LG.W / iw, LG.H / ih);
  const dw = k ? iw * k : LG.W, dh = k ? ih * k : LG.H;
  const c = document.createElement("canvas"); c.width = LG.W; c.height = LG.H;
  const x = c.getContext("2d"); x.fillStyle = "#000"; x.fillRect(0, 0, LG.W, LG.H);
  const sc = lgScale(LG.src, dw, dh);
  x.imageSmoothingEnabled = false; x.drawImage(sc, Math.round((LG.W - sc.width) / 2), Math.round((LG.H - sc.height) / 2));
  const vals = lgTo565(x.getImageData(0, 0, LG.W, LG.H).data, LG.W, LG.H, LG.dither);
  LG.vals = vals; LG.code = lgToCode(vals, LG.W, LG.H, LG.name);
  const pc = document.createElement("canvas"); pc.width = LG.W; pc.height = LG.H;                  // ตัวอย่าง = ผลหลังแปลงเป็น RGB565 จริง
  const px = pc.getContext("2d"), im = px.createImageData(LG.W, LG.H);
  for (let i = 0; i < vals.length; i++) {
    const v = vals[i], r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    im.data[i * 4] = (r << 3) | (r >> 2); im.data[i * 4 + 1] = (g << 2) | (g >> 4); im.data[i * 4 + 2] = (b << 3) | (b >> 2); im.data[i * 4 + 3] = 255;
  }
  px.putImageData(im, 0, 0); LG.url = pc.toDataURL("image/png");
}
function lgPicked(file) {
  if (!file) return;
  const img = new Image(), u = URL.createObjectURL(file);
  img.onload = () => {
    LG.src = img; LG.name = file.name; LG.msg = "";
    try { lgBuild(); } catch (e) { LG.src = null; LG.code = ""; LG.url = ""; LG.msg = "✗ แปลงรูปไม่สำเร็จ (รูปใหญ่เกินหน่วยความจำมือถือ?) ลองย่อรูปให้เล็กลงก่อน"; }
    URL.revokeObjectURL(u); lgRefresh();
  };
  img.onerror = () => { LG.src = null; LG.code = ""; LG.url = ""; LG.msg = "✗ เปิดรูปนี้ไม่ได้ — ใช้ไฟล์ PNG หรือ JPG"; URL.revokeObjectURL(u); lgRefresh(); };
  img.src = u;
}
function lgRefresh() { const b = $("#setOpts"); if (b) b._h = null; if (typeof setSub !== "undefined" && setSub === "logo") renderSetSub(); S.dirty = true; }

function lgDownload() {                                      // ดาวน์โหลด/แชร์ไฟล์ splash_custom.h
  if (!LG.code) return;
  try {
    const f = new File([LG.code], LG_FILE, { type: "text/plain" });
    if (navigator.canShare && navigator.canShare({ files: [f] })) { navigator.share({ files: [f], title: LG_FILE }).catch(() => {}); return; }
  } catch (e) {}
  try {
    const a = document.createElement("a"); a.href = URL.createObjectURL(new Blob([LG.code], { type: "text/plain" })); a.download = LG_FILE;
    document.body.appendChild(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 800); toast("ดาวน์โหลด " + LG_FILE, 3000); return;
  } catch (e) {}
  lgCopy();
}
async function lgCopy() {                                    // คัดลอกโค้ดทั้งหมดไปวางเองได้
  if (!LG.code) return;
  try { await navigator.clipboard.writeText(LG.code); toast("คัดลอกโค้ดแล้ว — วางลงไฟล์ include/" + LG_FILE, 4000); return; } catch (e) {}
  try {
    const t = document.createElement("textarea"); t.value = LG.code; t.style.cssText = "position:fixed;left:-9999px;top:0";
    document.body.appendChild(t); t.select(); const ok = document.execCommand("copy"); t.remove();
    toast(ok ? "คัดลอกโค้ดแล้ว — วางลงไฟล์ include/" + LG_FILE : "คัดลอกไม่ได้ ใช้ปุ่มดาวน์โหลดแทน", 4000);
  } catch (e) { toast("คัดลอกไม่ได้ ใช้ปุ่มดาวน์โหลดแทน", 4000); }
}

/* ---- ลบโลโก้เก่าที่เคยส่งผ่านบลูทูธ (เฟิร์มแวร์รุ่น 1.3.x) ---- */
function lgWaitReply(ev, ms) { return new Promise(res => { const t = setTimeout(() => { LG.wait = null; res(null); }, ms); LG.wait = { ev, done: o => { clearTimeout(t); LG.wait = null; res(o); } }; }); }
function lgOnReply(o) { if (LG.wait && LG.wait.ev === o.ev) LG.wait.done(o); }   // เรียกจาก onObj case "img"
async function lgDelete() {
  if (LG.busy) return;
  if (S.link !== "on" || transport() !== "ble") { toast("ต้องเชื่อมต่อเกจทางบลูทูธก่อน"); return; }
  if (!(await confirmBox("ลบโลโก้เก่าที่เคยส่งผ่านบลูทูธออกจากเกจ?", "ลบ"))) return;
  LG.busy = true; send("I d"); const r = await lgWaitReply("d", 4000); LG.busy = false;
  LG.msg = r && r.ok ? "ลบแล้ว — เกจจะใช้ภาพที่ฝังในเฟิร์มแวร์ตอนบูตครั้งต่อไป" : "เกจไม่ตอบ"; lgRefresh();
}

function logoHtml() {
  const st = S.st || {}, has = st.spl, kb = LG.code ? Math.round(LG.code.length / 1024) : 0;
  let h = '<div class="box">' + okv("เฟิร์มแวร์เกจ", st.fw || "--") + (has ? okv("โลโก้เก่าที่ส่งทางบลูทูธ", '<span class="hl">ยังค้างอยู่ในเกจ</span>') : "") + "</div>";
  h += oh("รูปหน้าบูต", LG.src ? LG.name : "ยังไม่ได้เลือกรูป", obtn("logopick", "เลือกรูป"));
  if (LG.url) {
    h += '<div style="padding:8px;text-align:center"><img src="' + LG.url + '" style="width:320px;max-width:100%;aspect-ratio:4/3;image-rendering:pixelated;border:1px solid #1e8bff;border-radius:6px;background:#000"><div class="note">ตัวอย่างความละเอียดจริง 320×240 (หลังแปลงเป็นสี RGB565 ที่จอเกจแสดงได้)</div></div>';
    h += oh("การจัดภาพ", "", oseg("lgfit", [["cover", "เต็มจอ (ครอป)"], ["contain", "เห็นทั้งภาพ"], ["stretch", "ยืดเต็ม"]], LG.fit));
    h += oh("กระจายสี (dither)", "เปิด = ภาพไล่เฉดเนียน ปิด = โลโก้สีเรียบคมกว่า", osw("lgdith", LG.dither));
    h += '<div style="padding:8px">' + obtn("logodl", "ดาวน์โหลดไฟล์ " + LG_FILE + " (" + kb + " KB)", "grn") + "</div>";
    h += '<div style="padding:0 8px 8px">' + obtn("logocopy", "หรือ คัดลอกโค้ดทั้งหมด") + "</div>";
    h += '<div class="note"><b>ขั้นต่อไป :</b><br>1) วางไฟล์ <b>' + LG_FILE + '</b> ไว้ในโฟลเดอร์ <b>include/</b> ของโปรเจกต์ (อัปโหลดขึ้น GitHub ทับของเดิมได้เลย)<br>2) Build เฟิร์มแวร์ใหม่ (GitHub → Actions → Build Firmware)<br>3) อัปเดตเฟิร์มแวร์เข้าเกจ (ตั้งค่า → เฟิร์มแวร์เกจ / OTA) — เกจจะใช้ภาพนี้ตอนบูตทันที ไม่ต้องตั้งค่าอื่น</div>';
  }
  if (LG.msg) h += '<div class="note ' + (/^✓/.test(LG.msg) ? "good" : /^✗/.test(LG.msg) ? "bad" : "") + '">' + LG.msg.replace(/[<>&]/g, "") + "</div>";
  if (has) h += oh("ลบโลโก้เก่าในเกจ", "เป็นภาพที่เคยส่งทางบลูทูธ (รุ่นเก่า) — ถ้าไม่ลบ เกจจะใช้ภาพเก่าก่อนภาพที่ฝังในเฟิร์มแวร์", obtn("logodel", "ลบ"));
  h += '<div class="note"><b>วิธีเตรียมรูป :</b> ใช้รูปแนวนอนสัดส่วน 4:3 (เช่น 640×480 หรือ 960×720) PNG/JPG ยิ่งคมยิ่งดี — แอปย่อเป็น 320×240 เต็มจอให้เอง ตัวหนังสือควรหนาและอยู่ห่างขอบ ~5% รายละเอียดดูไฟล์ docs/วิธีเปลี่ยนโลโก้หน้าบูต.md</div>';
  return h;
}
