// ทดสอบกราฟ 3D (02h-surface3d.js) กับ XDF/BIN จริง : วาดไม่พัง, จำนวนจุด = ช่องทั้งหมด, แตะเลือกช่องได้, ค่าเดิมแสดงเฉพาะช่องที่แก้
const fs = require("fs"), vm = require("vm");
const base = __dirname + "/../../";
const ctx = { console, TextDecoder, Uint8Array, DataView, Math, Set, Map, JSON, toast() {}, localStorage: { getItem() { return null; }, setItem() {} }, indexedDB: null,
  document: { getElementById: () => null, body: { classList: { toggle() {} } }, querySelector: () => null }, obtn: () => "", ROM: { slots: [], fslot: 1, SIZE: 65536 }, S: { page: "tune" }, setTimeout, clearTimeout, romSave() {}, confirmBox: async () => true, window: {} };
vm.createContext(ctx);
const src = ["02f-xdf.js", "02g-tune.js", "02h-surface3d.js"].map(f => fs.readFileSync(base + "mobile/src/js/" + f, "utf8")).join("\n");
vm.runInContext(src + "\nthis.T=TUNE;this.N=TN3;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tuneApply,tn3Prep,tn3Render,tn3Pick};", ctx);
ctx.tuneEd = ctx.tuneTop = ctx.tuneList = ctx.tMsg = () => {}; let painted = 0; ctx.tuneSelPaint = () => { painted++; };
let fails = 0; const ok = (c, m) => { console.log((c ? "ok   " : "FAIL ") + m); if (!c) fails++; };
ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(base + "tools/rom_test/tune_test.bin")), "t.bin");
ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(base + "tools/rom_test/tune_test.xdf")), "t.xdf");
const it = ctx.TI_(); let fails0 = 0;
[["Fuel", it[2]], ["Ignition", it[3]]].forEach(([nm, t]) => {
  ctx.T.cur = t.uid; ctx.T.sel.clear();
  const calls = { n: 0, text: [] }, g = new Proxy({}, { get: (o, k) => k === "measureText" ? s => ({ width: String(s).length * 7 }) : k in o ? o[k] : (...a) => { calls.n++; if (k === "fillText") calls.text.push(a[0]); }, set: (o, k, v) => { o[k] = v; return true; } });
  let D = ctx.fn.tn3Prep(t);
  ok(D.rows === t.rows && D.cols === t.cols && D.hi >= D.lo, nm + ": อ่านตาราง " + D.cols + "×" + D.rows + " ค่า " + D.lo + ".." + D.hi);
  ok(D.xl[1] !== "#2" && /^\d/.test(D.xl[1]) && D.yl[0] === "800", nm + ": ป้ายแกนเป็นค่า TPS/RPM จริง (ไม่ใช่ลำดับ 1-25/1-29) " + D.xl[1] + " / " + D.yl[0]);
  let pts = ctx.fn.tn3Render(g, 640, 480, D, ctx.N, ctx.T.sel, true);
  ok(pts.length === t.rows * t.cols && calls.n > t.rows * t.cols, nm + ": วาดครบ " + pts.length + " จุด");
  // แก้ 4 ช่อง -> กราฟต้องรู้ว่าแก้ (ค่าเดิมต่างจากค่าปัจจุบัน)
  ctx.T.sel = new Set(["z,5,5", "z,5,6", "z,6,5", "z,6,6"]); ctx.fn.tuneApply("add", 7);
  D = ctx.fn.tn3Prep(t); let nd = 0; for (let r = 0; r < D.rows; r++) for (let c = 0; c < D.cols; c++) if (Math.abs(D.v[r][c] - D.o[r][c]) > 1e-9) nd++;
  ok(nd === 4, nm + ": ค่าเดิมต่างเฉพาะ 4 ช่องที่แก้ (พบ " + nd + ")");
  ctx.T.sel = new Set(["z,5,5"]); pts = ctx.fn.tn3Render(g, 640, 480, D, ctx.N, ctx.T.sel, true);
  ok(calls.text.some(s => /ค่า/.test(s)) , nm + ": แสดงค่าช่องที่เลือก");
  // แตะที่จุดของ r=10,c=12 -> เลือกช่องนั้น
  ctx.N.pts = pts; const p = pts.find(q => q.r === 10 && q.c === 12); ctx.T.sel.clear(); ctx.T.addSel = false; ctx.fn.tn3Pick(p.x + 3, p.y - 2);
  ok(ctx.T.sel.size === 1 && ctx.T.sel.has("z,10,12"), nm + ": แตะจุด -> เลือก z,10,12 ได้");
  ctx.T.addSel = true; const p2 = pts.find(q => q.r === 3 && q.c === 3); ctx.fn.tn3Pick(p2.x, p2.y);
  ok(ctx.T.sel.size === 2, nm + ": โหมดเลือกเพิ่ม -> 2 ช่อง"); ctx.T.addSel = false;
  [[-38, 36], [0, 89], [0, 7], [-90, 7], [200, 50]].forEach(v => { ctx.N.yaw = v[0]; ctx.N.pitch = v[1]; fails0 += ctx.fn.tn3Render(g, 360, 300, D, ctx.N, ctx.T.sel, false).length === t.rows * t.cols ? 0 : 1; });
  ok(fails0 === 0, nm + ": ทุกมุมกล้องวาดได้ครบ");
});
console.log(fails ? "FAILED " + fails : "\nALL PASSED"); process.exit(fails ? 1 : 0);
