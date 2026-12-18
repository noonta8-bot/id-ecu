/* ============================================================
   ออโต้จูนน้ำมัน (Auto-Tune) : วัด AF จริงแบบเรียลไทม์จาก ECU ขณะขับ/ลองรอบ -> เทียบกับ "AF เป้าหมาย" ของแต่ละช่อง
   -> บอกว่าแต่ละช่องในตารางน้ำมันต้อง เพิ่ม/ลด กี่ % -> กดใช้ค่า (ย้อนกลับได้) -> บันทึกลงมือถือ / ส่งเข้าเกจ
   - ตำแหน่งช่อง = รอบเครื่อง (RPM) × องศาคันเร่ง (TPS) ใกล้ที่สุดตามแกนของตารางจริงในไฟล์
   - ชดเชยความหน่วงของเซ็นเซอร์ O2 (ค่าเริ่มต้น 300 ms) : ค่า AF ที่อ่านตอนนี้ ถูกนับให้ช่องที่ยืนอยู่เมื่อ 300 ms ก่อน
   - ไม่นับตัวอย่างตอน เครื่องยังไม่อุ่น / รอบต่ำ / ตัดน้ำมันตอนปล่อยคันเร่ง / กำลังเร่ง-ปล่อยคันเร่งเร็ว (ค่า AF ไม่นิ่ง)
   - สูตร : เปอร์เซ็นต์ปรับ = (AF เฉลี่ย ÷ AF เป้า − 1) × 100 × ความแรง (AF สูง = บาง = ต้องเพิ่มน้ำมัน) จำกัดต่อรอบไม่เกิน ±สูงสุด
   ============================================================ */
const AT = { run: false, lockOn: false, lock: 13.0, z: [14.7, 14.0, 13.2, 12.6], zb: [5, 35, 70], minN: 8, gain: 70, maxStep: 12, minRpm: 900, minEot: 55, lag: 300, uid: null,
  cells: {}, ring: [], ema: 0, st: { n: 0, skip: {} }, live: { r: -1, c: -1, af: 0, tgt: 0, corr: 0, why: "" }, applied: 0, view: "all", zoom: 1, adv: false, ax: null, axK: "" };
try { const u = JSON.parse(localStorage.getItem("nui.tune.at") || "{}"); ["lockOn"].forEach(k => { if (typeof u[k] === "boolean") AT[k] = u[k]; }); ["lock", "minN", "gain", "maxStep", "minRpm", "minEot", "lag"].forEach(k => { if (typeof u[k] === "number" && isFinite(u[k])) AT[k] = u[k]; }); if (Array.isArray(u.z) && u.z.length === 4 && u.z.every(x => typeof x === "number")) AT.z = u.z; } catch (e) {}
const atSave = () => { try { localStorage.setItem("nui.tune.at", JSON.stringify({ lockOn: AT.lockOn, lock: AT.lock, z: AT.z, minN: AT.minN, gain: AT.gain, maxStep: AT.maxStep, minRpm: AT.minRpm, minEot: AT.minEot, lag: AT.lag })); } catch (e) {} };
const AT_ZN = ["เดินเบา", "เดินทาง", "เร่ง", "เร่งเต็ม"];
const atNear = (a, v) => { let b = 0, d = 1e18; for (let i = 0; i < a.length; i++) { const x = Math.abs(a[i] - v); if (x < d) { d = x; b = i; } } return b; };
/* แกนจริงของตาราง (ค่า TPS องศา / RPM) — แคชไว้ ไม่อ่านซ้ำทุกเฟรม */
function atAxes(t) {
  const key = t.uid + "|" + (TUNE.adj || 0) + "|" + (TUNE.bin ? TUNE.bin.length : 0);
  if (AT.ax && AT.axK === key && Date.now() - (AT.axT || 0) < 1500) return AT.ax;
  const xs = [], ys = []; let bad = false;
  if (!t.x || !t.y) bad = true; else { for (let c = 0; c < t.cols; c++) { const v = tVal(tCell(t, "x," + c)); if (v == null) bad = true; xs.push(v); } for (let r = 0; r < t.rows; r++) { const v = tVal(tCell(t, "y," + r)); if (v == null) bad = true; ys.push(v); } }
  AT.ax = bad ? null : { xs, ys }; AT.axK = key; AT.axT = Date.now(); return AT.ax;
}
const atTgt = deg => {                                              // AF เป้าหมาย ณ องศาคันเร่งนี้ (ล็อคค่าเดียว หรือแยกตามโซนคันเร่ง)
  if (AT.lockOn) return AT.lock;
  const p = Math.max(0, Math.min(100, deg / 72.5 * 100)); return p < AT.zb[0] ? AT.z[0] : p < AT.zb[1] ? AT.z[1] : p < AT.zb[2] ? AT.z[2] : AT.z[3];
};
const atCl = (v, a, b) => Math.max(a, Math.min(b, v));
function atCellStat(uid, r, c) { return (AT.cells[uid] || {})[r + "," + c] || null; }
function atCorr(t, r, c, ax) {                                      // -> {pct, n, avg, tgt} ของช่องนี้
  const s = atCellStat(t.uid, r, c); if (!s || !s.n) return null; ax = ax || atAxes(t);
  const avg = s.sum / s.n, tgt = atTgt(ax ? ax.xs[c] : 0);
  return { n: s.n, avg, tgt, pct: atCl((avg / tgt - 1) * 100 * AT.gain / 100, -AT.maxStep, AT.maxStep) };
}
/* รับค่าสดจากเกจ (เรียกจาก onLive ในไฟล์ 01-core.js ทุกเฟรม) */
function atFeed(L, now) {
  const t = AT.uid ? tFind(AT.uid) : null, lv = AT.live;
  if (!AT.run || !t || t.kind !== "table" || !TUNE.bin) return;
  const ax = atAxes(t); if (!ax) { lv.why = "ตารางนี้ไม่มีแกน TPS/RPM"; return; }
  const skip = w => { AT.st.skip[w] = (AT.st.skip[w] || 0) + 1; lv.why = w; };
  if (!(L.s === 2 || L.s === 3)) return skip("ยังไม่ได้ต่อ ECU");
  const r = atNear(ax.ys, L.rpm), c = atNear(ax.xs, L.tps);
  AT.ring.push({ t: now, r, c, tps: L.tps }); while (AT.ring.length && now - AT.ring[0].t > 3000) AT.ring.shift();
  lv.r = r; lv.c = c; lv.tgt = atTgt(ax.xs[c]); lv.af = L.af;
  AT.ema = AT.ema ? AT.ema + (L.af - AT.ema) * .25 : L.af;
  lv.corr = atCl((AT.ema / lv.tgt - 1) * 100 * AT.gain / 100, -AT.maxStep, AT.maxStep);
  if (L.rpm < AT.minRpm) return skip("รอบต่ำกว่า " + AT.minRpm);
  if (L.eot < AT.minEot) return skip("เครื่องยังไม่อุ่น (< " + AT.minEot + "°C)");
  if (!(L.af >= 8 && L.af <= 22)) return skip("ค่า AF ไม่ถูกต้อง");
  if (isFinite(L.inj) && L.inj < .25) return skip("ตัดน้ำมัน/ปล่อยคันเร่ง");
  let q = null; for (let i = AT.ring.length - 1; i >= 0; i--) if (now - AT.ring[i].t >= AT.lag) { q = AT.ring[i]; break; }   // ช่องเมื่อ lag ms ก่อน (O2 หน่วง)
  if (!q) return skip("รอเก็บค่า…");
  if (Math.abs(L.tps - q.tps) > 6) return skip("กำลังเร่ง/ปล่อยคันเร่งเร็ว");
  const m = AT.cells[t.uid] = AT.cells[t.uid] || {}, k = q.r + "," + q.c, s = m[k] = m[k] || { n: 0, sum: 0 };
  s.n++; s.sum += L.af; if (s.n > 200) { s.n = 100; s.sum /= 2; }
  AT.st.n++; lv.why = "";
}
function atReset(uidOnly) { if (uidOnly && AT.uid) delete AT.cells[AT.uid]; else AT.cells = {}; AT.ring = []; AT.ema = 0; AT.st = { n: 0, skip: {} }; }
/* ใช้ค่ากับตารางจริง (ย้อนกลับได้ด้วยปุ่ม ย้อน) */
function atApply(scope) {
  const t = tFind(TUNE.cur); if (!t || t.kind !== "table") return; const ax = atAxes(t);
  const keys = scope === "sel" ? [...TUNE.sel].filter(k => k[0] === "z").map(k => k.split(",").slice(1).join(",")) : Object.keys(AT.cells[t.uid] || {});
  if (scope === "sel" && !keys.length) { toast("แตะเลือกช่องในตารางก่อน"); return; }
  const batch = []; let n = 0, sum = 0;
  keys.forEach(k => {
    const [r, c] = k.split(",").map(Number), cr = atCorr(t, r, c, ax); if (!cr || cr.n < AT.minN || Math.abs(cr.pct) < .3) return;
    const ce = tCell(t, "z," + r + "," + c), cur = tVal(ce); if (cur == null) return;
    tWrite(batch, ce, cur * (1 + cr.pct / 100)); n++; sum += cr.pct; delete AT.cells[t.uid][k];                 // ใช้แล้ว ล้างข้อมูลช่องนั้นให้เก็บรอบใหม่
  });
  if (!n) { toast("ยังไม่มีช่องที่ตัวอย่างพอ (ต้อง ≥ " + AT.minN + " ครั้ง และต่างจากเป้า ≥ 0.3%)"); return; }
  tCommit(batch); AT.applied += n; tuneTop(); tuneList(); tuneEd(); toast("ปรับน้ำมัน " + n + " ช่อง (เฉลี่ย " + (sum / n >= 0 ? "+" : "") + (sum / n).toFixed(1) + "%) — กด “ย้อน” ถ้าไม่ต้องการ");
}
/* ---- หน้าจอ ---- */
const atSg = v => (v >= 0 ? "+" : "−") + Math.abs(v).toFixed(1);
function atCellStyle(cr) {                                          // สีช่อง : แดง = บาง(เพิ่มน้ำมัน) · น้ำเงิน = หนา(ลดน้ำมัน) · เขียว = ใกล้เป้า · เทา = ข้อมูลไม่พอ
  if (!cr) return "background:#0d1524;color:#4d5d78";
  if (cr.n < AT.minN) return "background:#162033;color:#8a9bb8";
  const a = Math.abs(cr.pct); if (a < 1.5) return "background:hsl(130,48%,24%);color:#fff";
  const k = Math.min(1, a / 10); return "background:hsl(" + (cr.pct > 0 ? 0 : 215) + ",65%," + Math.round(24 + 16 * k) + "%);color:#fff";
}
function atHtml(t) {
  const ax = atAxes(t), B = (a, l, c) => '<button class="btn sm ' + (c || "ghost") + '" data-tn="at_' + a + '">' + l + "</button>", inp = (id, lab, v, w) => '<label class="atI"><span>' + lab + '</span><input id="' + id + '" type="text" inputmode="decimal" autocomplete="off" value="' + v + '" style="width:' + (w || 58) + 'px"></label>';
  const vw = (k, l) => '<button class="seg' + (AT.view === k ? " on" : "") + '" data-tn="at_vw_' + k + '">' + l + "</button>";
  let side = '<div class="atLive" id="atLive"></div>';
  side += '<div class="atS"><div class="tnRow">' + B("run", AT.run ? "⏹ หยุดเก็บค่า" : "▶ เริ่มเก็บค่า AF", AT.run ? "red" : "grn") + B("clr", "ล้าง") + '</div><div class="note" id="atStat"></div></div>';
  side += '<div class="atS"><div class="atT">แสดงในตาราง</div><div class="segs">' + vw("all", "รวม") + vw("orig", "เดิม") + vw("pct", "% ที่เพิ่ม") + vw("new", "ใหม่") + "</div></div>";
  side += '<div class="atS"><div class="atT">เป้า AF</div><div class="tnRow">' + B("lock", AT.lockOn ? "🔒 ค่าเดียวทุกช่อง" : "🔓 แยกตามคันเร่ง", AT.lockOn ? "grn" : "ghost") + "</div><div class=\"tnRow\">" +
    (AT.lockOn ? B("lm", "−") + '<b class="atLk" id="atLk">' + AT.lock.toFixed(1) + "</b>" + B("lp", "＋") + inp("atLockV", "AF", AT.lock.toFixed(1), 56) : AT_ZN.map((n, i) => inp("atZ" + i, n, AT.z[i].toFixed(1), 54)).join("")) + "</div></div>";
  side += '<div class="atS"><div class="atT">ใช้ค่ากับรอม</div><div class="tnRow">' + B("selapply", "ช่องที่เลือก", "grn") + B("allapply", "ทั้งตาราง", "grn") + B("undo", "↶ ย้อน") + '</div><div class="tnRow">' + obtn("tn_savep", "💾 มือถือ", "grn") + obtn("tn_saveg", "➜ เกจ " + ROM.fslot) + "</div></div>";
  side += '<div class="atS"><div class="tnRow">' + B("adv", AT.adv ? "▾ ตั้งค่าเก็บข้อมูล" : "▸ ตั้งค่าเก็บข้อมูล") + B("zm", "A−") + B("zp", "A+") + "</div>" + (AT.adv ? '<div class="tnRow">' + inp("atMinN", "ตัวอย่างขั้นต่ำ", AT.minN, 46) + inp("atGain", "ความแรง %", AT.gain, 46) + inp("atMax", "สูงสุด ±%", AT.maxStep, 46) + inp("atMinRpm", "รอบต่ำสุด", AT.minRpm, 56) + inp("atMinEot", "อุ่น ≥°C", AT.minEot, 46) + inp("atLag", "หน่วง O2 ms", AT.lag, 52) + "</div>" : "") + "</div>";
  side += '<div class="note atHint">ในช่อง: <b>เดิม</b> (ค่าในไฟล์ตอนเปิด) · <b>%</b> ที่แอพจะเพิ่ม/ลด (แดง = เพิ่มน้ำมัน · น้ำเงิน = ลด · เขียว = ใกล้เป้า · เทา = ข้อมูลไม่พอ) · <b>ใหม่</b> = ค่าหลังเพิ่ม · ขอบขาว = ช่องที่รถอยู่ · ควรปิด O2 Feedback/LTFT ใน XDF ก่อนจูน</div>';
  if (!ax) return '<div class="atWrap"><div class="atMain"><div class="note bad" style="padding:10px">ตารางนี้ไม่มีแกน TPS/RPM จึงจูนอัตโนมัติไม่ได้ — เลือกแกนที่แท็บ “ตาราง” → ขนาด/แกน ก่อน</div></div><div class="atSide">' + side + "</div></div>";
  let h = '<div class="atWrap"><div class="atMain"><div class="tnGrid pan atG" id="atGrid" style="--tz:' + AT.zoom + '"><table class="tnT"><tr><td class="corner">RPM↓ TPS→</td>';
  for (let c = 0; c < t.cols; c++) h += '<td class="ax">' + tAxF(t.x, ax.xs[c]) + "</td>"; h += "</tr>";
  for (let r = 0; r < t.rows; r++) { h += '<tr><td class="ax">' + tAxF(t.y, ax.ys[r]) + "</td>"; for (let c = 0; c < t.cols; c++) h += '<td class="z" data-ak="' + r + "," + c + '"></td>'; h += "</tr>"; }
  return h + '</table></div></div><div class="atSide">' + side + "</div></div>";
}
function atUpdate() {                                               // อัปเดตเฉพาะตัวเลข/สี (ไม่วาดหน้าใหม่) ~4 ครั้ง/วินาที
  const g = document.getElementById("atGrid"), live = document.getElementById("atLive"); if (!live) return;
  const t = tFind(TUNE.cur); if (!t) return; const ax = atAxes(t), lv = AT.live, mine = AT.uid === t.uid;
  const fuel = /fuel|น้ำมัน/i.test(t.title), cnt = Object.keys(AT.cells[t.uid] || {}).length;
  const big = AT.run && mine && lv.af > 0 ? (Math.abs(lv.corr) < 1.5 ? '<b class="atOk">AF ใกล้เป้า ✓</b>' : lv.corr > 0 ? '<b class="atAdd">เพิ่มน้ำมัน ' + atSg(lv.corr) + "%</b>" : '<b class="atRed">ลดน้ำมัน ' + atSg(lv.corr) + "%</b>") : '<b class="atOff">' + (AT.run ? "รอค่าจากเครื่อง…" : "กด ▶ เริ่มเก็บค่า แล้วสตาร์ท/ลองรอบ") + "</b>";
  const sel = [...TUNE.sel].find(k => k[0] === "z"); let selTxt = "";
  if (sel && ax) { const [r, c] = sel.split(",").slice(1).map(Number), cr = atCorr(t, r, c, ax); selTxt = '<div class="atSel">ช่อง RPM ' + tAxF(t.y, ax.ys[r]) + " · TPS " + tAxF(t.x, ax.xs[c]) + (cr ? " · AF เฉลี่ย <b>" + cr.avg.toFixed(2) + "</b> เป้า " + cr.tgt.toFixed(1) + " · " + cr.n + " ครั้ง → <b>" + (cr.n < AT.minN ? "ข้อมูลไม่พอ" : atSg(cr.pct) + "%") + "</b>" : " · ยังไม่มีข้อมูล") + "</div>"; }
  const html = '<div class="atBig">' + big + "</div>" + (AT.run && mine && lv.af > 0 ? '<div class="atNum"><span>AF ตอนนี้ <b>' + lv.af.toFixed(1) + "</b></span><span>เป้า <b>" + lv.tgt.toFixed(1) + "</b></span><span>RPM <b>" + Math.round((S.live || {}).rpm || 0) + "</b></span><span>TPS <b>" + ((S.live || {}).tps || 0).toFixed(1) + "°</b></span></div>" : "") + selTxt +
    (!fuel ? '<div class="note bad">ตารางนี้ไม่ใช่ตารางน้ำมัน (Fuel) — ออโต้จูนปรับตัวเลขเป็นเปอร์เซ็นต์ ใช้กับตารางน้ำมันเท่านั้น</div>' : "") + (AT.run && !mine ? '<div class="note bad">กำลังเก็บค่าให้ตารางอื่นอยู่ — กด หยุด แล้วเริ่มใหม่เพื่อเก็บให้ตารางนี้</div>' : "");
  if (live._h !== html) { live.innerHTML = html; live._h = html; }
  const st = document.getElementById("atStat"); if (st) st.textContent = (AT.run ? "● กำลังเก็บ " : "หยุด ") + AT.st.n + " ตัวอย่าง · " + cnt + " ช่อง" + (AT.run && lv.why ? " · ข้าม: " + lv.why : "") + (AT.applied ? " · ใช้แล้ว " + AT.applied + " ช่อง" : "");
  if (!g || !ax) return;
  const vwm = AT.view, fmt = v => v == null ? "" : tAxF(t, v), cells = [...g.querySelectorAll("td[data-ak]")];
  let lo = 1e18, hi = -1e18; const vals = {};
  cells.forEach(td => { const p = td.dataset.ak.split(","), v = tVal(tCell(t, "z," + p[0] + "," + p[1])); vals[td.dataset.ak] = v; if (v != null) { lo = Math.min(lo, v); hi = Math.max(hi, v); } });
  cells.forEach(td => {
    const p = td.dataset.ak.split(","), r = +p[0], c = +p[1], ce = tCell(t, "z," + r + "," + c), cur = vals[td.dataset.ak], orig = tOrigVal(ce), cr = atCorr(t, r, c, ax);
    const ready = cr && cr.n >= AT.minN && Math.abs(cr.pct) >= .3, pct = ready ? cr.pct : 0, nw = cur == null ? null : cur * (1 + pct / 100);
    const pTxt = cr ? (cr.n < AT.minN ? "·" : atSg(cr.pct) + "%") : "", sty = vwm === "orig" || vwm === "new" ? "background:" + tHeat(vwm === "orig" ? orig : nw, lo, hi) + ";color:#fff" : atCellStyle(cr);
    const here = mine && AT.run && lv.r === r && lv.c === c, sl = TUNE.sel.has("z," + r + "," + c), chg = orig != null && cur != null && Math.abs(orig - cur) > 1e-9;
    const html = vwm === "orig" ? fmt(orig) : vwm === "new" ? fmt(nw) : vwm === "pct" ? pTxt : '<i class="o">' + fmt(orig) + '</i><b class="p">' + pTxt + '</b><u class="n">' + fmt(nw) + "</u>", key = html + sty + here + sl + chg + vwm;
    if (td._k !== key) { td._k = key; td.innerHTML = html; td.style.cssText = sty; td.classList.toggle("here", here); td.classList.toggle("sel", sl); td.classList.toggle("chg", chg); td.classList.toggle("tri", vwm === "all"); }
  });
}
function atInit(root) {
  setInterval(() => { if (document.getElementById("atGrid") || document.getElementById("atLive")) { try { atUpdate(); } catch (e) {} } }, 250);
  root.addEventListener("click", e => { const td = e.target.closest && e.target.closest("td[data-ak]"); if (!td) return; const k = "z," + td.dataset.ak; if (TUNE.addSel) { if (TUNE.sel.has(k)) TUNE.sel.delete(k); else TUNE.sel.add(k); } else TUNE.sel = new Set([k]); atUpdate(); });
  root.addEventListener("input", e => {
    const id = e.target.id || "", v = parseFloat(String(e.target.value).replace(",", ".")); if (!/^at/.test(id) || !isFinite(v)) return;
    if (/^atZ[0-3]$/.test(id)) AT.z[+id[3]] = atCl(v, 8, 20); else if (id === "atLockV") AT.lock = atCl(v, 8, 20); else if (id === "atMinN") AT.minN = atCl(Math.round(v), 1, 200); else if (id === "atGain") AT.gain = atCl(v, 5, 100);
    else if (id === "atMax") AT.maxStep = atCl(v, 1, 30); else if (id === "atMinRpm") AT.minRpm = atCl(v, 300, 6000); else if (id === "atMinEot") AT.minEot = atCl(v, 0, 120); else if (id === "atLag") AT.lag = atCl(v, 0, 1500); else return;
    atSave();
  });
}
function atAct(a) {
  const t = tFind(TUNE.cur);
  switch (a) {
    case "run": if (AT.run) AT.run = false; else { if (!t || t.kind !== "table") return; AT.uid = t.uid; AT.run = true; AT.ring = []; AT.ema = 0; } tuneEd(); return;
    case "clr": atReset(true); atUpdate(); return;
    case "lock": AT.lockOn = !AT.lockOn; atSave(); tuneEd(); return;
    case "lm": AT.lock = atCl(Math.round((AT.lock - .1) * 10) / 10, 8, 20); atSave(); tuneEd(); return;
    case "lp": AT.lock = atCl(Math.round((AT.lock + .1) * 10) / 10, 8, 20); atSave(); tuneEd(); return;
    case "adv": AT.adv = !AT.adv; tuneEd(); return;
    case "vw_all": case "vw_orig": case "vw_pct": case "vw_new": AT.view = a.slice(3); tuneEd(); return;
    case "zm": case "zp": { AT.zoom = atCl(Math.round((AT.zoom + (a === "zp" ? .1 : -.1)) * 10) / 10, .6, 1.8); const g = document.getElementById("atGrid"); if (g) g.style.setProperty("--tz", AT.zoom); return; }
    case "selapply": atApply("sel"); return;
    case "allapply": atApply("all"); return;
    case "undo": tuneUndo(); return;
  }
}
