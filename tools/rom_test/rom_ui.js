/* ============================================================
   รอม ECU : "ดูด" (อ่านรอมเก็บในเกจ) / "อัด" (เขียนไฟล์เข้า ECU) + ช่องไฟล์ในเกจ (0 = สำรองจาก ECU, 1-4 = ไฟล์ผู้ใช้)
   รองรับรอม 64 KB (Start Offset 0x8000, เช็คซัมที่ address 0) ผ่านบลูทูธเท่านั้น ; โปรโตคอลดู src/rom.h
   ไฟล์ที่ส่งเข้าเกจ : ชิ้นไบนารี [0xB2][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...] ; ไฟล์ที่ดึงกลับ : ข้อความไบนารีหัว 0x02
   ============================================================ */
const ROM = { SIZE: 65536, st: null, slots: [], file: null, name: "", crc: 0, msg: "", busy: false, wait: {}, pw: "", pct: 0, dl: null, job: "" };
const ROM_PH = ["ว่าง", "รอ ECU ตอบ", "กำลังดูด", "รอก่อนลบ ECU", "กำลังลบ ECU", "กำลังอัด", "ปิดงานเขียน", "เสร็จแล้ว", "ล้มเหลว"];
const ROM_ECU = ["ไม่ตอบ", "ไม่ทราบ", "ปกติ", "FLASH", "SECURE", "RECOVER", "RECOVER"];
const ROM_ERR = { 1: "ไม่พบ ECU (ตรวจสาย K-Line แล้วเปิดกุญแจ)", 2: "ECU ไม่อยู่โหมด SECURE — ต้องใส่รหัสผ่านตอนเปิดกุญแจ", 3: "อ่านรอมไม่สำเร็จ", 4: "ลบ ECU ไม่สำเร็จ",
  5: "เขียนรอมไม่สำเร็จ — ห้ามปิดกุญแจ ให้อัดซ้ำจนสำเร็จ", 6: "ปิดงานหลังเขียนไม่ผ่าน", 7: "ยกเลิกแล้ว", 8: "คำสั่งไม่ถูกต้อง", 9: "ยังไม่มีไฟล์สำรองจาก ECU — ให้ “ดูด” ก่อน",
  10: "ไฟล์ในช่องนั้นใช้ไม่ได้", 11: "เขียน/ลบหน่วยความจำของเกจไม่สำเร็จ" };

const ROM_CT = (() => { const t = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
function romCrc32(u) { let c = 0xFFFFFFFF; for (let i = 0; i < u.length; i++) c = ROM_CT[(c ^ u[i]) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }
function romFixSum(u) { let s = 0; for (let i = 1; i < u.length; i++) s += u[i]; const b = (256 - (s & 255)) & 255, ch = u[0] !== b; u[0] = b; return ch; }   // ผลรวมทั้งไฟล์ = 0 (mod 256) โดยแก้ไบต์ที่ address 0
const romHex8 = n => (n >>> 0).toString(16).toUpperCase().padStart(8, "0");
const romSleep = ms => new Promise(r => setTimeout(r, ms));
const romEsc = s => String(s == null ? "" : s).replace(/[<>&"]/g, "");
function romDirty() { const b = $("#setOpts"); if (b && S.page === "settings" && setSub === "rom" && !(document.activeElement && document.activeElement.tagName === "INPUT")) { b._h = null; renderSetSub(); } S.dirty = true; }
function romMsg(m) { ROM.msg = m; romDirty(); }
function romReady() { if (S.link !== "on" || transport() !== "ble" || cfg.sim) { toast("ต้องเชื่อมต่อเกจทางบลูทูธก่อน"); return false; } return true; }
function romRefresh() { if (S.link === "on" && transport() === "ble" && !cfg.sim) { send("R l"); send("R s"); } }

function romWaitReply(ev, ms) { return new Promise(res => { const t = setTimeout(() => { delete ROM.wait[ev]; res(null); }, ms); ROM.wait[ev] = { t, res }; }); }   // รอได้หลายคำตอบพร้อมกัน (แยกตาม ev)
function romCancelWait(ev) { const w = ROM.wait[ev]; if (w) { clearTimeout(w.t); delete ROM.wait[ev]; w.res(null); } }
async function romCmd(cmd, ev, ms) { const p = romWaitReply(ev, ms); if (!send(cmd)) { romCancelWait(ev); return null; } return p; }
function romOnReply(o) { const w = ROM.wait[o.ev]; if (w) { clearTimeout(w.t); delete ROM.wait[o.ev]; w.res(o); } }

/* ---- ข้อความจากเกจ (เรียกจาก onObj / bleMsg) ---- */
function romOnObj(o) {
  if (o.t === "romslots") { ROM.slots = (o.s || []).map(a => ({ n: a[0], ok: !!a[1], crc: a[2] >>> 0, good: !!a[3], src: a[4], label: a[5] || "" })); romDirty(); return; }
  if (o.ev) { romOnReply(o); return; }                       // คำตอบของคำสั่ง
  ROM.st = o; ROM.pct = o.pct || 0;
  if (ROM.job && (o.ph === 7 || o.ph === 8)) {
    const job = ROM.job; ROM.job = "";
    if (o.ph === 7) romMsg(job === "write" ? "✓ อัดเสร็จแล้ว — ปิดกุญแจ รอสักครู่ แล้วเปิดใหม่ ทดสอบสตาร์ตเครื่อง" : "✓ ดูดรอมเสร็จแล้ว เก็บในช่อง 0 ของเกจ");
    else romMsg("✗ " + (ROM_ERR[o.err] || "ผิดพลาด (รหัส " + o.err + ")"));
    romRefresh();
  } else romDirty();
}
function romOnBin(b) {                                          // ชิ้นไฟล์ที่เกจส่งกลับ : [0x02][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...]
  const d = ROM.dl; if (!d) return;
  const off = (b[1] << 8) | b[2];
  for (let i = 3; i < b.length && off + i - 3 < ROM.SIZE; i++) d.buf[off + i - 3] = b[i];
  d.got += b.length - 3; d.pct = Math.min(99, Math.floor(d.got * 100 / ROM.SIZE));
}

/* ---- เลือกไฟล์จากมือถือ ---- */
async function romPicked(f) {
  if (!f) return;
  try {
    const u = new Uint8Array(await f.arrayBuffer());
    if (u.length !== ROM.SIZE) { ROM.file = null; romMsg("✗ ไฟล์ต้องมีขนาด 64 KB (65,536 ไบต์) พอดี — ไฟล์นี้ " + u.length.toLocaleString() + " ไบต์"); return; }
    const fixed = romFixSum(u);
    ROM.file = u; ROM.name = f.name || "rom.bin"; ROM.crc = romCrc32(u);
    romMsg("✓ เลือกไฟล์ " + romEsc(ROM.name) + (fixed ? " — แก้เช็คซัมที่ address 0 ให้แล้ว (ไฟล์เดิมเช็คซัมไม่ตรง)" : " — เช็คซัมถูกต้อง"));
  } catch (e) { romMsg("✗ อ่านไฟล์ไม่ได้"); }
}

/* ---- ส่งไฟล์เข้าช่อง 1-4 ---- */
async function romUpload(slot) {
  if (!ROM.file) { toast("เลือกไฟล์ .bin ก่อน"); return; }
  if (ROM.busy || ROM.job) { toast("เกจกำลังทำงานอยู่"); return; }
  const sl = ROM.slots[slot];
  if (sl && sl.ok && !(await confirmBox("ช่อง " + slot + " มีไฟล์อยู่แล้ว (" + romEsc(sl.label) + ") — เขียนทับ?", "เขียนทับ"))) return;
  ROM.busy = true; ROM.pct = 0;
  try {
    for (let t = 0; t < 3; t++) {
      romMsg("กำลังส่งไฟล์เข้าช่อง " + slot + (t ? " (ลองใหม่ครั้งที่ " + t + ")" : "") + "…");
      let r = await romCmd("R u " + slot + " " + ROM.SIZE, "u", 6000);
      if (!r || !r.ok) { romMsg("✗ เกจไม่รับไฟล์ (เกจกำลังทำงานอื่น หรือไม่ได้ติดตั้งเฟิร์มแวร์รุ่นที่มีรอม)"); return; }
      const ch = Math.max(14, Math.min(200, (r.mtu || 23) - 6)), u = ROM.file; let ok = true;
      for (let off = 0, k = 0; off < ROM.SIZE; off += ch, k++) {
        const n = Math.min(ch, ROM.SIZE - off), pk = new Uint8Array(3 + n);
        pk[0] = 0xB2; pk[1] = off >> 8; pk[2] = off & 255; pk.set(u.subarray(off, off + n), 3);
        if (!(await bleWriteBin(pk))) { ok = false; break; }
        if ((k & 15) === 15) { await romSleep(15); ROM.pct = Math.floor(off * 100 / ROM.SIZE); romDirty(); }
      }
      if (!ok) { romMsg("✗ ส่งไฟล์ไม่สำเร็จ (บลูทูธหลุด)"); return; }
      r = await romCmd("R e " + ROM.crc, "e", 10000);
      if (r && r.ok) { romMsg("✓ ส่งไฟล์เข้าช่อง " + slot + " แล้ว (CRC " + romHex8(ROM.crc) + ")"); romRefresh(); return; }
      if (r && r.err === 3) { romMsg("✗ เช็คซัมของไฟล์ไม่ถูกต้อง"); return; }
    }
    romMsg("✗ ส่งไฟล์ไม่ผ่านการตรวจ CRC (ข้อมูลตกหล่น) ลองอีกครั้ง");
  } finally { ROM.busy = false; ROM.pct = 0; romDirty(); }
}

/* ---- ดูด (อ่านรอมจาก ECU) ---- */
async function romRead(copyTo) {
  if (ROM.busy || ROM.job) { toast("เกจกำลังทำงานอยู่"); return; }
  if (ROM.pw && ROM.pw.length !== 28) { toast("รหัสผ่านต้องยาว 28 ตัว (hex 14 ไบต์) หรือเว้นว่าง"); return; }
  if (!(await confirmBox("ดูดรอมจาก ECU เก็บในช่อง 0" + (copyTo ? " และคัดลอกลงช่อง " + copyTo : "") + " ?\nต่อสาย K-Line ให้เรียบร้อย แล้วเปิดกุญแจ (ห้ามสตาร์ตเครื่อง) — ใช้เวลาราว 2-3 นาที", "เริ่มดูด"))) return;
  const r = await romCmd("R r" + (copyTo ? " " + copyTo : "") + (ROM.pw ? " " + ROM.pw : ""), "r", 5000);
  if (r && r.ok) { ROM.job = "read"; romMsg("เริ่มดูดแล้ว — เกจรอ ECU ตอบ (เปิดกุญแจ" + (ROM.pw ? " ตอนนี้เกจจะส่งรหัสผ่านให้เอง" : "") + ")"); }
  else romMsg("✗ เกจไม่รับคำสั่งดูด (กำลังทำงานอื่น / โหมด DEMO / ยังไม่มีพาร์ทิชันรอม)");
}

/* ---- อัด (เขียนไฟล์ในช่องเข้า ECU) ---- */
async function romWrite(slot) {
  const sl = ROM.slots[slot];
  if (ROM.busy || ROM.job) { toast("เกจกำลังทำงานอยู่"); return; }
  if (!sl || !sl.ok) { toast("ช่อง " + slot + " ว่าง"); return; }
  if (!ROM.st || !ROM.st.bak) { romMsg("✗ ยังไม่มีไฟล์สำรองจาก ECU — ให้ “ดูด” ก่อนทุกครั้ง"); return; }
  if (!sl.good) { romMsg("✗ ไฟล์ในช่องนี้เช็คซัมไม่ผ่าน"); return; }
  const nm = slot === 0 ? "ไฟล์สำรองจาก ECU (กู้คืน)" : "ช่อง " + slot + " (" + romEsc(sl.label) + ")";
  if (!(await confirmBox("อัด " + nm + " เข้า ECU ?\nCRC " + romHex8(sl.crc) + "\n\n• แบตต้องเต็ม ใช้ไฟนิ่ง ห้ามปิดกุญแจ ห้ามถอดสายระหว่างอัด\n• ถ้าไฟดับกลางทาง ECU จะสตาร์ตไม่ติดจนกว่าจะอัดสำเร็จ\n• เกจเริ่มลบ ECU หลังรอ 11 วินาที — ยกเลิกได้ก่อนลบเท่านั้น", "อัดเลย"))) return;
  const r = await romCmd("R w " + slot + " " + sl.crc, "w", 5000);
  if (r && r.ok) { ROM.job = "write"; romMsg("เริ่มอัดแล้ว — ห้ามดับไฟ"); }
  else { send("R s"); romMsg("✗ เกจไม่รับคำสั่งอัด (ต้องมีไฟล์สำรองครบ และไฟล์ในช่องต้องผ่านการตรวจ)"); }
}

/* ---- ดึงไฟล์จากช่องในเกจมาเก็บในมือถือ ---- */
function romSave(u, name) {
  try {
    const f = new File([u], name, { type: "application/octet-stream" });
    if (navigator.canShare && navigator.canShare({ files: [f] })) { navigator.share({ files: [f], title: name }).catch(() => {}); return; }
  } catch (e) {}
  try { const a = document.createElement("a"); a.href = URL.createObjectURL(new Blob([u], { type: "application/octet-stream" })); a.download = name; document.body.appendChild(a); a.click(); setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 800); toast("ดาวน์โหลด " + name, 3000); } catch (e) { toast("บันทึกไฟล์ไม่ได้"); }
}
async function romDownload(slot) {
  if (ROM.busy || ROM.job) { toast("เกจกำลังทำงานอยู่"); return; }
  ROM.busy = true;
  try {
    for (let t = 0; t < 3; t++) {
      ROM.dl = { slot, buf: new Uint8Array(ROM.SIZE), got: 0, pct: 0 };
      romMsg("กำลังดึงไฟล์ช่อง " + slot + (t ? " (ลองใหม่ครั้งที่ " + t + ")" : "") + "…");
      const pFin = romWaitReply("dl", 45000);                                  // ลงทะเบียนรอ "จบ" ก่อนสั่ง กันคำตอบมาติดกัน
      const r = await romCmd("R g " + slot, "g", 5000);
      if (!r || !r.ok) { romCancelWait("dl"); romMsg("✗ เกจไม่ส่งไฟล์ (เกจกำลังทำงานอื่น หรือช่องว่าง)"); return; }
      const fin = await pFin;
      if (fin && fin.ok && romCrc32(ROM.dl.buf) === (fin.crc >>> 0)) {
        const sl = ROM.slots[slot] || {}, nm = "rom_slot" + slot + "_" + (romEsc(sl.label).replace(/[^A-Za-z0-9_.-]/g, "") || "ecu") + ".bin";
        romSave(ROM.dl.buf, nm); romMsg("✓ ดึงไฟล์ช่อง " + slot + " แล้ว (" + nm + ")"); return;
      }
    }
    romMsg("✗ ดึงไฟล์ไม่ครบ (ข้อมูลตกหล่น) ลองอีกครั้ง");
  } finally { ROM.dl = null; ROM.busy = false; romDirty(); }
}

async function romRename(slot) {
  const sl = ROM.slots[slot] || {}, n = prompt("ชื่อช่อง " + slot + " (A-Z a-z 0-9 _ . - ไม่เกิน 15 ตัว)", sl.label || "");
  if (n == null) return;
  const clean = n.replace(/[^A-Za-z0-9 _.-]/g, "_").slice(0, 15).trim();
  if (clean) send("R n " + slot + " " + clean);
}
async function romRemove(slot) { if (await confirmBox("ลบไฟล์ในช่อง " + slot + " ออกจากเกจ?", "ลบ")) send("R d " + slot); }

function romAct(a) {                                            // data-act = "rom_<คำสั่ง>_<ช่อง>"
  const p = a.split("_"), k = p[1], n = +p[2] || 0;
  if (k === "pick") { $("#romFile").value = ""; $("#romFile").click(); return; }
  if (!romReady()) return;
  if (k === "up") romUpload(n); else if (k === "rd") romRead(n); else if (k === "wr") romWrite(n); else if (k === "dl") romDownload(n);
  else if (k === "nm") romRename(n); else if (k === "rm") romRemove(n); else if (k === "x") { send("R x"); toast("สั่งยกเลิกแล้ว (ยกเลิกได้ก่อนเริ่มลบ ECU เท่านั้น)"); }
  else if (k === "ref") romRefresh();
}

/* ---- หน้าจอ ---- */
function romHtml() {
  const st = ROM.st || {}, on = S.link === "on" && transport() === "ble" && !cfg.sim, ph = st.ph || 0, running = ph >= 1 && ph <= 6;
  let h = '<div class="box">' + okv("การเชื่อมต่อ", on ? "บลูทูธ ✓" : '<span class="hl">ต้องต่อเกจทางบลูทูธ</span>') + okv("รอมที่รองรับ", "64 KB · Start 0x8000") +
    okv("ECU (ที่เกจเห็นล่าสุด)", ROM_ECU[st.ecu || 0]) + okv("งานของเกจ", ROM_PH[ph] || "--") + okv("ไฟล์สำรองจาก ECU", st.bak ? (st.bg ? "มี · เช็คซัมถูก" : '<span class="hl">มี · เช็คซัมไม่ผ่าน</span>') : '<span class="hl">ยังไม่มี — ต้อง “ดูด” ก่อนจึงอัดได้</span>') + "</div>";
  if (running || ROM.busy) {
    const pct = ROM.dl ? ROM.dl.pct : (ROM.pct || 0);
    h += '<div style="padding:8px"><div style="height:14px;border-radius:7px;background:#1f2b38;overflow:hidden"><div style="width:' + pct + '%;height:100%;background:#ffb020"></div></div><div class="note" style="text-align:center">' +
      (running ? ROM_PH[ph] + (ph === 3 ? " (" + (st.w || 0) + " วิ)" : "") : "กำลังส่ง/รับไฟล์") + " · " + pct + '%' + (ph >= 4 && ph <= 6 ? ' — <b>ห้ามดับไฟ / ห้ามถอดสาย</b>' : '') + "</div></div>";
    if (running && ph <= 3 && ROM.job) h += '<div style="padding:0 8px 8px">' + obtn("rom_x", "ยกเลิก", "red") + "</div>";
  }
  h += oh("ไฟล์จากมือถือ (.bin 64 KB)", ROM.file ? romEsc(ROM.name) + " · CRC " + romHex8(ROM.crc) : "ยังไม่ได้เลือก — ใช้ส่งเข้าช่อง 1-4", obtn("rom_pick", "เลือกไฟล์"));
  h += oh("รหัสผ่านตอนดูด (ถ้า ECU ต้องใช้)", "hex 28 ตัว = 14 ไบต์ เว้นว่างถ้าไม่ใช้ · เกจส่งให้ตอน ECU เพิ่งเปิด", '<input id="romPw" type="text" maxlength="28" autocomplete="off" autocapitalize="off" spellcheck="false" value="' + romEsc(ROM.pw) + '" style="width:170px">');
  h += oh("ดูด ECU เก็บในช่อง 0", "อ่านรอมทั้ง 64 KB ใช้เวลาราว 2-3 นาที", obtn("rom_rd_0", "ดูด"));
  for (let n = 0; n < 5; n++) {
    const sl = ROM.slots[n] || { ok: false, label: "", crc: 0, good: false, src: 0 };
    const t = n === 0 ? "0 · สำรองจาก ECU ล่าสุด" : n + " · " + (sl.ok ? romEsc(sl.label || "FILE") : "ว่าง");
    const sub = sl.ok ? "CRC " + romHex8(sl.crc) + " · " + (sl.good ? "เช็คซัมถูก" : "เช็คซัมไม่ผ่าน") + " · " + (sl.src ? "ดูดจาก ECU" : "ส่งจากแอป") : "ไม่มีไฟล์";
    let b = "";
    if (n > 0) b += obtn("rom_up_" + n, "ใส่ไฟล์ที่เลือก", ROM.file ? "" : "ghost") + obtn("rom_rd_" + n, "ดูดลงช่องนี้");
    if (sl.ok) b += obtn("rom_wr_" + n, n === 0 ? "กู้คืนเข้า ECU" : "อัดเข้า ECU", "red") + obtn("rom_dl_" + n, "ดึงมามือถือ");
    if (n > 0 && sl.ok) b += obtn("rom_nm_" + n, "ตั้งชื่อ") + obtn("rom_rm_" + n, "ลบ", "red");
    h += '<div class="box" style="margin-top:6px">' + oh(t, sub, "") + '<div style="padding:0 8px 8px;display:flex;flex-wrap:wrap;gap:6px">' + b + "</div></div>";
  }
  if (ROM.msg) h += '<div class="note ' + (/^✓/.test(ROM.msg) ? "good" : /^✗/.test(ROM.msg) ? "bad" : "") + '">' + ROM.msg.replace(/[<>&]/g, "") + "</div>";
  h += '<div style="padding:0 8px 8px">' + obtn("rom_ref", "รีเฟรชสถานะ", "ghost") + "</div>";
  h += '<div class="note"><b>ลำดับที่แนะนำ :</b><br>1) เปิดกุญแจ ต่อสาย K-Line แล้วกด “ดูด” เก็บไฟล์เดิมของรถไว้ก่อนเสมอ<br>2) เลือกไฟล์ .bin 64 KB ที่จะเขียน → “ใส่ไฟล์ที่เลือก” ลงช่อง 1-4 (แอปแก้เช็คซัมที่ address 0 ให้)<br>3) “อัดเข้า ECU” จากช่องที่ต้องการ — เกจเขียนจากไฟล์ในตัวเอง บลูทูธหลุดระหว่างเขียนก็ไม่กระทบ<br>4) ถ้าผิดพลาด กู้คืนจากช่อง 0 (ไฟล์สำรองล่าสุดที่ดูดมา) — แต่ถ้าดูดใหม่ ช่อง 0 จะถูกแทนที่ ให้ดึงไฟล์เก็บในมือถือไว้ด้วย</div>';
  return h;
}
function romInit() {
  const f = $("#romFile"); if (f) f.addEventListener("change", e => romPicked(e.target.files && e.target.files[0]));
  const b = $("#setOpts"); if (b) b.addEventListener("input", e => { if (e.target.id === "romPw") ROM.pw = e.target.value.replace(/[^0-9a-fA-F]/g, "").slice(0, 28); });
}
