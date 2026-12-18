/* ============================================================
   หน้าจอ : เครื่องมือกราฟ, Home, AF Map, DTC, Sensors
   ============================================================ */
const cache = {};
function put(id, txt, color) {                         // อัปเดตข้อความเฉพาะเมื่อเปลี่ยน
  const e = cache[id] || (cache[id] = { el: document.getElementById(id), t: null, c: null });
  if (!e.el) return;
  if (e.t !== txt) { e.el.textContent = txt; e.t = txt; }
  if (color !== undefined && e.c !== color) { e.el.style.color = color; e.c = color; }
}

/* ---------- กราฟเส้นบน canvas ---------- */
function prepCanvas(cv) {
  const w = cv.clientWidth, h = cv.clientHeight;
  if (!w || !h) return null;
  const k = Math.max(1, (window.devicePixelRatio || 1) * APPSCALE), bw = Math.round(w * k), bh = Math.round(h * k);
  if (cv.width !== bw || cv.height !== bh) { cv.width = bw; cv.height = bh; }
  const c = cv.getContext("2d"); c.setTransform(k, 0, 0, k, 0, 0); c.clearRect(0, 0, w, h);
  return { c, w, h };
}
/* o: {xmin,xmax,xticks:[{v,l}],axes:[{min,max,ticks:[{v,l}],color}],series:[{pts,color,ax,w}],marker:{x,color},pad:{l,r,t,b}} */
function drawChart(cv, o) {
  const P = prepCanvas(cv); if (!P) return;
  const { c, w, h } = P, ax = o.axes || [];
  const pl = (o.pad && o.pad.l) || (ax[0] ? 66 : 20), pr = (o.pad && o.pad.r) || (ax[1] ? 66 : 20), pt = (o.pad && o.pad.t) || 44, pb = 44;
  const X = v => pl + (v - o.xmin) / (o.xmax - o.xmin) * (w - pl - pr);
  const Y = (v, a) => { const A = ax[a || 0]; return h - pb - (v - A.min) / (A.max - A.min) * (h - pt - pb); };
  c.strokeStyle = "#ffffff1c"; c.lineWidth = 1; c.fillStyle = "#cfd8ea"; c.font = "600 20px system-ui,sans-serif";
  (o.xticks || []).forEach(t => { const x = X(t.v); c.beginPath(); c.moveTo(x, pt); c.lineTo(x, h - pb); c.stroke(); c.textAlign = "center"; c.fillText(t.l, x, h - 14); });
  ax.forEach((A, i) => (A.ticks || []).forEach(t => {
    const y = Y(t.v, i); if (i === 0) { c.beginPath(); c.moveTo(pl, y); c.lineTo(w - pr, y); c.stroke(); }
    c.fillStyle = A.color || "#fff"; c.font = "700 21px system-ui,sans-serif"; c.textAlign = i === 0 ? "right" : "left"; c.fillText(t.l, i === 0 ? pl - 8 : w - pr + 8, y + 7);
  }));
  c.strokeStyle = "#e6ecf8"; c.lineWidth = 1.6; c.strokeRect(pl, pt, w - pl - pr, h - pt - pb);
  c.save(); c.beginPath(); c.rect(pl, pt, w - pl - pr, h - pt - pb); c.clip();
  (o.series || []).forEach(s => {
    if (!s.pts || s.pts.length < 2) return;
    c.strokeStyle = s.color; c.lineWidth = s.w || 3.2; c.lineJoin = "round"; c.globalAlpha = s.alpha || 1; c.beginPath();
    let st = false; s.pts.forEach(p => { if (p[1] == null) { st = false; return; } const x = X(p[0]), y = Y(p[1], s.ax); if (!st) { c.moveTo(x, y); st = true; } else c.lineTo(x, y); });
    c.stroke(); c.globalAlpha = 1;
    if (s.dots) s.pts.forEach(p => { if (p[1] == null) return; c.fillStyle = s.color; c.beginPath(); c.arc(X(p[0]), Y(p[1], s.ax), 4.5, 0, 7); c.fill(); });
  });
  if (o.marker) { const x = X(o.marker.x); c.strokeStyle = o.marker.color || "#fff"; c.setLineDash([6, 6]); c.lineWidth = 2; c.beginPath(); c.moveTo(x, pt); c.lineTo(x, h - pb); c.stroke(); c.setLineDash([]); }
  c.restore();
  if (o.legend) {
    c.font = "700 22px system-ui,sans-serif"; let tw = o.legend.reduce((a, l) => a + c.measureText(l[0]).width + 62, 0), x = (w - tw) / 2;
    c.fillStyle = "#070b12"; c.strokeStyle = "#e6ecf8"; c.lineWidth = 1.4; c.beginPath(); c.roundRect ? c.roundRect(x - 14, 4, tw + 18, 34, 8) : c.rect(x - 14, 4, tw + 18, 34); c.fill(); c.stroke();
    o.legend.forEach(l => { c.fillStyle = l[1]; c.fillRect(x, 17, 26, 8); c.fillStyle = "#fff"; c.textAlign = "left"; c.fillText(l[0], x + 34, 29); x += c.measureText(l[0]).width + 62; });
  }
}
const tk = (a, b, st, f) => { const r = []; for (let v = a; v <= b + 1e-9; v += st) r.push({ v, l: f ? f(v) : String(v) }); return r; };

/* ============================================================
   HOME
   ============================================================ */
const DIAL = { cx: 200, cy: 190, a0: 150, sweep: 225 };
function dialAng(rpm) { return DIAL.a0 + DIAL.sweep * clamp(rpm, 0, cfg.rpmMax) / cfg.rpmMax; }
function polar(r, deg) { const a = deg * Math.PI / 180; return [DIAL.cx + r * Math.cos(a), DIAL.cy + r * Math.sin(a)]; }
function arcPath(r, d0, d1) { const p0 = polar(r, d0), p1 = polar(r, d1); return "M" + p0[0].toFixed(1) + " " + p0[1].toFixed(1) + "A" + r + " " + r + " 0 " + (d1 - d0 > 180 ? 1 : 0) + " 1 " + p1[0].toFixed(1) + " " + p1[1].toFixed(1); }
function buildDial() {
  const svg = $("#dialSvg"), mid = clamp(cfg.redStart, 1000, cfg.rpmMax), am = dialAng(mid), ae = DIAL.a0 + DIAL.sweep;
  let s = '<defs><linearGradient id="gB" x1="0" y1="1" x2="1" y2="0"><stop offset="0" stop-color="#0a54e8"/><stop offset=".6" stop-color="#2da9ff"/><stop offset="1" stop-color="#9bd3ff"/></linearGradient>' +
    '<linearGradient id="gR" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ff5a5a"/><stop offset=".5" stop-color="#ff0314"/><stop offset="1" stop-color="#c40010"/></linearGradient>' +
    '<filter id="glow" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="3.2" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter></defs>';
  s += '<path d="' + arcPath(150, DIAL.a0 - 2, ae + 2) + '" stroke="#06101f" stroke-width="34" fill="none" stroke-linecap="round"/>';
  s += '<path d="' + arcPath(150, DIAL.a0, am) + '" stroke="url(#gB)" stroke-width="26" fill="none" filter="url(#glow)"/>';
  s += '<path d="' + arcPath(142, DIAL.a0 + 1, am) + '" stroke="#d8efff" stroke-opacity=".75" stroke-width="3" fill="none"/>';
  s += '<path d="' + arcPath(150, am, ae) + '" stroke="url(#gR)" stroke-width="26" fill="none" filter="url(#glow)"/>';
  s += '<path d="' + arcPath(142, am, ae) + '" stroke="#ffb0b0" stroke-opacity=".7" stroke-width="3" fill="none"/>';
  for (let r = 0; r <= cfg.rpmMax; r += 500) {
    const maj = r % 1000 === 0, a = dialAng(r), p0 = polar(maj ? 116 : 124, a), p1 = polar(136, a);
    s += '<line x1="' + p0[0].toFixed(1) + '" y1="' + p0[1].toFixed(1) + '" x2="' + p1[0].toFixed(1) + '" y2="' + p1[1].toFixed(1) + '" stroke="#fff" stroke-width="' + (maj ? 3.4 : 1.6) + '" stroke-linecap="round"/>';
    if (r % 2000 === 0) { const q = polar(96, a); s += '<text x="' + q[0].toFixed(1) + '" y="' + (q[1] + 8).toFixed(1) + '" text-anchor="middle" font-size="25" font-weight="800" font-style="italic" fill="#fff">' + (r / 1000) + "</text>"; }
  }
  s += '<g id="dMark" style="transition:transform .06s linear"><line x1="' + (DIAL.cx + 104) + '" y1="' + DIAL.cy + '" x2="' + (DIAL.cx + 170) + '" y2="' + DIAL.cy + '" stroke="#fff" stroke-width="5" stroke-linecap="round" filter="url(#glow)"/></g>';
  svg.innerHTML = s;
}
function renderHome() {
  const L = live(), ok = !!L;
  const rpm = ok ? L.rpm : 0;
  put("hRpm", String(Math.round(rpm)));
  $("#dMark").setAttribute("transform", "rotate(" + dialAng(rpm).toFixed(1) + " " + DIAL.cx + " " + DIAL.cy + ")");
  const tp = ok ? tpsPct(L) : 0;
  $("#hWot").classList.toggle("on", ok && tp >= 75);
  const g = gpsKmh(); put("hSpd", g != null ? String(Math.round(g)) : "--");
  put("hAf", ok && L.af > 1 ? fx(L.af, 1) : "--", ok ? afColor(L.af) : "#6b7c96");
  put("hTps", ok ? fx(tp, 1) : "--");
  put("hMap", ok && isNum(L.map) ? fx(L.map, 1) : "--");
  const hot = ok && (L.ta || (S.st.tOn === 1 && L.eot >= (S.st.tC || 110)));
  put("hEot", ok ? String(Math.round(L.eot)) : "--", hot ? "#ff2a3a" : "#fff");
  const ect = ok ? (isNum(L.ect) ? L.ect : L.eot) : null;
  put("hEct", ok ? String(Math.round(ect)) : "--", hot ? "#ff2a3a" : "#fff");
  $("#tHeat").classList.toggle("flash", !!hot);
  const bn = ok && L.bn;
  put("hLt", ok ? (L.lt < 0 ? "-" : "+") + Math.abs(L.lt).toFixed(3) : "--", bn ? "#ff9a1f" : "#36f902");
  put("hSt", ok ? (L.st < 0 ? "-" : "+") + Math.abs(L.st).toFixed(3) : "--", bn ? "#ff9a1f" : "#39cdfc");
  put("hSpk", ok ? fx(L.spk, 1) : "--");
  put("hInj", ok ? String(Math.round(L.inj * 1000)) : "--");
  put("hMode", ok ? (String(L.md)) : "--", bn ? "#ff9a1f" : "#d608f7");
  $("#tMode").classList.toggle("flash", !!bn);
  // ไอคอนสถานะ
  const eo = S.link === "on" ? (ok ? { t: "ECU : Connected", c: "#2cf53a" } : { t: S.live && S.live.s === 1 ? "ECU : Connecting" : "ECU : Offline", c: "#ffd400" }) : { t: "Gauge : Offline", c: "#ff3b3b" };
  if (ok && L.s === 3) { eo.t = "ECU : Demo"; eo.c = "#d608f7"; }
  put("ecuTxt", eo.t, eo.c); $("#ecuDot").style.background = eo.c; $("#ecuDot").style.boxShadow = "0 0 10px " + eo.c;
  $("#icLink").classList.toggle("off", S.link !== "on");
  $("#icGps").classList.toggle("off", !(S.gps.state === "ok" || S.gps.state === "sim"));
}

/* ============================================================
   AF MAP
   ============================================================ */
const AFS = { tab: "table", kind: "afr", row: 6, col: 8, yaw: 0.6, auto: true, z: 1.4, follow: true, userT: 0, lastCur: "" };   // z = ซูมตาราง (0.6-3) ; follow = เลื่อนตามเคอร์เซอร์เอง
const KIND = { afr: { n: "AF", d: 1, col: afCellColor, lo: 10, hi: 15 }, inj: { n: "INJ (ms)", d: 2, col: injCellColor, lo: 0, hi: 10 }, igt: { n: "IGT (°)", d: 1, col: igtCellColor, lo: 0, hi: 40 } };
function afDims() { const M = S.map; return [(M ? M.rows : AF_ROWS).length, (M ? M.cols : AF_COLS).length]; }
function buildAfTable() {
  const T = $("#afTable"), rows = (S.map && S.map.rows) || AF_ROWS, cols = (S.map && S.map.cols) || AF_COLS, NC = cols.length;
  const z = AFS.z; T.style.setProperty("--afz", z);
  T.style.gridTemplateColumns = Math.round(96 * z) + "px repeat(" + NC + "," + Math.round(84 * z) + "px)"; T.style.gridAutoRows = Math.round(46 * z) + "px";
  let h = '<div class="afh corner"><span class="a">TPS</span><span class="b">RPM</span></div>';
  cols.forEach(c => h += '<div class="afh ch">' + c.toFixed(1) + "</div>");
  rows.forEach((r, i) => { h += '<div class="afh rr">' + r + "</div>"; for (let j = 0; j < NC; j++) h += '<div class="afc empty" id="ac' + i + "_" + j + '">–</div>'; });
  T.innerHTML = h; AFS.cells = null;
}
function liveCell() {
  const L = live(); if (!L || !S.map) return null;
  const rows = S.map.rows, cols = S.map.cols, tp = L.tps;
  let bi = -1, bd = 1e9; rows.forEach((r, i) => { const d = Math.abs(r - L.rpm); if (d < bd) { bd = d; bi = i; } });
  let bj = 0; bd = 1e9; cols.forEach((c, j) => { const d = Math.abs(c - tp); if (d < bd) { bd = d; bj = j; } });
  if (L.rpm < rows[0] - 250 || L.rpm > rows[rows.length - 1] + 250) return null;
  return [bi, bj];
}
function renderAfHead() {
  const L = live(); put("afRpm", L ? String(Math.round(L.rpm)) : "0"); put("afTps", L ? fx(L.tps, 1) : "--");
}
function renderAfTable() {
  const M = S.map, K = KIND[AFS.kind]; if (!M || !M[AFS.kind]) return;
  const [NR, NC] = afDims();
  if (!AFS.cells) { AFS.cells = []; for (let i = 0; i < NR; i++) { AFS.cells[i] = []; for (let j = 0; j < NC; j++) AFS.cells[i][j] = document.getElementById("ac" + i + "_" + j); } }
  const cur = liveCell();
  for (let i = 0; i < NR; i++) for (let j = 0; j < NC; j++) {
    const e = AFS.cells[i][j]; if (!e) continue; const v = M[AFS.kind][i * NC + j], n = M.n[i * NC + j], key = n ? v + "|" + AFS.kind : "x";
    if (e._k !== key) {
      e._k = key;
      if (n) { e.className = "afc"; e.textContent = v.toFixed(K.d); e.style.setProperty("--cc", K.col(v)); } else { e.className = "afc empty"; e.textContent = "–"; e.style.removeProperty("--cc"); }
    }
    const isCur = !!cur && cur[0] === i && cur[1] === j;
    if (e._c !== isCur) { e._c = isCur; e.classList.toggle("cur", isCur); }
  }
  afFollow(cur);
}
/* เลื่อนตารางให้ช่องที่รถอยู่ตอนนี้ (รอบ x TPS) อยู่กลางจอเอง ; ถ้าผู้ใช้เพิ่งลาก/ซูมเอง จะหยุดตาม 3 วินาที */
function afFollow(cur, force) {
  if (!AFS.follow || !cur || !AFS.cells) return;
  const key = cur[0] + "_" + cur[1] + "_" + AFS.z; if (!force && key === AFS.lastCur) return;
  if (!force && Date.now() - AFS.userT < 3000) return;
  const e = AFS.cells[cur[0]] && AFS.cells[cur[0]][cur[1]], w = $("#afTable"); if (!e || !w) return;
  AFS.lastCur = key;
  const hh = Math.round(46 * AFS.z), hw = Math.round(96 * AFS.z);                                  // หัวตาราง (sticky) บัง ต้องเผื่อ
  w.scrollTo({ left: Math.max(0, e.offsetLeft - hw - (w.clientWidth - hw) / 2 + e.offsetWidth / 2), top: Math.max(0, e.offsetTop - hh - (w.clientHeight - hh) / 2 + e.offsetHeight / 2), behavior: "smooth" });
}
function afSetZoom(z) {
  AFS.z = clamp(Math.round(z * 100) / 100, 0.6, 3); AFS.sig = null; buildAfTable(); AFS.userT = 0; S.dirty = true;
  setTimeout(() => { renderAfTable(); afFollow(liveCell(), true); }, 30);
}
function afData(i, j) { const M = S.map; const NC = M ? M.cols.length : 0; return M && M.n[i * NC + j] ? M[AFS.kind][i * NC + j] : null; }
function renderAfChart() {
  const M = S.map, cv = $("#afCv"); if (!M) return;
  const K = KIND[AFS.kind], L = live();
  const ay = AFS.kind === "afr" ? { min: 10, max: 15, ticks: tk(10, 15, 1, v => v.toFixed(0)), color: "#cfd8ea" } : { min: K.lo, max: K.hi, ticks: tk(K.lo, K.hi, (K.hi - K.lo) / 5, v => v.toFixed(0)), color: "#cfd8ea" };
  const [NR, NC] = afDims(); const pal = ["#39cdfc", "#2cf53a", "#ffe500", "#ff9a1f", "#ff2a3a", "#d608f7", "#1f86ff", "#7dffb0", "#ffd0a0", "#ff6ab0", "#a0a0ff"];
  if (AFS.tab === "3d") { draw3d(cv); return; }
  const o = { axes: [ay], series: [], pad: { l: 70, r: 24, t: 60 } };
  if (AFS.tab === "tps") {
    o.xmin = 0; o.xmax = 75; o.xticks = tk(0, 75, 15, v => v + "");
    for (let i = 0; i < NR; i++) { const pts = M.cols.map((c, j) => [c, afData(i, j)]); o.series.push({ pts, color: pal[i % 11], ax: 0, w: i === AFS.row ? 5 : 2, alpha: i === AFS.row ? 1 : .35, dots: i === AFS.row }); }
    if (L) o.marker = { x: clamp(L.tps, 0, 75), color: "#fff" };
  } else {
    o.xmin = M.rows[0]; o.xmax = M.rows[NR - 1]; o.xticks = M.rows.filter((r, i) => i % 2 === 0).map(r => ({ v: r, l: (r / 1000) + "k" }));
    for (let j = 0; j < NC; j++) { const pts = M.rows.map((r, i) => [r, afData(i, j)]); o.series.push({ pts, color: pal[j % 11], ax: 0, w: j === AFS.col ? 5 : 2, alpha: j === AFS.col ? 1 : .35, dots: j === AFS.col }); }
    if (L) o.marker = { x: clamp(L.rpm, o.xmin, o.xmax), color: "#fff" };
  }
  drawChart(cv, o);
}
function draw3d(cv) {
  const P = prepCanvas(cv); if (!P) return; const { c, w, h } = P, M = S.map, K = KIND[AFS.kind]; const [NR, NC] = afDims();
  const val = (i, j) => { const v = afData(i, j); return v == null ? null : v; };
  const ht = v => v == null ? 0 : (AFS.kind === "afr" ? (15 - v) / 5 : (v - K.lo) / (K.hi - K.lo)) * 7.5;
  const yaw = AFS.yaw, cy = Math.cos(yaw), sy = Math.sin(yaw), pit = 0.62, sc = Math.min(w, h * 1.5) / 16;
  const pr = (j, i, y) => { const X = (j / (NC - 1) - 0.5) * 10, Z = (i / (NR - 1) - 0.5) * 10, x = X * cy - Z * sy, z = X * sy + Z * cy; return [w / 2 + x * sc * 1.35, h * 0.52 + (z * Math.sin(pit) - y * Math.cos(pit)) * sc * 1.1, z]; };
  const quads = [];
  for (let i = 0; i < NR - 1; i++) for (let j = 0; j < NC - 1; j++) {
    const vs = [val(i, j), val(i, j + 1), val(i + 1, j + 1), val(i + 1, j)], have = vs.filter(v => v != null);
    const mv = have.length ? have.reduce((x, y) => x + y, 0) / have.length : null, hh = vs.map(v => ht(v == null ? mv : v));
    const p = [pr(j, i, hh[0]), pr(j + 1, i, hh[1]), pr(j + 1, i + 1, hh[2]), pr(j, i + 1, hh[3])];
    quads.push({ p, z: (p[0][2] + p[1][2] + p[2][2] + p[3][2]) / 4, v: have.length ? have.reduce((a, b) => a + b, 0) / have.length : null });
  }
  quads.sort((a, b) => a.z - b.z);
  c.lineJoin = "round";
  quads.forEach(q => { c.beginPath(); q.p.forEach((p, k) => k ? c.lineTo(p[0], p[1]) : c.moveTo(p[0], p[1])); c.closePath(); c.fillStyle = q.v == null ? "#0b1320" : K.col(q.v); c.fill(); c.strokeStyle = "#000a"; c.lineWidth = 1; c.stroke(); });
  const cur = liveCell(); if (cur) { const p = pr(cur[1], cur[0], ht(val(cur[0], cur[1])) + .25); c.fillStyle = "#fff"; c.beginPath(); c.arc(p[0], p[1], 9, 0, 7); c.fill(); c.strokeStyle = "#000"; c.lineWidth = 3; c.stroke(); }
  c.fillStyle = "#cfd8ea"; c.font = "600 19px system-ui"; c.textAlign = "left"; c.fillText("ลากนิ้วเพื่อหมุน  •  แกนหน้า = RPM 1000→12000 , แกนข้าง = TPS 0→75  •  สูง = " + (AFS.kind === "afr" ? "หนา (AF ต่ำ)" : "ค่าสูง"), 14, h - 12);
}
function renderAfNote() {
  const M = S.map, st = S.st || {}; if (!M) { put("afNote", "ยังไม่ได้รับตารางจากเกจ"); return; }
  const e = document.getElementById("afNote");
  const s = "ช่องที่มีข้อมูล " + (M.cells || 0) + " | ตัวอย่าง " + (M.pts || 0) + " | " + (st.rec ? "● กำลังบันทึกแมพที่เกจ" : "○ หยุดบันทึกแมพ") + " | ช่องว่าง (–) = ยังไม่มีข้อมูล";
  if (e.textContent !== s) e.textContent = s;
}
function renderAf() {
  renderAfHead(); renderAfNote();
  $("#afRecT").textContent = S.st.rec ? "REC ON" : "REC";
  if (AFS.tab === "table") renderAfTable(); else renderAfChart();
}
function setAfTab(t) {
  AFS.tab = t;
  $$("#afSide .sb").forEach(b => b.classList.toggle("on", b.dataset.af === t));
  $("#afTable").style.display = t === "table" ? "grid" : "none";
  $("#afChartBox").style.display = t === "table" ? "none" : "block";
  const pick = $("#afPick");
  if (t === "tps" || t === "rpm") {
    const M = S.map || { rows: AF_ROWS, cols: AF_COLS };
    const arr = t === "tps" ? M.rows : M.cols, sel = t === "tps" ? AFS.row : AFS.col;
    pick.innerHTML = '<span style="align-self:center;font-weight:700;margin-right:4px">' + (t === "tps" ? "RPM:" : "TPS:") + "</span>" + arr.map((v, i) => '<button class="chip' + (i === sel ? " on" : "") + '" data-i="' + i + '">' + v + "</button>").join("");
    pick.style.display = "flex";
  } else pick.style.display = "none";
  S.dirty = true; if (t !== "table") setTimeout(renderAf, 30);
}
function initAf() {
  buildAfTable();
  $$("#afSide .sb").forEach(b => b.onclick = () => setAfTab(b.dataset.af));
  $("#afPick").onclick = e => { const b = e.target.closest("button"); if (!b) return; if (AFS.tab === "tps") AFS.row = +b.dataset.i; else AFS.col = +b.dataset.i; setAfTab(AFS.tab); };
  $$("#afKind .chip").forEach(b => b.onclick = () => { AFS.kind = b.dataset.k; $$("#afKind .chip").forEach(x => x.classList.toggle("on", x === b)); if (AFS.cells) AFS.cells.forEach(r => r.forEach(e => e._k = null)); S.dirty = true; });
  $("#afZp").onclick = () => afSetZoom(AFS.z * 1.25);
  $("#afZm").onclick = () => afSetZoom(AFS.z / 1.25);
  $("#afFol").onclick = () => { AFS.follow = !AFS.follow; $("#afFol").classList.toggle("on", AFS.follow); AFS.lastCur = ""; if (AFS.follow) { AFS.userT = 0; afFollow(liveCell(), true); } };
  { const tw = $("#afTable"); let pd = 0;                                                         // บีบสองนิ้วเพื่อซูม + จำเวลาที่ผู้ใช้ลากเอง
    const dist = t => Math.hypot(t[0].clientX - t[1].clientX, t[0].clientY - t[1].clientY);
    tw.addEventListener("touchstart", e => { AFS.userT = Date.now(); if (e.touches.length === 2) pd = dist(e.touches); }, { passive: true });
    tw.addEventListener("touchmove", e => { AFS.userT = Date.now(); if (e.touches.length === 2 && pd) { const d = dist(e.touches); if (Math.abs(d / pd - 1) > 0.18) { afSetZoom(AFS.z * (d / pd)); pd = d; } } }, { passive: true });
    tw.addEventListener("touchend", () => { pd = 0; }, { passive: true });
    tw.addEventListener("wheel", () => { AFS.userT = Date.now(); }, { passive: true }); }
  $("#afRec").onclick = () => { gset("rec", S.st.rec ? 0 : 1); toast(S.st.rec ? "เริ่มบันทึกแมพที่เกจ" : "หยุดบันทึกแมพ (เกจเซฟลงหน่วยความจำ)"); };
  $("#afSave").onclick = () => { send("P ms 1"); toast("สั่งเกจเซฟแมพลงหน่วยความจำแล้ว"); };
  $("#afClr").onclick = async () => { if (await confirmBox("ล้างตารางแมพที่เกจบันทึกไว้ทั้งหมด?", "ล้างแมพ")) { gset("mc", 1); setTimeout(() => send("Q m"), 400); toast("ล้างแมพแล้ว"); } };
  let drag = null; const cv = $("#afCv");
  cv.addEventListener("pointerdown", e => { drag = { x: e.clientX, yaw: AFS.yaw }; cv.setPointerCapture(e.pointerId); });
  cv.addEventListener("pointermove", e => { if (drag && AFS.tab === "3d") { AFS.yaw = drag.yaw + (e.clientX - drag.x) / 160 / APPSCALE; S.dirty = true; } });
  cv.addEventListener("pointerup", () => { drag = null; });
  window.onMap = () => { if (S.page === "afmap") { buildAfTableIfNeeded(); } S.dirty = true; };
}
function buildAfTableIfNeeded() { /* หัวตารางใช้ค่าจากเกจ: ถ้าแกนต่างจากที่สร้างไว้ให้สร้างใหม่ */
  const M = S.map; if (!M) return; const sig = M.rows.join() + "/" + M.cols.join();
  if (AFS.sig !== sig) { AFS.sig = sig; buildAfTable(); }
}

/* ============================================================
   DTC
   ============================================================ */
const SAE = { "1-1": ["P0107", "MAP Sensor Circuit Low"], "1-2": ["P0108", "MAP Sensor Circuit High"], "7-1": ["P0117", "Engine Coolant Temp Sensor Circuit Low"], "7-2": ["P0118", "Engine Coolant Temp Sensor Circuit High"],
  "8-1": ["P0122", "Throttle Position Sensor Circuit Low"], "8-2": ["P0123", "Throttle Position Sensor Circuit High"], "9-1": ["P0112", "Intake Air Temp Sensor Circuit Low"], "9-2": ["P0113", "Intake Air Temp Sensor Circuit High"],
  "11-1": ["P0500", "Vehicle Speed Sensor"], "12-1": ["P0201", "Injector #1 Circuit"], "29-1": ["P0505", "Idle Air Control Valve (IACV)"], "33-2": ["P0605", "ECU Memory (EPROM) Error"],
  "54-1": ["54-1", "Bank Angle Sensor Low"], "57-1": ["57-1", "Over Heating"] };
function dtcInfo(d) { const m = SAE[d.c]; return m ? { code: m[0], desc: m[1], honda: d.c } : { code: d.c, desc: d.d || "UNKNOWN (see manual)", honda: d.c }; }
const DT = { tab: "dtc", last: { rd: 0, cl: 0, rs: 0 } };
function renderDtcList() {
  const D = S.dtc, al = $("#dtcAlert"), list = $("#dtcList");
  let html = "";
  if (!D || !D.valid) { al.className = "dtcalert"; $("#dtcAlertT").textContent = S.link === "on" ? (D && D.rd === 1 ? "กำลังอ่านรหัส…" : "ยังไม่ได้อ่านรหัส (กด อ่านรหัส)") : "ยังไม่ได้เชื่อมต่อเกจ"; al.firstChild.innerHTML = svgIcon("warn"); }
  else if (D.cur.length) { al.className = "dtcalert"; al.firstChild.innerHTML = svgIcon("warn"); $("#dtcAlertT").textContent = "พบรหัสความผิดปกติ " + D.cur.length + " รายการ"; }
  else { al.className = "dtcalert ok"; al.firstChild.innerHTML = svgIcon("check"); $("#dtcAlertT").textContent = "ไม่พบรหัสความผิดปกติ"; }
  if (D && D.valid) {
    D.cur.forEach(d => { const x = dtcInfo(d); html += '<div class="dtcrow"><div class="dtccode num">' + x.code + '</div><div class="dtcvl"></div><div class="dtcdesc">' + x.desc + "<small>รหัส Honda " + x.honda + "</small></div></div>"; });
    if (D.his.length) html += '<div class="note" style="padding-top:10px">ประวัติรหัสที่เคยเกิด: ' + D.his.map(d => { const x = dtcInfo(d); return x.code + " (" + x.desc + ")"; }).join(" , ") + "</div>";
  }
  if (list._h !== html) { list.innerHTML = html; list._h = html; }
  const n = D && D.valid ? D.cur.length : 0, b = $("#dtcBadge"); b.style.display = n ? "block" : "none"; b.textContent = n;
}
function onDtcMsg(o) {
  const msg = { rd: ["กำลังอ่านรหัส…", "อ่านรหัสสำเร็จ", "อ่านไม่สำเร็จ (ECU ไม่ตอบ)"], cl: ["กำลังลบรหัส…", "ลบรหัสสำเร็จ", "ลบไม่สำเร็จ"], rs: ["กำลังรีเซ็ต ECU…", "รีเซ็ต ECU สำเร็จ", "รีเซ็ตไม่สำเร็จ"] };
  ["rd", "cl", "rs"].forEach(k => { if (o[k] !== DT.last[k]) { if (o[k] === 1) toast(msg[k][0]); else if (o[k] === 2 || o[k] === 3) { if (DT.last[k] === 1) toast(msg[k][o[k] - 1]); } DT.last[k] = o[k]; } });
  S.dirty = true;
}
const SENS_ROWS = [
  ["รอบเครื่อง (RPM)", L => fx(L.rpm, 0)], ["TPS (องศา ECU 0-72.5)", L => fx(L.tps, 1)], ["TPS (%)", L => fx(tpsPct(L), 1)], ["TPS (V)", L => fx(L.tv, 2)],
  ["อุณหภูมิเครื่อง ECT/EOT (°C)", L => fx(L.eot, 1)], ["แบตเตอรี่ (V)", L => fx(L.bat, 1)], ["O2 (V)", L => fx(L.o2, 2)], ["AF (อัตราส่วนผสม)", L => fx(L.af, 1)],
  ["LTFT (%)", L => sgn(trimPct(L.lt), 1)], ["STFT (%)", L => sgn(trimPct(L.st), 1)], ["หัวฉีด (ms)", L => fx(L.inj, 2)], ["หัวฉีด Duty (%)", L => fx(L.duty, 1)],
  ["จุดระเบิด (° ก่อน TDC)", L => fx(L.spk, 1)], ["MAP (kPa)", L => isNum(L.map) ? fx(L.map, 1) : "--"], ["IAT (°C)", L => isNum(L.iat) ? fx(L.iat, 1) : "--"],
  ["โหมด ECU (MMODE)", L => String(L.md)], ["เกียร์ว่าง", L => L.nt ? "ใช่" : "ไม่"], ["SCS", L => L.scs ? "ON" : "OFF"], ["ปั๊มน้ำมัน", L => L.pmp ? "ON" : "OFF"]];
function renderDtcSens() {
  const L = live(), box = $("#dtcSens");
  if (!box._b) { box._b = 1; box.innerHTML = SENS_ROWS.map((r, i) => '<div class="kv"><span>' + r[0] + '</span><b id="ds' + i + '">--</b></div>').join(""); }
  SENS_ROWS.forEach((r, i) => put("ds" + i, L ? r[1](L) : "--"));
}
function renderDtc() {
  const L = live();
  renderDtcList();
  put("rO2", L ? fx(L.o2, 2) : "--"); put("rEct", L ? fx(L.eot, 0) : "--", L && L.ta ? "#ff3b3b" : "#2cf53a");
  put("rIat", L && isNum(L.iat) ? fx(L.iat, 0) : "--"); put("rMap", L && isNum(L.map) ? fx(L.map, 1) : "--");
  put("rBat", L ? fx(L.bat, 1) : "--", L && L.bat < 11.8 ? "#ff3b3b" : "#2cf53a"); put("rPmp", L ? (L.pmp ? "ON" : "OFF") : "--");
  if (DT.tab === "sens") renderDtcSens();
  if (DT.tab === "ft") {
    const hs = S.hist, t0 = hs.length ? hs[hs.length - 1].t : 0, pts = k => hs.map(p => [(p.t - t0) / 1000, p[k]]);
    drawChart($("#ftCv"), { xmin: -60, xmax: 0, xticks: tk(-60, 0, 10, v => v + "s"), axes: [{ min: -20, max: 20, ticks: tk(-20, 20, 10, v => (v > 0 ? "+" : "") + v + "%"), color: "#cfd8ea" }], series: [{ pts: pts("lt"), color: "#36f902", ax: 0 }, { pts: pts("st"), color: "#39cdfc", ax: 0 }], pad: { l: 80, r: 24, t: 20 } });
    put("ftNow", L ? "LTFT " + sgn(trimPct(L.lt), 1) + "%   STFT " + sgn(trimPct(L.st), 1) + "%" : "--");
  }
  if (DT.tab === "o2") {
    const hs = S.hist, t0 = hs.length ? hs[hs.length - 1].t : 0, pts = (k, f) => hs.map(p => [(p.t - t0) / 1000, f ? f(p[k]) : p[k]]);
    drawChart($("#o2Cv"), { xmin: -60, xmax: 0, xticks: tk(-60, 0, 10, v => v + "s"), axes: [{ min: 0, max: 1, ticks: tk(0, 1, .25, v => v.toFixed(2)), color: "#ffe500" }, { min: 10, max: 20, ticks: tk(10, 20, 2.5, v => v.toFixed(1)), color: "#39cdfc" }],
      series: [{ pts: pts("o2"), color: "#ffe500", ax: 0 }, { pts: pts("af"), color: "#39cdfc", ax: 1 }], pad: { l: 80, r: 80, t: 20 } });
    put("o2Now", L ? "O2 " + fx(L.o2, 2) + " V   AF " + fx(L.af, 1) : "--");
  }
}
function setDtTab(t) {
  DT.tab = t; $$("#dtcSide .sb").forEach(b => b.classList.toggle("on", b.dataset.dt === t));
  ["dtc", "sens", "ft", "o2"].forEach(k => $("#dtcTab-" + k).style.display = k === t ? "flex" : "none"); S.dirty = true;
}
function initDtc() {
  $$("#dtcSide .sb").forEach(b => b.onclick = () => setDtTab(b.dataset.dt));
  $("#dtcRead").onclick = () => { if (S.link !== "on") return toast("ยังไม่ได้เชื่อมต่อเกจ"); send("C r"); setTimeout(() => send("Q d"), 600); };
  $("#dtcClear").onclick = async () => { if (S.link !== "on") return toast("ยังไม่ได้เชื่อมต่อเกจ"); if (await confirmBox("ลบรหัสความผิดปกติ (DTC) ออกจาก ECU?", "ลบ DTC")) { send("C c"); setTimeout(() => send("Q d"), 900); } };
  window.onDtc = o => { S.dtc = o; onDtcMsg(o); };
  setInterval(() => { if (S.page === "dtc" && S.link === "on" && !cfg.sim) send("Q d"); }, 1500);
  setInterval(() => { if (S.page === "afmap" && S.link === "on" && !cfg.sim) send("Q m"); }, 2500);
  setInterval(() => { if (S.link === "on" && !cfg.sim && S.page !== "dtc") send("Q d"); }, 15000);   // ให้ป้ายตัวเลข DTC ที่ปุ่มเมนูอัปเดต
}

/* ============================================================
   SENSORS (หน้าเมนู)
   ============================================================ */
const SC = [
  ["เครื่องยนต์"], ["RPM", L => fx(L.rpm, 0), "rpm", L => L.rpm / cfg.rpmMax, "#39cdfc"], ["TPS", L => fx(tpsPct(L), 1), "%", L => tpsPct(L) / 100, "#ffe500"],
  ["TPS (V)", L => fx(L.tv, 2), "V", L => L.tv / 5, "#ffe500"], ["อุณหภูมิเครื่อง", L => fx(L.eot, 0), "°C", L => L.eot / 130, L => L.eot > 110 ? "#ff3b3b" : L.eot < 60 ? "#39cdfc" : "#2cf53a"],
  ["น้ำมัน / ไอเสีย"], ["AF", L => fx(L.af, 1), "", L => (20 - L.af) / 10, L => afColor(L.af)], ["O2", L => fx(L.o2, 2), "V", L => L.o2, "#ffe500"],
  ["LTFT", L => sgn(trimPct(L.lt), 1), "%", L => (trimPct(L.lt) + 25) / 50, "#36f902"], ["STFT", L => sgn(trimPct(L.st), 1), "%", L => (trimPct(L.st) + 25) / 50, "#39cdfc"],
  ["หัวฉีด", L => fx(L.inj, 2), "ms", L => L.inj / 10, "#fb6737"], ["Duty หัวฉีด", L => fx(L.duty, 1), "%", L => L.duty / 100, "#fb6737"],
  ["จุดระเบิด", L => fx(L.spk, 1), "°", L => L.spk / 45, "#ffdd01"], ["MAP", L => isNum(L.map) ? fx(L.map, 1) : "--", "kPa", L => (L.map || 0) / 110, "#37dbff"],
  ["ไฟ / อื่น ๆ"], ["แบตเตอรี่", L => fx(L.bat, 1), "V", L => (L.bat - 8) / 8, L => L.bat < 11.8 || L.bat > 15 ? "#ff3b3b" : "#2cf53a"], ["IAT", L => isNum(L.iat) ? fx(L.iat, 0) : "--", "°C", L => (L.iat || 0) / 80, "#39cdfc"],
  ["ความเร็ว (GPS)", () => { const g = gpsKmh(); return g != null ? String(Math.round(g)) : "--"; }, "km/h", () => (gpsKmh() || 0) / 200, "#fff"],
  ["ปั๊มน้ำมัน", L => L.pmp ? "ON" : "OFF", "", L => L.pmp ? 1 : 0, "#2cf53a"], ["เกียร์ว่าง", L => L.nt ? "ว่าง" : "ติดเกียร์", "", L => L.nt ? 1 : 0, "#ffd400"],
  ["SCS", L => L.scs ? "ON" : "OFF", "", L => L.scs ? 1 : 0, "#2cf53a"], ["โหมด ECU", L => L.bn || L.md > 1 ? "เด้ง M" + L.md : "M" + L.md, "", L => L.md / 4, L => L.bn ? "#ff9a1f" : "#d608f7"]];
let sensBuilt = false;
function renderSensors() {
  const g = $("#sGrid");
  if (!sensBuilt) {
    sensBuilt = true;
    g.innerHTML = SC.map((c, i) => c.length === 1 ? '<div class="shead">' + c[0] + "</div>" : '<div class="scard"><div class="k">' + c[0] + '</div><div class="v num"><span id="sv' + i + '">--</span><small>' + c[2] + '</small></div><div class="bar"><i id="sb' + i + '"></i></div></div>').join("") +
      '<div class="box sinfo"><div class="kv"><span>รหัส ECU</span><b id="siId">--</b></div><div class="kv"><span>จำนวนแฟลช ECU</span><b id="siFl">--</b></div><div class="kv"><span>อัตราอ่าน ECU</span><b id="siRt">--</b></div><div class="kv"><span>ข้อผิดพลาดการอ่าน</span><b id="siEr">--</b></div></div>';
  }
  const L = live(), st = S.st || {};
  SC.forEach((c, i) => {
    if (c.length === 1) return;
    const col = L ? (typeof c[4] === "function" ? c[4](L) : c[4]) : "#5c6b82";
    put("sv" + i, L ? c[1](L) : "--", col);
    const b = document.getElementById("sb" + i); if (b) { const w = L ? clamp(c[3](L), 0, 1) * 100 : 0; b.style.width = w.toFixed(0) + "%"; b.style.background = col; }
  });
  put("siId", (st.id || "--") + (st.idh && st.idh !== "--" && !/^ID /.test(st.id || "") ? " (" + st.idh + ")" : "")); put("siFl", st.fl >= 0 ? String(st.fl) : "--"); put("siRt", st.rate != null ? fx(st.rate, 1) + " Hz" : "--"); put("siEr", st.err != null ? String(st.err) : "--");
}
