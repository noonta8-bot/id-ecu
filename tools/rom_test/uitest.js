// ทดสอบตรรกะแอป (02e-rom.js) กับเกจจำลองใน node : CRC, แก้เช็คซัม, ส่งไฟล์เป็นชิ้น, ดึงไฟล์กลับ, ชิ้นข้อมูลหาย
const fs = require("fs"), zlib = require("zlib"), vm = require("vm");
let fails = 0; const ok = (c, m) => { console.log((c ? "ok   " : "FAIL ") + m); if (!c) fails++; };
const SIZE = 65536;
const G = { slots: [{}, {}, {}, {}, {}], up: null, dropAt: -1, dropOnce: true };
const crc32 = b => zlib.crc32(b) >>> 0;
const ctx = { S: { link: "on", dirty: false, page: "x" }, cfg: { sim: false }, transport: () => "ble", toast: m => console.log("toast:", m), confirmBox: async () => true,
  $: () => null, okv: () => "", oh: () => "", obtn: () => "", setSub: "", renderSetSub() {}, prompt: () => null, console, setTimeout, clearTimeout, Promise, Uint8Array, Uint32Array,
  Blob: class {}, File: class {}, navigator: {}, document: { activeElement: null }, URL };
ctx.send = cmd => { setTimeout(() => gaugeCmd(cmd), 1); return true; };
ctx.BLE = { on: true, busy: false, q: [] };
ctx.bleDrain = async () => {};
ctx.bleWriteBin = async u => {                                   // เกจรับชิ้นไฟล์
  if (u[0] !== 0xB2 || !G.up) return false;
  const off = (u[1] << 8) | u[2], n = u.length - 3;
  if (G.dropAt >= 0 && off === G.dropAt && G.dropOnce) { G.dropOnce = false; return true; }   // ทำชิ้นหาย 1 ชิ้น
  if (off !== G.up.pos) { G.up.gap = true; return true; }
  G.up.buf.set(u.subarray(3), off); G.up.pos += n; return true;
};
function gaugeCmd(c) {
  const p = c.split(" "), o = obj => ctx.romOnObj(obj);
  if (p[1] === "u") { G.up = { slot: +p[2], buf: new Uint8Array(SIZE), pos: 0, gap: false }; o({ t: "rom", ev: "u", ok: 1, mtu: 247 }); }
  else if (p[1] === "e") {
    const u = G.up, good = !u.gap && u.pos === SIZE && crc32(u.buf) === (+p[2] >>> 0);
    if (good) G.slots[u.slot] = { ok: 1, crc: crc32(u.buf), good: 1, src: 0, label: "FILE", data: u.buf };
    o({ t: "rom", ev: "e", ok: good ? 1 : 0, err: good ? 0 : 2 });
    if (good) o({ t: "romslots", s: G.slots.map((s, i) => [i, s.ok || 0, s.crc || 0, s.good || 0, s.src || 0, s.label || ""]) });
  } else if (p[1] === "g") {
    const s = G.slots[+p[2]]; o({ t: "rom", ev: "g", ok: s.ok ? 1 : 0, slot: +p[2], mtu: 247 });
    for (let off = 0; off < SIZE; off += 200) { const n = Math.min(200, SIZE - off); ctx.romOnBin([2, off >> 8, off & 255, ...s.data.subarray(off, off + n)]); }
    o({ t: "rom", ev: "dl", ok: 1, slot: +p[2], crc: s.crc });
  }
}
vm.createContext(ctx);
vm.runInContext(fs.readFileSync("rom_ui.js", "utf8") + "\nthis.romOnObj=romOnObj;this.romOnBin=romOnBin;this.romUpload=romUpload;this.romDownload=romDownload;this.romPicked=romPicked;this.ROM=ROM;this.romCrc32=romCrc32;this.romFixSum=romFixSum;romSave=(u,n)=>{this.__saved={u,n}};", ctx);
(async () => {
  const rnd = new Uint8Array(SIZE); for (let i = 0; i < SIZE; i++) rnd[i] = (i * 131 + (i >> 5) * 7) & 255; rnd[100] ^= 1;   // ทำให้ผลรวมไม่เป็น 0
  ok(ctx.romCrc32(rnd) === crc32(rnd), "CRC32 ตรงกับ zlib");
  const f = Uint8Array.from(rnd); ctx.romFixSum(f); let s = 0; for (const b of f) s += b; ok((s & 255) === 0, "ผลรวมไฟล์หลังแก้เช็คซัม = 0 (mod 256)");
  ok(!ctx.romFixSum(Uint8Array.from(f)), "ไฟล์ที่เช็คซัมถูกอยู่แล้วไม่ถูกแก้");
  await ctx.romPicked({ name: "bad.bin", arrayBuffer: async () => new ArrayBuffer(1000) }); ok(ctx.ROM.file === null && /64 KB/.test(ctx.ROM.msg), "ปฏิเสธไฟล์ขนาดไม่ใช่ 64 KB");
  await ctx.romPicked({ name: "tune.bin", arrayBuffer: async () => rnd.buffer.slice(0) }); ok(ctx.ROM.file && ctx.ROM.file.length === SIZE, "รับไฟล์ 64 KB");
  s = 0; for (const b of ctx.ROM.file) s += b; ok((s & 255) === 0 && /แก้เช็คซัม/.test(ctx.ROM.msg), "แก้เช็คซัมให้ไฟล์ที่เลือก");
  await ctx.romUpload(2); ok(/^✓/.test(ctx.ROM.msg) && G.slots[2].ok && G.slots[2].crc === ctx.ROM.crc, "ส่งไฟล์เข้าช่อง 2 สำเร็จ CRC ตรง");
  ok(Buffer.compare(Buffer.from(G.slots[2].data), Buffer.from(ctx.ROM.file)) === 0, "ไฟล์ในเกจตรงกับไฟล์ในมือถือทุกไบต์");
  G.dropAt = 4000; G.dropOnce = true; await ctx.romUpload(3);
  ok(/^✓/.test(ctx.ROM.msg) && G.slots[3].ok, "ชิ้นข้อมูลหาย 1 ชิ้น -> แอปส่งใหม่เองจนผ่าน CRC");
  ctx.ROM.slots = G.slots.map((x, i) => ({ n: i, ok: !!x.ok, crc: x.crc || 0, good: !!x.good, src: 0, label: x.label || "" }));
  await ctx.romDownload(2);
  ok(ctx.__saved && Buffer.compare(Buffer.from(ctx.__saved.u), Buffer.from(ctx.ROM.file)) === 0 && /slot2/.test(ctx.__saved.n), "ดึงไฟล์ช่อง 2 กลับมาครบ ตรงทุกไบต์");
  console.log(fails ? fails + " FAILED" : "ALL PASSED"); process.exit(fails ? 1 : 0);
})();
