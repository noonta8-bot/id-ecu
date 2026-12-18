/* ============================================================
   เอนจินอ่าน XDF (TunerPro) + อ่าน/เขียนค่าในไฟล์ .bin  — ไม่แตะ DOM (ทดสอบด้วย node ได้)
   รองรับ XDF แบบ XML : XDFTABLE (แกน x/y/z) · XDFCONSTANT · XDFFLAG · BASEOFFSET · DEFAULTS · CATEGORY
   สูตรแปลงค่า MATH equation (ตัวแปร X) ทั้งขาอ่านและขาเขียน (แก้สูตรกลับให้อัตโนมัติ)
   ============================================================ */
const XDF = {};
/* ---- XML ตัวเล็ก (ไม่พึ่ง DOMParser) ---- */
XDF.xml = function (s, thai) {
  const root = { n: "#", a: {}, c: [], t: "" }, st = [root], re = /<!--[\s\S]*?-->|<\?[\s\S]*?\?>|<!\[CDATA\[([\s\S]*?)\]\]>|<(\/?)([A-Za-z_][\w:.-]*)((?:\s+[\w:.-]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*(\/?)>|([^<]+)/g;
  const ent = t => t.replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&quot;/g, '"').replace(/&apos;/g, "'").replace(/&#(\d+);/g, (m, d) => { d = +d; return String.fromCharCode(thai && ((d >= 0xA1 && d <= 0xDA) || (d >= 0xDF && d <= 0xFB)) ? 0x0E01 + d - 0xA1 : d); }).replace(/&#x([0-9a-f]+);/gi, (m, h) => String.fromCharCode(parseInt(h, 16))).replace(/&amp;/g, "&");
  let m;
  while ((m = re.exec(s))) {
    const cur = st[st.length - 1];
    if (m[3]) {
      if (m[2]) { if (st.length > 1) st.pop(); continue; }
      const a = {}; String(m[4] || "").replace(/([\w:.-]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g, (x, k, v1, v2) => { a[k] = ent(v1 != null ? v1 : v2); return ""; });
      const nd = { n: m[3], a, c: [], t: "" }; cur.c.push(nd); if (!m[5]) st.push(nd);
    } else if (m[1] != null) cur.t += m[1];
    else if (m[6] != null) cur.t += ent(m[6]);
  }
  return root;
};
const xk = (nd, name) => nd.c.filter(x => x.n === name);
const x1 = (nd, name) => nd.c.find(x => x.n === name);
const xt = (nd, name, d) => { const e = x1(nd, name); return e ? e.t.trim() : d; };
const xnum = (v, d) => { if (v == null || v === "") return d; v = String(v).trim(); const n = /^-?0x/i.test(v) ? parseInt(v, 16) : parseFloat(v); return isNaN(n) ? d : n; };
/* ---- สูตร ---- */
XDF.fn = function (eq) {
  if (!eq) return null;
  let e = String(eq).replace(/\s+/g, "").replace(/\^/g, "**").replace(/\bln\(/gi, "Math.log(").replace(/\blog\(/gi, "Math.log10(").replace(/\b(sqrt|abs|sin|cos|tan|exp|floor|ceil|round|pow|min|max)\(/gi, (m, f) => "Math." + f.toLowerCase() + "(").replace(/\bpi\b/gi, "Math.PI");
  const chk = e.replace(/Math\.(log10|log|sqrt|abs|sin|cos|tan|exp|floor|ceil|round|pow|min|max|PI)/g, "").replace(/\bX\b/g, "");
  if (/[^0-9.+\-*\/%(),eE\s*]/.test(chk.replace(/\*\*/g, "*"))) return null;      // มีตัวแปร/คำอื่นที่ไม่รู้จัก -> ไม่ใช้สูตร
  try { const f = new Function("X", "return (" + e + ");"); const t = f(1); return typeof t === "number" && isFinite(t) ? f : null; } catch (er) { return null; }
};
/* ---- นิยามของแต่ละค่า (def) : { kind, title, cat, addr, bits, signed, lsb, float, f(raw)->value, units, dec, min, max } ---- */
XDF.def = function (nd, H) {
  const em = x1(nd, "EMBEDDEDDATA"), D = H.defaults, d = { addr: -1, bits: D.bits, signed: D.signed, lsb: D.lsb, float: D.float, stride: 0, colmajor: false };
  if (em) {
    d.addr = xnum(em.a.mmedaddress, -1); d.bits = xnum(em.a.mmedelementsizebits, D.bits);
    const fl = xnum(em.a.mmedtypeflags, 0); d.signed = fl & 1 ? 1 : (em.a.mmedtypeflags == null ? D.signed : 0); d.lsb = fl & 2 ? 1 : (em.a.mmedtypeflags == null ? D.lsb : 0); d.colmajor = !!(fl & 4); d.float = (fl & 0x10000) ? 1 : D.float;
    d.ms = xnum(em.a.mmedmajorstridebits, 0); d.ns = xnum(em.a.mmedminorstridebits, 0);
  }
  const mt = x1(nd, "MATH"); d.eq = mt ? mt.a.equation || "" : ""; d.f = XDF.fn(d.eq) || (x => x);
  d.lin = (() => { const a = d.f(0), b = d.f(1), c = d.f(7); return Math.abs(c - (a + (b - a) * 7)) < 1e-9 * (1 + Math.abs(c)); })();
  d.units = xt(nd, "units", ""); d.dec = xnum(xt(nd, "decimalpl", ""), -1); d.min = xnum(xt(nd, "min", ""), null); d.max = xnum(xt(nd, "max", ""), null);
  d.bytes = Math.max(1, d.bits >> 3); d.count = xnum(xt(nd, "indexcount", ""), 1);
  return d;
};
XDF.parse = function (text, name) {
  const thai = /&#(1[6-9]\d|2[0-4]\d|25[01]);/.test(text) && !/&#(2[5-9]\d|[3-9]\d\d|\d{4,});/.test(text), root = XDF.xml(text, thai), X = root.c.find(c => c.n === "XDFFORMAT");
  if (!X) throw new Error("ไม่ใช่ไฟล์ XDF แบบ XML");
  const hd = x1(X, "XDFHEADER") || { c: [], a: {} }, df = x1(hd, "DEFAULTS"), bo = x1(hd, "BASEOFFSET");
  const H = { name: name || "", title: xt(hd, "deftitle", name || ""), base: 0, cats: {}, defaults: { bits: df ? xnum(df.a.datasizeinbits, 8) : 8, signed: df ? xnum(df.a.signed, 0) : 0, lsb: df ? xnum(df.a.lsbfirst, 0) : 0, float: df ? xnum(df.a.float, 0) : 0, dec: df ? xnum(df.a.sigdigits, 2) : 2 } };
  if (bo) H.base = xnum(bo.a.offset, 0) * (xnum(bo.a.subtract, 0) ? -1 : 1);
  const rg = x1(hd, "REGION"); H.region = rg ? xnum(rg.a.size, 0) : 0;            // ขนาดไฟล์ที่ XDF นี้ทำมาให้ (ใช้เตือนเมื่อเปิดกับ BIN คนละขนาด)
  xk(hd, "CATEGORY").forEach(c => { H.cats[xnum(c.a.index, 0)] = c.a.name || ""; });
  const catOf = nd => { const cm = xk(nd, "CATEGORYMEM")[0]; if (!cm) return "ทั่วไป"; const i = xnum(cm.a.category, 0) - 1; return H.cats[i] || H.cats[xnum(cm.a.index, -9)] || "ทั่วไป"; };
  const byUid = {}; X.c.forEach(nd => { if (nd.a && nd.a.uniqueid != null && (nd.n === "XDFTABLE" || nd.n === "XDFCONSTANT")) byUid[xnum(nd.a.uniqueid, -1)] = nd; });
  const axisOf = a => {                                           // นิยามแกน : ที่อยู่ในไฟล์ หรือโยงไปตารางอื่น
    const d = XDF.def(a, H), ei = x1(a, "embedinfo"), lk = ei ? xnum(ei.a.linkobjid, -1) : -1, em = x1(a, "EMBEDDEDDATA");
    if ((d.addr < 0 || !em || em.a.mmedaddress == null) && lk >= 0 && byUid[lk]) {
      const sn = byUid[lk], zn = sn.n === "XDFTABLE" ? xk(sn, "XDFAXIS").find(q => q.a.id === "z") : sn;
      if (zn) { const sd = XDF.def(zn, H); if (sd.addr >= 0) { const cnt = d.count > 1 ? d.count : (xk(sn, "XDFAXIS").reduce((p, q) => p * (q.a.id === "z" ? 1 : Math.max(1, XDF.def(q, H).count)), 1) || 1);
        Object.assign(d, { addr: sd.addr, bits: sd.bits, signed: sd.signed, lsb: sd.lsb, float: sd.float, eq: sd.eq, f: sd.f, lin: sd.lin, bytes: sd.bytes, ms: sd.ms, ns: sd.ns, colmajor: sd.colmajor, count: cnt, linkTitle: xt(sn, "title", "") });
        if (!xt(a, "decimalpl", "") ) d.dec = sd.dec; if (!d.units) d.units = sd.units; } }
    }
    const ms = d.ms > 0 ? d.ms >> 3 : 0, ns = d.ns > 0 ? d.ns >> 3 : 0; d.stride = ms || ns || 0; return d;
  };
  const items = [];
  X.c.forEach(nd => {
    try {
      if (nd.n === "XDFCONSTANT") { const d = XDF.def(nd, H); d.kind = "const"; d.title = xt(nd, "title", "(ไม่มีชื่อ)"); d.cat = catOf(nd); d.desc = xt(nd, "description", ""); d.id = items.length; if (d.addr >= 0) items.push(d); }
      else if (nd.n === "XDFFLAG") { const em = x1(nd, "EMBEDDEDDATA"); if (!em) return; const d = { kind: "flag", title: xt(nd, "title", "(ไม่มีชื่อ)"), cat: catOf(nd), desc: xt(nd, "description", ""), addr: xnum(em.a.mmedaddress, -1), bits: xnum(em.a.mmedelementsizebits, 8), mask: xnum(xt(nd, "mask", "1"), 1), lsb: xnum(em.a.mmedtypeflags, 0) & 2 ? 1 : 0, signed: 0, float: 0, id: items.length }; d.bytes = Math.max(1, d.bits >> 3); if (d.addr >= 0) items.push(d); }
      else if (nd.n === "XDFTABLE") {
        const ax = {}; xk(nd, "XDFAXIS").forEach(a => { ax[a.a.id] = a; });
        const z = ax.z; if (!z) return;
        let dz = XDF.def(z, H), tx = ax.x ? axisOf(ax.x) : null, ty = ax.y ? axisOf(ax.y) : null, zem = x1(z, "EMBEDDEDDATA");
        const sameAx = a => a && a.addr >= 0 && zem && a.addr === dz.addr;
        if (sameAx(tx)) tx = null; if (sameAx(ty)) ty = null;                 // แกนที่ชี้ไบต์เดียวกับข้อมูล (XDF ผิด) ไม่ใช่แกนจริง
        // ขนาดตาราง: ใช้ mmedrowcount/mmedcolcount ของข้อมูล (z) ก่อน เหมือน TunerPro ; ไม่มีค่อยใช้จำนวนบนแกน
        const zc = xnum(zem && zem.a.mmedcolcount, 0), zr = xnum(zem && zem.a.mmedrowcount, 0);
        const cols = Math.max(1, zc || (tx ? tx.count : 1)), rows = Math.max(1, zr || (ty ? ty.count : 1));
        const labels = a => a ? xk(a, "LABEL").sort((p, q) => xnum(p.a.index, 0) - xnum(q.a.index, 0)).map(l => l.a.value) : [];
        const d = Object.assign(dz, { kind: "table", title: xt(nd, "title", "(ไม่มีชื่อ)"), cat: catOf(nd), desc: xt(nd, "description", ""), cols, rows, x: tx && tx.addr >= 0 ? tx : null, y: ty && ty.addr >= 0 ? ty : null, xl: labels(ax.x), yl: labels(ax.y), id: items.length });
        if (d.x) d.x.cnt = cols; if (d.y) d.y.cnt = rows;
        if (d.addr >= 0) items.push(d);
      }
    } catch (e) { /* ข้ามรายการที่อ่านไม่ได้ */ }
  });
  H.items = items; return H;
};
/* ---- อ่าน/เขียน raw ---- */
XDF.rd = function (u, off, d) {
  if (off < 0 || off + d.bytes > u.length) return null;
  const dv = new DataView(u.buffer, u.byteOffset, u.byteLength), le = !!d.lsb;
  if (d.float && d.bytes === 4) return dv.getFloat32(off, le);
  if (d.bytes === 1) return d.signed ? dv.getInt8(off) : dv.getUint8(off);
  if (d.bytes === 2) return d.signed ? dv.getInt16(off, le) : dv.getUint16(off, le);
  if (d.bytes === 3) { const a = u[off], b = u[off + 1], c = u[off + 2], v = le ? a | (b << 8) | (c << 16) : (a << 16) | (b << 8) | c; return d.signed && v & 0x800000 ? v - 0x1000000 : v; }
  return d.signed ? dv.getInt32(off, le) : dv.getUint32(off, le);
};
XDF.wr = function (u, off, d, v) {
  if (off < 0 || off + d.bytes > u.length) return false;
  const dv = new DataView(u.buffer, u.byteOffset, u.byteLength), le = !!d.lsb;
  if (d.float && d.bytes === 4) dv.setFloat32(off, v, le);
  else if (d.bytes === 1) dv.setUint8(off, v & 255);
  else if (d.bytes === 2) dv.setUint16(off, v & 0xFFFF, le);
  else if (d.bytes === 3) { v &= 0xFFFFFF; if (le) { u[off] = v & 255; u[off + 1] = (v >> 8) & 255; u[off + 2] = (v >> 16) & 255; } else { u[off] = (v >> 16) & 255; u[off + 1] = (v >> 8) & 255; u[off + 2] = v & 255; } }
  else dv.setUint32(off, v >>> 0, le);
  return true;
};
XDF.rng = d => { const n = Math.pow(2, d.bytes * 8); return d.signed ? [-n / 2, n / 2 - 1] : [0, n - 1]; };
XDF.toVal = (d, raw) => d.f(raw);
XDF.toRaw = function (d, v) {
  if (d.float) return v;
  const [lo, hi] = XDF.rng(d);
  if (d.lin) { const a = d.f(0), b = d.f(1); if (b === a) return Math.max(lo, Math.min(hi, 0)); return Math.max(lo, Math.min(hi, Math.round((v - a) / (b - a)))); }
  let L = lo, R = hi; const inc = d.f(R) >= d.f(L);                      // สูตรไม่เป็นเส้นตรง: หาค่าใกล้สุดด้วยการแบ่งครึ่ง (ต้องเพิ่ม/ลดต่อเนื่อง)
  for (let i = 0; i < 40 && R - L > 1; i++) { const M = Math.floor((L + R) / 2); if ((d.f(M) < v) === inc) L = M; else R = M; }
  return Math.abs(d.f(L) - v) <= Math.abs(d.f(R) - v) ? L : R;
};
XDF.fmt = function (d, v) {
  if (v == null || isNaN(v)) return "--";
  let n = d.dec >= 0 ? d.dec : (d.lin && Math.abs(d.f(1) - d.f(0)) >= 1 ? 0 : 2);
  const s = v.toFixed(Math.min(6, n)); return s;
};
/* ที่อยู่ในไฟล์ = ที่อยู่ใน XDF + BASEOFFSET + ค่าปรับของผู้ใช้ */
XDF.off = (H, adj, a) => a + (H.base || 0) + (adj || 0);
/* ระยะห่างของข้อมูล (stride) แบบ TunerPro : major = ระยะระหว่างช่องที่อยู่ติดกันในแถว (คอลัมน์ถัดไป) , minor = ระยะระหว่างแถว
   (ถ้าเป็น column-major สลับกัน) ; ถ้าเป็น 0 = เรียงต่อกัน เช่น EOT/IAT (ข้อมูลสลับกับแกน เว้น 2 ไบต์) , Fuel/Ign Cut (เว้น 10 ไบต์) */
XDF.strides = function (t) {
  const n = t.bytes, ms = t.ms > 0 ? t.ms >> 3 : 0, ns = t.ns > 0 ? t.ns >> 3 : 0, cols = t.cols || 1, rows = t.rows || 1;
  // ไม่ระบุ minor : แถวถัดไปเริ่มต่อจากไบต์สุดท้ายของช่องสุดท้าย = (จำนวน-1)×ระยะ + ขนาดช่อง (ตรวจกับ K2J-TH1-64K : ข้อมูลสลับ 4 ไบต์ แถวละ 34 ไบต์)
  if (t.colmajor) { const rs = ms || n, cs = ns || (rows > 1 ? (rows - 1) * rs + n : rs); return [rs, cs]; }
  const cs = ms || n, rs = ns || (cols > 1 ? (cols - 1) * cs + n : cs); return [rs, cs];
};
XDF.cellAddr = function (t, r, c) { const [rs, cs] = XDF.strides(t); return t.addr + r * rs + c * cs; };
/* เช็คว่า XDF ตรงรุ่นกับ BIN ไหม : ตารางรอบ (RPM) ต้องไล่ขึ้นเรียบในช่วง 300–20000
   (ใช้ค่าจริงแทนขนาดใน REGION เพราะ XDF 48 KB หลายตัวก็เขียน REGION เป็น 64 KB) ; rdv(t, r, c) = ค่าช่อง */
XDF.sanity = function (H, rdv) {
  const rp = (H.items || []).filter(t => t.kind === "table" && /^\s*(rpm|รอบเครื่อง)/i.test(t.title) && (t.rows === 1 || t.cols === 1) && t.rows * t.cols >= 5);
  for (const t of rp) {
    const n = t.rows * t.cols, v = []; for (let i = 0; i < n; i++) v.push(t.rows === 1 ? rdv(t, 0, i) : rdv(t, i, 0));
    if (v.some(x => x == null || !isFinite(x) || x < 300 || x > 20000) || v.some((x, i) => i && x < v[i - 1])) return "⚠ ตาราง “" + t.title + "” ค่าไม่เรียง (" + v.slice(0, 4).map(x => x == null ? "--" : Math.round(x)).join(", ") + " …) — XDF น่าจะไม่ตรงรุ่น/ขนาดกับ BIN นี้ ค่าในตารางอื่นจะเพี้ยนด้วย";
  }
  return "";
};
/* ตรวจว่าทุกรายการอยู่ในขนาดไฟล์ไหม (ใช้เดาออฟเซ็ต) */
XDF.maxEnd = function (H) { let mx = 0, mn = 1e9; H.items.forEach(t => { mn = Math.min(mn, t.addr); const e = t.kind === "table" ? XDF.cellAddr(t, t.rows - 1, t.cols - 1) + t.bytes : t.addr + t.bytes; mx = Math.max(mx, e); }); return [mn, mx]; };
XDF.guessAdj = function (H, size) { const [mn, mx] = XDF.maxEnd(H), b = H.base || 0; if (!H.items.length) return 0; if (mx + b <= size && mn + b >= 0) return 0; for (const o of [-0x8000, -0x10000, -0x4000, 0x8000]) if (mx + b + o <= size && mn + b + o >= 0) return o; return 0; };
/* เช็คซัม Honda: ผลรวมทุกไบต์ = 0 (mod 256) โดยปรับไบต์ที่ address 0 */
XDF.sumOk = u => { let s = 0; for (let i = 0; i < u.length; i++) s += u[i]; return (s & 255) === 0; };
XDF.fixSum = u => { let s = 0; for (let i = 1; i < u.length; i++) s += u[i]; const b = (256 - (s & 255)) & 255, ch = u[0] !== b; u[0] = b; return ch; };
XDF.isText = u => { let i = 0; if (u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) i = 3; if (u[0] === 0xFF && u[1] === 0xFE) return "utf16"; while (i < u.length && u[i] <= 32) i++; return u[i] === 60 ? "utf8" : ""; };
XDF.cp874 = function (u) {                                      // ภาษาไทย Windows-874 / TIS-620 -> ข้อความ (ทำเอง ไม่พึ่ง TextDecoder)
  const sp = { 0x80: 0x20AC, 0x85: 0x2026, 0x91: 0x2018, 0x92: 0x2019, 0x93: 0x201C, 0x94: 0x201D, 0x95: 0x2022, 0x96: 0x2013, 0x97: 0x2014, 0xA0: 0xA0 };
  let s = "", i = 0; if (u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) i = 3;
  const out = []; for (; i < u.length; i++) { const b = u[i]; out.push(b < 0x80 ? b : (b >= 0xA1 && b <= 0xDA) || (b >= 0xDF && b <= 0xFB) ? 0x0E01 + b - 0xA1 : sp[b] || 63); }
  for (let k = 0; k < out.length; k += 8000) s += String.fromCharCode.apply(null, out.slice(k, k + 8000)); return s;
};
XDF.decode = function (u) {
  const t = XDF.isText(u); if (t === "utf16") return new TextDecoder("utf-16le").decode(u);
  try { return new TextDecoder("utf-8", { fatal: true }).decode(u).replace(/^\uFEFF/, ""); } catch (e) { return XDF.cp874(u); }   // ไม่ใช่ UTF-8 = ไฟล์ ANSI ไทย
};

/* ที่อยู่ของสมาชิกที่ i บนแกน (แกนที่โยงมาจากตารางอื่นใช้ cellFn) */
XDF.axAddr = (d, i) => d.cellFn ? d.cellFn(i) : d.addr + i * (d.stride || d.bytes);
