/* ============================================================
   ไล่รถ (Drive log) + วิเคราะห์อาการ, ตั้งค่า, การนำทาง, เริ่มระบบ
   ============================================================ */
const DV = { tab: "run", viewId: null, sel: { rpm: 1, tps: 1, af: 1, spd: 1, eot: 0, lt: 0, st: 0, bat: 0, map: 0, spk: 0 }, sumT: 0 };
function demoRows() {                                   // ตัวอย่าง 40 วินาที (ใช้ตอนโหมดจำลองและยังไม่เคยบันทึก)
  const rows = [];
  for (let i = 0; i <= 200; i++) {
    const t = i * 0.2, k = t / 40;
    const rpm = 3800 + 5600 * Math.sin(Math.min(1, k * 1.9) * Math.PI / 2) * (k < .55 ? 1 : 1 - (k - .55) * .9) + 120 * Math.sin(t * 5);
    const tps = clamp(40 + 55 * Math.sin(k * Math.PI * 1.1) + 6 * Math.sin(t * 1.3), 20, 98);
    const af = 13.0 + 0.5 * Math.sin(t * .8) + 0.25 * Math.sin(t * 9) - (k < .1 ? 2 * (1 - k * 10) : 0);
    rows.push([t, rpm, tps, af, 70 + 26 * k, 40 + 143 * Math.sin(k * Math.PI * .85), 13.6, 2.3, 1.1, 60, 15, 3, 0]);
  }
  return rows;
}
function driveView() {                                  // {rows, running, title}
  if (Rec.on) return { rows: Rec.rows, running: true };
  const ss = sessions();
  if (DV.viewId) { const x = ss.find(s => s.id === DV.viewId); if (x) return { rows: x.rows, running: false, sess: x }; }
  if (ss.length) return { rows: ss[0].rows, running: false, sess: ss[0] };
  if (cfg.sim) { if (!DV._demo) DV._demo = demoRows(); return { rows: DV._demo, running: false, demo: true }; }
  return { rows: [], running: false };
}
function renderDrive() {
  const V = driveView(), rows = V.rows, st = calcStats(rows);
  $("#recPill").className = "recPill " + (Rec.on ? "on" : "idle");
  if (DV.tab === "run") {
    put("dMaxSpd", rows.length ? String(Math.round(st.maxSpd)) : "--"); put("dMaxRpm", rows.length ? Math.round(st.maxRpm).toLocaleString("en-US") : "--");
    put("dAvgAf", st.avgAf ? fx(st.avgAf, 1) : "--"); put("dMaxT", rows.length ? String(Math.round(st.maxT)) : "--");
    const dur = st.dur, xmax = Math.max(40, Math.ceil(Math.min(dur, 1e5) / 10) * 10), win = Math.min(xmax, 120), xmin = xmax > 120 ? xmax - 120 : 0;
    const rmax = Math.max(10000, Math.ceil(st.maxRpm / 2000) * 2000);
    const pts = f => rows.map(r => [r[0], f(r)]);
    drawChart($("#drvCv"), { xmin, xmax: xmin + win, xticks: tk(xmin, xmin + win, win > 60 ? 20 : 10, v => v + "s"),
      axes: [{ min: 0, max: rmax, ticks: tk(0, rmax, 2000, v => v === 0 ? "0" : v / 1000 + "k"), color: "#ff2a3a" }, { min: 0, max: 100, ticks: tk(0, 100, 20), color: "#ffe500" }],
      series: [{ pts: pts(r => r[1]), color: "#ff1a1a", ax: 0 }, { pts: pts(r => r[2]), color: "#ffe500", ax: 1 }, { pts: pts(r => r[3] * 3), color: "#1e9bff", ax: 1, w: 2.6 }],
      legend: [["RPM", "#ff1a1a"], ["AF", "#1e9bff"], ["TPS", "#ffe500"]] });
  } else if (DV.tab === "graph") renderDrvGraph(rows);
  else if (DV.tab === "sum" && nowMs() - DV.sumT > 1500) { DV.sumT = nowMs(); renderSummary(V); }
}
const GS = [["rpm", "RPM", "#ff1a1a", 1, r => r[1], 0, () => Math.max(10000, cfg.rpmMax * .8)], ["tps", "TPS", "#ffe500", 1, r => r[2], 0, () => 100], ["af", "AF", "#1e9bff", 1, r => r[3], 8, () => 20],
  ["spd", "ความเร็ว", "#ffffff", 1, r => r[5], 0, () => 200], ["eot", "อุณหภูมิ", "#ff7a00", 1, r => r[4], 0, () => 130], ["lt", "LTFT", "#36f902", 1, r => r[7], -25, () => 25],
  ["st", "STFT", "#39cdfc", 1, r => r[8], -25, () => 25], ["bat", "แบต", "#d608f7", 1, r => r[6], 8, () => 16], ["map", "MAP", "#37dbff", 1, r => r[9], 0, () => 110], ["spk", "จุดระเบิด", "#ffdd01", 1, r => r[10], 0, () => 45]];
function buildGTgl() {
  $("#gTgl").innerHTML = GS.map(g => '<button class="chip' + (DV.sel[g[0]] ? " on" : "") + '" data-g="' + g[0] + '" style="flex:0 0 auto;padding:0 12px;min-width:0;border-color:' + g[2] + '">' + g[1] + "</button>").join("");
}
function renderDrvGraph(rows) {
  const st = calcStats(rows), xmax = Math.max(40, Math.ceil(st.dur / 10) * 10), xmin = xmax > 300 ? xmax - 300 : 0;
  const series = GS.filter(g => DV.sel[g[0]]).map(g => ({ pts: rows.map(r => [r[0], (g[4](r) - g[5]) / (g[6]() - g[5]) * 100]), color: g[2], ax: 0, w: 2.8 }));
  drawChart($("#drvCv2"), { xmin, xmax, xticks: tk(xmin, xmax, (xmax - xmin) > 100 ? 60 : 10, v => v + "s"), axes: [{ min: 0, max: 100, ticks: tk(0, 100, 25, v => v + "%"), color: "#cfd8ea" }], series, pad: { l: 70, r: 24, t: 64 } });
}
function sev(level, title, text) { return '<div class="sumcard ' + level + '"><div class="dot"></div><div><h5>' + title + "</h5><p>" + text + "</p></div></div>"; }
function analyze(rows) {
  const out = [], st = S.st || {}, avg = (a, f) => a.length ? a.reduce((s, r) => s + f(r), 0) / a.length : null, sd = (a, f) => { if (a.length < 3) return 0; const m = avg(a, f); return Math.sqrt(avg(a, r => (f(r) - m) ** 2)); };
  const valid = rows.filter(r => r[3] > 5);
  if (rows.length < 20) return [sev("info", "ข้อมูลยังน้อย", "ต้องมีข้อมูลอย่างน้อยประมาณ 10 วินาทีขึ้นไป — กด REC ที่แท็บ \"ไล่รถ\" แล้วขับหรือเร่งเครื่องตามปกติ จากนั้นกด หยุด")];
  const wot = valid.filter(r => r[2] >= 70 && r[1] > 3000), cru = valid.filter(r => r[2] >= 5 && r[2] <= 35 && r[1] >= 2000 && r[1] <= 6000), idl = valid.filter(r => r[1] >= 900 && r[1] <= 2200 && r[2] < 6);
  if (wot.length >= 3) { const a = avg(wot, r => r[3]); out.push(a > 13.8 ? sev("bad", "เปิดคันเร่งมาก: ผสมบาง (AF " + a.toFixed(1) + ")", "ช่วงคันเร่ง ≥70% ผสมบางกว่าเป้าหมาย 12.2–13.2 เสี่ยงร้อน/น็อค/กำลังตก ควรเติมน้ำมันที่ช่วงรอบนี้ หรือตรวจรั่วอากาศ/หัวฉีด/ปั๊ม") :
    a < 11.5 ? sev("warn", "เปิดคันเร่งมาก: ผสมหนา (AF " + a.toFixed(1) + ")", "น้ำมันหนาเกินไป เปลืองและอาจทำให้รอบแรงไม่ไป/หัวเทียนดำ ลองลดน้ำมันช่วงนี้") : sev("ok", "เปิดคันเร่งมาก: AF " + a.toFixed(1) + " ปกติ", "อยู่ในช่วงที่เหมาะกับการเร่งเต็ม (ประมาณ 11.5–13.8)")); }
  else out.push(sev("info", "ยังไม่มีช่วงเร่งเต็ม", "ไม่พบข้อมูลช่วงคันเร่ง ≥70% และรอบ >3000 — ลองเร่งช่วงที่ปลอดภัยแล้วบันทึกใหม่"));
  if (cru.length >= 5) { const a = avg(cru, r => r[3]); out.push(a > 16 ? sev("bad", "ช่วงเดินทาง: บางเกิน (AF " + a.toFixed(1) + ")", "อาจมีอาการสะอึก/เร่งไม่ขึ้น/ร้อน — เช็กรั่วอากาศ ท่อไอดี และค่าน้ำมันช่วงคันเร่งน้อย") : a < 13.2 ? sev("warn", "ช่วงเดินทาง: หนา (AF " + a.toFixed(1) + ")", "ช่วงคันเร่งน้อยหนากว่าปกติ อาจเปลืองน้ำมัน") : sev("ok", "ช่วงเดินทาง: AF " + a.toFixed(1) + " ปกติ", "ผสมอยู่ในช่วงประหยัด/ลื่น (ประมาณ 13.2–16)")); }
  if (idl.length >= 5) { const s = sd(idl, r => r[3]); out.push(s > 1.2 ? sev("warn", "รอบเดินเบา: AF แกว่ง (±" + s.toFixed(1) + ")", "เดินเบาไม่นิ่ง/สะดุด — ตรวจหัวเทียน หัวฉีด รั่วอากาศ และสายเซ็นเซอร์ O2") : sev("ok", "รอบเดินเบา: นิ่งดี", "AF แกว่งเพียง ±" + s.toFixed(1))); }
  const lt = avg(rows, r => Math.abs(r[7])), sts = sd(rows, r => r[8]);
  out.push(lt > 8 ? sev("bad", "ค่าชดเชยระยะยาว (LTFT) สูง: เฉลี่ย ±" + lt.toFixed(1) + "%", "ECU ต้องชดเชยมาก แปลว่าการจ่ายน้ำมัน/อากาศผิดจากแมพ — ตรวจรั่วอากาศ หัวฉีดตัน ปั๊มอ่อน หรือรีเซ็ตค่าเรียนรู้") : lt > 4 ? sev("warn", "LTFT ค่อนข้างสูง ±" + lt.toFixed(1) + "%", "เริ่มชดเชยมากกว่าปกติ ควรติดตามต่อ") : sev("ok", "ค่าชดเชย (LTFT) ปกติ", "เฉลี่ย ±" + lt.toFixed(1) + "%"));
  if (sts > 6) out.push(sev("warn", "STFT แกว่งมาก (σ " + sts.toFixed(1) + "%)", "ค่าชดเชยระยะสั้นแกว่ง อาจเป็นเซ็นเซอร์ O2 เริ่มเสื่อม/โหมดเด้ง (ยังไม่ล็อกโหมด)"));
  const bn = rows.filter(r => r[12]).length; if (bn > rows.length * .2) out.push(sev("warn", "โหมดเด้ง " + Math.round(bn / rows.length * 100) + "% ของเวลา", "ECU ยังไม่ล็อกโหมด — ควรล็อกโหมดด่วนก่อนไล่รถเพื่อให้ผลแม่นยำ"));
  const mt = Math.max.apply(null, rows.map(r => r[4])), lim = st.tC || 110;
  out.push(mt >= lim ? sev("bad", "อุณหภูมิสูงสุด " + mt.toFixed(0) + "°C (เกินที่ตั้งเตือน " + lim + "°C)", "เครื่องร้อน — ตรวจน้ำหล่อเย็น/น้ำมันเครื่อง พัดลม และอย่าเร่งต่อเนื่อง") : mt >= lim - 12 ? sev("warn", "อุณหภูมิสูงสุด " + mt.toFixed(0) + "°C ใกล้ค่าเตือน", "ควรระวังการเร่งหนักต่อเนื่อง") : sev("ok", "อุณหภูมิสูงสุด " + mt.toFixed(0) + "°C ปกติ", "ต่ำกว่าค่าเตือน " + lim + "°C"));
  const mr = Math.max.apply(null, rows.map(r => r[1])), sr = st.sR || 9000, over = rows.filter(r => r[1] >= sr).length;
  if (over) out.push(sev("info", "รอบเกินจุดเปลี่ยนเกียร์ " + over + " ตัวอย่าง", "รอบสูงสุด " + Math.round(mr).toLocaleString("en-US") + " rpm (ตั้งเตือนไว้ที่ " + sr + ")"));
  const bmin = Math.min.apply(null, rows.map(r => r[6]).filter(v => v > 1)); if (isFinite(bmin) && bmin < cfg.battLow) out.push(sev("warn", "แบตเตอรี่ต่ำสุด " + bmin.toFixed(1) + " V", "แรงดันต่ำขณะวิ่ง ตรวจชุดชาร์จ/แบตเตอรี่"));
  if (S.dtc && S.dtc.valid && S.dtc.cur.length) out.push(sev("bad", "พบ DTC " + S.dtc.cur.length + " รายการ", S.dtc.cur.map(d => { const x = dtcInfo(d); return x.code + " " + x.desc; }).join(" , ") + " — ดูที่หน้า DTC"));
  return out;
}
function renderSummary(V) {
  const ss = sessions(); let h = analyze(V.rows).join("");
  h += '<div class="sessions"><h5>การไล่รถที่บันทึกไว้' + (V.demo ? " (กำลังแสดงข้อมูลตัวอย่างจากโหมดจำลอง)" : "") + "</h5>" + (ss.length ? ss.map(s => '<div class="srow"><div class="grow"><b>' + new Date(s.t0).toLocaleString("th-TH", { dateStyle: "short", timeStyle: "short" }) + "</b> — " + fmtDur(s.st.dur) + " นาที<small>เร็วสุด " + Math.round(s.st.maxSpd) + " km/h • " + Math.round(s.st.maxRpm) + " rpm • AF เฉลี่ย " + fx(s.st.avgAf, 1) + " • " + Math.round(s.st.maxT) + "°C</small></div>" +
    '<button class="btn sm" data-sopen="' + s.id + '">ดู</button><button class="btn sm ghost" data-scsv="' + s.id + '">CSV</button><button class="btn sm red" data-sdel="' + s.id + '">ลบ</button></div>').join("") : '<div class="note">ยังไม่มีข้อมูล — กด REC ที่แท็บ "ไล่รถ"</div>') + "</div>";
  $("#sumWrap").innerHTML = h;
}
function setDvTab(t) {
  DV.tab = t; $$("#drvTabs .tabb").forEach(b => b.classList.toggle("on", b.dataset.dv === t));
  ["run", "graph", "sum"].forEach(k => $("#dv-" + k).classList.toggle("on", k === t)); DV.sumT = 0; S.dirty = true;
}
function initDrive() {
  $$("#drvTabs .tabb").forEach(b => b.onclick = () => setDvTab(b.dataset.dv));
  $("#recPill").onclick = () => { if (Rec.on) return; if (S.link !== "on" && !cfg.sim) toast("ยังไม่ได้เชื่อมต่อเกจ — จะบันทึกเมื่อมีข้อมูล"); recStart(); };
  $("#recStop").onclick = () => { if (Rec.on) recStop(); else toast("ยังไม่ได้เริ่มบันทึก (กด REC)"); };
  buildGTgl();
  $("#gTgl").onclick = e => { const b = e.target.closest("button"); if (!b) return; DV.sel[b.dataset.g] = DV.sel[b.dataset.g] ? 0 : 1; b.classList.toggle("on"); S.dirty = true; };
  $("#sumWrap").onclick = async e => {
    const b = e.target.closest("button"); if (!b) return; const ss = sessions();
    if (b.dataset.sopen) { DV.viewId = +b.dataset.sopen; DV.sumT = 0; toast("แสดงการไล่รถที่เลือก"); setDvTab("run"); }
    else if (b.dataset.scsv) { const s = ss.find(x => x.id === +b.dataset.scsv); if (s) exportCsv(s.rows, "nui-drive-" + s.id + ".csv"); }
    else if (b.dataset.sdel && await confirmBox("ลบการไล่รถนี้?", "ลบ")) { LS.set("nui.sess", JSON.stringify(ss.filter(x => x.id !== +b.dataset.sdel))); if (DV.viewId === +b.dataset.sdel) DV.viewId = null; DV.sumT = 0; S.dirty = true; }
  };
  window.onSessions = () => { DV.sumT = 0; DV.viewId = null; S.dirty = true; };
}

/* ============================================================
   เฟิร์มแวร์เกจ / อัปเดต OTA : ตรวจรุ่นจอในไฟล์ .bin ก่อนส่ง (เกจตรวจซ้ำอีกชั้นก่อนเขียน)
   ============================================================ */
const FW_SLOT = 0x1C0000;                                   // ช่อง OTA 1.75 MB (ถ้าเกจบอกขนาดจริงใน /info จะใช้ค่าของเกจ)
const FW = { info: null, buf: null, name: "", size: 0, tag: null, err: "", force: false, busy: false, up: 0, res: null, try: 0, note: "" };
function fwRefresh() { const b = $("#setOpts"); if (b) b._h = null; if (S.page === "settings" && setSub === "fw") renderSetSub(); S.dirty = true; }
function fwLoadInfo() {
  if (cfg.sim || transport() === "ble") { FW.info = null; return; }       // โหมดบลูทูธ: อ่านข้อมูลจากสถานะที่เกจส่งมา (ไม่ผ่าน HTTP)
  fetch("http://" + host() + "/info", { cache: "no-store" }).then(r => r.json()).then(j => { FW.info = j; fwRefresh(); }).catch(() => {});
}
function fwParse(u8) {                                     // ตรวจหัวไฟล์ + หาป้ายรุ่น (ต้องตรงกับที่เกจตรวจ)
  const r = { tag: null, err: "" };
  if (u8.length < 64) { r.err = "ไฟล์เล็กผิดปกติ"; return r; }
  if (u8[0] !== 0xE9 || u8[32] !== 0x32 || u8[33] !== 0x54 || u8[34] !== 0xCD || u8[35] !== 0xAB) { r.err = "ไม่ใช่ไฟล์เฟิร์มแวร์แอป — ใช้ firmware.bin (ห้ามใช้ merged.bin หรือ bootloader.bin)"; return r; }
  if ((u8[12] | (u8[13] << 8)) !== 0) { r.err = "ไฟล์นี้สร้างสำหรับชิปอื่น (ไม่ใช่ ESP32)"; return r; }
  if (u8.length > FW_SLOT) { r.err = "ไฟล์ใหญ่เกินช่อง OTA (" + Math.round(u8.length / 1024) + " KB)"; return r; }
  const P = [64, 64, 78, 85, 73, 70, 87, 64, 64];            // ตัวอักษรของหัวป้าย (เก็บเป็นตัวเลข ไม่ให้ซ้ำกับป้ายจริงในไฟล์เกจ)
  for (let i = 0; i + 9 < u8.length; i++) {
    if (u8[i] !== 64) continue;
    let k = 0; while (k < 9 && u8[i + k] === P[k]) k++;
    if (k < 9) continue;
    let t = "", j = i + 9;
    while (j < u8.length && t.length < 110) { t += String.fromCharCode(u8[j]); if (t.length >= 2 && t.slice(-2) === String.fromCharCode(64, 64)) break; j++; }
    if (t.slice(-2) !== String.fromCharCode(64, 64) || t.indexOf("env=") < 0 || t.indexOf("chip=") < 0) continue;
    const g = key => { const m = t.match(new RegExp(key + "=([^;@]+)")); return m ? m[1] : ""; };
    r.tag = { env: g("env"), lcd: g("lcd"), chip: g("chip"), ver: g("ver") };
    return r;
  }
  r.err = "ไม่พบป้ายรุ่นในไฟล์ — เป็นเฟิร์มแวร์รุ่นเก่า (ก่อนมีระบบ OTA) หรือไม่ใช่ไฟล์ของโปรเจกต์นี้";
  return r;
}
function fwPicked(file) {
  if (!file) return;
  const rd = new FileReader();
  rd.onload = () => {
    const buf = rd.result, r = fwParse(new Uint8Array(buf));
    Object.assign(FW, { buf, name: file.name, size: file.size, tag: r.tag, err: r.err, force: false, res: null, up: 0 });
    fwRefresh();
  };
  rd.onerror = () => { FW.err = "อ่านไฟล์ไม่ได้"; FW.tag = null; fwRefresh(); };
  rd.readAsArrayBuffer(file);
}
function fwVerdict() {                                      // -> {k:"none|ok|diff|bad", txt}
  const st = S.st || {};
  if (!FW.buf) return { k: "none", txt: "" };
  if (FW.err || !FW.tag) return { k: "bad", txt: FW.err || "ไฟล์ใช้ไม่ได้" };
  if (!st.env) return { k: "bad", txt: "ยังไม่ทราบรุ่นของเกจ — ต่อ Wi-Fi เกจก่อน" };
  if (FW.tag.chip && st.brd && FW.tag.chip !== "ESP32") return { k: "bad", txt: "ชิปไม่ตรง" };
  if (FW.tag.env === st.env) return { k: "ok", txt: "ตรงกับเกจ: จอ " + st.lcd + " (" + st.env + ")" };
  return { k: "diff", txt: "ไฟล์นี้สำหรับจอ " + FW.tag.lcd + " (" + FW.tag.env + ") แต่เกจใช้จอ " + (st.lcd || "?") + " (" + st.env + ") — ถ้าอัปเดตแล้วจออาจเพี้ยน/ขาว" };
}
/* ส่งไฟล์เข้าเกจ : ตรวจว่าเข้าถึงเกจได้ก่อน -> ส่ง -> ถ้าสายหลุด/หมดเวลา (เกจยังใช้ของเดิม) ลองใหม่อัตโนมัติสูงสุด 3 ครั้ง
   Android : ผูกแอปกับ Wi-Fi ของเกจก่อน (ไม่งั้น Wi-Fi ที่ "ไม่มีอินเทอร์เน็ต" อาจถูกข้ามไปใช้เน็ตมือถือ แล้วส่งไม่ถึงเกจ) */
const FW_TRIES = 3;
function fwBind(on) {
  try { if (window.NuiNet) return on ? window.NuiNet.bindWifi() : window.NuiNet.unbind(); } catch (e) { }
  return "";
}
function fwFail(msg) { FW.busy = false; FW.res = { ok: 0, msg }; fwBind(false); fwRefresh(); }
function fwPing(ok, bad) {                                  // เกจตอบ /info ไหม (4 วินาที)
  const c = typeof AbortController === "function" ? new AbortController() : null, t = setTimeout(() => { if (c) c.abort(); }, 4000);
  fetch("http://" + host() + "/info", { cache: "no-store", signal: c ? c.signal : undefined })
    .then(r => r.json()).then(j => { clearTimeout(t); FW.info = j; ok(j); }).catch(() => { clearTimeout(t); bad(); });
}
function fwUpload() {
  if (FW.busy || !FW.buf) return;
  FW.busy = true; FW.up = 0; FW.res = null; FW.try = 0; fwBind(true); fwRefresh();
  const attempt = () => {
    FW.try++; FW.up = 0; fwRefresh();
    fwPing(info => {
      const slot = info && info.max ? Math.min(info.max, FW_SLOT) : FW_SLOT;
      if (FW.buf.byteLength > slot) return fwFail("ไฟล์ใหญ่เกินช่อง OTA ของเกจ (" + Math.round(FW.buf.byteLength / 1024) + " KB > " + Math.round(slot / 1024) + " KB) — ลดขนาดเฟิร์มแวร์แล้ว build ใหม่");
      send1();
    }, () => {
      if (FW.try < FW_TRIES) { setTimeout(attempt, 1500); return; }
      fwFail("แอปเข้าถึงเกจไม่ได้ (192.168.4.1) — เช็กว่า: 1) เปิด Wi-Fi เกจแล้ว 2) มือถือต่อ Wi-Fi " + (S.st && S.st.ssid || "NUI-GAUGE") + " อยู่ (ถ้ามีข้อความ “ไม่มีอินเทอร์เน็ต” ให้เลือกคงการเชื่อมต่อไว้) 3) ปิดเน็ตมือถือชั่วคราว");
    });
  };
  const send1 = () => {
    const x = new XMLHttpRequest(), fd = new FormData();
    let done = false;
    const retry = why => {                                  // สายหลุดกลางทาง : เกจทิ้งไฟล์ที่ค้างเอง ใช้เฟิร์มแวร์เดิมต่อ -> ส่งใหม่ได้เลย
      if (done) return; done = true;
      if (FW.try < FW_TRIES) { FW.note = "ส่งไม่สำเร็จ (" + why + ") — ลองใหม่ครั้งที่ " + (FW.try + 1) + "/" + FW_TRIES; fwRefresh(); setTimeout(attempt, 3000); }
      else fwFail("ส่งไฟล์ไม่สำเร็จ " + FW_TRIES + " ครั้ง (" + why + ") — เกจยังใช้เฟิร์มแวร์เดิม · ลองเข้า http://192.168.4.1 ด้วยเบราว์เซอร์ของมือถือเพื่ออัปเดตแทน");
    };
    x.open("POST", "http://" + host() + "/update?force=" + (FW.force ? 1 : 0));
    x.upload.onprogress = e => { if (!e.lengthComputable) return; const p = Math.round(e.loaded * 100 / e.total); if (p !== FW.up) { FW.up = p; fwRefresh(); } };
    x.onload = () => {
      if (done) return; done = true;
      let r; try { r = JSON.parse(x.responseText); } catch (e) { r = null; }
      if (!r) { if (x.status === 200 || x.status === 0) { FW.busy = false; FW.res = { ok: 0, msg: "เกจตอบกลับไม่ถูกต้อง — ดูจอเกจว่าอัปเดตเสร็จหรือไม่" }; } else { FW.busy = false; FW.res = { ok: 0, msg: "เกจตอบ HTTP " + x.status }; } fwBind(false); fwRefresh(); return; }
      FW.busy = false; FW.res = r; FW.note = ""; fwBind(false);
      if (r.ok) { FW.buf = null; toast("อัปเดตสำเร็จ — เกจกำลังรีสตาร์ต", 4000); }
      fwRefresh();
    };
    x.onerror = () => retry("สายหลุด");
    x.ontimeout = () => retry("หมดเวลา");
    x.onabort = () => retry("ถูกยกเลิก");
    x.timeout = 240000;
    fd.append("fw", new Blob([FW.buf], { type: "application/octet-stream" }), FW.name);
    x.send(fd);
  };
  attempt();
}
function fwHtml() {
  const st = S.st || {}, I = FW.info, v = fwVerdict();
  let h = '<div class="box">' + okv("รุ่นบอร์ด", st.brd || "--") + okv("ไดร์เวอร์จอที่เกจใช้อยู่", st.lcd ? '<span class="hl">' + st.lcd + "</span>" : "--") +
    okv("ชื่อรุ่นไฟล์ (env)", st.env ? '<span class="hl">' + st.env + "</span>" : "--") + okv("เวอร์ชันเฟิร์มแวร์", st.fw || "--");
  if (I) h += okv("ชิป", I.chip + " · " + I.cores + " คอร์ · " + I.mhz + " MHz · แฟลช " + Math.round(I.flashKB / 1024) + " MB") + okv("ช่องที่รันอยู่", I.slot + " (" + I.appKB + " / " + I.slotKB + " KB)") + okv("Build", I.build) + okv("MAC", I.mac);
  h += "</div>";
  h += '<div class="note warn">ใช้ไฟล์ <b>firmware.bin</b> จาก artifact <b>firmware-' + (st.env || "?") + '</b> เท่านั้น (ห้ามใช้ merged.bin) · ดับเครื่องยนต์ก่อนอัปเดต · ระหว่างอัปเดตห้ามปิดเกจ/ปิดแอป</div>';
  if (cfg.sim) return h + '<div class="note bad">โหมดจำลองอยู่ — อัปเดตจริงไม่ได้ (ปิดโหมดจำลองและต่อ Wi-Fi เกจก่อน)</div>';
  if (transport() === "ble") {                               // บลูทูธ: ไฟล์ใหญ่ส่งผ่าน Wi-Fi ของเกจ -> ใช้หน้าเว็บอัปเดตของเกจ (เสถียรกว่าส่งจากในแอป)
    h += oh("1) เปิด Wi-Fi ของเกจ", st.wf ? "เปิดอยู่" : "ปิดอยู่", st.wf ? obtn("wifioff", "ปิด Wi-Fi") : obtn("wifion", "เปิด Wi-Fi")) +
      '<div class="note">2) ในมือถือ เชื่อมต่อ Wi-Fi <b>NUI-GAUGE</b> (รหัส 12345678) — ถ้าถามว่าไม่มีอินเทอร์เน็ต ให้เลือกคงการเชื่อมต่อไว้ (ปิดเน็ตมือถือชั่วคราวช่วยให้เสถียรขึ้น)<br>' +
      '3) เปิดเบราว์เซอร์ไปที่ <b>http://192.168.4.1</b> → เลือกไฟล์ <b>firmware.bin</b> (หน้านั้นตรวจรุ่นจอให้) → อัปเดตเกจ<br>' +
      '4) เกจรีสตาร์ตเอง แล้วแอปจะต่อบลูทูธใหม่ ; อย่าลืมกด “ปิด Wi-Fi” เมื่อเสร็จ</div>';
    return h;
  }
  if (S.link !== "on") h += '<div class="note bad">ยังไม่ได้เชื่อมต่อเกจ</div>';
  h += oh("ไฟล์เฟิร์มแวร์ (.bin)", FW.buf ? FW.name + " · " + Math.round(FW.size / 1024) + " KB" : "ยังไม่ได้เลือกไฟล์", FW.busy ? "" : obtn("fwpick", FW.buf ? "เปลี่ยนไฟล์" : "เลือกไฟล์"));
  if (FW.buf) {
    if (FW.tag) h += okv("รุ่นในไฟล์", '<span class="hl">' + FW.tag.lcd + "</span> (" + FW.tag.env + ") v" + FW.tag.ver);
    h += '<div class="note ' + (v.k === "ok" ? "good" : "bad") + '">' + (v.k === "ok" ? "✓ " : v.k === "diff" ? "⚠ " : "✗ ") + v.txt + "</div>";
    if (v.k === "diff") h += oh("ยืนยันว่าตั้งใจเปลี่ยนไดร์เวอร์จอ", "ต้องกดยืนยันก่อนจึงจะอัปโหลดได้", obtn("fwforce", FW.force ? "✓ ยืนยันแล้ว" : "ยืนยัน", FW.force ? "grn" : "ghost"));
    const can = !FW.busy && S.link === "on" && (v.k === "ok" || (v.k === "diff" && FW.force));
    h += '<div style="padding:8px">' + obtn("fwgo", FW.busy ? "กำลังอัปโหลด…" : "อัปเดตเกจ", can ? "grn" : "dis") + "</div>";
  }
  if (FW.busy) h += '<div class="pbar"><i style="width:' + FW.up + '%"></i></div><div class="note">ส่งไฟล์ ' + FW.up + "% (ครั้งที่ " + Math.max(FW.try, 1) + "/" + FW_TRIES + ") — จอเกจจะแสดงแถบความคืบหน้า · อย่าปิดแอป/ปิดเกจ" + (FW.note ? "<br>" + FW.note : "") + "</div>";
  if (FW.res) h += '<div class="note ' + (FW.res.ok ? "good" : "bad") + '">' + (FW.res.ok ? "✓ " : "✗ ") + FW.res.msg + "</div>";
  return h;
}

/* ============================================================
   ตั้งค่า
   ============================================================ */
const SETT = { ui: "ตั้งค่าการแสดงผล (UI)", log: "ตั้งค่าการเก็บข้อมูล / Log", veh: "เลือกโมเดลรถ / โปรโตคอล", conn: "การเชื่อมต่อ ECU / เกจ", alert: "แจ้งเตือน (เตือนความร้อน/น้ำมันหนา)", fw: "เฟิร์มแวร์เกจ / อัปเดต OTA", logo: "โลโก้หน้าบูตของเกจ", rom: "รอม ECU (ดูด/อัด) + ช่องไฟล์ 4 ช่อง", about: "เกี่ยวกับแอป" };
let setSub = null;
const oh = (t, sub, right) => '<div class="opt"><div class="t">' + t + (sub ? "<small>" + sub + "</small>" : "") + '</div><div class="r">' + (right || "") + "</div></div>";
const osw = (id, on) => '<div class="sw' + (on ? " on" : "") + '" data-sw="' + id + '"></div>';
const oseg = (id, arr, cur) => '<div class="seg">' + arr.map(a => '<button data-seg="' + id + '" data-v="' + a[0] + '" class="' + (String(a[0]) === String(cur) ? "on" : "") + '">' + a[1] + "</button>").join("") + "</div>";
const ostep = (id, val, unit) => '<button class="stepbtn" data-st="' + id + '" data-d="-1">−</button><span class="val num">' + val + (unit || "") + '</span><button class="stepbtn" data-st="' + id + '" data-d="1">+</button>';
const obtn = (act, label, cls) => '<button class="btn sm ' + (cls || "") + '" data-act="' + act + '">' + label + "</button>";
const okv = (k, v) => '<div class="kv"><span>' + k + "</span><b>" + v + "</b></div>";
function fmtUp(s) { return pad2(Math.floor(s / 3600)) + ":" + pad2(Math.floor(s / 60 % 60)) + ":" + pad2(Math.floor(s % 60)); }
const GPSTXT = { off: "ปิด", ok: "ได้สัญญาณ", wait: "รอสัญญาณ…", denied: "ไม่ได้รับอนุญาต", nosupport: "ใช้ไม่ได้ในหน้าเว็บนี้ (ต้องใช้แอป)", sim: "จำลอง" };
function renderSetSub() {
  const st = S.st || {}, box = $("#setOpts"); let h = "";
  switch (setSub) {
    case "ui":
      h = oh("ความสว่างหน้าจอเกจ", "ปรับที่ตัวเกจ (บันทึกในเกจ)", '<input type="range" min="10" max="255" value="' + (st.bri || 200) + '" data-rng="bri">') +
        oh("ภาษาหน้าจอเกจ", "", oseg("lang", [[0, "English"], [1, "ไทย"]], st.lang || 0)) +
        oh("ค้างหน้าจอแอปไว้", "ไม่ให้จอมือถือดับขณะใช้งาน", osw("wake", cfg.wake)) +
        oh("เริ่มโซนสีแดงของวงรอบ", "สีของวงรอบบนหน้า Home", ostep("redStart", cfg.redStart)) +
        oh("รอบสูงสุดของวงรอบ", "", oseg("rpmMax", [[10000, "10,000"], [11000, "11,000"], [12000, "12,000"], [14000, "14,000"]], cfg.rpmMax)) +
        oh("แสดงเต็มจอ", "", obtn("fs", "เต็มจอ"));
      break;
    case "log":
      h = oh("อัตราเก็บข้อมูลขณะ REC", "ครั้งต่อวินาที", oseg("logHz", [[1, "1 Hz"], [2, "2 Hz"], [5, "5 Hz"]], cfg.logHz)) +
        oh("เวลาสูงสุดต่อรอบ", "หยุดบันทึกอัตโนมัติเมื่อครบ", oseg("logMax", [[5, "5 นาที"], [10, "10"], [20, "20"], [30, "30"]], cfg.logMax)) +
        oh("เริ่ม/หยุด REC อัตโนมัติ", "เริ่มเมื่อเครื่องติด หยุดเมื่อดับเกิน 10 วินาที", osw("autoRec", cfg.autoRec)) +
        oh("บันทึกตารางแมพ AF ที่เกจ", "เกจบันทึก AF/INJ/IGT ตามรอบ×TPS ตลอดเวลา", osw("rec", st.rec)) +
        oh("เซฟ / ล้างตารางแมพที่เกจ", "จำนวนช่องที่มีข้อมูล " + (st.cells || 0), obtn("msave", "เซฟแมพ") + obtn("mclr", "ล้างแมพ", "red")) +
        oh("การไล่รถที่เก็บในแอป", sessions().length + " รายการ", obtn("csvlast", "ส่งออก CSV", "ghost") + obtn("clrsess", "ล้างทั้งหมด", "red"));
      break;
    case "veh":
      h = oh("รุ่นรถ (วิธีอ่านอุณหภูมิเครื่อง ECT)", "เลือกให้ตรงกับรถ มีผลกับค่าอุณหภูมิ", oseg("veh", [[7, "ตรวจจับเอง"], [3, "เวฟ"], [4, "PCX"], [5, "Giorno+"], [6, "Lead"], [1, "ออโต้ (Giorno)"], [2, "ออโต้ (CTS)"], [0, "เกียร์"]], st.veh != null ? st.veh : 7)) +
        oh("โปรโตคอล", "Honda PGM-FI K-Line 10400 baud 8N1", '<b style="color:#ffd400;font-size:22px">K-Line</b>') +
        oh("โหมดทดลองของเกจ (DEMO)", "ให้เกจจำลองค่า ใช้ทดสอบโดยไม่ต่อรถ", osw("demo", st.demo)) +
        oh("เปิดอ่าน ECU", "ปิดเพื่อหยุดสื่อสาร K-Line", osw("ecuOn", st.ecuOn));
      break;
    case "conn": {
      const L = S.live, es = S.link !== "on" ? "—" : !L ? "—" : ["ปิด", "กำลังเชื่อมต่อ", "เชื่อมต่อแล้ว", "โหมดทดลอง"][L.s];
      h = (LAST_STOP ? oh("⚠ ครั้งก่อนแอปหยุดทำงานตอนขั้น", String(LAST_STOP).replace(/[<>&]/g, ""), "") : "") + oh("ช่องทางเชื่อมต่อเกจ", transport() === "ble" ? "บลูทูธ (แนะนำ) — เสถียรกว่า และใช้เน็ต/แผนที่ในมือถือได้ตามปกติ" : "Wi-Fi ของเกจ (ต้องเปิด Wi-Fi เกจก่อน)", oseg("tr", [["ble", "บลูทูธ"], ["wifi", "Wi-Fi"]], transport())) +
        (transport() === "ble" ? oh("แอปที่เปิดอยู่เป็นแบบ", NATIVE ? "แอปมือถือ (ใช้บลูทูธได้)" : WEBBLE ? "เว็บ (Web Bluetooth) — ใช้บลูทูธได้ แต่ต้องเปิดหน้านี้ค้างไว้ตลอด" : "⚠ เบราว์เซอร์/เว็บ — ใช้บลูทูธไม่ได้ ต้องติดตั้งไฟล์ APK ของแอป (nui-gauge-apk) แล้วเปิดแอป “NUI Gauge”", '<b style="color:' + (NATIVE ? "#2cf53a" : "#ff3b3b") + ';font-size:22px">' + (NATIVE ? "APP" : "WEB") + "</b>") : "") +
        (transport() === "ble" ? oh("เกจที่จำไว้", cfg.bleId ? "จำเกจไว้แล้ว — เชื่อมต่ออัตโนมัติ" : "ยังไม่ได้เลือก (กด “เลือกเกจ” แล้วเลือก NUI-GAUGE)", obtn("blepick", cfg.bleId ? "เลือกเกจใหม่" : "เลือกเกจ")) : "") +
        (transport() === "ble" && NATIVE ? oh("โปรไฟล์บลูทูธ (จับคู่กับมือถือ)",
          (st.hid == null ? "ต่อเกจก่อน" : st.hid ? "เกจเปิดโปรไฟล์ HID อยู่ — มือถือเห็น NUI-GAUGE ในตั้งค่า > บลูทูธ" : "เกจปิดโปรไฟล์ HID (BLE ล้วน) — แอปต่อได้ แต่ไม่ขึ้นในตั้งค่าบลูทูธมือถือ") +
          (st.hid != null && !!st.hidn !== !!st.hid ? " | ⚠ รอรีสตาร์ตเกจเพื่อใช้ค่าใหม่" : "") +
          " | จับคู่ในมือถือ: " + (BLE.bonded == null ? "--" : BLE.bonded ? "จับคู่แล้ว" : "ยังไม่ได้จับคู่") + " | เกจจำไว้ " + (st.bnd != null ? st.bnd : "--") + " เครื่อง" + (st.enc ? " | ลิงก์เข้ารหัสแล้ว" : ""),
          (st.hid ? obtn("bondgo", BLE.bonding ? "กำลังจับคู่…" : BLE.bonded ? "จับคู่แล้ว" : "จับคู่เลย") : "") + obtn("hidtog", st.hidn ? "ปิดโปรไฟล์" : "เปิดโปรไฟล์", "ghost")) +
          oh("ลืมการจับคู่ / รีสตาร์ตเกจ", "ใช้เมื่อมือถือค้างที่ “กำลังจับคู่” หรือจับคู่แล้วต่อไม่ติด (แล้วลืม NUI-GAUGE ในตั้งค่าบลูทูธมือถือด้วย) | ฉุกเฉิน: กดปุ่ม BOOT ที่บอร์ดค้าง 3 วินาทีใน 20 วินาทีแรกหลังเปิดเกจ",
            obtn("bondclr", "ลืมการจับคู่", "red") + obtn("gaugerb", "รีสตาร์ตเกจ", "ghost")) : "") +
        oh("สถานะเกจ", S.link === "on" ? "ต่อผ่าน" + (transport() === "ble" ? "บลูทูธ" : " Wi-Fi " + (st.ssid || "NUI-GAUGE")) + " แล้ว" : "ยังไม่ได้เชื่อมต่อ", '<b style="color:' + (S.link === "on" ? "#2cf53a" : "#ff3b3b") + ';font-size:24px">' + (cfg.sim ? "จำลอง" : S.link === "on" ? "ONLINE" : "OFFLINE") + "</b>") +
        (transport() === "ble" && S.link !== "on" && !cfg.sim ? oh("ข้อความล่าสุดจากบลูทูธ", String(BLE.err || "กำลังรอ/ยังไม่มีข้อผิดพลาด").replace(/[<>&]/g, "")) +
          oh("ขั้นตอนล่าสุด", BLE.log.length ? BLE.log.join("  ›  ").replace(/[<>&]/g, "") : "ยังไม่เริ่มต่อ — กด “เลือกเกจ”") : "") +
        oh("สถานะ ECU", "จำนวนมือถือที่ต่อเกจ: " + (st.cl != null ? st.cl : "--"), '<b style="color:#ffd400;font-size:24px">' + es + "</b>") +
        (transport() === "ble" ? "" : oh("ที่อยู่เกจ (IP)", "ค่าเริ่มต้น 192.168.4.1 — Wi-Fi: NUI-GAUGE", '<input type="text" id="ipIn" inputmode="decimal" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="192.168.4.1" value="' + (cfg.ip || "") + '">' + obtn("reconn", "เชื่อมต่อใหม่"))) +
        oh("ต่อ ECU ใหม่", "เริ่มเซสชัน K-Line อีกครั้ง", obtn("ecure", "ต่อ ECU ใหม่")) +
        oh("Wi-Fi ของเกจ", st.wf ? "เปิดอยู่ (ชื่อ " + (st.ssid || "NUI-GAUGE") + ") — ปิดเมื่อใช้งานเสร็จ" : "ปิดอยู่ (เปิดเฉพาะตอนอัปเดตเฟิร์มแวร์ OTA)", st.wf ? obtn("wifioff", "ปิด Wi-Fi") : obtn("wifion", "เปิด Wi-Fi")) +
        oh("ใช้ GPS มือถือวัดความเร็ว", "สถานะ: " + (GPSTXT[S.gps.state] || "--"), osw("gps", cfg.gps)) +
        oh("แหล่งความเร็วบนหน้าจอเกจ", "แอปใช้ GPS มือถือเสมอ", oseg("spd", [[0, "อัตโนมัติ"], [1, "ECU"], [2, "มือถือ"]], st.spd || 0)) +
        oh("โหมดจำลองในแอป", "ดูหน้าตาแอปโดยไม่ต้องต่อเกจ", osw("sim", cfg.sim));
    } break;
    case "alert":
      h = oh("เตือนเครื่องร้อน", "เกจเตือนที่จอด้วย", osw("tOn", st.tOn)) + oh("อุณหภูมิที่เตือน", "", ostep("tC", st.tC != null ? st.tC : 110, "°C")) +
        oh("เตือนเปลี่ยนเกียร์", "", osw("sOn", st.sOn)) + oh("รอบที่เตือน", "", ostep("sR", st.sR != null ? st.sR : 9000)) +
        oh("เตือนผสมบาง (AF สูง)", "ตอนคันเร่ง ≥60% ในแอป", osw("afLeanOn", cfg.afLeanOn)) + oh("AF บางกว่า", "", ostep("afLean", cfg.afLean.toFixed(1))) +
        oh("เตือนน้ำมันหนา (AF ต่ำ)", "", osw("afRichOn", cfg.afRichOn)) + oh("AF หนากว่า", "", ostep("afRich", cfg.afRich.toFixed(1))) +
        oh("เตือนแบตเตอรี่ต่ำ", "", osw("battOn", cfg.battOn)) + oh("แรงดันต่ำกว่า", "", ostep("battLow", cfg.battLow.toFixed(1), " V")) +
        oh("สั่นเมื่อเตือน", "", osw("vib", cfg.vib)) + oh("เสียงบี๊บเมื่อเตือน", "", osw("beep", cfg.beep)) + oh("ทดสอบการแจ้งเตือน", "", obtn("testal", "ทดสอบ"));
      break;
    case "fw": h = fwHtml(); break;
    case "logo": h = logoHtml(); break;
    case "rom": h = romHtml(); break;
    case "about":
      h = '<div class="about"><svg class="logo" style="height:64px" viewBox="0 0 270 52">' + $(".logo").innerHTML + '</svg><div style="font-size:24px;font-weight:700">Nui Smart Gauge</div><div class="note">เวอร์ชันแอป 2.0.0 — เกจส่งเฉพาะค่า หน้าจอวาดบนมือถือ</div></div>' +
        '<div class="box">' + okv("รุ่นบอร์ด / จอ", (st.brd || "--") + " / " + (st.lcd || "--")) + okv("เฟิร์มแวร์เกจ", st.fw ? "v" + st.fw + " (" + (st.env || "") + ")" : "--") + okv("รหัส ECU", st.id || "--") + okv("จำนวนแฟลช ECU", st.fl >= 0 && st.fl != null ? st.fl : "--") + okv("อัตราอ่าน ECU", st.rate != null ? fx(st.rate, 1) + " Hz" : "--") + okv("ข้อผิดพลาดการอ่าน", st.err != null ? st.err : "--") +
        okv("หน่วยความจำว่างของเกจ", st.heap ? Math.round(st.heap / 1024) + " KB" : "--") + okv("เกจเปิดมานาน", st.up != null ? fmtUp(st.up) : "--") + okv("Wi-Fi เกจ", st.ssid || "--") + okv("ตัวอย่างแมพที่เกจ", st.pts != null ? st.pts : "--") + "</div>" +
        '<div class="note">ค่า MAP / IAT / ความเร็วจาก ECU แสดงเมื่อเกจส่งมา; ความเร็วบนแอปใช้ GPS มือถือ</div>';
      break;
  }
  if (box._h !== h) { box.innerHTML = h; box._h = h; injectIcons(box); }
}
function openSet(k) {
  setSub = k; $("#setList").style.display = k ? "none" : "flex"; $("#setOpts").style.display = k ? "flex" : "none";
  if (k === "fw") fwLoadInfo();
  if (k === "rom") romRefresh();
  $("#setOpts")._h = null; if (k) renderSetSub(); updateTitle(); S.dirty = true;
}
const STEPS = { redStart: [500, 3000, null], tC: [1, 60, 150], sR: [100, 3000, 12000], afLean: [.5, 13, 20], afRich: [.5, 8, 13], battLow: [.2, 9, 13] };
function initSettings() {
  $$("[data-set]").forEach(b => b.onclick = () => openSet(b.dataset.set));
  const box = $("#setOpts");
  box.addEventListener("click", async e => {
    const t = e.target.closest("[data-sw],[data-seg],[data-st],[data-act]"); if (!t) return;
    if (t.dataset.sw === "lgdith") { LG.dither = !LG.dither; lgBuild(); }
    else if (t.dataset.seg === "lgfit") { LG.fit = t.dataset.v; lgBuild(); }
    else if (t.dataset.sw) {
      const k = t.dataset.sw, G = ["rec", "tOn", "sOn", "demo", "ecuOn"];
      if (G.includes(k)) { const nv = S.st[k] ? 0 : 1; S.st[k] = nv; send("P " + (k === "ecuOn" ? "ecu" : k) + " " + nv); }
      else { cfg[k] = !cfg[k]; saveCfg(); if (k === "wake") wakeKick(); if (k === "gps") { cfg.gps ? gpsKick() : gpsStop(); } if (k === "sim") { connect(); } }
    } else if (t.dataset.seg) {
      const k = t.dataset.seg, v = +t.dataset.v;
      if (k === "tr") { cfg.tr = t.dataset.v; saveCfg(); connect(); toast(cfg.tr === "ble" ? "ใช้บลูทูธ" : "ใช้ Wi-Fi"); }
      else if (["lang", "veh", "spd"].includes(k)) gset(k, v); else { cfg[k] = v; saveCfg(); if (k === "rpmMax") { buildDial(); } }
    } else if (t.dataset.st) {
      const k = t.dataset.st, d = +t.dataset.d, sp = STEPS[k], isG = ["tC", "sR"].includes(k), cur = isG ? (S.st[k] || 0) : cfg[k], mx = sp[2] == null ? cfg.rpmMax : sp[2];
      const nv = clamp(+(cur + d * sp[0]).toFixed(2), sp[1], mx);
      if (isG) gset(k, nv); else { cfg[k] = nv; saveCfg(); if (k === "redStart") buildDial(); }
    } else if (t.dataset.act) {
      const a = t.dataset.act;
      if (a === "fs") { const d = document.documentElement; try { (d.requestFullscreen || d.webkitRequestFullscreen).call(d); } catch (x) {} }
      else if (a === "blepick") { HOLD = false; cfg.bleId = ""; saveCfg(); connect(); }
      else if (a === "bondgo") { bleBondNow(); }
      else if (a === "hidtog") { const on = S.st.hidn ? 0 : 1; if (send("H " + on)) toast(on ? "สั่งเปิดโปรไฟล์ HID แล้ว — กด “รีสตาร์ตเกจ” เพื่อใช้ค่าใหม่" : "สั่งปิดโปรไฟล์ HID แล้ว — กด “รีสตาร์ตเกจ” เพื่อใช้ค่าใหม่", 5000); else toast("ยังไม่ได้เชื่อมต่อเกจ"); }
      else if (a === "bondclr") { if (await confirmBox("ลบรายการจับคู่ทั้งหมดที่เกจ?\nจากนั้นให้ไปตั้งค่า > บลูทูธ ของมือถือ แล้วกด “ลืมอุปกรณ์” NUI-GAUGE ด้วย จึงจับคู่ใหม่", "ลืมการจับคู่")) { if (send("H c")) { BLE.bonded = false; toast("ลืมการจับคู่ที่เกจแล้ว — อย่าลืมลบ NUI-GAUGE ในตั้งค่าบลูทูธมือถือ", 6000); } else toast("ยังไม่ได้เชื่อมต่อเกจ"); } }
      else if (a === "gaugerb") { if (await confirmBox("รีสตาร์ตเกจ? (ใช้ ~5 วินาที แอปจะต่อกลับเอง)", "รีสตาร์ต")) { if (send("H r")) toast("กำลังรีสตาร์ตเกจ…", 4000); else toast("ยังไม่ได้เชื่อมต่อเกจ"); } }
      else if (a === "wifion") { if (send("W 1")) toast("สั่งเปิด Wi-Fi เกจแล้ว — รอ 5 วินาที"); else toast("ยังไม่ได้เชื่อมต่อเกจ"); }
      else if (a === "wifioff") { if (send("W 0")) toast("สั่งปิด Wi-Fi เกจแล้ว"); else toast("ยังไม่ได้เชื่อมต่อเกจ"); }
      else if (a.slice(0, 4) === "rom_") { romAct(a); }
      else if (a === "logopick") { $("#lgFile").value = ""; $("#lgFile").click(); }
      else if (a === "logodl") { lgDownload(); }
      else if (a === "logocopy") { lgCopy(); }
      else if (a === "logodel") { lgDelete(); }
      else if (a === "fwpick") { $("#fwFile").value = ""; $("#fwFile").click(); }
      else if (a === "fwforce") { FW.force = !FW.force; }
      else if (a === "fwgo") { const v = fwVerdict(); if (!FW.busy && S.link === "on" && (v.k === "ok" || (v.k === "diff" && FW.force)) && await confirmBox("อัปเดตเฟิร์มแวร์เกจเป็น " + FW.tag.lcd + " (" + FW.tag.env + ") v" + FW.tag.ver + " ?\nห้ามปิดเกจหรือถอดสายระหว่างอัปเดต", "เริ่มอัปเดต")) fwUpload(); }
      else if (a === "msave") { send("P ms 1"); toast("สั่งเกจเซฟแมพแล้ว"); }
      else if (a === "mclr") { if (await confirmBox("ล้างตารางแมพที่เกจบันทึกไว้ทั้งหมด?", "ล้างแมพ")) { gset("mc", 1); toast("ล้างแมพแล้ว"); } }
      else if (a === "csvlast") { const v = driveView(); if (v.rows.length) exportCsv(v.rows); else toast("ยังไม่มีข้อมูลไล่รถ"); }
      else if (a === "clrsess") { if (await confirmBox("ลบการไล่รถที่เก็บไว้ทั้งหมด?", "ลบทั้งหมด")) { LS.del("nui.sess"); DV.viewId = null; toast("ลบแล้ว"); } }
      else if (a === "reconn") { cfg.ip = ($("#ipIn").value || "").trim(); saveCfg(); connect(); toast("กำลังเชื่อมต่อใหม่…"); }
      else if (a === "ecure") { if (S.link === "on") { send("C n"); toast("สั่งต่อ ECU ใหม่"); } else toast("ยังไม่ได้เชื่อมต่อเกจ"); }
      else if (a === "testal") { const o = { s: 3, rpm: 9500, tps: 70, eot: 118, bat: 13, lt: 1, st: 1, md: 1, ta: 1, sa: 1, bn: 0, af: 13, o2: .5, spk: 20, inj: 3, duty: 10, tv: 3 }; alertCheck(o, nowMs()); setTimeout(() => { $("#alertbar").innerHTML = ""; $("#alertbar").style.display = "none"; AL.act = {}; }, 2500); }
    }
    $("#setOpts")._h = null; renderSetSub(); S.dirty = true;
  });
  romInit();
  $("#lgFile").addEventListener("change", e => lgPicked(e.target.files && e.target.files[0]));
  $("#fwFile").addEventListener("change", e => fwPicked(e.target.files && e.target.files[0]));
  box.addEventListener("change", e => { const r = e.target.dataset.rng; if (r) gset(r, +e.target.value); });
  window.onStatus = () => { if (S.page === "settings" && setSub && !(document.activeElement && document.activeElement.tagName === "INPUT")) renderSetSub(); S.dirty = true; };
}

/* ============================================================
   การนำทาง + วาดหน้าจอ
   ============================================================ */
const TITLES = { home: "", afmap: "ตารางเก็บค่า AF รายละเอียด", dtc: "DTC และสถานะเซ็นเซอร์", sensors: "Sensors และข้อมูลเครื่อง", drive: "ไล่รถตามมอก & วิเคราะห์อาการ", speed: "วัดความเร็ว GPS (ระยะ 100–1000 เมตร)", flash: "แฟลช ECU", tune: "แก้ไขรอม (Tune)", settings: "ตั้งค่าต่างๆ" };
function updateTitle() { $("#ttl").textContent = S.page === "settings" && setSub ? SETT[setSub] : TITLES[S.page]; }
function go(p) {
  if (p === S.page && p === "settings" && setSub) { openSet(null); return; }
  S.page = p; document.body.dataset.page = p; document.body.classList.toggle("tnFull", p === "tune" && !!TUNE.full);
  $$(".view").forEach(v => v.classList.toggle("on", v.id === "v-" + p));
  $$("#nav .nb").forEach(b => b.classList.toggle("on", b.dataset.go === p || (p === "tune" && b.dataset.go === "flash")));
  if (p === "settings") openSet(null);
  updateTitle();
  if (p === "afmap") { buildAfTableIfNeeded(); setAfTab(AFS.tab); send("Q m"); }
  if (p === "dtc") send("Q d");
  if (p === "tune") tuneShow();
  if (p === "flash") { const f = $("#flashBody"); if (f) f._h = null; romRefresh(); }
  S.dirty = true; setTimeout(() => { S.dirty = true; }, 60);
}
function render() {
  const now = new Date(); put("clock", pad2(now.getHours()) + ":" + pad2(now.getMinutes()));
  switch (S.page) {
    case "home": renderHome(); break;
    case "afmap": renderAf(); break;
    case "dtc": renderDtc(); break;
    case "sensors": renderSensors(); break;
    case "drive": renderDrive(); break;
    case "speed": renderSpeed(); break;
    case "flash": renderFlash(); break;
  }
  if (S.page !== "dtc") renderDtcList();
  if (S.page !== "home") renderHomeStatusOnly();
}
function renderHomeStatusOnly() { /* ป้ายตัวเลข DTC ถูกอัปเดตใน renderDtcList */ }
let lastR = 0;
function loop(t) { requestAnimationFrame(loop); if (t - lastR < 45) return; if (!S.dirty && t - lastR < 400) return; lastR = t; S.dirty = false; try { render(); } catch (e) { console.error(e); } }

/* ---------- เริ่มระบบ ---------- */
injectIcons(document);
layout();
buildDial(); initAf(); initDtc(); initDrive(); initSettings(); initSpeed(); flashInit(); tuneInit();
$$("[data-go]").forEach(b => b.onclick = () => go(b.dataset.go));
$("#btnBack").onclick = () => { if (S.page === "settings" && setSub) openSet(null); else if (S.page === "tune") { if (TUNE.form) { TUNE.form = null; tuneEd(); } else if (TUNE.axPick) { TUNE.axPick = null; tuneEd(); } else if (TUNE.cur) { TUNE.cur = null; TUNE.sel.clear(); tuneAll(); } else go("flash"); } else go("home"); };
window.onRelayout = () => { S.dirty = true; setTimeout(() => { S.dirty = true; }, 80); };
go(QS.get("page") || "home");
if (QS.get("sub")) openSet(QS.get("sub"));
if (QS.get("tab") && S.page === "afmap") setAfTab(QS.get("tab"));
if (QS.get("dv")) setDvTab(QS.get("dv"));
if (QS.get("dt")) setDtTab(QS.get("dt"));
connect(); wakeKick(); gpsKick();
requestAnimationFrame(loop);
window.NUI = { S, cfg, go, onMsg, simLive };
