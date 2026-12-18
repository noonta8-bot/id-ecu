/* ============================================================
   แก้ไขรอม (Tune) แบบ TunerPro : เปิด .bin + .xdf จากภายนอก -> แก้ตารางน้ำมัน/ไฟ/ค่าคงที่ (รอบตัด ฯลฯ) -> บันทึก .bin ลงมือถือ หรือส่งเข้าเกจ
   รองรับไฟล์ 48 KB (49,152) และ 64 KB (65,536) ; เอนจินอ่าน XDF อยู่ที่ 02f-xdf.js
   ============================================================ */
const TUNE = { bin: null, orig: null, binName: "", xdfName: "", H: { items: [], base: 0, cats: {} }, adj: 0, man: [], cur: null, sel: new Set(), anchor: null, cmp: null, cmpName: "", zoom: 1, full: false, list: true, mode: "sel", axEdit: false, addSel: false, zr: 3, zc: 3, tools: false, tab: "", menu: false, axmap: {}, axPick: null, axc: [], base: new Set(), tv: "", undo: [], q: "", msg: "", clip: null, form: null, want: false, coll: {}, saveT: null, ready: false, v3: false, at: false };
const TUNE_SIZES = [49152, 65536];
try { TUNE.man = JSON.parse(localStorage.getItem("nui.tune.man") || "[]") || []; } catch (e) { TUNE.man = []; }
try { TUNE.axmap = JSON.parse(localStorage.getItem("nui.tune.axmap") || "{}") || {}; } catch (e) { TUNE.axmap = {}; }
try { const u = JSON.parse(localStorage.getItem("nui.tune.ui") || "{}"); if (u.zoom >= .5 && u.zoom <= 2.6) TUNE.zoom = u.zoom; if (u.mode === "pan") TUNE.mode = "pan"; if (u.tools === true) TUNE.tools = true; if (u.v3 === true) TUNE.v3 = true; } catch (e) {}
const tuneUiSave = () => { try { localStorage.setItem("nui.tune.ui", JSON.stringify({ zoom: TUNE.zoom, mode: TUNE.mode, tools: TUNE.tools, v3: TUNE.v3 })); } catch (e) {} };
/* ---- เก็บไฟล์ที่เปิดไว้ (IndexedDB) ให้เปิดแอปมาแล้วยังอยู่ ---- */
const tdb = () => new Promise(res => { try { const r = indexedDB.open("nui_tune", 1); r.onupgradeneeded = () => r.result.createObjectStore("kv"); r.onsuccess = () => res(r.result); r.onerror = () => res(null); } catch (e) { res(null); } });
async function tput(k, v) { try { const db = await tdb(); if (!db) return; await new Promise(r => { const q = db.transaction("kv", "readwrite").objectStore("kv").put(v, k); q.onsuccess = q.onerror = () => r(); }); } catch (e) {} }
async function tget(k) { try { const db = await tdb(); if (!db) return null; return await new Promise(r => { const q = db.transaction("kv").objectStore("kv").get(k); q.onsuccess = () => r(q.result == null ? null : q.result); q.onerror = () => r(null); }); } catch (e) { return null; } }
function tuneSaveSoon() { clearTimeout(TUNE.saveT); TUNE.saveT = setTimeout(() => { tput("bin", TUNE.bin); tput("orig", TUNE.orig); tput("meta", { binName: TUNE.binName, xdfName: TUNE.xdfName, adj: TUNE.adj }); }, 700); }
const tEsc = s => String(s == null ? "" : s).replace(/[<>&"]/g, "");
const tMsg = (m) => { TUNE.msg = m; tuneTop(); };

/* ---- รายการทั้งหมด = จาก XDF + ที่เพิ่มเอง ---- */
function tuneMan(m, i) {
  const sc = +m.scale || 1, of = +m.offs || 0, d = { kind: m.kind, title: m.title || "(ไม่มีชื่อ)", cat: "รายการที่เพิ่มเอง", desc: "", addr: m.addr | 0, bits: m.bits || 8, bytes: (m.bits || 8) >> 3, signed: m.signed ? 1 : 0, lsb: m.lsb ? 1 : 0, float: 0, mask: m.mask || 1, f: x => x * sc + of, lin: true, units: m.units || "", dec: m.dec == null ? -1 : m.dec, cols: m.cols || 1, rows: m.rows || 1, abs: true, man: true, id: "m" + i, x: null, y: null, xl: [], yl: [] };
  return d;
}
let TI = [];                                                     // แคชรายการ
function tuneRefreshItems() { TI = TUNE.H.items.map((t, i) => (t.uid = "x" + i, t)).concat(TUNE.man.map((m, i) => { const d = tuneMan(m, i); d.uid = "m" + i; return d; })); tuneAxes(); }
/* แกน X/Y ของตาราง : ใช้ตามที่ XDF ระบุ ; ถ้าไฟล์ไม่ได้ระบุที่อยู่แกน -> ลองโยงกับตารางแกน (เช่น TPS 1×25 / RPM 1×29) ที่จำนวนตรงกัน ; ผู้ใช้เลือกเองได้ */
function tAxisFrom(src, n, how) {
  const d = Object.assign({}, src, { count: n, linkTitle: src.title, how: how || "" }), vert = src.cols === 1;
  d.cellFn = i => vert ? XDF.cellAddr(src, i, 0) : XDF.cellAddr(src, 0, i); return d;
}
function tuneAxes() {
  const oneD = TUNE.H.items.filter(t => t.kind === "table" && (t.cols === 1 || t.rows === 1) && t.cols * t.rows > 1);
  TI.forEach(t => {
    if (t.kind !== "table" || t.man) return;
    if (t.x0 === undefined) { t.x0 = t.x || null; t.y0 = t.y || null; }
    const ov = TUNE.axmap[TUNE.xdfName + "|" + t.title] || {};
    [["x", t.cols, /tps|องศา|คันเร่ง|throttle/i], ["y", t.rows, /rpm|รอบ/i]].forEach(([k, n, re]) => {
      let ax = t[k + "0"], src = null, how = "";
      if (ov[k]) { src = oneD.find(s => s !== t && s.title === ov[k] && s.cols * s.rows === n); how = "เลือกเอง"; }
      if (!src && !ax && n > 1 && !(t[k + "l"] || []).length) {
        let c = oneD.filter(s => s !== t && s.cols * s.rows === n); if (c.length > 1) c = c.filter(s => re.test(s.title)); if (c.length === 1) { src = c[0]; how = "เลือกให้อัตโนมัติ"; }
      }
      t[k] = src ? tAxisFrom(src, n, how) : ax;
    });
  });
}
const tLabs = l => (l || []).length && l.every(v => /^0(\.0+)?$/.test(String(v).trim())) ? [] : (l || []);   // ป้าย “0.00” ทั้งแถว = ค่าตั้งต้นของ TunerPro ไม่ใช่ชื่อจริง -> ใช้ #1 #2 …
const tFind = id => TI.find(t => t.uid === id);
const tOff = (t, a) => t.abs ? a : XDF.off(TUNE.H, TUNE.adj, a);
function tCell(t, k) {
  const p = k.split(",");
  if (p[0] === "z") return { d: t, off: tOff(t, XDF.cellAddr(t, +p[1], +p[2])) };
  if (p[0] === "x") return { d: t.x, off: tOff(t, XDF.axAddr(t.x, +p[1])) };
  return { d: t.y, off: tOff(t, XDF.axAddr(t.y, +p[1])) };
}
function tIn(t) {                                                // รายการนี้อยู่ในขนาดไฟล์ทั้งหมดไหม
  if (!TUNE.bin) return false; const n = TUNE.bin.length;
  const ok = (d, a) => { const o = tOff(t, a); return o >= 0 && o + d.bytes <= n; };
  if (t.kind !== "table") return ok(t, t.addr);
  return ok(t, XDF.cellAddr(t, 0, 0)) && ok(t, XDF.cellAddr(t, t.rows - 1, t.cols - 1)) && (!t.x || ok(t.x, XDF.axAddr(t.x, 0)) && ok(t.x, XDF.axAddr(t.x, t.cols - 1))) && (!t.y || ok(t.y, XDF.axAddr(t.y, 0)) && ok(t.y, XDF.axAddr(t.y, t.rows - 1)));
}
const tFlagOn = (t, off) => { const r = XDF.rd(TUNE.bin, off, t); return r != null && ((r & t.mask) >>> 0) === (t.mask >>> 0); };   // ธง = บิตตามมาสก์ครบทุกบิต (อ่านตามขนาด/ลำดับไบต์ใน XDF)
const tuneSanity = () => TUNE.bin ? XDF.sanity(TUNE.H, (t, r, c) => tVal(tCell(t, "z," + r + "," + c))) : "";
function tVal(c) { const r = XDF.rd(TUNE.bin, c.off, c.d); return r == null ? null : XDF.toVal(c.d, r); }
function tOrigVal(c) { const r = XDF.rd(TUNE.orig, c.off, c.d); return r == null ? null : XDF.toVal(c.d, r); }
function tChanged(c) { for (let i = 0; i < c.d.bytes; i++) if (TUNE.bin[c.off + i] !== TUNE.orig[c.off + i]) return true; return false; }
function tDiffBytes() { let n = 0; const a = TUNE.bin, b = TUNE.orig; if (!a || !b) return 0; for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) n++; return n; }
function tItemChanged(t) {
  if (t.kind !== "table") { const c = { d: t, off: tOff(t, t.addr) }; return tChanged(c); }
  for (let r = 0; r < t.rows; r++) for (let c = 0; c < t.cols; c++) if (tChanged(tCell(t, "z," + r + "," + c))) return true;
  return false;
}

/* ---- แก้ค่า (พร้อมย้อนกลับ) ---- */
function tWrite(batch, c, v) {                                   // v = ค่าที่แสดง (หลังสูตร)
  const raw = XDF.toRaw(c.d, v); if (c.off < 0 || c.off + c.d.bytes > TUNE.bin.length) return;
  batch.push({ off: c.off, b: TUNE.bin.slice(c.off, c.off + c.d.bytes) }); XDF.wr(TUNE.bin, c.off, c.d, raw);
}
function tCommit(batch) { if (!batch.length) return; TUNE.undo.push(batch); if (TUNE.undo.length > 60) TUNE.undo.shift(); tuneSaveSoon(); }
function tuneUndo() { const b = TUNE.undo.pop(); if (!b) { toast("ไม่มีอะไรให้ย้อน"); return; } for (let i = b.length - 1; i >= 0; i--) TUNE.bin.set(b[i].b, b[i].off); tuneSaveSoon(); tuneAll(); }
function tuneApply(op, val) {
  const t = tFind(TUNE.cur); if (!t || !TUNE.sel.size) { toast("เลือกช่องในตารางก่อน"); return; }
  if (op === "div" && val === 0) { toast("หารด้วย 0 ไม่ได้"); return; }
  const cmp = TUNE.cmp || TUNE.orig, batch = [];
  TUNE.sel.forEach(k => {
    const c = tCell(t, k), cur = tVal(c); if (cur == null) return; let n = cur;
    if (op === "set") n = val; else if (op === "add") n = cur + val; else if (op === "sub") n = cur - val; else if (op === "mul") n = cur * val; else if (op === "div") n = cur / val; else if (op === "pct") n = cur * (1 + val / 100);
    else if (op === "rev") { const o = tOrigVal(c); if (o != null) n = o; }
    else if (op === "cmp") { const r = XDF.rd(cmp, c.off, c.d); if (r != null) n = XDF.toVal(c.d, r); }
    if (!isFinite(n)) return; tWrite(batch, c, n);
  });
  tCommit(batch); tuneEd(); tuneTop(); tuneList();
}
function tuneSmooth() {                                          // เฉลี่ยกับช่องรอบข้าง 3×3 (ช่องข้อมูล) หรือ 3 ช่อง (แกน)
  const t = tFind(TUNE.cur); if (!t || t.kind !== "table") return;
  const ks = [...TUNE.sel].map(k => k.split(",")); if (!ks.length) { toast("เลือกช่องในตารางก่อน"); return; }
  const batch = [], z = ks.filter(p => p[0] === "z").map(p => [+p[1], +p[2]]);
  if (z.length) {
    const src = {}; for (let r = 0; r < t.rows; r++) for (let c = 0; c < t.cols; c++) src[r + "," + c] = tVal(tCell(t, "z," + r + "," + c));
    z.forEach(([r, c]) => { let s = 0, n = 0; for (let a = -1; a <= 1; a++) for (let b = -1; b <= 1; b++) { const v = src[(r + a) + "," + (c + b)]; if (v != null) { s += v; n++; } } if (n) tWrite(batch, tCell(t, "z," + r + "," + c), s / n); });
  } else {
    ["x", "y"].forEach(kd => { const n = kd === "x" ? t.cols : t.rows, v = []; for (let i = 0; i < n; i++) v[i] = tVal(tCell(t, kd + "," + i));
      ks.filter(p => p[0] === kd).forEach(p => { const i = +p[1]; let s = 0, m = 0; for (let a = -1; a <= 1; a++) if (v[i + a] != null) { s += v[i + a]; m++; } if (m) tWrite(batch, tCell(t, kd + "," + i), s / m); }); });
  }
  tCommit(batch); tuneEd(); tuneTop(); tuneList();
}
/* Interpolate X / Y / XY : ค่าที่ปลายของช่องที่เลือกเป็นตัวตั้ง แล้วไล่เส้นตรงตามลำดับช่อง (เหมือน TunerPro) */
function tuneInterp(mode) {
  const t = tFind(TUNE.cur); if (!t || t.kind !== "table") return;
  const ks = [...TUNE.sel].map(k => k.split(",")), z = ks.filter(p => p[0] === "z").map(p => [+p[1], +p[2]]), batch = [];
  const get = k => tVal(tCell(t, k)), put = (k, v) => { if (v != null && isFinite(v)) tWrite(batch, tCell(t, k), v); };
  const line = (cells, key) => { if (cells.length < 2) return; const a = cells[0], b = cells[cells.length - 1], n = b - a; if (n < 2) return; const v0 = get(key(a)), v1 = get(key(b)); cells.forEach(i => { if (i !== a && i !== b) put(key(i), v0 + (v1 - v0) * (i - a) / n); }); };
  if (z.length) {
    if (mode === "x") { const m = {}; z.forEach(([r, c]) => (m[r] = m[r] || []).push(c)); Object.keys(m).forEach(r => line(m[r].sort((p, q) => p - q), c => "z," + r + "," + c)); }
    else if (mode === "y") { const m = {}; z.forEach(([r, c]) => (m[c] = m[c] || []).push(r)); Object.keys(m).forEach(c => line(m[c].sort((p, q) => p - q), r => "z," + r + "," + c)); }
    else {
      const r0 = Math.min(...z.map(p => p[0])), r1 = Math.max(...z.map(p => p[0])), c0 = Math.min(...z.map(p => p[1])), c1 = Math.max(...z.map(p => p[1]));
      if (r1 - r0 < 1 || c1 - c0 < 1) { toast("Interpolate XY ต้องเลือกเป็นกรอบอย่างน้อย 2×2 ช่อง"); return; }
      const g = (r, c) => get("z," + r + "," + c), v00 = g(r0, c0), v01 = g(r0, c1), v10 = g(r1, c0), v11 = g(r1, c1);
      z.forEach(([r, c]) => { const u = (c - c0) / (c1 - c0), w = (r - r0) / (r1 - r0), top = v00 + (v01 - v00) * u, bot = v10 + (v11 - v10) * u; put("z," + r + "," + c, top + (bot - top) * w); });
    }
  } else ["x", "y"].forEach(kd => { const ix = ks.filter(p => p[0] === kd).map(p => +p[1]).sort((p, q) => p - q); line(ix, i => kd + "," + i); });
  if (!batch.length) { toast("เลือกอย่างน้อย 3 ช่องติดกันในแถว/คอลัมน์ (ปลายสองด้านเป็นค่าตั้งต้น)"); return; }
  tCommit(batch); tuneEd(); tuneTop(); tuneList();
}
function tuneCopy() {
  const t = tFind(TUNE.cur); if (!t) return; const z = [...TUNE.sel].filter(k => k[0] === "z").map(k => k.split(",").map(Number)); if (!z.length) { toast("เลือกช่องข้อมูลก่อน"); return; }
  const r0 = Math.min(...z.map(p => p[1])), c0 = Math.min(...z.map(p => p[2])), cells = z.map(p => ({ r: p[1] - r0, c: p[2] - c0, v: tVal(tCell(t, "z," + p[1] + "," + p[2])) }));
  TUNE.clip = cells; toast("คัดลอก " + cells.length + " ช่องแล้ว");
}
function tunePaste() {
  const t = tFind(TUNE.cur); if (!t || !TUNE.clip) { toast("ยังไม่ได้คัดลอก"); return; }
  const z = [...TUNE.sel].filter(k => k[0] === "z").map(k => k.split(",").map(Number)); if (!z.length) { toast("แตะช่องที่จะวางก่อน (มุมซ้ายบน)"); return; }
  const r0 = Math.min(...z.map(p => p[1])), c0 = Math.min(...z.map(p => p[2])), batch = [];
  TUNE.clip.forEach(q => { const r = r0 + q.r, c = c0 + q.c; if (r < t.rows && c < t.cols && q.v != null) tWrite(batch, tCell(t, "z," + r + "," + c), q.v); });
  tCommit(batch); tuneEd(); tuneTop();
}

/* ---- เปิดไฟล์ ---- */
function tuneLoadBin(u, name) {
  if (TUNE_SIZES.indexOf(u.length) < 0) { tMsg("✗ รองรับไฟล์ 48 KB (49,152 ไบต์) หรือ 64 KB (65,536 ไบต์) เท่านั้น — ไฟล์นี้ " + u.length.toLocaleString() + " ไบต์"); return false; }
  TUNE.bin = Uint8Array.from(u); TUNE.orig = Uint8Array.from(u); TUNE.binName = name || "rom.bin"; TUNE.undo = []; TUNE.cmp = null; TUNE.cmpName = ""; TUNE.sel.clear(); TUNE.cur = null;
  TUNE.adj = XDF.guessAdj(TUNE.H, u.length); tuneSaveSoon(); tMsg("✓ เปิด " + tEsc(TUNE.binName) + " (" + (u.length >> 10) + " KB)" + (TUNE.H.items.length ? "" : " — ต่อไปเปิดไฟล์ XDF หรือเพิ่มรายการเอง")); tuneAll(); return true;
}
function tuneLoadXdf(u, name) {
  if (!XDF.isText(u)) {
    tMsg("✗ ไฟล์ XDF นี้ถูกเข้ารหัส/ป้องกันไว้ (ไม่ใช่ XML) แอปอ่านไม่ได้ — ต้องใช้ XDF แบบไม่ล็อก (ขอผู้ทำไฟล์ส่งแบบไม่ป้องกันมา) หรือกด “+ เพิ่มรายการเอง” ใส่ที่อยู่ตารางเอง");
    return false;
  }
  try {
    const text = XDF.decode(u), H = XDF.parse(text, name); if (!H.items.length) { tMsg("✗ อ่านไฟล์ XDF ได้ แต่ไม่พบตาราง/ค่าคงที่ที่ใช้ได้"); return false; }
    TUNE.H = H; TUNE.xdfName = name || "def.xdf"; TUNE.cur = null; TUNE.sel.clear(); if (TUNE.bin) TUNE.adj = XDF.guessAdj(H, TUNE.bin.length);
    tput("xdfraw", Uint8Array.from(u)); tuneSaveSoon(); tuneRefreshItems(); tMsg("✓ เปิด XDF " + tEsc(TUNE.xdfName) + " — พบ " + H.items.length + " รายการ" + (TUNE.adj ? " · ปรับออฟเซ็ตที่อยู่ให้ " + (TUNE.adj < 0 ? "-" : "+") + Math.abs(TUNE.adj).toString(16).toUpperCase() : "")); tuneAll(); return true;
  } catch (e) { tMsg("✗ อ่าน XDF ไม่ได้: " + tEsc(e && e.message)); return false; }
}
async function tuneFile(kind, f) {
  if (!f) return;
  try { const u = new Uint8Array(await f.arrayBuffer()); if (kind === "bin") tuneLoadBin(u, f.name); else tuneLoadXdf(u, f.name); } catch (e) { tMsg("✗ อ่านไฟล์ไม่ได้"); }
}
function tuneOnDump(buf, name) { TUNE.want = false; if (tuneLoadBin(buf, name)) go("tune"); }       // เรียกจาก romDownload เมื่อกด "จากเกจ"

/* ---- บันทึก ---- */
function tuneFixed() { const u = Uint8Array.from(TUNE.bin), ch = XDF.fixSum(u); return { u, ch }; }
function tuneSavePhone() {
  if (!TUNE.bin) { toast("ยังไม่ได้เปิดไฟล์ .bin"); return; }
  const { u, ch } = tuneFixed(); TUNE.bin = Uint8Array.from(u); tuneSaveSoon();
  const nm = (TUNE.binName.replace(/\.[^.]*$/, "") || "rom").replace(/_tuned$/, "") + "_tuned.bin";
  romSave(u, nm); tMsg("✓ บันทึกไฟล์ " + nm + (ch ? " (แก้เช็คซัมที่ address 0 ให้แล้ว)" : "")); tuneTop();
}
async function tuneSaveGauge() {
  if (!TUNE.bin) { toast("ยังไม่ได้เปิดไฟล์ .bin"); return; }
  if (TUNE.bin.length !== ROM.SIZE) { tMsg("✗ เกจอัดเข้า ECU ได้เฉพาะไฟล์ 64 KB — ไฟล์ 48 KB บันทึกลงมือถือได้อย่างเดียว"); return; }
  if (!romReady()) return;
  const { u } = tuneFixed(); TUNE.bin = Uint8Array.from(u); tuneSaveSoon();
  ROM.file = u; ROM.name = (TUNE.binName.replace(/\.[^.]*$/, "") || "rom").replace(/_tuned$/, "") + "_tuned.bin"; ROM.crc = romCrc32(u);
  await romUpload(ROM.fslot); tMsg("ส่งเข้าช่อง " + ROM.fslot + " ของเกจแล้ว (ดูผลที่หน้า แฟลช) — จากนั้นอัดเข้า ECU ที่หน้าแฟลช");
}
async function tuneClose(kind) {
  if (kind === "bin") {
    const n = TUNE.bin ? tDiffBytes() : 0;
    if (n > 0 && !(await confirmBox("ไฟล์ BIN มีการแก้ไข " + n + " ไบต์ที่ยังไม่ได้บันทึก — ปิดไฟล์เลย?", "ปิดไฟล์"))) return;
    TUNE.bin = null; TUNE.orig = null; TUNE.binName = ""; TUNE.undo = []; TUNE.cmp = null; TUNE.cmpName = ""; TUNE.sel.clear(); TUNE.cur = null; TUNE.list = true; AT.run = false; AT.cells = {};
    tput("bin", null); tput("orig", null); tMsg("✓ ปิดไฟล์ BIN แล้ว");
  } else {
    TUNE.H = { items: [], base: 0, cats: {} }; TUNE.xdfName = ""; TUNE.cur = null; TUNE.sel.clear(); TUNE.list = true; AT.run = false;
    tput("xdfraw", null); tMsg("✓ ปิดไฟล์ XDF แล้ว");
  }
  tuneSaveSoon(); tuneAll();
}
function tuneFromGauge() { if (!romReady()) return; TUNE.want = true; romDownload(ROM.fslot); }

/* ---- หน้าจอ ---- */
const T$ = id => document.getElementById(id);
function tuneTop() {
  const el = T$("tnTop"); if (!el) return;
  const b = TUNE.bin, n = b ? tDiffBytes() : 0;
  let slots = ""; for (let i = 1; i <= 4; i++) slots += '<button class="chip' + (i === ROM.fslot ? " on" : "") + '" data-tn="slot_' + i + '">' + i + (ROM.slots[i] && ROM.slots[i].ok ? "●" : "") + "</button>";
  const chip = (lab, name, has, kind, open) => '<span class="tnFile' + (has ? " on" : "") + '">' + (has ? '<b title="' + tEsc(name) + '">' + lab + " " + tEsc(name) + '</b><button class="x" data-act="tn_close' + kind + '" aria-label="ปิด ' + lab + '">✕ ปิด</button>' : '<button class="op" data-act="tn_' + open + '">+ เปิด ' + lab + "</button>") + "</span>";
  const h = '<div class="tnBar">' + chip("BIN", TUNE.binName, !!b, "bin", "bin") + chip("XDF", TUNE.xdfName, TUNE.H.items.length > 0, "xdf", "xdf") +
    '<span class="grow"></span><button class="btn sm ' + (TUNE.list ? "grn" : "ghost") + '" data-tn="list">☰ รายการ</button>' + obtn("tn_undo", "↶ ย้อน", "ghost") +
    obtn("tn_savep", "💾 บันทึกลงมือถือ", b ? "grn" : "ghost") + obtn("tn_saveg", "➜ ส่งเข้าเกจ " + ROM.fslot, b && b.length === ROM.SIZE ? "" : "ghost") +
    '<button class="btn sm ' + (TUNE.menu ? "grn" : "ghost") + '" data-tn="menu">⋯ เพิ่มเติม</button></div>' +
    (TUNE.menu ? '<div class="tnMenu">' + obtn("tn_gdl", "ดึงไฟล์จากเกจ ช่อง " + ROM.fslot, "ghost") + '<span class="tnSl chips">ช่อง ' + slots + "</span>" + obtn("tn_add", "+ เพิ่มรายการเอง", "ghost") +
      '<button class="btn sm ' + (TUNE.full ? "grn" : "ghost") + '" data-tn="full">' + (TUNE.full ? "ออกเต็มจอ" : "เต็มจอ") + "</button>" +
      '<span class="tnAdjL">ออฟเซ็ตที่อยู่ (hex): <input id="tnAdj" type="text" inputmode="text" autocomplete="off" autocapitalize="off" value="' + (TUNE.adj < 0 ? "-" : "") + Math.abs(TUNE.adj).toString(16).toUpperCase() + '"></span></div>' : "") +
    '<div class="tnInfo"><span>BIN: <b>' + (b ? (b.length >> 10) + " KB · เช็คซัม " + (XDF.sumOk(b) ? '<i class="g">✓</i>' : '<i class="y">จะแก้ตอนบันทึก</i>') + " · แก้ " + n + " ไบต์" : '<i class="y">ยังไม่ได้เปิด</i>') + "</b></span>" +
    "<span>XDF: <b>" + (TUNE.H.items.length ? TUNE.H.items.length + " รายการ" : '<i class="y">ยังไม่ได้เปิด</i>') + "</b></span></div>" +
    (b && tuneSanity() ? '<div class="note bad">' + tEsc(tuneSanity()) + "</div>" : "") +
    (TUNE.msg ? '<div class="note ' + (/^✓/.test(TUNE.msg) ? "good" : /^✗/.test(TUNE.msg) ? "bad" : "") + '">' + TUNE.msg.replace(/[<>&]/g, "") + "</div>" : "");
  if (el._h !== h) { el.innerHTML = h; el._h = h; }
}
function tuneList() {
  const el = T$("tnList"); if (!el) return; if (!TUNE.bin) { el.innerHTML = '<div class="note">เปิดไฟล์ .bin ก่อน</div>'; return; }
  const q = TUNE.q.trim().toLowerCase(), cats = {};
  TI.forEach(t => { if (q && (t.title + " " + t.cat).toLowerCase().indexOf(q) < 0) return; (cats[t.cat] = cats[t.cat] || []).push(t); });
  let h = ""; const names = Object.keys(cats);
  if (!names.length) h = '<div class="note">' + (TI.length ? "ไม่พบรายการ" : "ยังไม่มีรายการ — เปิดไฟล์ XDF หรือกด “+ เพิ่มรายการเอง”") + "</div>";
  names.forEach(cn => {
    const open = q || !TUNE.coll[cn];
    h += '<button class="tnCat" data-tn="cat_' + tEsc(cn) + '">' + (open ? "▾ " : "▸ ") + tEsc(cn) + " <small>" + cats[cn].length + "</small></button>";
    if (open) cats[cn].forEach(t => { const ok = tIn(t), ch = ok && tItemChanged(t); h += '<button class="tnIt' + (t.uid === TUNE.cur ? " on" : "") + (ok ? "" : " bad") + '" data-it="' + t.uid + '"><span class="ic">' + (t.kind === "table" ? "▦" : t.kind === "flag" ? "⚑" : "#") + "</span>" + tEsc(t.title) + (t.kind === "table" ? " <small>" + t.cols + "×" + t.rows + "</small>" : "") + (ch ? ' <i class="y">●</i>' : "") + (ok ? "" : " <small>นอกไฟล์</small>") + "</button>"; });
  });
  if (el._h !== h) { el.innerHTML = h; el._h = h; }
}
function tHeat(v, lo, hi) { if (v == null) return "#222"; if (hi <= lo) return "hsl(215,45%,22%)"; const x = Math.max(0, Math.min(1, (v - lo) / (hi - lo))); return "hsl(" + Math.round(215 - 215 * x) + ",62%," + (22 + 8 * x) + "%)"; }
const tAxF = (a, v) => { const s = XDF.fmt(a, v); return s.indexOf(".") < 0 ? s : s.replace(/\.?0+$/, ""); };
const tZone = (n, i) => i >= 3 ? [0, n] : [Math.ceil(n * i / 3), Math.ceil(n * (i + 1) / 3)];
function tZoneLab(t, kd, i) {                                       // ป้ายโซน: ช่วงค่าแกนจริงจากไฟล์
  const n = kd === "r" ? t.rows : t.cols, ax = kd === "r" ? t.y : t.x, [a, b] = tZone(n, i); if (b <= a) return "";
  if (!ax) return (a + 1) + "–" + b;
  const g = k => { const v = tVal(tCell(t, k)); return v == null ? "?" : tAxF(ax, v); }, p = kd === "r" ? "y," : "x,";
  return g(p + a) + "–" + g(p + (b - 1));
}
function tuneEd() {
  const el = T$("tnEd"); if (!el) return;
  if (!TUNE.bin) { el.innerHTML = '<div class="note" style="padding:14px;font-size:20px;line-height:1.6">เริ่มใช้งาน:<br>① “เปิด BIN” เลือกไฟล์รอม (48 หรือ 64 KB) จากมือถือ หรือ “จากเกจ” ดึงจากช่องในเกจ<br>② “เปิด XDF” เลือกไฟล์นิยามตาราง (XDF แบบ XML ของ TunerPro) — ไม่มี XDF ก็ใช้ “+ เพิ่มรายการเอง” ได้<br>③ แตะรายการด้านซ้าย แล้วลากนิ้วเลือกช่อง แก้ค่า แล้ว “บันทึกลงมือถือ” หรือ “ส่งเข้าเกจ” (เช็คซัมแก้ให้อัตโนมัติ)</div>'; el._h = null; return; }
  if (TUNE.form) { tuneForm(el); return; }
  const t = tFind(TUNE.cur);
  if (!t) { el.innerHTML = '<div class="note" style="padding:14px;font-size:20px">เลือกรายการทางซ้ายเพื่อแก้ไข</div>'; el._h = null; return; }
  if (TUNE.axPick) { tuneAxPick(el, t); return; }
  const keepX = el.querySelector(".tnGrid"), sx = keepX ? keepX.scrollLeft : 0, sy = keepX ? keepX.scrollTop : 0;
  let h = '<div class="tnHd"><b>' + tEsc(t.title) + "</b><small>" + (t.units ? tEsc(t.units) + " · " : "") + "0x" + t.addr.toString(16).toUpperCase() + " · " + t.bits + " บิต" + (t.eq ? " · สูตร " + tEsc(t.eq) : "") + "</small>" +
    '<button class="btn sm ghost" data-tn="list">' + (TUNE.list ? "ซ่อนรายการ" : "☰ รายการ") + "</button>" + (t.man ? obtn("tn_delman", "ลบรายการ", "red") : "") + "</div>";
  if (!tIn(t)) { el.innerHTML = h + '<div class="note bad" style="padding:12px;font-size:19px">ที่อยู่ของรายการนี้อยู่นอกไฟล์ — ลองแก้ “ออฟเซ็ตที่อยู่ (hex)” ด้านบน (เช่น -8000)</div>'; return; }
  if (t.kind === "flag") {
    const c = { d: t, off: tOff(t, t.addr) }, on = tFlagOn(t, c.off);
    el.innerHTML = h + '<div style="padding:14px"><button class="btn ' + (on ? "grn" : "ghost") + '" data-tn="flag">' + (on ? "เปิด (1)" : "ปิด (0)") + "</button> <small class='note'>บิตมาสก์ 0x" + t.mask.toString(16).toUpperCase() + "</small></div>"; return;
  }
  if (t.kind === "const") {
    const c = { d: t, off: tOff(t, t.addr) }, v = tVal(c), o = tOrigVal(c), raw = XDF.rd(TUNE.bin, c.off, t);
    el.innerHTML = h + '<div style="padding:12px;display:flex;flex-wrap:wrap;gap:10px;align-items:center"><input id="tnCv" type="text" inputmode="decimal" autocomplete="off" value="' + XDF.fmt(t, v) + '" style="width:200px"><span class="note">' + tEsc(t.units) + "</span>" + obtn("tn_cset", "บันทึกค่า", "grn") + obtn("tn_crev", "คืนค่าเดิม", "ghost") + "</div>" +
      '<div class="note" style="padding:0 14px 8px">ค่าดิบ ' + raw + " (0x" + (raw >>> 0).toString(16).toUpperCase() + ") · ค่าเดิมในไฟล์ " + XDF.fmt(t, o) + (t.desc ? "<br>" + tEsc(t.desc) : "") + "</div>"; return;
  }
  /* ---- ตาราง ---- */
  let lo = 1e18, hi = -1e18; const vals = [];
  for (let r = 0; r < t.rows; r++) { vals[r] = []; for (let c = 0; c < t.cols; c++) { const v = tVal(tCell(t, "z," + r + "," + c)); vals[r][c] = v; if (v != null) { lo = Math.min(lo, v); hi = Math.max(hi, v); } } }
  const axc = (a, i, k, lab, dim) => {
    if (a) { const c = tCell(t, k), v = tVal(c); return '<td class="ax' + (TUNE.axEdit ? " edit" : "") + (TUNE.sel.has(k) ? " sel" : "") + (tChanged(c) ? " chg" : "") + '" data-k="' + k + '">' + tAxF(a, v) + "</td>"; }
    const lb = lab[i] != null ? lab[i] : (dim > 1 ? "#" + (i + 1) : "ค่า"); return '<td class="ax" data-k="' + k + '">' + tEsc(lb) + "</td>";
  };
  const nx = (t.x ? 1 : 0) + (t.y ? 1 : 0), miss = t.cols > 1 && !t.x && !(t.xl || []).length || t.rows > 1 && !t.y && !(t.yl || []).length;
  const note = [t.x && t.x.how ? "แกน X ← " + t.x.linkTitle + " (" + t.x.how + ")" : t.x && t.x.linkTitle ? "แกน X ← " + t.x.linkTitle : "", t.y && t.y.how ? "แกน Y ← " + t.y.linkTitle + " (" + t.y.how + ")" : t.y && t.y.linkTitle ? "แกน Y ← " + t.y.linkTitle : ""].filter(Boolean).join(" · ");
  const viewMode = TUNE.at ? "a" : TUNE.v3 ? "3" : "t", seg = (k, l) => '<button class="seg' + (viewMode === k ? " on" : "") + '" data-tn="view_' + k + '">' + l + "</button>";
  h += '<div class="tnAxBar">' + (miss ? '<span class="y">ไฟล์ XDF ไม่ได้ระบุแกนของตารางนี้ — เลือกแกนที่ “ขนาด/แกน” →</span>' : "<span>" + tEsc(note) + "</span>") + (t.cols > 1 && t.rows > 1 ? '<span class="segs">' + seg("t", "▦ ตาราง") + seg("3", "⛰ 3D") + seg("a", "🎯 ออโต้จูน") + "</span>" : "") + "</div>";
  const useAt = TUNE.at && t.cols > 1 && t.rows > 1, use3 = !useAt && TUNE.v3 && t.cols > 1 && t.rows > 1;
  if (useAt) h += atHtml(t); else if (use3) h += tn3Html(t); else {
    h += '<div class="tnGrid ' + TUNE.mode + '" id="tnGrid" style="--tz:' + TUNE.zoom + '"><table class="tnT"><tr><td class="corner">' + (t.y && t.y.units ? tEsc(t.y.units) + "↓ " : "") + (t.x && t.x.units ? tEsc(t.x.units) + "→" : "") + "</td>";
  for (let c = 0; c < t.cols; c++) h += axc(t.x, c, "x," + c, tLabs(t.xl), t.cols); h += "</tr>";
  for (let r = 0; r < t.rows; r++) {
    h += "<tr>" + axc(t.y, r, "y," + r, tLabs(t.yl), t.rows);
    for (let c = 0; c < t.cols; c++) { const k = "z," + r + "," + c, v = vals[r][c], ce = tCell(t, k); h += '<td class="z' + (TUNE.sel.has(k) ? " sel" : "") + (tChanged(ce) ? " chg" : "") + '" data-k="' + k + '" style="background:' + tHeat(v, lo, hi) + '">' + XDF.fmt(t, v) + "</td>"; }
    h += "</tr>";
  }
  h += "</table></div>";
  }
  /* ---- เครื่องมือ (แถวเดียวเล็ก ๆ + ลิ้นชักเปิดเมื่อกดแท็บ) ---- */
  const B = (a, l, c) => '<button class="btn sm' + (c ? " " + c : "") + '" data-tn="' + a + '">' + l + "</button>";
  const zr = (kd, cur) => ["ทั้งหมด", "ต้น", "กลาง", "ท้าย"].map((nm, j) => { const i = j === 0 ? 3 : j - 1, lb = tZoneLab(t, kd, i); return '<button class="btn sm' + (cur === i ? " grn" : " ghost") + '" data-tn="zone_' + kd + "_" + i + '">' + nm + (lb && i < 3 ? "<small>" + lb + "</small>" : "") + "</button>"; }).join("");
  const tb = (k, l) => B("tab_" + k, l + (TUNE.tab === k ? " ▾" : " ▴"), TUNE.tab === k ? "grn" : "ghost");
  if (!useAt) {
    h += '<div class="tnTools"><div class="tnRow"><input id="tnVal" type="text" inputmode="decimal" autocomplete="off" placeholder="ค่า" value="' + tEsc(TUNE.tv) + '">' +
      B("op_set", "ใส่ค่า", "grn") + B("op_add", "+") + B("op_sub", "−") + B("op_mul", "×") + B("op_div", "÷") + B("op_pct", "%") + '<span class="grow"></span><span class="note" id="tnCnt"></span>' + tb("sel", "เลือก") + tb("adj", "ปรับแต่ง") + tb("view", "ขนาด/แกน") + "</div>";
    if (TUNE.tab === "sel") {
      h += '<div class="tnRow">' + B("mode", TUNE.mode === "sel" ? "✋ ลากเลือก (เปิด)" : "↔ โหมดเลื่อน", TUNE.mode === "sel" ? "grn" : "ghost") + B("addsel", "เลือกเพิ่ม " + (TUNE.addSel ? "เปิด" : "ปิด"), TUNE.addSel ? "grn" : "ghost") + B("all", "ทั้งตาราง", "ghost") + B("rowsel", "แถว", "ghost") + B("colsel", "คอลัมน์", "ghost") + B("clr", "ล้าง", "ghost") + B("axedit", "แก้แกน " + (TUNE.axEdit ? "เปิด" : "ปิด"), TUNE.axEdit ? "grn" : "ghost") + "</div>" +
        (t.cols * t.rows > 3 ? '<div class="tnRow"><span class="tnLb">โซนรอบ</span>' + zr("r", TUNE.zr) + "</div>" + (t.cols > 1 ? '<div class="tnRow"><span class="tnLb">โซนคันเร่ง</span>' + zr("c", TUNE.zc) + "</div>" : "") : "");
    } else if (TUNE.tab === "adj") {
      h += '<div class="tnRow">' + B("smooth", "Smooth") + B("ix", "Interpolate X") + B("iy", "Interpolate Y") + B("ixy", "Interpolate XY") + B("op_rev", "คืนเดิม", "ghost") + B("copy", "คัดลอก", "ghost") + B("paste", "วาง", "ghost") + "</div>" +
        '<div class="tnRow">' + B("op_cmp", "ก๊อปจากไฟล์เทียบ") + B("cmpopen", "เปิด BIN เทียบ", "ghost") + (TUNE.cmp ? B("cmpclr", "ใช้ไฟล์ตั้งต้น", "ghost") : "") + '<span class="note">เทียบกับ: ' + tEsc(TUNE.cmp ? TUNE.cmpName : "ไฟล์ตั้งต้นตอนเปิด") + "</span></div>";
    } else if (TUNE.tab === "view") {
      h += '<div class="tnRow"><span class="tnLb">ขนาด</span>' + B("zout", "A−", "ghost") + '<input type="range" id="tnZoom" min="0.5" max="2.6" step="0.05" value="' + TUNE.zoom + '">' + B("zin", "A+", "ghost") + B("fit", "พอดีจอ", "ghost") + '<span class="note">บีบนิ้วขยาย/ย่อได้</span></div>' +
        '<div class="tnRow"><span class="tnLb">แกน</span>' + B("axpick_x", "แกน X (TPS)", "ghost") + B("axpick_y", "แกน Y (RPM)", "ghost") + "</div>";
    }
    h += "</div>";
  }
  el.innerHTML = h; el._h = null;
  const g = el.querySelector(".tnGrid"); if (g) { g.scrollLeft = sx; g.scrollTop = sy; }
  tuneSelPaint();
  if (use3) tn3Draw();
  if (useAt) atUpdate();
}
function tuneSelPaint() {                                          // ทาสีช่องที่เลือก โดยไม่วาดตารางใหม่ (ลากนิ้วลื่น)
  if (T$("atGrid")) { atUpdate(); const na = T$("tnCnt"); if (na) na.textContent = "เลือก " + TUNE.sel.size + " ช่อง"; return; }
  if (T$("tn3c")) {                                                // โหมดกราฟ 3D : วาดกราฟใหม่ + อัปเดตจำนวนช่อง/ค่าในกล่องใส่ค่า
    tn3Draw(); const n3 = T$("tnCnt"); if (n3) n3.textContent = "เลือก " + TUNE.sel.size + " ช่อง";
    const t3 = tFind(TUNE.cur), v3 = T$("tnVal"), f3 = [...TUNE.sel][0];
    if (t3 && v3 && f3) { const c = tCell(t3, f3), cv = tVal(c); if (cv != null) v3.placeholder = "ค่า (ตอนนี้ " + XDF.fmt(c.d, cv) + ")"; }
    return;
  }
  const g = T$("tnGrid"); if (!g) return;
  const rs = new Set(), cs = new Set(); TUNE.sel.forEach(k => { if (k[0] === "z") { const p = k.split(","); rs.add(p[1]); cs.add(p[2]); } });
  g.querySelectorAll("td[data-k]").forEach(td => {
    const k = td.dataset.k, p = k.split(","); td.classList.toggle("sel", TUNE.sel.has(k));
    if (td.classList.contains("ax")) td.classList.toggle("hl", !TUNE.sel.has(k) && (p[0] === "y" ? rs.has(p[1]) : cs.has(p[1])));
  });
  const n = T$("tnCnt"); if (n) n.textContent = "เลือก " + TUNE.sel.size + " ช่อง";
  const t = tFind(TUNE.cur), v = T$("tnVal"), f = [...TUNE.sel][0];
  if (t && v && f) { const c = tCell(t, f), cv = tVal(c); if (cv != null) v.placeholder = "ค่า (ตอนนี้ " + XDF.fmt(c.d, cv) + ")"; }
}
function tuneAxPick(el, t) {                                        // เลือกตารางที่เป็นแกน X/Y เอง
  const kd = TUNE.axPick, n = kd === "x" ? t.cols : t.rows;
  TUNE.axc = TUNE.H.items.filter(s => s !== t && s.kind === "table" && (s.cols === 1 || s.rows === 1) && s.cols * s.rows === n);
  el.innerHTML = '<div class="tnHd"><b>เลือกตารางที่เป็นแกน ' + kd.toUpperCase() + " (" + (kd === "x" ? "TPS" : "RPM") + ")</b><small>ต้องมี " + n + " ค่า · " + tEsc(t.title) + "</small></div><div class=\"tnForm\">" +
    (TUNE.axc.length ? TUNE.axc.map((s, i) => '<button class="tnIt" data-tn="axset_' + i + '"><span class="ic">▦</span>' + tEsc(s.title) + " <small>" + s.cols + "×" + s.rows + "</small></button>").join("") : '<div class="note bad">ไม่พบตาราง 1 มิติที่มี ' + n + " ค่าในไฟล์ XDF</div>") +
    '<div style="display:flex;gap:8px;padding:6px 0">' + obtn("tn_axclr", "ใช้ตามไฟล์ XDF", "ghost") + obtn("tn_axcancel", "ยกเลิก", "ghost") + "</div></div>";
  el._h = null;
}
function tuneForm(el) {
  const f = TUNE.form;
  const inp = (id, lab, v, w) => '<label class="tnF"><span>' + lab + '</span><input id="' + id + '" type="text" autocomplete="off" autocapitalize="off" value="' + tEsc(v) + '" style="width:' + (w || 130) + 'px"></label>';
  const chip = (k, arr) => '<span class="chips">' + arr.map(a => '<button class="chip' + (f[k] === a[0] ? " on" : "") + '" data-tn="f_' + k + "_" + a[0] + '">' + a[1] + "</button>").join("") + "</span>";
  el.innerHTML = '<div class="tnHd"><b>เพิ่มรายการเอง</b><small>ใช้เมื่อไม่มี XDF หรือ XDF อ่านไม่ได้ · ที่อยู่ = ตำแหน่งในไฟล์ .bin (ไบต์แรก = 0)</small></div><div class="tnForm">' +
    '<div class="tnF"><span>ชนิด</span>' + chip("kind", [["table", "ตาราง"], ["const", "ค่าเดียว"], ["flag", "บิต/ธง"]]) + "</div>" +
    inp("tfT", "ชื่อ", f.title, 260) + inp("tfA", "ที่อยู่ (hex)", f.addr, 110) +
    '<div class="tnF"><span>ขนาด</span>' + chip("bits", [[8, "8 บิต"], [16, "16 บิต"]]) + chip("signed", [[0, "ไม่มีเครื่องหมาย"], [1, "มีเครื่องหมาย"]]) + chip("lsb", [[0, "สูง→ต่ำ"], [1, "ต่ำ→สูง"]]) + "</div>" +
    (f.kind === "table" ? inp("tfC", "คอลัมน์", f.cols, 70) + inp("tfR", "แถว", f.rows, 70) : "") + (f.kind === "flag" ? inp("tfM", "มาสก์ (hex)", f.mask, 80) : inp("tfS", "ตัวคูณ", f.scale, 90) + inp("tfO", "ค่าบวก", f.offs, 90) + inp("tfU", "หน่วย", f.units, 90)) +
    '<div style="display:flex;gap:8px;padding:6px 0">' + obtn("tn_fsave", "บันทึกรายการ", "grn") + obtn("tn_fcancel", "ยกเลิก", "ghost") + '</div><div class="note">ค่าที่แสดง = ค่าดิบ × ตัวคูณ + ค่าบวก (ตัวอย่าง: รอบเครื่อง ค่าดิบ ×100)</div></div>';
  el._h = null;
}
function tuneLayout() {                                            // ซ่อน/แสดงรายการ + โหมดเต็มจอ
  const l = document.querySelector("#tuneBody .tnL"); if (l) l.style.display = TUNE.list || !TUNE.cur ? "" : "none";
  const tb = T$("tuneBody"); if (tb) tb.classList.toggle("hasCur", !!TUNE.cur);
  document.body.classList.toggle("tnFull", S.page === "tune" && !!TUNE.full);
}
function tuneAll() { tuneRefreshItems(); tuneTop(); tuneList(); tuneEd(); tuneLayout(); }
function tuneShow() { tuneAll(); }

/* ---- ปุ่ม/อีเวนต์ ---- */
function tuneNum() { const e = T$("tnVal"); const v = parseFloat(String(e ? e.value : "").replace(",", ".")); TUNE.tv = e ? e.value : ""; return v; }
function tuneZoomSet(z, redraw) {
  TUNE.zoom = Math.max(.5, Math.min(2.6, Math.round(z * 100) / 100)); const g = T$("tnGrid"); if (g) g.style.setProperty("--tz", TUNE.zoom);
  const s = T$("tnZoom"); if (s) s.value = TUNE.zoom; tuneUiSave();
}
function tuneFit() {                                               // ย่อ/ขยายให้ทั้งตารางพอดีหน้าจอ
  const g = T$("tnGrid"), t = tFind(TUNE.cur); if (!g || !t) return;
  const w = (t.cols + 1) * 62 + 12, hh = (t.rows + 1) * 40 + 4; tuneZoomSet(Math.min(g.clientWidth / w, g.clientHeight / hh)); g.scrollLeft = 0; g.scrollTop = 0;
}
function tuneZone(kd, i) {
  const t = tFind(TUNE.cur); if (!t || t.kind !== "table") return;
  if (kd === "r") TUNE.zr = i; else TUNE.zc = i;
  const [r0, r1] = tZone(t.rows, TUNE.zr), [c0, c1] = tZone(t.cols, t.cols > 1 ? TUNE.zc : 3);
  TUNE.sel.clear(); for (let r = r0; r < r1; r++) for (let c = c0; c < c1; c++) TUNE.sel.add("z," + r + "," + c); tuneEd();
}
function tuneAct(a) {
  const t = tFind(TUNE.cur);
  if (a.slice(0, 5) === "slot_") { ROM.fslot = +a.slice(5) || 1; tuneTop(); return; }
  if (a.slice(0, 4) === "cat_") { const c = a.slice(4); TUNE.coll[c] = !TUNE.coll[c]; const l = T$("tnList"); if (l) l._h = null; tuneList(); return; }
  if (a.slice(0, 2) === "f_") { const p = a.split("_"), v = p[2]; TUNE.form[p[1]] = p[1] === "kind" ? v : +v; tuneFormRead(); tuneEd(); return; }
  if (a.slice(0, 4) === "tab_") { const k = a.slice(4); TUNE.tab = TUNE.tab === k ? "" : k; tuneEd(); return; }
  if (a.slice(0, 3) === "at_") { atAct(a.slice(3)); return; }
  if (a.slice(0, 3) === "v3_") { tn3View(a.slice(3)); return; }
  if (a.slice(0, 5) === "zone_") { const p = a.split("_"); tuneZone(p[1], +p[2]); return; }
  if (a.slice(0, 7) === "axpick_") { TUNE.axPick = a.slice(7); tuneEd(); return; }
  if (a.slice(0, 6) === "axset_") {
    const s = TUNE.axc[+a.slice(6)]; if (t && s) { const key = TUNE.xdfName + "|" + t.title; TUNE.axmap[key] = Object.assign(TUNE.axmap[key] || {}, { [TUNE.axPick]: s.title }); try { localStorage.setItem("nui.tune.axmap", JSON.stringify(TUNE.axmap)); } catch (e) {} }
    TUNE.axPick = null; TUNE.sel.clear(); tuneRefreshItems(); tuneEd(); return;
  }
  switch (a) {
    case "op_set": case "op_add": case "op_sub": case "op_mul": case "op_div": case "op_pct": { const v = tuneNum(); if (isNaN(v)) { toast("ใส่ตัวเลขในช่อง “ค่า” ก่อน"); return; } tuneApply(a.slice(3), v); return; }
    case "op_cmp": tuneApply("cmp"); return;
    case "op_rev": tuneApply("rev"); return;
    case "smooth": tuneSmooth(); return;
    case "ix": tuneInterp("x"); return; case "iy": tuneInterp("y"); return; case "ixy": tuneInterp("xy"); return;
    case "cmpopen": T$("tuneCmpF").click(); return;
    case "cmpclr": TUNE.cmp = null; TUNE.cmpName = ""; tuneEd(); return;
    case "mode": TUNE.mode = TUNE.mode === "sel" ? "pan" : "sel"; tuneUiSave(); tuneEd(); return;
    case "addsel": TUNE.addSel = !TUNE.addSel; tuneEd(); return;
    case "axedit": TUNE.axEdit = !TUNE.axEdit; TUNE.sel.clear(); tuneEd(); return;
    case "view_t": TUNE.v3 = false; TUNE.at = false; tuneUiSave(); tuneEd(); return;
    case "view_3": TUNE.v3 = true; TUNE.at = false; tuneUiSave(); tuneEd(); return;
    case "view_a": TUNE.at = true; tuneEd(); return;
    case "menu": TUNE.menu = !TUNE.menu; tuneTop(); return;
    case "tools": TUNE.tools = !TUNE.tools; tuneUiSave(); tuneEd(); return;
    case "list": TUNE.list = !TUNE.list; tuneLayout(); tuneTop(); tuneEd(); return;
    case "full": TUNE.full = !TUNE.full; tuneLayout(); tuneTop(); return;
    case "zin": tuneZoomSet(TUNE.zoom + .15); return; case "zout": tuneZoomSet(TUNE.zoom - .15); return; case "fit": tuneFit(); return;
    case "all": if (t && t.kind === "table") { TUNE.sel.clear(); for (let r = 0; r < t.rows; r++) for (let c = 0; c < t.cols; c++) TUNE.sel.add("z," + r + "," + c); TUNE.zr = TUNE.zc = 3; tuneEd(); } return;
    case "rowsel": case "colsel": { const z = [...TUNE.sel].filter(k => k[0] === "z"); if (!t || !z.length) { toast("แตะช่องก่อน"); return; } const [, r, c] = z[0].split(",").map(Number); TUNE.sel.clear(); if (a === "rowsel") for (let i = 0; i < t.cols; i++) TUNE.sel.add("z," + r + "," + i); else for (let i = 0; i < t.rows; i++) TUNE.sel.add("z," + i + "," + c); tuneEd(); return; }
    case "clr": TUNE.sel.clear(); tuneSelPaint(); return;
    case "copy": tuneCopy(); return;
    case "paste": tunePaste(); return;
    case "flag": { if (!t) return; const o = tOff(t, t.addr); if (o < 0 || o + t.bytes > TUNE.bin.length) return; const batch = [{ off: o, b: TUNE.bin.slice(o, o + t.bytes) }]; XDF.wr(TUNE.bin, o, t, (XDF.rd(TUNE.bin, o, t) ^ t.mask) >>> 0); tCommit(batch); tuneEd(); tuneTop(); tuneList(); return; }
  }
}
function tuneFormRead() { const f = TUNE.form; if (!f) return; const g = id => { const e = T$(id); return e ? e.value : null; }; if (g("tfT") != null) f.title = g("tfT"); if (g("tfA") != null) f.addr = g("tfA"); if (g("tfC") != null) f.cols = g("tfC"); if (g("tfR") != null) f.rows = g("tfR"); if (g("tfM") != null) f.mask = g("tfM"); if (g("tfS") != null) f.scale = g("tfS"); if (g("tfO") != null) f.offs = g("tfO"); if (g("tfU") != null) f.units = g("tfU"); }
function tuneFormSave() {
  tuneFormRead(); const f = TUNE.form, addr = parseInt(String(f.addr).replace(/^0x/i, ""), 16);
  if (isNaN(addr) || addr < 0 || (TUNE.bin && addr >= TUNE.bin.length)) { toast("ที่อยู่ไม่ถูกต้อง (ต้องอยู่ในไฟล์)"); return; }
  const m = { kind: f.kind, title: f.title || "รายการ " + (TUNE.man.length + 1), addr, bits: +f.bits || 8, signed: +f.signed || 0, lsb: +f.lsb || 0, scale: parseFloat(f.scale) || 1, offs: parseFloat(f.offs) || 0, units: f.units || "", cols: Math.max(1, Math.min(64, parseInt(f.cols) || 1)), rows: Math.max(1, Math.min(64, parseInt(f.rows) || 1)), mask: parseInt(String(f.mask || "1").replace(/^0x/i, ""), 16) || 1 };
  TUNE.man.push(m); try { localStorage.setItem("nui.tune.man", JSON.stringify(TUNE.man)); } catch (e) {}
  TUNE.form = null; tuneRefreshItems(); TUNE.cur = "m" + (TUNE.man.length - 1); TUNE.sel.clear(); tuneAll();
}
/* ---- เลือกช่อง: ลากนิ้วอิสระ (กรอบสี่เหลี่ยม) · แตะหัวแถว/หัวคอลัมน์ = เลือกทั้งแถว/คอลัมน์ · บีบนิ้ว = ซูม · 2 นิ้ว = เลื่อน ---- */
function tuneInit() {
  const root = T$("tuneBody"); if (!root) return;
  tn3Init(root); atInit(root);
  T$("tuneBinF").addEventListener("change", e => { tuneFile("bin", e.target.files && e.target.files[0]); e.target.value = ""; });
  T$("tuneXdfF").addEventListener("change", e => { tuneFile("xdf", e.target.files && e.target.files[0]); e.target.value = ""; });
  T$("tuneCmpF").addEventListener("change", async e => {
    const f = e.target.files && e.target.files[0]; e.target.value = ""; if (!f) return;
    try { const u = new Uint8Array(await f.arrayBuffer()); if (!TUNE.bin || u.length !== TUNE.bin.length) { tMsg("✗ ไฟล์เทียบต้องขนาดเท่ากับไฟล์ที่เปิดอยู่ (" + (TUNE.bin ? TUNE.bin.length.toLocaleString() : 0) + " ไบต์)"); return; } TUNE.cmp = u; TUNE.cmpName = f.name; tMsg("✓ เปิดไฟล์เทียบ " + tEsc(f.name)); tuneEd(); } catch (er) { tMsg("✗ อ่านไฟล์ไม่ได้"); }
  });
  root.addEventListener("click", async e => {
    const bt = e.target.closest("[data-act]"), tn = e.target.closest("[data-tn]"), it = e.target.closest("[data-it]");
    if (bt && /^tn_/.test(bt.dataset.act)) {
      const a = bt.dataset.act.slice(3);
      if (a === "bin") T$("tuneBinF").click(); else if (a === "xdf") T$("tuneXdfF").click(); else if (a === "gdl") tuneFromGauge(); else if (a === "savep") tuneSavePhone(); else if (a === "saveg") tuneSaveGauge(); else if (a === "undo") tuneUndo(); else if (a === "closebin") tuneClose("bin"); else if (a === "closexdf") tuneClose("xdf");
      else if (a === "add") { TUNE.form = { kind: "table", title: "", addr: "", bits: 8, signed: 0, lsb: 0, cols: "16", rows: "16", mask: "01", scale: "1", offs: "0", units: "" }; tuneEd(); }
      else if (a === "fsave") tuneFormSave(); else if (a === "fcancel") { TUNE.form = null; tuneEd(); }
      else if (a === "axcancel") { TUNE.axPick = null; tuneEd(); }
      else if (a === "axclr") { const t = tFind(TUNE.cur); if (t) { const key = TUNE.xdfName + "|" + t.title, o = TUNE.axmap[key]; if (o) { delete o[TUNE.axPick]; if (!o.x && !o.y) delete TUNE.axmap[key]; try { localStorage.setItem("nui.tune.axmap", JSON.stringify(TUNE.axmap)); } catch (er) {} } } TUNE.axPick = null; tuneRefreshItems(); tuneEd(); }
      else if (a === "delman") { const t = tFind(TUNE.cur); if (t && t.man && await confirmBox("ลบรายการ “" + t.title + "” ?", "ลบ")) { TUNE.man.splice(+t.uid.slice(1), 1); try { localStorage.setItem("nui.tune.man", JSON.stringify(TUNE.man)); } catch (er) {} TUNE.cur = null; tuneAll(); } }
      else if (a === "cset") { const t = tFind(TUNE.cur), v = parseFloat(String((T$("tnCv") || {}).value).replace(",", ".")); if (t && !isNaN(v)) { const b = []; tWrite(b, { d: t, off: tOff(t, t.addr) }, v); tCommit(b); tuneEd(); tuneTop(); tuneList(); toast("บันทึกค่าแล้ว"); } else toast("ใส่ตัวเลขก่อน"); }
      else if (a === "crev") { const t = tFind(TUNE.cur); if (t) { const c = { d: t, off: tOff(t, t.addr) }, o = tOrigVal(c), b = []; if (o != null) tWrite(b, c, o); tCommit(b); tuneEd(); tuneTop(); tuneList(); } }
      return;
    }
    if (tn) { tuneAct(tn.dataset.tn); return; }
    if (it) { TUNE.cur = it.dataset.it; TUNE.sel.clear(); TUNE.form = null; TUNE.axPick = null; TUNE.zr = TUNE.zc = 3; TUNE.list = false; tuneLayout(); tuneList(); tuneEd(); return; }
  });
  /* ---- ท่าทางบนตาราง ---- */
  const ptrs = new Map(); let drag = null, pinch = null, tap = null, last = null, timer = null;
  const hitAt = (x, y) => {
    const el = document.elementFromPoint(x, y), td = el && el.closest && el.closest("#tnGrid td[data-k]"); if (!td) return null;
    const p = td.dataset.k.split(",");
    if (p[0] === "z") return { t: "z", r: +p[1], c: +p[2] };
    if (TUNE.axEdit) return { t: "ax", kd: p[0], i: +p[1] };
    return p[0] === "y" ? { t: "rh", r: +p[1] } : { t: "ch", c: +p[1] };
  };
  const rectKeys = (a, b) => {
    const t = tFind(TUNE.cur), out = new Set(TUNE.base); if (!t) return out; const add = (r0, r1, c0, c1) => { for (let r = Math.min(r0, r1); r <= Math.max(r0, r1); r++) for (let c = Math.min(c0, c1); c <= Math.max(c0, c1); c++) out.add("z," + r + "," + c); };
    b = b || a;
    if (a.t === "z") { const r = b.t === "z" || b.t === "rh" ? b.r : a.r, c = b.t === "z" || b.t === "ch" ? b.c : a.c; add(a.r, r, a.c, c); }
    else if (a.t === "rh") add(a.r, b.t === "z" || b.t === "rh" ? b.r : a.r, 0, t.cols - 1);
    else if (a.t === "ch") add(0, t.rows - 1, a.c, b.t === "z" || b.t === "ch" ? b.c : a.c);
    else if (a.t === "ax") { const j = b.t === "ax" && b.kd === a.kd ? b.i : a.i; for (let i = Math.min(a.i, j); i <= Math.max(a.i, j); i++) out.add(a.kd + "," + i); }
    return out;
  };
  const update = h => { if (!drag || !h) return; TUNE.sel = rectKeys(drag.a, h); tuneSelPaint(); };
  const begin = (ev, h) => {
    drag = { a: h }; TUNE.base = TUNE.addSel ? new Set(TUNE.sel) : new Set();
    if (TUNE.addSel && h.t === "z" && TUNE.base.has("z," + h.r + "," + h.c)) { drag.rm = true; }
    update(h);
  };
  const edge = () => {                                             // เลื่อนตารางเองเมื่อลากนิ้วไปชิดขอบ
    const g = T$("tnGrid"); if (!g || !last || !drag) return; const r = g.getBoundingClientRect(), m = 46; let dx = 0, dy = 0;
    if (last.x > r.right - m) dx = 1 + (last.x - (r.right - m)) / 8; else if (last.x < r.left + m + 60) dx = -1 - (r.left + m + 60 - last.x) / 8;
    if (last.y > r.bottom - m) dy = 1 + (last.y - (r.bottom - m)) / 8; else if (last.y < r.top + m + 30) dy = -1 - (r.top + m + 30 - last.y) / 8;
    if (dx || dy) { g.scrollLeft += dx * 3; g.scrollTop += dy * 3; update(hitAt(last.x, last.y)); }
  };
  root.addEventListener("pointerdown", ev => {
    const g = ev.target.closest && ev.target.closest("#tnGrid"); if (!g) return;
    ptrs.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    if (ptrs.size === 2) { const [p, q] = [...ptrs.values()]; pinch = { d: Math.hypot(p.x - q.x, p.y - q.y) || 1, z: TUNE.zoom, cx: (p.x + q.x) / 2, cy: (p.y + q.y) / 2 }; drag = null; tap = null; clearInterval(timer); return; }
    if (ptrs.size > 2) return;
    const h = hitAt(ev.clientX, ev.clientY); if (!h) return; last = { x: ev.clientX, y: ev.clientY };
    if (TUNE.mode === "sel") { begin(ev, h); clearInterval(timer); timer = setInterval(edge, 40); } else tap = { x: ev.clientX, y: ev.clientY, h };
  });
  root.addEventListener("pointermove", ev => {
    if (!ptrs.has(ev.pointerId)) return; ptrs.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    if (pinch && ptrs.size >= 2) {
      const [p, q] = [...ptrs.values()], d = Math.hypot(p.x - q.x, p.y - q.y) || 1, cx = (p.x + q.x) / 2, cy = (p.y + q.y) / 2, g = T$("tnGrid");
      if (g) { g.scrollLeft -= cx - pinch.cx; g.scrollTop -= cy - pinch.cy; } pinch.cx = cx; pinch.cy = cy; tuneZoomSet(pinch.z * d / pinch.d); return;
    }
    last = { x: ev.clientX, y: ev.clientY };
    if (tap && Math.hypot(ev.clientX - tap.x, ev.clientY - tap.y) > 10) tap = null;
    if (drag) update(hitAt(ev.clientX, ev.clientY));
  });
  const up = ev => {
    const had = ptrs.delete(ev.pointerId);
    if (pinch && ptrs.size < 2) { pinch = null; tuneUiSave(); }
    if (ev.type === "pointerup" && tap) { drag = { a: tap.h }; TUNE.base = TUNE.addSel ? new Set(TUNE.sel) : new Set(); if (TUNE.addSel && tap.h.t === "z" && TUNE.base.has("z," + tap.h.r + "," + tap.h.c)) drag.rm = true; update(tap.h); }
    if (drag && drag.rm && ev.type === "pointerup") { const h = drag.a; TUNE.sel.delete("z," + h.r + "," + h.c); tuneSelPaint(); }
    tap = null; if (!ptrs.size) { drag = null; clearInterval(timer); }
  };
  root.addEventListener("pointerup", up); root.addEventListener("pointercancel", up);
  root.addEventListener("input", e => {
    if (e.target.id === "tnSearch") { TUNE.q = e.target.value; const l = T$("tnList"); if (l) l._h = null; tuneList(); }
    else if (e.target.id === "tnAdj") { const s = e.target.value.trim(), neg = s[0] === "-", n = parseInt(s.replace(/^[-+]/, "").replace(/^0x/i, ""), 16); if (!isNaN(n)) { TUNE.adj = neg ? -n : n; tuneSaveSoon(); const l = T$("tnList"); if (l) l._h = null; tuneList(); tuneEd(); } }
    else if (e.target.id === "tnVal") TUNE.tv = e.target.value;
    else if (e.target.id === "tnZoom") tuneZoomSet(+e.target.value);
  });
  root.addEventListener("keydown", e => { if (e.key === "Enter" && e.target.id === "tnVal") { const v = tuneNum(); if (!isNaN(v)) tuneApply("set", v); } });
  /* กู้ไฟล์ที่เปิดค้างไว้ (XDF เก็บเป็นไบต์ดิบ แล้วถอดรหัสใหม่ทุกครั้ง) */
  (async () => {
    try {
      const x = await tget("xdfraw"), b = await tget("bin"), o = await tget("orig"), m = await tget("meta") || {};
      if (x) { try { TUNE.H = XDF.parse(XDF.decode(new Uint8Array(x)), m.xdfName); TUNE.xdfName = m.xdfName || "def.xdf"; } catch (e) {} }
      if (b && b.length && TUNE_SIZES.indexOf(b.length) >= 0) { TUNE.bin = new Uint8Array(b); TUNE.orig = new Uint8Array(o && o.length === b.length ? o : b); TUNE.binName = m.binName || "rom.bin"; TUNE.adj = typeof m.adj === "number" ? m.adj : XDF.guessAdj(TUNE.H, b.length); }
    } catch (e) {}
    TUNE.ready = true; tuneAll();
  })();
}
