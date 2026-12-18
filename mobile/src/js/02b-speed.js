/* ============================================================
   วัดความเร็ว GPS : จับเวลา + ความเร็ว ที่ระยะ 100/200/210/300/420/500/560/600/700/800/880/1000 เมตร
   - ระยะ = อินทิเกรตความเร็ว GPS (ค่าโดปเปลอร์) ตามเวลาของ GPS ; จุดตัดระยะคำนวณแทรกค่าให้ ไม่ปัดตามรอบ 1 วินาทีของ GPS
   - หน่วยความเร็ว: km/h · m/s (เมตรต่อวินาที) · ft/s (ฟุตต่อวินาที) · mph   หน่วยระยะ: เมตร / ฟุต
   - โหมด: ออกตัวจากหยุดนิ่ง (เริ่มจับเวลาเองเมื่อรถขยับ) / เริ่มทันที (เริ่มจับตั้งแต่กดปุ่ม ใช้วัดช่วงที่รถวิ่งอยู่แล้ว)
   ============================================================ */
const SP_T = [100, 200, 210, 300, 420, 500, 560, 600, 700, 800, 880, 1000];                 // เมตร
const SP_FT = 3.28084;
const SP_UNITS = { kmh: ["km/h", 3.6], ms: ["m/s", 1], fts: ["ft/s", SP_FT], mph: ["mph", 2.23694] };
const SP = { st: "idle", t0: 0, d: 0, lastT: 0, lastV: 0, wall: 0, v: 0, hasFix: false, splits: [], still: 0 };

function spHist() { try { return JSON.parse(LS.get("nui.spd") || "[]"); } catch (e) { return []; } }
function spSave() {
  if (!SP.splits.length) return;
  const h = spHist(); h.unshift({ ts: Date.now(), md: cfg.spMd, sp: SP.splits.map(x => ({ d: x.d, t: +x.t.toFixed(3), v: +x.v.toFixed(2) })) });
  h.length = Math.min(h.length, 30);
  while (h.length && !LS.set("nui.spd", JSON.stringify(h))) h.pop();
}
function spReset() { Object.assign(SP, { st: "idle", t0: 0, d: 0, lastT: 0, lastV: 0, splits: [], still: 0 }); S.dirty = true; }

function spdFeed(v, ts) {                                          // v = m/s , ts = เวลา GPS (ms)
  SP.v = v; SP.wall = nowMs(); SP.hasFix = true;
  if (SP.st === "armed") {
    if (v < 1) { SP.lastT = ts; SP.lastV = 0; return; }              // ยังไม่ขยับ (< 3.6 km/h)
    const prev = SP.lastT && ts - SP.lastT < 3000 ? SP.lastT : ts - 500;
    SP.t0 = (prev + ts) / 2;                                          // สมมุติว่าเร่งเชิงเส้นจากหยุดนิ่ง: เริ่มออกตัวกึ่งกลางระหว่างสองจุด
    SP.d = v * (ts - SP.t0) / 2000; SP.lastT = ts; SP.lastV = v; SP.st = "run"; S.dirty = true;
    spCross(0, SP.d, SP.t0, ts, 0, v);
    return;
  }
  if (SP.st !== "run") return;
  const dt = (ts - SP.lastT) / 1000; if (dt <= 0) return;
  const seg = (SP.lastV + v) / 2 * dt;
  spCross(SP.d, SP.d + seg, SP.lastT, ts, SP.lastV, v);
  SP.d += seg; SP.lastT = ts; SP.lastV = v; S.dirty = true;
  if (SP.splits.length >= SP_T.length) { SP.st = "done"; spSave(); toast("วัดครบ " + SP_T[SP_T.length - 1] + " เมตรแล้ว"); }
}
function spCross(d0, d1, t0, t1, v0, v1) {                          // บันทึกทุกระยะเป้าหมายที่คร่อมอยู่ใน (d0, d1]
  for (const T of SP_T) {
    if (SP.splits.some(x => x.d === T) || !(T > d0 && T <= d1)) continue;
    const f = (T - d0) / (d1 - d0);
    SP.splits.push({ d: T, t: (t0 + f * (t1 - t0) - SP.t0) / 1000, v: v0 + (v1 - v0) * f });
  }
}
function spPress() {
  if (SP.st === "armed" || SP.st === "run") { if (SP.st === "run") spSave(); SP.st = "idle"; toast("หยุดวัดแล้ว"); S.dirty = true; return; }
  if (gpsKmh() == null && !cfg.sim) { toast("ยังไม่มีสัญญาณ GPS — เปิดแอปกลางแจ้งแล้วรอสักครู่"); return; }
  spReset();
  if (cfg.spMd === "roll") {
    SP.t0 = Date.now(); SP.lastT = SP.t0; SP.lastV = (gpsKmh() || 0) / 3.6; SP.st = "run"; SP.wall = nowMs(); toast("เริ่มจับเวลาแล้ว");
  } else { SP.st = "armed"; toast("พร้อมแล้ว — ออกตัวได้เลย"); }
  S.dirty = true;
}
function spConv() { return SP_UNITS[cfg.spU] || SP_UNITS.kmh; }
const spFmtD = m => cfg.spDU === "ft" ? Math.round(m * SP_FT) + " ft" : Math.round(m) + " m";
const spFmtD2 = m => cfg.spDU === "ft" ? Math.round(m) + " m" : Math.round(m * SP_FT) + " ft";

function initSpeed() {
  const bind = (id, attr, key) => $("#" + id).addEventListener("click", e => {
    const b = e.target.closest(".chip"); if (!b) return; cfg[key] = b.dataset[attr]; saveCfg(); S.dirty = true;
  });
  bind("spUnit", "u", "spU"); bind("spDU", "du", "spDU"); bind("spMode", "md", "spMd");
  $("#spGo").onclick = spPress; $("#spRst").onclick = () => { spReset(); toast("รีเซ็ตแล้ว"); };
  setInterval(() => { if (S.gps.state === "sim" && S.gps.kmh != null) spdFeed(S.gps.kmh / 3.6, nowMs()); }, 200);   // โหมดจำลอง
}
/* ---------- สถานะดาวเทียม : จำนวนที่ใช้/เจอ + ความแรงสัญญาณ ----------
   Android: อ่านจาก GnssStatus ผ่าน window.NuiGnss (MainActivity) ได้จำนวนดาวเทียมและ C/N0 (dB-Hz) จริง
   iOS / เบราว์เซอร์: ระบบไม่ให้ข้อมูลดาวเทียม -> ประเมินความแรงจากความแม่นยำ GPS (accuracy, เมตร) แทน */
function gnssBars(g, acc) {                                    // 0..5
  if (g && g.ok && g.used > 0) return Math.max(1, Math.min(5, Math.round((g.cn0 - 15) / 5)));
  if (acc != null) return acc <= 5 ? 5 : acc <= 10 ? 4 : acc <= 20 ? 3 : acc <= 50 ? 2 : 1;
  return 0;
}
function gnssCard() {
  const g = S.gnss && nowMs() - S.gnss.t < 4000 ? S.gnss : null, fix = gpsKmh() != null || S.gps.state === "sim";
  const acc = S.gps.acc != null && nowMs() - S.gps.t < 8000 ? S.gps.acc : null;
  let st, cls;
  const bars0 = gnssBars(g, fix ? acc : null);
  if (fix && g && g.ok && g.used > 0) S.gnssPeak = Math.max(S.gnssPeak || 0, g.cn0); else if (!fix && nowMs() - (S.gps.t || 0) > 5000) S.gnssPeak = 0;   // ค่าแรงสุดค้างไว้ตั้งแต่ล็อกได้
  if (S.gps.state === "denied") { st = "ไม่ได้รับอนุญาตใช้ตำแหน่ง"; cls = "bad"; }
  else if (S.gps.state === "nosupport") { st = "เครื่องนี้ไม่รองรับ GPS"; cls = "bad"; }
  else if (fix) { st = bars0 >= 4 ? "พร้อมวัด · ล็อกสัญญาณแล้ว" : "ล็อกแล้ว · รอสัญญาณแรงขึ้น"; cls = bars0 >= 4 ? "ok" : "wait"; }
  else if (g && g.vis > 0) { st = "กำลังล็อกสัญญาณ… เจอ " + g.vis + " ดวง"; cls = "wait"; }
  else { st = "กำลังค้นหาดาวเทียม…"; cls = "wait"; }
  const b = gnssBars(g, fix ? acc : null);
  const cn = g && g.ok && g.used > 0 ? g.cn0 : null;
  const lbl = !b ? "--" : b >= 5 ? "ดีมาก" : b === 4 ? "ดี" : b === 3 ? "พอใช้" : b === 2 ? "อ่อน" : "อ่อนมาก";
  let h = '<div class="gh ' + cls + '"><i></i><b>' + st + "</b></div>";
  if (g && g.ok) h += '<div class="gr"><span>ดาวเทียมที่ใช้ <b>' + g.used + "</b> / เจอ <b>" + g.vis + "</b> ดวง</span>" + (acc != null && fix ? "<span>±" + Math.round(acc) + " m</span>" : "") + "</div>";
  else h += '<div class="gr"><span>จำนวนดาวเทียม: ' + (S.gps.state === "sim" ? "จำลอง" : "ดูได้เฉพาะแอป Android") + "</span>" + (acc != null && fix ? "<span>±" + Math.round(acc) + " m</span>" : "") + "</div>";
  h += '<div class="gb"><span class="sig">';
  for (let i = 1; i <= 5; i++) h += '<u class="' + (i <= b ? "on" : "") + '" style="height:' + (5 + i * 3) + 'px"></u>';
  h += "</span><span>ความแรงสัญญาณ: <b>" + lbl + "</b>" + (cn != null ? " · " + cn.toFixed(0) + " dB-Hz (แรงสุด " + (S.gnssPeak || cn).toFixed(0) + ")" : "") + "</span></div>";
  if (g && g.ok && g.s && g.s.length) {                         // แท่งความแรงของแต่ละดวง (สีเข้ม = ใช้คำนวณตำแหน่ง)
    h += '<div class="gs">' + g.s.slice(0, 20).map(x => '<u class="' + (x[1] ? "use" : "") + '" style="height:' + Math.max(3, Math.min(30, Math.round(x[0] * 0.7))) + 'px"></u>').join("") + "</div>";
  }
  return h;
}
function renderSpeed() {
  const [uName, uK] = spConv();
  $$("#spUnit .chip").forEach(b => b.classList.toggle("on", b.dataset.u === cfg.spU));
  $$("#spDU .chip").forEach(b => b.classList.toggle("on", b.dataset.du === cfg.spDU));
  $$("#spMode .chip").forEach(b => b.classList.toggle("on", b.dataset.md === cfg.spMd));
  const g = gpsKmh(), run = SP.st === "run", ex = run ? (nowMs() - SP.wall) / 1000 : 0;
  const v = run ? SP.v : (g != null ? g / 3.6 : null);
  $("#spV").textContent = v == null ? "--" : (v * uK).toFixed(uK > 3 || uK === 1 ? 0 : 1).replace(/^(\d+)$/, "$1");
  $("#spU").textContent = uName;
  const d = run || SP.st === "done" ? SP.d + (run ? SP.v * Math.min(ex, 1.5) : 0) : 0;
  const el = run ? (SP.lastT - SP.t0) / 1000 + Math.min(ex, 1.5) : SP.st === "done" && SP.splits.length ? SP.splits[SP.splits.length - 1].t : 0;
  $("#spD").textContent = cfg.spDU === "ft" ? Math.round(d * SP_FT) + " ft" : Math.round(d) + " m";
  $("#spT").textContent = el.toFixed(2) + " s";
  $("#spSt").textContent = (SP.st === "armed" ? "พร้อม — รอออกตัว… " : run ? "กำลังวัด… " : SP.st === "done" ? "เสร็จสิ้น " : "หยุด ") +
    "· GPS: " + (g != null ? "ok" : S.gps.state === "denied" ? "ไม่ได้รับอนุญาต" : "รอสัญญาณ");
  $("#spGo").textContent = SP.st === "armed" || run ? "หยุด" : "เริ่มวัด";
  $("#spGo").className = "btn " + (SP.st === "armed" || run ? "red" : "grn");
  let h = '<div class="hd"><span>ระยะ</span><span>เวลา</span><span>ความเร็ว (' + uName + ')</span></div>';
  const nxt = SP_T.find(T => !SP.splits.some(x => x.d === T));
  for (const T of SP_T) {
    const x = SP.splits.find(y => y.d === T);
    h += '<div class="rw' + (x ? " ok" : T === nxt && (run || SP.st === "armed") ? " cur" : "") + '"><span class="a">' + spFmtD(T) + "<small>" + spFmtD2(T) + "</small></span>" +
      '<span class="t">' + (x ? x.t.toFixed(2) + " s" : "--") + '</span><span class="v">' + (x ? (x.v * uK).toFixed(uK === 1 || uK > 3 ? (uK === 1 ? 1 : 0) : 1) : "--") + "</span></div>";
  }
  const tb = $("#spTbl"); if (tb._h !== h) { tb.innerHTML = h; tb._h = h; }
  { const gh = gnssCard(), gb = $("#spGps"); if (gb._h !== gh) { gb.innerHTML = gh; gb._h = gh; } }
  const best = {}; spHist().forEach(r => r.sp.forEach(x => { if (!best[x.d] || x.t < best[x.d].t) best[x.d] = x; }));
  let hh = "<h5>ดีที่สุดที่เคยทำได้</h5>" + (Object.keys(best).length ? SP_T.filter(T => best[T]).map(T => spFmtD(T) + " " + best[T].t.toFixed(2) + " s").join(" · ") : "ยังไม่มีประวัติ");
  const hb = $("#spHist"); if (hb._h !== hh) { hb.innerHTML = hh; hb._h = hh; }
}
