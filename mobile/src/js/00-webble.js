/* ============================================================
   บลูทูธบนเว็บ (Web Bluetooth) — ใช้ตอนเปิดหน้านี้ในเบราว์เซอร์ที่มี navigator.bluetooth ผ่าน HTTPS
   เช่น แอป Bluefy บน iPhone (Safari ธรรมดาไม่มี Web Bluetooth) หรือ Chrome บน Android
   ทำตัวเป็น "ปลั๊กอิน BluetoothLe" ปลอม ให้โค้ดบลูทูธเดิมใช้ต่อได้โดยไม่ต้องแก้โปรโตคอล
   ============================================================ */
const WEBBLE = !!(navigator.bluetooth && window.isSecureContext && !(window.Capacitor && Capacitor.isNativePlatform && Capacitor.isNativePlatform()));
const WebBlePlugin = (() => {
  const SVC = "7a6f0001-2f4a-4b8e-9c3d-4e5549474147";
  const devs = {}, chars = {}, lsn = {};
  const hex = u => Array.from(u, b => (b < 16 ? "0" : "") + b.toString(16)).join(" ");
  const unhex = h => { h = String(h || "").replace(/[^0-9a-fA-F]/g, ""); const o = new Uint8Array(h.length >> 1); for (let i = 0; i < o.length; i++) o[i] = parseInt(h.substr(i * 2, 2), 16); return o; };
  const emit = (ev, a) => (lsn[ev] || []).slice().forEach(f => { try { f(a); } catch (e) {} });
  const keep = d => { devs[d.id] = d; if (!d._nui) { d._nui = 1; d.addEventListener("gattserverdisconnected", () => { Object.keys(chars).forEach(k => { if (k.indexOf(d.id + "|") === 0) delete chars[k]; }); emit("disconnected|" + d.id, {}); }); } return d; };
  async function find(id) {
    if (devs[id]) return devs[id];
    try { if (navigator.bluetooth.getDevices) for (const d of await navigator.bluetooth.getDevices()) keep(d); } catch (e) {}
    if (devs[id]) return devs[id];
    throw new Error("no device selected");
  }
  async function chr(id, s, c) {
    const k = id + "|" + s + "|" + c; if (chars[k]) return chars[k];
    const d = await find(id); if (!d.gatt.connected) throw new Error("ยังไม่ได้ต่อเกจ");
    return (chars[k] = await (await d.gatt.getPrimaryService(s)).getCharacteristic(c));
  }
  return {
    async initialize() { if (!navigator.bluetooth) throw new Error("เบราว์เซอร์นี้ไม่มี Web Bluetooth (บน iPhone ใช้แอป Bluefy)"); },
    async pick() {                                       // ต้องเรียกจากการแตะของผู้ใช้เท่านั้น
      const d = await navigator.bluetooth.requestDevice({ filters: [{ services: [SVC] }, { namePrefix: "NUI" }], optionalServices: [SVC] });
      keep(d); return d.id;
    },
    async getBondedDevices() { try { if (navigator.bluetooth.getDevices) { const l = await navigator.bluetooth.getDevices(); l.forEach(keep); return { devices: l.filter(d => /^NUI/i.test(d.name || "")).map(d => ({ deviceId: d.id, name: d.name })) }; } } catch (e) {} return { devices: [] }; },
    async connect({ deviceId, timeout }) {
      const d = await find(deviceId);
      await Promise.race([d.gatt.connect(), new Promise((_, j) => setTimeout(() => j(new Error("ต่อเกจไม่ทันเวลา")), timeout || 20000))]);
    },
    async disconnect({ deviceId }) { const d = devs[deviceId]; if (d && d.gatt && d.gatt.connected) d.gatt.disconnect(); },
    async requestConnectionPriority() {},
    async requestLEScan() {}, async stopLEScan() {},
    async addListener(ev, fn) { (lsn[ev] = lsn[ev] || []).push(fn); return { remove() { const a = lsn[ev] || [], i = a.indexOf(fn); if (i >= 0) a.splice(i, 1); } }; },
    async startNotifications({ deviceId, service, characteristic }) {
      const c = await chr(deviceId, service, characteristic), ev = "notification|" + deviceId + "|" + service + "|" + characteristic;
      c.addEventListener("characteristicvaluechanged", e => emit(ev, { value: hex(new Uint8Array(e.target.value.buffer, e.target.value.byteOffset, e.target.value.byteLength)) }));
      await c.startNotifications();
    },
    async writeWithoutResponse({ deviceId, service, characteristic, value }) {
      const c = await chr(deviceId, service, characteristic), u = unhex(value);
      if (c.writeValueWithoutResponse) await c.writeValueWithoutResponse(u); else await c.writeValue(u);
    },
    async isBonded() { return { isBonded: false }; }, async createBond() {}
  };
})();
