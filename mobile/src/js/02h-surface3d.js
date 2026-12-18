/* ============================================================
   กราฟ 3 มิติของตาราง (ตารางไฟ / ตารางน้ำมัน / ตารางอื่น ๆ ที่เป็น 2 มิติ) — วาดด้วย canvas ล้วน ไม่พึ่งไลบรารี
   - ลากนิ้ว 1 นิ้ว = หมุน · บีบ 2 นิ้ว/ล้อเมาส์ = ซูม · แตะจุด = เลือกช่องนั้น (ช่องที่เลือกไปใช้กับเครื่องมือแก้ตัวเลขได้ทันที)
   - สีตามค่า (น้ำเงิน→แดง) · เส้นประสีเทา = ค่าเดิมในไฟล์ตั้งต้น (เห็นว่าแก้ตรงไหนไปแค่ไหน) · จุดส้ม = ช่องที่ถูกแก้
   - ฟังก์ชันวาด tn3Render() เป็นฟังก์ชันล้วน (รับ ctx 2D) เพื่อทดสอบนอกเบราว์เซอร์ได้
   ============================================================ */
const TN3 = { yaw: -38, pitch: 36, zoom: 1, orig: true, pts: [], tapAt: null };
try { const u = JSON.parse(localStorage.getItem("nui.tune.v3") || "{}"); if (typeof u.yaw === "number") TN3.yaw = u.yaw; if (typeof u.pitch === "number") TN3.pitch = Math.max(4, Math.min(89, u.pitch)); if (u.zoom >= .5 && u.zoom <= 3) TN3.zoom = u.zoom; if (u.orig === false) TN3.orig = false; } catch (e) {}
const tn3Save = () => { try { localStorage.setItem("nui.tune.v3", JSON.stringify({ yaw: TN3.yaw, pitch: TN3.pitch, zoom: TN3.zoom, orig: TN3.orig })); } catch (e) {} };
const TN3_VIEWS = { iso: [-38, 36], top: [0, 89], front: [0, 7], side: [-90, 7] };

/* ข้อมูลตาราง -> เมทริกซ์ค่า + ค่าเดิม + ป้ายแกน (อ่านด้วยฟังก์ชันเดียวกับตารางตัวเลข) */
function tn3Prep(t) {
  const rows = t.rows, cols = t.cols, v = [], o = [];
  let lo = 1e18, hi = -1e18;
  for (let r = 0; r < rows; r++) {
    v[r] = []; o[r] = [];
    for (let c = 0; c < cols; c++) {
      const ce = tCell(t, "z," + r + "," + c), a = tVal(ce), b = tOrigVal(ce);
      v[r][c] = a; o[r][c] = b == null ? a : b;
      if (a != null) { lo = Math.min(lo, a); hi = Math.max(hi, a); }
      if (TN3.orig && b != null) { lo = Math.min(lo, b); hi = Math.max(hi, b); }
    }
  }
  if (lo > hi) { lo = 0; hi = 1; }
  const lab = (a, i, k, lb, n) => { if (a) { const x = tVal(tCell(t, k + "," + i)); return x == null ? "?" : tAxF(a, x); } const l = lb[i]; return l != null ? String(l) : (n > 1 ? "#" + (i + 1) : ""); };
  const xl = [], yl = [];
  for (let c = 0; c < cols; c++) xl.push(lab(t.x, c, "x", tLabs(t.xl), cols));
  for (let r = 0; r < rows; r++) yl.push(lab(t.y, r, "y", tLabs(t.yl), rows));
  return { rows, cols, v, o, lo, hi, xl, yl, xn: tn3Short(t.x && (t.x.units || t.x.title)) || "X", yn: tn3Short(t.y && (t.y.units || t.y.title)) || "Y", zn: t.units || "", fmt: x => XDF.fmt(t, x), title: t.title };
}
const tn3Short = s => String(s || "").replace(/\s*[(（].*$/, "").trim().slice(0, 14);   // ชื่อแกนแบบสั้น เช่น "TPS (ตารางองศา…)" -> "TPS"
const tn3Heat = (x, l) => "hsl(" + Math.round(215 - 215 * Math.max(0, Math.min(1, x))) + ",78%," + Math.round(l) + "%)";

/* วาดกราฟ : g = ctx 2D, W×H = ขนาดพื้นที่ (px CSS), D = ผล tn3Prep, cam = {yaw,pitch,zoom}, sel = Set ของ "z,r,c", showOrig = วาดเส้นค่าเดิม */
function tn3Render(g, W, H, D, cam, sel, showOrig) {
  const { rows, cols, v, o, lo, hi } = D, span = hi - lo || 1, HZ = .9;
  const ya = cam.yaw * Math.PI / 180, pa = cam.pitch * Math.PI / 180, cy_ = Math.cos(ya), sy_ = Math.sin(ya), cp = Math.cos(pa), sp = Math.sin(pa);
  const PH = H - 52, S = Math.min(W / 3.3, PH / 2.75) * cam.zoom, cx = W / 2 + 14, cyy = PH / 2 + 12;   // เว้นแถบล่าง 52px ไว้แสดงค่าช่องที่เลือก
  const nx = c => cols > 1 ? c / (cols - 1) * 2 - 1 : 0, ny = r => rows > 1 ? r / (rows - 1) * 2 - 1 : 0, nz = x => ((x - lo) / span - .5) * HZ;
  const P = (X, Y, Z) => {                                          // ก่อน: หมุนรอบแกนตั้ง (yaw) แล้วเอียง (pitch) ; w = ระยะเข้าหาผู้ดู (มาก = ใกล้)
    const x1 = X * cy_ - Y * sy_, y1 = X * sy_ + Y * cy_, up = y1 * sp + Z * cp, w = -y1 * cp + Z * sp, f = 1 / (1 - .1 * w);
    return { x: cx + x1 * S * f, y: cyy - up * S * f, w };
  };
  g.fillStyle = "#060b14"; g.fillRect(0, 0, W, H);
  const pts = [];                                                  // จุดยอดทั้งหมดสำหรับแตะเลือก
  const V = []; for (let r = 0; r < rows; r++) { V[r] = []; for (let c = 0; c < cols; c++) { const z = v[r][c]; V[r][c] = z == null ? null : P(nx(c), ny(r), nz(z)); } }
  /* พื้น + กรอบ */
  const fz = -HZ / 2 - .02, fl = [P(-1, -1, fz), P(1, -1, fz), P(1, 1, fz), P(-1, 1, fz)];
  g.beginPath(); fl.forEach((p, i) => i ? g.lineTo(p.x, p.y) : g.moveTo(p.x, p.y)); g.closePath(); g.fillStyle = "rgba(60,90,140,.12)"; g.fill(); g.strokeStyle = "rgba(120,160,220,.55)"; g.lineWidth = 1; g.stroke();
  for (let i = 1; i < 4; i++) for (const s of [0, 1]) { const a = -1 + i * .5, p = s ? [P(a, -1, fz), P(a, 1, fz)] : [P(-1, a, fz), P(1, a, fz)]; g.beginPath(); g.moveTo(p[0].x, p[0].y); g.lineTo(p[1].x, p[1].y); g.strokeStyle = "rgba(120,160,220,.16)"; g.stroke(); }
  /* ผิว : วาดจากไกลมาใกล้ */
  const q = [];
  for (let r = 0; r < rows - 1; r++) for (let c = 0; c < cols - 1; c++) {
    const a = V[r][c], b = V[r][c + 1], d = V[r + 1][c + 1], e = V[r + 1][c]; if (!a || !b || !d || !e) continue;
    const z = (v[r][c] + v[r][c + 1] + v[r + 1][c + 1] + v[r + 1][c]) / 4;
    const nxv = (b.y - a.y) * (e.x - a.x) - (b.x - a.x) * (e.y - a.y);   // ทิศหน้าผิว (ใช้ทำเงา)
    q.push({ p: [a, b, d, e], w: (a.w + b.w + d.w + e.w) / 4, z, sh: nxv > 0 ? 1 : 0 });
  }
  q.sort((m, n) => m.w - n.w);
  q.forEach(f => {
    g.beginPath(); f.p.forEach((p, i) => i ? g.lineTo(p.x, p.y) : g.moveTo(p.x, p.y)); g.closePath();
    g.fillStyle = tn3Heat((f.z - lo) / span, 40 + 12 * (f.sh ? 1 : 0) + 6 * ((f.z - lo) / span)); g.fill();
    g.strokeStyle = "rgba(255,255,255,.22)"; g.lineWidth = .8; g.stroke();
  });
  /* เส้นค่าเดิม (เฉพาะส่วนที่ถูกแก้) */
  const diff = (r, c) => v[r][c] != null && Math.abs(v[r][c] - o[r][c]) > 1e-9;
  if (showOrig) {
    const O = (r, c) => P(nx(c), ny(r), nz(o[r][c]));
    g.save(); g.setLineDash([4, 3]); g.strokeStyle = "rgba(230,236,250,.85)"; g.lineWidth = 1.2;
    const seg = (r0, c0, r1, c1) => { if (!diff(r0, c0) && !diff(r1, c1)) return; const a = O(r0, c0), b = O(r1, c1); g.beginPath(); g.moveTo(a.x, a.y); g.lineTo(b.x, b.y); g.stroke(); };
    for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) { if (c + 1 < cols) seg(r, c, r, c + 1); if (r + 1 < rows) seg(r, c, r + 1, c); }
    g.restore();
  }
  for (let r = 0; r < rows; r++) for (let c = 0; c < cols; c++) { const p = V[r][c]; if (!p) continue; pts.push({ r, c, x: p.x, y: p.y, w: p.w }); if (diff(r, c)) { g.beginPath(); g.arc(p.x, p.y, 2.6, 0, 6.2832); g.fillStyle = "#ffb020"; g.fill(); } }
  /* ช่องที่เลือก */
  let first = null;
  sel.forEach(k => {
    const p = k.split(","); if (p[0] !== "z") return; const r = +p[1], c = +p[2], pp = V[r] && V[r][c]; if (!pp) return; if (!first) first = { r, c };
    const fl0 = P(nx(c), ny(r), fz); g.beginPath(); g.moveTo(pp.x, pp.y); g.lineTo(fl0.x, fl0.y); g.strokeStyle = "rgba(255,255,255,.55)"; g.lineWidth = 1; g.stroke();
    g.beginPath(); g.arc(pp.x, pp.y, 6, 0, 6.2832); g.fillStyle = "#ffd75a"; g.fill(); g.strokeStyle = "#fff"; g.lineWidth = 2; g.stroke();
  });
  /* ป้ายแกน : ติดที่ขอบด้านใกล้ผู้ดู */
  g.font = "12px sans-serif"; g.textBaseline = "middle"; g.fillStyle = "#ffd75a";
  const nearY = P(0, -1, fz).w > P(0, 1, fz).w ? -1 : 1, nearX = P(-1, 0, fz).w > P(1, 0, fz).w ? -1 : 1;
  const stepX = Math.max(1, Math.ceil((cols - 1) / 5)), stepY = Math.max(1, Math.ceil((rows - 1) / 6));
  g.textAlign = "center";
  for (let c = 0; c < cols; c += stepX) { const p = P(nx(c), nearY * 1.13, fz); g.fillText(D.xl[c], p.x, p.y); }
  for (let r = 0; r < rows; r += stepY) { const p = P(nearX * 1.13, ny(r), fz); g.fillText(D.yl[r], p.x, p.y); }
  g.fillStyle = "#8fc0ff"; g.font = "bold 12px sans-serif";
  { const p = P(0, nearY * 1.38, fz); g.fillText(D.xn + " →", p.x, p.y); const q2 = P(nearX * 1.38, 0, fz); g.fillText("↑ " + D.yn, q2.x, q2.y); }
  /* แถบสี + ค่าต่ำสุด/สูงสุด */
  const lx = 8, ly = 30, lh = Math.max(60, Math.min(H * .42, 180));
  for (let i = 0; i < 30; i++) { g.fillStyle = tn3Heat(1 - i / 29, 46); g.fillRect(lx, ly + lh * i / 30, 10, lh / 30 + 1); }
  g.fillStyle = "#cfe0ff"; g.font = "12px sans-serif"; g.textAlign = "left"; g.fillText(D.fmt(hi), lx + 14, ly + 4); g.fillText(D.fmt(lo), lx + 14, ly + lh - 2);
  /* หัวข้อ + ค่าช่องที่เลือก */
  g.fillStyle = "#fff"; g.font = "bold 14px sans-serif"; g.textAlign = "left"; g.fillText(D.title + (D.zn ? "  (" + D.zn + ")" : ""), 10, 14);
  if (first) {
    const val = v[first.r][first.c], ov = o[first.r][first.c], ch = val != null && Math.abs(val - ov) > 1e-9;
    const s1 = D.yn + " " + D.yl[first.r] + "  ·  " + D.xn + " " + D.xl[first.c], s2 = "ค่า " + (val == null ? "-" : D.fmt(val)) + (ch ? "   (เดิม " + D.fmt(ov) + ")" : "") + (sel.size > 1 ? "   · เลือก " + sel.size + " ช่อง" : "");
    g.font = "bold 14px sans-serif"; const w = Math.max(g.measureText(s1).width, g.measureText(s2).width) + 16;
    g.fillStyle = "rgba(10,20,38,.95)"; g.fillRect(W - w - 6, H - 46, w, 40); g.strokeStyle = "#2f8dff"; g.lineWidth = 1; g.strokeRect(W - w - 6, H - 46, w, 40);
    g.fillStyle = "#cfe0ff"; g.textAlign = "left"; g.fillText(s1, W - w + 2, H - 33); g.fillStyle = ch ? "#ffb020" : "#2cf53a"; g.fillText(s2, W - w + 2, H - 15);
  } else { g.fillStyle = "#7f93b0"; g.font = "13px sans-serif"; g.textAlign = "right"; g.fillText("แตะจุดบนกราฟเพื่อเลือกช่อง · ลากหมุน · บีบซูม", W - 8, H - 12); }
  return pts;
}

/* ---- ส่วนที่ผูกกับหน้าจอ ---- */
function tn3Html(t) {
  const B = (a, l, on) => '<button class="btn sm ' + (on ? "grn" : "ghost") + '" data-tn="v3_' + a + '">' + l + "</button>";
  return '<div class="tn3" id="tn3box"><canvas id="tn3c"></canvas><div class="tn3bar">' + B("iso", "เฉียง") + B("top", "มุมบน") + B("front", "หน้า") + B("side", "ข้าง") + B("orig", "ค่าเดิม", TN3.orig) + B("zin", "＋") + B("zout", "－") + "</div></div>";
}
function tn3Draw() {
  const cv = document.getElementById("tn3c"), t = tFind(TUNE.cur); if (!cv || !t || t.kind !== "table") return;
  const box = cv.parentElement, W = box.clientWidth, H = box.clientHeight; if (!W || !H) { setTimeout(tn3Draw, 60); return; }
  const dpr = Math.min(2.5, window.devicePixelRatio || 1);
  if (cv.width !== Math.round(W * dpr) || cv.height !== Math.round(H * dpr)) { cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr); }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0);
  TN3.pts = tn3Render(g, W, H, tn3Prep(t), TN3, TUNE.sel, TN3.orig);
}
function tn3View(a) {
  if (TN3_VIEWS[a]) { TN3.yaw = TN3_VIEWS[a][0]; TN3.pitch = TN3_VIEWS[a][1]; }
  else if (a === "orig") TN3.orig = !TN3.orig;
  else if (a === "zin") TN3.zoom = Math.min(3, TN3.zoom * 1.2); else if (a === "zout") TN3.zoom = Math.max(.5, TN3.zoom / 1.2);
  tn3Save(); if (a === "orig") tuneEd(); else tn3Draw();
}
function tn3Pick(x, y) {                                            // แตะ -> เลือกจุดยอดที่ใกล้ที่สุด (ในรัศมี 30px ; ถ้าใกล้เท่ากันเอาตัวที่อยู่ใกล้ผู้ดูกว่า)
  let best = null, bd = 30 * 30;
  TN3.pts.forEach(p => { const d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y) - p.w * 4; if (d < bd) { bd = d; best = p; } });
  if (!best) return;
  const k = "z," + best.r + "," + best.c;
  if (TUNE.addSel) { if (TUNE.sel.has(k)) TUNE.sel.delete(k); else TUNE.sel.add(k); } else TUNE.sel = new Set([k]);
  tuneSelPaint();
}
function tn3Init(root) {
  const ptrs = new Map(); let mv = 0, t0 = 0, pinch = null;
  const cvOf = e => e.target && e.target.id === "tn3c" ? e.target : null;
  root.addEventListener("pointerdown", e => {
    const cv = cvOf(e); if (!cv) return; try { cv.setPointerCapture(e.pointerId); } catch (er) {}
    ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY }); if (ptrs.size === 1) { mv = 0; t0 = Date.now(); }
    if (ptrs.size === 2) { const [p, q] = [...ptrs.values()]; pinch = { d: Math.hypot(p.x - q.x, p.y - q.y) || 1, z: TN3.zoom }; }
  });
  root.addEventListener("pointermove", e => {
    if (!ptrs.has(e.pointerId)) return; const old = ptrs.get(e.pointerId); ptrs.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (ptrs.size >= 2 && pinch) { const [p, q] = [...ptrs.values()], d = Math.hypot(p.x - q.x, p.y - q.y) || 1; TN3.zoom = Math.max(.5, Math.min(3, pinch.z * d / pinch.d)); mv = 99; tn3Draw(); return; }
    const dx = e.clientX - old.x, dy = e.clientY - old.y; mv += Math.abs(dx) + Math.abs(dy);
    if (mv > 8) { TN3.yaw += dx * .5; TN3.pitch = Math.max(4, Math.min(89, TN3.pitch + dy * .4)); tn3Draw(); }
  });
  const up = e => {
    if (!ptrs.has(e.pointerId)) return; const was = ptrs.size; ptrs.delete(e.pointerId);
    if (e.type === "pointerup" && was === 1 && mv <= 8 && Date.now() - t0 < 600) { const cv = cvOf(e); if (cv) { const r = cv.getBoundingClientRect(); tn3Pick(e.clientX - r.left, e.clientY - r.top); } }
    if (ptrs.size < 2) pinch = null; if (!ptrs.size) tn3Save();
  };
  root.addEventListener("pointerup", up); root.addEventListener("pointercancel", up);
  root.addEventListener("wheel", e => { if (!cvOf(e)) return; e.preventDefault(); TN3.zoom = Math.max(.5, Math.min(3, TN3.zoom * (e.deltaY < 0 ? 1.1 : 1 / 1.1))); tn3Save(); tn3Draw(); }, { passive: false });
}
