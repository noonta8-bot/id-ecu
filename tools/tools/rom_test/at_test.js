// ทดสอบออโต้จูน (02i-autotune.js) : จำลองค่าสดจากเครื่อง -> ต้องได้ % เพิ่ม/ลดน้ำมันถูกต้อง, ตัวอย่างที่ไม่ควรนับต้องไม่ถูกนับ, ใช้ค่าแล้วตารางเปลี่ยนตรง, ย้อนกลับได้
const fs = require("fs"), vm = require("vm"); const base = __dirname + "/../../";
const ctx = { console, TextDecoder, Uint8Array, DataView, Math, Set, Map, JSON, Date, toast: m => { ctx._toast = m; }, localStorage: { getItem() { return null; }, setItem() {} }, indexedDB: null,
  document: { getElementById: () => null, body: { classList: { toggle() {} } }, querySelector: () => null }, obtn: () => "", ROM: { slots: [], fslot: 1, SIZE: 65536 }, S: { page: "tune", live: {} }, setTimeout, clearTimeout, setInterval: () => 0, romSave() {}, confirmBox: async () => true, window: {} };
vm.createContext(ctx);
const src = ["02f-xdf.js", "02g-tune.js", "02h-surface3d.js", "02i-autotune.js"].map(f => fs.readFileSync(base + "mobile/src/js/" + f, "utf8")).join("\n");
vm.runInContext(src + "\nthis.T=TUNE;this.A=AT;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tVal,tCell,tFind,atFeed,atCorr,atApply,atAxes,atTgt,tuneUndo,atReset};", ctx);
ctx.tuneEd = ctx.tuneTop = ctx.tuneList = ctx.tuneSelPaint = ctx.tMsg = ctx.tuneAll = () => {};
let fails = 0; const ok = (c, m) => { console.log((c ? "ok   " : "FAIL ") + m); if (!c) fails++; };
ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(base + "tools/rom_test/tune_test.bin")), "t.bin");
ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(base + "tools/rom_test/tune_test.xdf")), "t.xdf");
const fuel = ctx.TI_()[2]; ctx.T.cur = fuel.uid; const ax = ctx.fn.atAxes(fuel);
ok(ax && ax.xs.length === 25 && ax.ys.length === 29, "แกนจริง " + ax.xs.length + "×" + ax.ys.length + " (TPS " + ax.xs[3].toFixed(2) + "°, RPM " + ax.ys[0] + ")");
ctx.A.uid = fuel.uid; ctx.A.run = true; ctx.A.lockOn = false;
let T0 = 1000; const frame = (o) => { T0 += 50; ctx.fn.atFeed(Object.assign({ s: 2, rpm: 4000, tps: 20, af: 13.8, eot: 85, inj: 3 }, o), T0); };
// จุดทำงาน A : RPM แถว 10, TPS คอลัมน์ 8 — AF วัดได้ บางกว่าเป้า 10% => ต้องเพิ่มน้ำมัน (ความแรง 70% -> +7.0%)
const rA = 10, cA = 8, rpmA = ax.ys[rA], tpsA = ax.xs[cA], tgtA = ctx.fn.atTgt(tpsA);
for (let i = 0; i < 40; i++) frame({ rpm: rpmA, tps: tpsA, af: tgtA * 1.10 });
let c = ctx.fn.atCorr(fuel, rA, cA);
console.log("A: n=" + c.n + " avg=" + c.avg.toFixed(2) + " tgt=" + c.tgt + " pct=" + c.pct.toFixed(2));
ok(c.n >= 30 && Math.abs(c.pct - 7) < .05, "AF บางกว่าเป้า 10% -> แนะนำเพิ่มน้ำมัน +" + c.pct.toFixed(1) + "%");
// จุดทำงาน B : หนากว่าเป้า 6% -> ลด
const rB = 20, cB = 14, rpmB = ax.ys[rB], tpsB = ax.xs[cB], tgtB = ctx.fn.atTgt(tpsB);
for (let i = 0; i < 40; i++) frame({ rpm: rpmB, tps: tpsB, af: tgtB * 0.94 });
c = ctx.fn.atCorr(fuel, rB, cB); ok(c.pct < 0 && Math.abs(c.pct + 4.2) < .05, "AF หนากว่าเป้า 6% -> แนะนำลดน้ำมัน " + c.pct.toFixed(1) + "%");
// ไม่ควรนับ
const nBefore = ctx.A.st.n;
for (let i = 0; i < 20; i++) frame({ rpm: rpmA, tps: tpsA, af: 20, eot: 30 });          // เครื่องยังไม่อุ่น
for (let i = 0; i < 20; i++) frame({ rpm: 700, tps: tpsA, af: 20 });                     // รอบต่ำ
for (let i = 0; i < 20; i++) frame({ rpm: rpmA, tps: tpsA, af: 20, inj: 0.1 });         // ตัดน้ำมัน
for (let i = 0; i < 20; i++) frame({ rpm: rpmA, tps: tpsA, af: 3 });                     // AF ผิดปกติ
for (let i = 0; i < 20; i++) frame({ s: 1, rpm: rpmA, tps: tpsA, af: 20 });             // ยังไม่ต่อ ECU
ok(ctx.A.st.n === nBefore, "ไม่นับตัวอย่าง: ไม่อุ่น/รอบต่ำ/ตัดน้ำมัน/AF ผิด/ไม่ต่อ ECU (นับเพิ่ม " + (ctx.A.st.n - nBefore) + ")");
// กำลังเร่งเร็ว : คันเร่งกระโดด 20° ใน 50 ms -> ช่วงนั้นไม่นับ และ ไม่ทำให้ช่องปลายทางเพี้ยน
const nB2 = ctx.A.st.n; for (let i = 0; i < 6; i++) frame({ rpm: rpmA, tps: i < 3 ? 5 : 40, af: 19 });
const stray = ctx.fn.atCorr(fuel, ctx.A.live.r, ctx.A.live.c);
ok(ctx.A.st.n - nB2 <= 2, "เร่ง/ปล่อยคันเร่งเร็ว: นับน้อยมาก (" + (ctx.A.st.n - nB2) + ")");
// ชดเชย lag O2 : รถยืนที่ช่อง A นานพอ แล้วเลื่อนไปช่อง C ค่า AF ใน 300 ms แรกยังเป็นของช่อง A
ctx.fn.atReset(true); ctx.A.run = true;
const rC = 5, cC = 4; for (let i = 0; i < 30; i++) frame({ rpm: rpmA, tps: tpsA, af: tgtA * 1.05 });
for (let i = 0; i < 4; i++) frame({ rpm: ax.ys[rC], tps: ax.xs[cC] + (i ? 0 : 0), af: tgtA * 1.05 });   // เพิ่งเปลี่ยนช่อง (ค่า AF ยังเป็นของช่องเดิม)
ok((ctx.A.cells[fuel.uid][rC + "," + cC] || { n: 0 }).n === 0, "ค่า AF ช่วง 300 ms หลังย้ายช่อง ยังไม่ถูกนับให้ช่องใหม่ (ชดเชยหน่วง O2)");
// ล็อคเป้า AF = 13.0 ทุกช่อง
ctx.A.lockOn = true; ctx.A.lock = 13.0; ok(ctx.fn.atTgt(5) === 13 && ctx.fn.atTgt(70) === 13, "ล็อคเป้า AF ทุกช่อง = 13.0");
// ใช้ค่า : ช่อง A ต้องเปลี่ยน ×1.07 (ก่อนอื่นเก็บใหม่ให้ได้ +7%)
ctx.fn.atReset(false); ctx.A.run = true; ctx.A.lockOn = false; ctx.A.uid = fuel.uid;
for (let i = 0; i < 40; i++) frame({ rpm: rpmA, tps: tpsA, af: tgtA * 1.10 });
const key = "z," + rA + "," + cA, before = ctx.fn.tVal(ctx.fn.tCell(fuel, key)); ctx.T.sel = new Set([key]);
const exp = Math.round(before * 1.07); ctx.fn.atApply("sel"); const after = ctx.fn.tVal(ctx.fn.tCell(fuel, key));
console.log("ใช้ค่า: " + before + " -> " + after + " (คาด ~" + before * 1.07 + ")");
ok(Math.abs(after - before * 1.07) <= Math.max(1, before * 0.01), "ใช้ค่า: ตารางน้ำมันเพิ่ม ~7% ตรงช่อง");
ok(!ctx.A.cells[fuel.uid][rA + "," + cA], "ใช้แล้วล้างข้อมูลช่องนั้นเพื่อเก็บรอบใหม่");
ctx.fn.tuneUndo(); ok(ctx.fn.tVal(ctx.fn.tCell(fuel, key)) === before, "ย้อนกลับ (Undo) ได้");
// ตัวอย่างไม่พอ -> ไม่ปรับ
ctx.fn.atReset(false); ctx.A.run = true; ctx.A.uid = fuel.uid; for (let i = 0; i < 6; i++) frame({ rpm: rpmA, tps: tpsA, af: tgtA * 1.2 });
ctx.T.sel = new Set([key]); ctx.fn.atApply("sel"); ok(ctx.fn.tVal(ctx.fn.tCell(fuel, key)) === before, "ตัวอย่าง < ขั้นต่ำ -> ไม่ปรับตาราง");
// จำกัดสูงสุด ±12%
ctx.fn.atReset(false); ctx.A.run = true; ctx.A.uid = fuel.uid; for (let i = 0; i < 60; i++) frame({ rpm: rpmA, tps: tpsA, af: tgtA * 1.5 });
ok(ctx.fn.atCorr(fuel, rA, cA).pct === 12, "จำกัดการปรับต่อรอบไม่เกิน ±12%");
console.log(fails ? "FAILED " + fails : "\nALL PASSED"); process.exit(fails ? 1 : 0);
