/* ============================================================
   หน้าต่างเลือกเกจบลูทูธในแอป : สแกน BLE แล้วแสดงรายการ -> แตะ "เชื่อมต่อ" ได้เลย
   ไม่ต้องจับคู่ในตั้งค่ามือถือ ไม่ใช้รหัส PIN (ช่อง GATT ของเกจไม่ได้ตั้งให้เข้ารหัส)
   ============================================================ */
const BP = { on: false, devs: {}, all: false, lsn: null, timer: null, scanning: false };
// อุปกรณ์ที่จับคู่ไว้ในเครื่อง (Android เท่านั้น) : เห็นเกจได้แม้เกจไม่ได้โฆษณา เพราะกำลังต่อกับระบบมือถือ (HID) อยู่
async function bleBondedList(P) {
  try { const r = await P.getBondedDevices(); return Array.isArray(r) ? r : (r && r.devices) || []; } catch (e) { return []; }
}
async function bleBondedGauge(P) {
  const l = (await bleBondedList(P)).filter(d => /^NUI/i.test(d.name || ""));
  return l.length ? l[0].deviceId : "";
}
const bpIsGauge = d => /^NUI/i.test(d.name || "") || (d.uuids || []).some(u => String(u).toLowerCase() === BLE.svc);
function bpRender() {
  if (WEBBLE) {                                              // เว็บ: ไม่มีการสแกน ต้องแตะปุ่มเพื่อเปิดหน้าต่างเลือกอุปกรณ์ของระบบ
    $("#bpList").innerHTML = '<div class="empty"><button class="btn grn" id="bpWeb" style="font-size:22px;padding:14px 26px">เลือก NUI-GAUGE</button><br><br>' + (BP.err ? "⚠ " + BP.err.replace(/[<>&]/g, "") : "เปิดเกจและบลูทูธมือถือ แล้วแตะปุ่มด้านบน เลือก NUI-GAUGE ในหน้าต่างที่เด้งขึ้น") + "</div>";
    $("#bpSt").textContent = ""; $("#bpAll").style.display = $("#bpScan").style.display = "none"; return;
  }
  const arr = Object.values(BP.devs).filter(d => BP.all || bpIsGauge(d)).sort((a, b) => (bpIsGauge(b) - bpIsGauge(a)) || ((b.rssi || -999) - (a.rssi || -999)));
  const el = $("#bpList");
  let h = "";
  for (const d of arr) {
    const nm = String(d.name || "(ไม่มีชื่อ)").replace(/[<>&]/g, "");
    h += '<div class="dv' + (bpIsGauge(d) ? " gauge" : "") + '"><div class="n">' + nm + "<small>" + String(d.id).replace(/[<>&]/g, "") + '</small></div><span class="rs">' + (d.rssi != null ? d.rssi + " dBm" : d.bonded ? "จับคู่ไว้" : "") +
      '</span><button class="btn sm grn" data-pk="' + String(d.id).replace(/"/g, "") + '">เชื่อมต่อ</button></div>';
  }
  if (!arr.length) h = '<div class="empty">' + (BP.err ? "⚠ " + BP.err.replace(/[<>&]/g, "") : BP.scanning ? "กำลังค้นหา NUI-GAUGE…<br>เช็กว่าเกจเปิดอยู่ และเปิดบลูทูธ + ตำแหน่ง (Location) ของมือถือแล้ว" : "ไม่พบเกจ — กด “สแกนใหม่” หรือ “แสดงทุกอุปกรณ์”") + "</div>";
  if (el._h !== h) { el.innerHTML = h; el._h = h; }
  $("#bpSt").textContent = BP.scanning ? "กำลังสแกน…" : "หยุดสแกนแล้ว";
  $("#bpAll").textContent = BP.all ? "เฉพาะเกจ" : "แสดงทุกอุปกรณ์";
}
async function bpStop() {
  clearTimeout(BP.timer); BP.scanning = false;
  const P = BLE.P; if (BP.lsn) { try { BP.lsn.remove(); } catch (e) {} BP.lsn = null; }
  if (P) { try { await P.stopLEScan(); } catch (e) {} }
}
async function bpScan() {
  const P = blePlugin(); BP.err = ""; BP.devs = {}; bpRender();
  if (WEBBLE) return;
  if (!P) { BP.err = "บลูทูธใช้ได้เฉพาะในแอปมือถือ"; bpRender(); return; }
  await bpStop();
  try {
    await P.initialize({ androidNeverForLocation: false });
    BP.lsn = await P.addListener("onScanResult", r => {
      const dv = r && r.device; if (!dv || !dv.deviceId) return;
      BP.devs[dv.deviceId] = { id: dv.deviceId, name: dv.name || r.localName || "", rssi: r.rssi, uuids: r.uuids || [] };
      bpRender();
    });
    for (const d of await bleBondedList(P)) if (!BP.devs[d.deviceId]) BP.devs[d.deviceId] = { id: d.deviceId, name: d.name || "", rssi: null, uuids: [], bonded: true };
    BP.scanning = true; bpRender();
    await P.requestLEScan({ allowDuplicates: true, scanMode: 2 });
    BP.timer = setTimeout(() => { bpStop().then(bpRender); }, 30000);
  } catch (e) {
    BP.scanning = false; BP.err = String((e && (e.message || e)) || "สแกนไม่สำเร็จ").slice(0, 120) + " — ตรวจสิทธิ์ “อุปกรณ์ใกล้เคียง/ตำแหน่ง” และเปิดบลูทูธ";
    bleLog("สแกนพลาด: " + BP.err.slice(0, 60)); bpRender();
  }
}
function blePick() {
  BP.on = true; BP.all = false; $("#blePk").classList.add("show"); bpScan();
}
async function bpClose() { BP.on = false; $("#blePk").classList.remove("show"); await bpStop(); }
$("#bpClose").onclick = bpClose;
$("#bpScan").onclick = bpScan;
$("#bpAll").onclick = () => { BP.all = !BP.all; bpRender(); };
$("#bpList").addEventListener("click", async e => {
  if (e.target.closest("#bpWeb")) {
    try { const id = await WebBlePlugin.pick(); cfg.bleId = id; saveCfg(); await bpClose(); bleLog("เลือกเกจแล้ว"); connect(); }
    catch (er) { const m = String((er && (er.message || er)) || ""); if (!/cancel|dismiss|chosen/i.test(m)) { BP.err = m.slice(0, 100); bpRender(); } }
    return;
  }
  const b = e.target.closest("[data-pk]"); if (!b) return;
  cfg.bleId = b.dataset.pk; saveCfg(); await bpClose(); bleLog("เลือกเกจแล้ว"); connect();
});

/* ============================================================
   โปรไฟล์บลูทูธ (HID) : จับคู่เกจกับมือถือ -> ขึ้นในตั้งค่า > บลูทูธ ของเครื่อง และต่อกลับเองเมื่อเปิดบลูทูธ
   แอปยังต่อเกจผ่านช่อง GATT เดิมได้ตามปกติ (ลิงก์เดียวกัน) ; Android เท่านั้นที่มี createBond / isBonded
   ============================================================ */
async function bleCheckBond() {
  const P = BLE.P, id = BLE.id || cfg.bleId; if (!P || !id) return;
  try { const r = await P.isBonded({ deviceId: id }); BLE.bonded = !!(r && r.isBonded); } catch (e) { BLE.bonded = null; }
  S.dirty = true;
}
async function bleBondNow() {
  const P = blePlugin(), id = BLE.id || cfg.bleId;
  if (!P || !id) { toast("ต้องเชื่อมต่อเกจในแอปก่อน แล้วค่อยกดจับคู่", 4000); return; }
  if (BLE.bonding) return;
  BLE.bonding = true; S.dirty = true;
  try {
    await bleCheckBond();
    if (BLE.bonded) { toast("จับคู่กับเกจไว้แล้ว", 3000); return; }
    toast("กำลังจับคู่… ถ้ามีหน้าต่างถามให้กด “จับคู่” (ไม่ต้องใส่รหัส)", 7000);
    bleLog("เริ่มจับคู่กับเกจ");
    await P.createBond({ deviceId: id });
    await bleCheckBond();
    bleLog("จับคู่สำเร็จ"); toast("จับคู่สำเร็จ — เกจขึ้นในตั้งค่า > บลูทูธ ของมือถือแล้ว", 5000);
  } catch (e) {
    const m = String((e && (e.message || e)) || "").slice(0, 80);
    bleLog("จับคู่พลาด: " + m.slice(0, 40));
    toast("จับคู่ไม่สำเร็จ" + (m ? ": " + m : "") + " — ลอง “ลืมการจับคู่” ที่เกจ + ลืมอุปกรณ์ NUI-GAUGE ในตั้งค่าบลูทูธมือถือ แล้วจับคู่ใหม่", 8000);
  } finally { BLE.bonding = false; S.dirty = true; }
}
