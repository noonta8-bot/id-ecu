// ROM read/write for Honda K-Line ECUs.  GNU GPL v3.
// Protocol ported from TunerPro-HondaECU (honda_ecu.cpp / kline_worker.cpp), which is itself a port of
// HondaECU 3.3.0 by Ryan Hope.  Function names follow those files so the code can be compared line by line.
#include "rom.h"
#include "config.h"
#include "ecu.h"
#include <esp_partition.h>
#include <Preferences.h>
#include <ctype.h>

// K-Line primitives that live in ecu.cpp
void kDrain();
void kInit();

// ---------------------------------------------------------------- state
static const esp_partition_t* g_part = nullptr;
static Preferences            g_pf;

static volatile uint8_t  g_phase = ROM_IDLE, g_pct = 0, g_err = 0, g_ecuSt = 0, g_wait = 0;
struct Meta { bool ok, good; uint8_t src; uint32_t crc; char label[16]; };
static Meta g_meta[ROM_NSLOT];
static uint8_t g_upSlot = 1, g_srcSlot = 1, g_copyTo = 0;
// ความคืบหน้าจริง : ไบต์ที่ส่ง/รับแล้ว + ความเร็ววัดจากเวลาจริง
static volatile uint32_t g_bytes = 0, g_bps = 0, g_total = ROM_SIZE;   // g_total = จำนวนไบต์ที่ต้องส่งจริงในงานนี้ (อัดแบบข้ามบล็อกว่าง < 64 KB)
static volatile uint32_t g_tStart = 0, g_tEnd = 0; static volatile bool g_tRun = false;   // เวลาที่ใช้ในงาน (ms) : เริ่มตอนรับคำสั่ง จบตอน finish()
static volatile uint8_t  g_mode = 0, g_wpend = 0, g_wslot = 0;
static uint32_t g_pT0 = 0, g_pLastT = 0, g_pLastB = 0; static float g_pEma = 0;
static void progReset() { g_bytes = 0; g_bps = 0; g_pEma = 0; g_pT0 = g_pLastT = millis(); g_pLastB = 0; }
static void progSet(uint32_t b) {
  g_bytes = b;
  const uint32_t now = millis();
  if (now - g_pLastT >= 500 && b >= g_pLastB) {
    const float v = (float)(b - g_pLastB) * 1000.0f / (float)(now - g_pLastT);
    g_pEma = g_pEma > 0 ? g_pEma * 0.6f + v * 0.4f : v;
    g_bps = (uint32_t)g_pEma; g_pLastT = now; g_pLastB = b;
  }
}
static void progEnd() {                                             // จบงาน : ความเร็วเฉลี่ยทั้งงาน
  const uint32_t dt = millis() - g_pT0;
  if (g_bytes && dt) g_bps = (uint32_t)((uint64_t)g_bytes * 1000 / dt);
}
static volatile bool     g_recover = false;                              // งานอัดนี้เป็นโหมดกู้คืน
static volatile bool     g_reqRead = false, g_reqWrite = false, g_cancel = false, g_pastPoint = false;
static uint8_t           g_pw[14];
static bool              g_hasPw = false;
// SECURITY ACCESS มาตรฐาน (ASCII "HelloHowAreYou") : ใช้อัตโนมัติเมื่อไม่ได้ระบุรหัสเอง
static const uint8_t     ROM_DEF_PW[14] = {0x48, 0x65, 0x6C, 0x6C, 0x6F, 0x48, 0x6F, 0x77, 0x41, 0x72, 0x65, 0x59, 0x6F, 0x75};

// upload (slot 1)
static bool     g_upOpen = false;
static uint32_t g_upPos = 0;
static bool     g_upGap = false;
static uint8_t  g_upBuf[256];
static uint32_t g_upFill = 0;

static inline uint32_t slotBase(uint8_t n) { return (uint32_t)n * ROM_SIZE; }
static void metaSave(int n) {
  char k[4]; snprintf(k, sizeof k, "v%d", n); g_pf.putBool(k, g_meta[n].ok);
  k[0] = 'c'; g_pf.putUInt(k, g_meta[n].crc); k[0] = 'g'; g_pf.putBool(k, g_meta[n].good);
  k[0] = 'o'; g_pf.putUInt(k, g_meta[n].src); k[0] = 'l'; g_pf.putString(k, g_meta[n].label);
}
static void metaSet(int n, bool ok, bool good, uint8_t src, uint32_t crc) {
  g_meta[n].ok = ok; g_meta[n].good = good; g_meta[n].src = src; g_meta[n].crc = crc; metaSave(n);
}

// ---------------------------------------------------------------- helpers
static uint32_t crc32Upd(uint32_t c, const uint8_t* p, size_t n) {   // CRC32 มาตรฐาน (เหมือน zlib) ; เริ่มด้วย 0
  c = ~c;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
  }
  return ~c;
}
static uint8_t sum8h(const uint8_t* d, size_t n) {                  // checksum8bitHonda
  unsigned s = 0; for (size_t i = 0; i < n; i++) s += d[i];
  return (uint8_t)(((s ^ 0xFF) + 1) & 0xFF);
}
static uint8_t sum8(const uint8_t* d, size_t n) {                    // checksum8bit
  int s = 0; for (size_t i = 0; i < n; i++) s += d[i];
  return (uint8_t)(0xFF - ((s - 1) >> 8));
}
static bool slotCrcSum(uint32_t base, uint32_t* crc, uint8_t* sumH) {  // CRC32 + ผลรวมไบต์ทั้ง 64 KB (ผลรวม Honda ต้อง = 0)
  if (!g_part) return false;
  static uint8_t b[512];
  uint32_t c = 0; unsigned s = 0;
  for (uint32_t o = 0; o < ROM_SIZE; o += sizeof b) {
    if (esp_partition_read(g_part, base + o, b, sizeof b) != ESP_OK) return false;
    c = crc32Upd(c, b, sizeof b);
    for (size_t i = 0; i < sizeof b; i++) s += b[i];
  }
  *crc = c; *sumH = (uint8_t)(s & 0xFF);
  return true;
}

// ---------------------------------------------------------------- Honda frames over K-Line
struct Rep { uint8_t d[40]; uint8_t dl; uint8_t rml; };
static uint8_t g_tx[160], g_rx[320];
static uint32_t g_timeoutMs = 200;                                   // dev->timeout
static int      g_retries   = 3;                                     // dev->retries

static bool hOnce(const uint8_t* mt, uint8_t ml, const uint8_t* d, uint8_t dl, Rep* rep) {
  uint8_t n = 0;
  memcpy(g_tx, mt, ml); n = ml;
  g_tx[n++] = (uint8_t)(2 + ml + dl);
  if (dl) { memcpy(g_tx + n, d, dl); n += dl; }
  g_tx[n] = sum8h(g_tx, n); n++;
  kDrain();
  Serial2.write(g_tx, n);
  Serial2.flush();
#if K_HAS_ECHO
  const size_t echo = n;
#else
  const size_t echo = 0;
#endif
  size_t got = 0, need = echo + ml + 1;
  bool lenKnown = false;
  const uint32_t t0 = millis();
  for (;;) {
    while (Serial2.available() && got < sizeof g_rx) g_rx[got++] = (uint8_t)Serial2.read();
    if (!lenKnown && got >= need) {
      const uint8_t L = g_rx[need - 1];
      if (L < ml + 2u || echo + L > sizeof g_rx) return false;
      need = echo + L; lenKnown = true;
    }
    if (lenKnown && got >= need) break;
    if (millis() - t0 > g_timeoutMs) return false;
    delay(1);
  }
  if (echo && memcmp(g_rx, g_tx, echo) != 0) return false;
  const uint8_t* rb = g_rx + echo;
  const uint8_t L = rb[ml];
  if (sum8h(rb, L - 1) != rb[L - 1]) return false;
  bool valid = false;
  if (ml == 3)      valid = rb[0] == (mt[0] | 0x10) && rb[1] == (mt[1] | 0x10);
  else if (ml == 2) valid = rb[0] == mt[0] && rb[1] == mt[1];
  else if (ml == 1) valid = rb[0] == (mt[0] & 0x0F);
  if (!valid) return false;
  if (rep) {
    rep->rml = L;
    rep->dl = (uint8_t)(L - 2 - ml);
    memcpy(rep->d, rb + ml + 1, rep->dl < sizeof rep->d ? rep->dl : sizeof rep->d);
  }
  return true;
}
static bool hCmd(const uint8_t* mt, uint8_t ml, const uint8_t* d, uint8_t dl, Rep* rep = nullptr) {   // send_command
  for (int r = 0; r <= g_retries; r++) if (hOnce(mt, ml, d, dl, rep)) return true;
  return false;
}

// ---------------------------------------------------------------- ECU state (detect_ecu_state)
enum St : uint8_t { S_OFF = 0, S_UNKNOWN, S_OK, S_FLASH, S_SECURE, S_RECOVER_OLD, S_RECOVER_NEW };

static bool cmd1(uint8_t m, std::initializer_list<uint8_t> d, Rep* rep = nullptr) {
  uint8_t buf[24]; uint8_t n = 0; for (uint8_t b : d) if (n < sizeof buf) buf[n++] = b;
  return hCmd(&m, 1, buf, n, rep);
}
static bool cmd3(uint8_t a, uint8_t b, uint8_t c, std::initializer_list<uint8_t> d, Rep* rep = nullptr) {
  const uint8_t mt[3] = {a, b, c};
  uint8_t buf[24]; uint8_t n = 0; for (uint8_t x : d) if (n < sizeof buf) buf[n++] = x;
  return hCmd(mt, 3, buf, n, rep);
}

static St detect() {
  const int saved = g_retries; g_retries = 0;
  St st = S_OFF;
  kInit();                                                            // wake + ping (FE 04 72 8C) ตามที่เกจใช้อยู่แล้ว
  Rep rp;
  if (cmd1(0x72, {0x71, 0x00}, &rp)) {
    st = S_OK;
    if (rp.dl >= 7 && rp.d[5] == 0x00 && rp.d[6] == 0x00) {
      st = S_UNKNOWN;
      if (cmd1(0x7D, {0x01, 0x01, 0x03})) st = S_RECOVER_OLD;
      else if (cmd1(0x7B, {0x00, 0x01, 0x04})) st = S_RECOVER_NEW;
    }
  } else if (cmd1(0x7E, {0x01, 0x01, 0x00})) st = S_FLASH;
  else if (cmd3(0x82, 0x82, 0x10, {0x00})) st = S_SECURE;
  g_retries = saved;
  g_ecuSt = st;
  return st;
}
static int writeStatus() {                                            // get_write_status : -1 = ไม่ตอบ
  Rep rp;
  if (cmd1(0x7E, {0x01, 0x01, 0x00}, &rp) && rp.dl > 1) return rp.d[1];
  return -1;
}

// ---------------------------------------------------------------- พาร์ทิชัน
static bool slotErase(uint32_t base) { return g_part && esp_partition_erase_range(g_part, base, ROM_SIZE) == ESP_OK; }

static void finish(uint8_t err) {
  if (g_bytes && (g_phase == ROM_READ || g_phase == ROM_WRITE || g_phase == ROM_POST)) progEnd();   // สรุปความเร็วเฉลี่ยทั้งงาน
  g_tEnd = millis(); g_tRun = false;
  g_err = err;
  g_phase = err ? ROM_FAIL : ROM_DONE;
  g_pct = err ? g_pct : 100;
  g_reqRead = g_reqWrite = false; g_cancel = false; g_pastPoint = false; g_hasPw = false;
  memset(g_pw, 0, sizeof g_pw);
}
static bool waitOrCancel(uint32_t ms) {                                 // true = ถูกยกเลิก
  uint32_t t0 = millis();
  while (millis() - t0 < ms) { if (g_cancel && !g_pastPoint) return true; delay(20); }
  return g_cancel && !g_pastPoint;
}

// ---------------------------------------------------------------- อ่านรอม (read_flash)
static uint8_t doRead() {
  g_phase = ROM_WAIT_ECU; g_pct = 0;
  St st = S_OFF; bool pwSent = false;
  const uint32_t tStart = millis();
  for (;;) {
    if (g_cancel) return ROME_CANCEL;
    st = detect();
    if (st == S_SECURE) break;
    if (st == S_OK && g_hasPw && !pwSent) {                             // do_password : 27 E0 <7 ไบต์แรก> , 27 E0 <7 ไบต์หลัง>
      uint8_t a[8], b[8]; a[0] = b[0] = 0xE0;
      memcpy(a + 1, g_pw, 7); memcpy(b + 1, g_pw + 7, 7);
      const uint8_t m = 0x27;
      const bool p1 = hCmd(&m, 1, a, 8), p2 = hCmd(&m, 1, b, 8);
      pwSent = true;
      if (p1 && p2) continue;                                           // ตรวจสถานะใหม่ ควรเป็น SECURE
    }
    if (st == S_OK || st == S_FLASH || st == S_RECOVER_OLD || st == S_RECOVER_NEW) return ROME_NOT_SECURE;
    if (millis() - tStart > 120000UL) return ROME_NO_ECU;               // รอ ECU ติดไม่เกิน 2 นาที
    if (waitOrCancel(300)) return ROME_CANCEL;
  }

  g_phase = ROM_READ; progReset();
  if (!slotErase(slotBase(0))) return ROME_FLASH;
  metaSet(0, false, false, 1, 0);

  static uint8_t blk[1024]; size_t fill = 0; uint32_t written = 0;
  uint32_t done = 0; int fails = 0;
  while (done < ROM_SIZE) {
    if (g_cancel) return ROME_CANCEL;
    const uint32_t loc = ROM_START_ADDR + done;
    const uint8_t size = (uint8_t)((ROM_SIZE - done) < 12 ? (ROM_SIZE - done) : 12);
    const uint8_t d[4] = {(uint8_t)(loc >> 16), (uint8_t)loc, (uint8_t)(loc >> 8), size};   // format_read: [b2][b0][b1][size]
    Rep rp;
    if (cmd3(0x82, 0x82, 0x00, {d[0], d[1], d[2], d[3]}, &rp) && rp.rml == size + 5 && rp.dl >= size) {
      memcpy(blk + fill, rp.d, size); fill += size; done += size; fails = 0;
      if (fill > sizeof blk - 12) {                                      // เขียนลงแฟลชทีละ 1 KB (ตำแหน่งชิดขอบ 4 ไบต์)
        const size_t w = fill & ~3u;
        if (esp_partition_write(g_part, slotBase(0) + written, blk, w) != ESP_OK) return ROME_FLASH;
        written += w; memmove(blk, blk + w, fill - w); fill -= w;
      }
      g_pct = (uint8_t)((uint64_t)done * 100 / ROM_SIZE); progSet(done);
    } else if (++fails > 20) {
      return ROME_READ;                                                  // ECU เงียบ/ตอบผิดต่อเนื่อง : ไม่ลดขนาดอ่านแบบต้นฉบับ เพราะรู้ขนาดรอมแน่นอน
    }
  }
  if (fill) {                                                            // ท้ายไฟล์ (64 KB หาร 4 ลงตัว จึงไม่เหลือเศษที่ไม่ชิดขอบ)
    while (fill & 3u) blk[fill++] = 0xFF;
    if (esp_partition_write(g_part, slotBase(0) + written, blk, fill) != ESP_OK) return ROME_FLASH;
  }
  uint32_t crc; uint8_t sumH;
  if (!slotCrcSum(slotBase(0), &crc, &sumH)) return ROME_FLASH;
  metaSet(0, true, sumH == 0, 1, crc);
  if (g_copyTo >= 1 && g_copyTo < ROM_NSLOT) {                            // สำเนาไปช่องที่เลือก (flash -> flash)
    const uint8_t t = g_copyTo; static uint8_t cp[1024];
    metaSet(t, false, false, 1, 0);
    if (!slotErase(slotBase(t))) return ROME_FLASH;
    for (uint32_t o = 0; o < ROM_SIZE; o += sizeof cp) {
      if (esp_partition_read(g_part, slotBase(0) + o, cp, sizeof cp) != ESP_OK || esp_partition_write(g_part, slotBase(t) + o, cp, sizeof cp) != ESP_OK) return ROME_FLASH;
    }
    strlcpy(g_meta[t].label, "ECU", sizeof g_meta[t].label);
    metaSet(t, true, sumH == 0, 1, crc);
  }
  return ROME_NONE;
}

// ---------------------------------------------------------------- เขียนรอม (write_flash / do_erase / do_post_write)
static bool ecuErase() {                                                 // HondaECU::do_erase
  cmd1(0x7E, {0x01, 0x02});
  cmd1(0x7E, {0x01, 0x03, 0x00, 0x00});
  writeStatus();
  cmd1(0x7E, {0x01, 0x0B, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF});
  writeStatus();
  cmd1(0x7E, {0x01, 0x0E, 0x01, 0x90});
  delay(40);
  Rep rp;
  return cmd1(0x7E, {0x01, 0x04, 0xFF}, &rp) && rp.dl > 1 && rp.d[1] == 0x00;
}
static bool ecuPostWrite() {                                             // HondaECU::do_post_write
  Rep rp;
  cmd1(0x7E, {0x01, 0x08}); delay(500); writeStatus();
  cmd1(0x7E, {0x01, 0x09}); delay(500); writeStatus();
  cmd1(0x7E, {0x01, 0x0A}); delay(500); writeStatus();
  cmd1(0x7E, {0x01, 0x0C}); delay(500);
  if (writeStatus() == 0x0F) return cmd1(0x7E, {0x01, 0x0D}, &rp) && rp.dl > 1 && rp.d[1] == 0x0F;
  return false;
}

// ---- อัดแบบข้ามบล็อกที่ไม่ได้ใช้ : หลังลบ ECU ทุกไบต์เป็น 0xFF อยู่แล้ว บล็อกที่ไฟล์เป็น 0xFF ทั้งบล็อกไม่ต้องส่ง ----
static bool blankBlk(const uint8_t* p, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (p[i] != 0xFF) return false; return true; }
static bool scanSend(uint8_t slot, uint32_t ws, bool skip, uint32_t* nSend) {      // นับจำนวนบล็อกที่ต้องส่งจริง (บล็อกแรกและบล็อกสุดท้ายส่งเสมอ)
  const uint32_t maxi = ROM_SIZE / ws; uint32_t cnt = 0; uint8_t b[128];
  for (uint32_t i = 0; i < maxi; i++) {
    if (!skip || i == 0 || i + 1 == maxi) { cnt++; continue; }
    if (esp_partition_read(g_part, slotBase(slot) + i * ws, b, ws) != ESP_OK) return false;
    if (!blankBlk(b, ws)) cnt++;
  }
  *nSend = cnt; return true;
}
static uint8_t doWrite() {
  g_phase = ROM_WAIT_ECU; g_pct = 0; g_wait = 0;
  St st = S_OFF;
  const uint32_t tStart = millis();
  for (;;) {                                                              // รอ ECU ที่พร้อมเขียน
    if (g_cancel) return ROME_CANCEL;
    st = detect();
    if (st == S_OK || st == S_FLASH || st == S_RECOVER_OLD || st == S_RECOVER_NEW) break;
    if (st == S_SECURE) return ROME_STILL_SECURE;                         // โหมด SECURE (เหลือจากการดูด) เขียนไม่ได้ : ปิด-เปิดกุญแจแล้วอัดใหม่ (โปรโตคอลต้นฉบับไม่เขียนจากโหมดนี้)
    if (millis() - tStart > (g_recover ? 300000UL : 120000UL)) return ROME_NO_ECU;     // โหมดกู้คืนรอได้ 5 นาที (ปิด-เปิดกุญแจระหว่างรอได้)
    if (waitOrCancel(300)) return ROME_CANCEL;
  }
  // ---- do_init_write ----
  if (st == S_RECOVER_NEW) {
    cmd1(0x7B, {0x00, 0x02, 0x76, 0x03, 0x17});
    cmd1(0x7B, {0x00, 0x03, 0x75, 0x05, 0x13});
    cmd1(0x72, {0x00, 0xF1});
    if (waitOrCancel(1000)) return ROME_CANCEL;
    cmd1(0x27, {0x00, 0x01, 0x00});
    detect(); if (waitOrCancel(100)) return ROME_CANCEL;
  } else if (st != S_FLASH) {
    cmd1(0x7D, {0x01, 0x02, 0x50, 0x47, 0x4D});
    cmd1(0x7D, {0x01, 0x03, 0x2D, 0x46, 0x49});
    detect(); if (waitOrCancel(100)) return ROME_CANCEL;
  }
  if (waitOrCancel(100)) return ROME_CANCEL;

  // ---- คำนวณบล็อกที่ต้องส่งจริง (ก่อนลบ ECU : ถ้าอ่านหน่วยความจำเกจผิดพลาดจะได้หยุดก่อนที่ ECU จะถูกลบ) ----
  bool skipOn = g_pf.getUInt("skf", 0) < 2;                              // ECU ปฏิเสธการข้ามที่อยู่ซ้ำ 2 ครั้ง = เลิกข้าม (ส่งทุกบล็อกตามลำดับ)
  bool jumped = false, fellBack = false;
  { uint32_t nb = 0; if (!scanSend(g_srcSlot, 128, skipOn, &nb)) return ROME_FLASH; g_total = nb * 128; }
  // ---- do_erase(wait = 11) ----
  detect(); writeStatus();
  g_phase = ROM_WAIT_ERASE;
  for (int w = 11; w > 0; w--) {
    g_wait = (uint8_t)w; g_pct = (uint8_t)(w * 100 / 11);
    if (waitOrCancel(1000)) return ROME_CANCEL;
  }
  g_wait = 0;
  g_pastPoint = true;                                                     // จากจุดนี้ ECU ถูกลบ ห้ามยกเลิก
  g_wpend = 1; g_wslot = g_srcSlot; g_pf.putBool("wp", true); g_pf.putUInt("ws", g_srcSlot);   // จำไว้ว่าอัดค้าง (ล้างเมื่ออัดสำเร็จ)
  g_phase = ROM_ERASE; g_pct = 0;
  if (!ecuErase()) return ROME_ERASE;
  delay(2000);
  bool erased = false;
  for (int e = 0; e < 1200; e++) {
    g_pct = (uint8_t)(e >= 35 ? 100 : e * 100 / 35);
    delay(100);
    Rep rp;
    if (cmd1(0x7E, {0x01, 0x05}, &rp) && rp.dl > 1) {
      if (rp.d[1] == 0x00) { writeStatus(); erased = true; break; }
      if (rp.d[1] == 0xFA) return ROME_ERASE;
    } else break;
  }
  if (!erased) return ROME_ERASE;
  detect();

  // ---- write_flash ----
  g_phase = ROM_WRITE; g_pct = 0; progReset();
  const uint32_t offseti = ROM_START_ADDR / 16;
  uint32_t writesize = 128, z = writesize / 16, maxi = ROM_SIZE / writesize, i = 0;
  static uint8_t x[132];                                                 // start(2) + 128 ไบต์ + end(2)
  int32_t prev = -1; uint32_t sent = 0;                                  // prev = ดัชนีบล็อกล่าสุดที่ส่งสำเร็จ
  while (i < maxi) {
    const uint32_t start = offseti + z * i;
    const uint32_t end = (i + 1 == maxi) ? 0 : offseti + z * (i + 1);
    x[0] = (uint8_t)(start >> 8); x[1] = (uint8_t)start;
    if (esp_partition_read(g_part, slotBase(g_srcSlot) + i * writesize, x + 2, writesize) != ESP_OK) return ROME_FLASH;
    if (skipOn && i != 0 && i + 1 != maxi && blankBlk(x + 2, writesize)) { i++; continue; }   // บล็อกว่าง (0xFF ทั้งบล็อก) ไม่ต้องส่ง
    x[2 + writesize] = (uint8_t)(end >> 8); x[3 + writesize] = (uint8_t)end;
    const size_t xl = 4 + writesize;
    uint8_t fr[2 + 132 + 2] = {0x01, 0x06};
    memcpy(fr + 2, x, xl);
    fr[2 + xl] = sum8(x, xl);
    fr[3 + xl] = sum8h(x, xl);
    const uint8_t m = 0x7E; Rep rp; bool okb = false;
    if (hCmd(&m, 1, fr, (uint8_t)(xl + 4), &rp)) {
      okb = true;
      if (rp.rml == 7) {
        const int returned = rp.dl >= 4 ? (rp.d[2] << 8 | rp.d[3]) : -1;
        if (returned != (int)(offseti + z * (i + 1))) okb = false;
      }
    } else if (i == 0 && writesize == 128) {                              // ECU รุ่นที่รับได้ทีละ 64 ไบต์
      writesize = 64; z = writesize / 16; maxi = ROM_SIZE / writesize; skipOn = false; g_total = ROM_SIZE; continue;
    }
    if (!okb) {
      if (skipOn && (int32_t)i != prev + 1) {                             // ECU ไม่รับการข้ามที่อยู่ -> ส่งตามลำดับทุกบล็อกต่อจากบล็อกล่าสุดที่สำเร็จ
        skipOn = false; fellBack = true; g_pf.putUInt("skf", g_pf.getUInt("skf", 0) + 1);
        g_total = ROM_SIZE; sent = (uint32_t)(prev + 1); i = sent; continue;
      }
      return ROME_WRITE;
    }
    if ((int32_t)i != prev + 1) jumped = true;
    prev = (int32_t)i; sent++; i++;
    g_pct = (uint8_t)((uint64_t)sent * 100 / (g_total / writesize ? g_total / writesize : 1)); if (g_pct > 100) g_pct = 100;
    progSet(sent * writesize);
    if (i % 2 == 0 && writesize == 64) { cmd1(0x7E, {0x01, 0x07}); delay(200); }
  }
  if (jumped && !fellBack) g_pf.putUInt("skf", 0);                       // ECU รับการข้ามได้จริง : ล้างตัวนับปฏิเสธ
  g_phase = ROM_POST; g_pct = 100; g_bytes = g_total; progEnd();
  const bool okPost = ecuPostWrite();
  if (okPost) { g_wpend = 0; g_pf.putBool("wp", false); }             // อัดสำเร็จ : ล้างสถานะค้าง
  return okPost ? ROME_NONE : ROME_POST;
}

// ---------------------------------------------------------------- API
void romBegin() {
  g_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "rom");
  g_pf.begin("rom", false);
  g_wpend = g_pf.getBool("wp", false) ? 1 : 0; g_wslot = g_pf.getUInt("ws", 1);
  if (g_part && g_part->size >= ROM_NSLOT * ROM_SIZE) {
    for (int n = 0; n < ROM_NSLOT; n++) {
      char k[4]; snprintf(k, sizeof k, "v%d", n);
      g_meta[n].ok = g_pf.getBool(k, false);
      k[0] = 'c'; g_meta[n].crc = g_pf.getUInt(k, 0);
      k[0] = 'g'; g_meta[n].good = g_pf.getBool(k, false);
      k[0] = 'o'; g_meta[n].src = (uint8_t)g_pf.getUInt(k, 0);
      k[0] = 'l'; g_meta[n].label[0] = 0; g_pf.getString(k, g_meta[n].label, sizeof g_meta[n].label);
    }
  }
}
RomStatus romStatus() {
  RomStatus s;
  s.phase = g_phase; s.pct = g_pct; s.err = g_err; s.ecu = g_ecuSt; s.wait = g_wait;
  s.elapsed = g_tStart ? ((g_tRun ? millis() : g_tEnd) - g_tStart) / 1000 : 0;
  s.bytes = g_bytes; s.total = g_total; s.bps = g_bps; s.mode = g_mode; s.slot = g_srcSlot; s.wpend = g_wpend; s.wslot = g_wslot; s.rec = g_recover;
  s.bak = g_meta[0].ok; s.bakGood = g_meta[0].good; s.bakCrc = g_meta[0].crc;
  s.slots = 0; for (int n = 0; n < ROM_NSLOT; n++) if (g_meta[n].ok) s.slots |= (uint8_t)(1u << n);
  return s;
}
bool romBusy() { return g_reqRead || g_reqWrite || (g_phase >= ROM_WAIT_ECU && g_phase <= ROM_POST); }

bool romUpBegin(uint8_t slot, uint32_t size) {
  g_upOpen = false;
  if (slot < 1 || slot >= ROM_NSLOT || !g_part || g_part->size < ROM_NSLOT * ROM_SIZE || size != ROM_SIZE || romBusy()) return false;
  metaSet(slot, false, false, 0, 0);
  if (!slotErase(slotBase(slot))) return false;
  g_upSlot = slot;
  g_upPos = 0; g_upFill = 0; g_upGap = false; g_upOpen = true;
  return true;
}
bool romUpChunk(uint32_t off, const uint8_t* d, size_t n) {
  if (!g_upOpen || !d) return false;
  if (off != g_upPos + g_upFill || off + n > ROM_SIZE) { g_upGap = true; return false; }   // ข้อมูลไม่เรียงหรือเกิน : CRC ตอนจบจะไม่ผ่าน
  while (n) {
    const size_t take = n < sizeof g_upBuf - g_upFill ? n : sizeof g_upBuf - g_upFill;
    memcpy(g_upBuf + g_upFill, d, take); g_upFill += take; d += take; n -= take;
    if (g_upFill == sizeof g_upBuf) {
      if (esp_partition_write(g_part, slotBase(g_upSlot) + g_upPos, g_upBuf, sizeof g_upBuf) != ESP_OK) { g_upGap = true; return false; }
      g_upPos += sizeof g_upBuf; g_upFill = 0;
    }
  }
  return true;
}
int romUpEnd(uint32_t crc32) {
  if (!g_upOpen) return 1;
  g_upOpen = false;
  if (g_upGap || g_upPos != ROM_SIZE || g_upFill != 0) return 2;
  uint32_t crc; uint8_t sumH;
  if (!slotCrcSum(slotBase(g_upSlot), &crc, &sumH) || crc != crc32) return 2;
  if (sumH != 0) return 3;                                                // เช็คซัมรวมต้อง = 0 (แอปแก้ให้ก่อนส่ง)
  if (!g_meta[g_upSlot].label[0]) strlcpy(g_meta[g_upSlot].label, "FILE", sizeof g_meta[g_upSlot].label);
  metaSet(g_upSlot, true, true, 0, crc);
  return 0;
}

static bool battOk() {                                                    // ต้องเปิดกุญแจ (ECU ออนไลน์) และแบต >= ROM_MIN_BATT_V
  if (ecuState() != ECU_ONLINE) return false;
  EcuData d; ecuGet(d);
  return d.batt >= ROM_MIN_BATT_V;
}
bool romReadReq(const uint8_t* pw14, uint8_t copyTo) {
  if (ecuDemo() || !g_part || g_part->size < ROM_NSLOT * ROM_SIZE || romBusy() || copyTo >= ROM_NSLOT) return false;
  if (!battOk()) { g_tStart = g_tEnd = 0; g_tRun = false; g_err = ROME_LOW_BATT; g_phase = ROM_FAIL; return false; }
  g_copyTo = copyTo; g_recover = false;
  g_hasPw = true;                                                         // ไม่ระบุรหัส = ใช้รหัสมาตรฐานอัตโนมัติ
  memcpy(g_pw, pw14 ? pw14 : ROM_DEF_PW, sizeof g_pw);
  g_err = 0; g_pct = 0; g_cancel = false; g_pastPoint = false; g_phase = ROM_WAIT_ECU;
  g_tStart = millis(); g_tEnd = 0; g_tRun = true; g_mode = 1; g_bytes = 0; g_bps = 0; g_total = ROM_SIZE;
  g_reqRead = true;
  return true;
}
static bool writeReq(uint8_t slot, uint32_t fileCrc, bool recover) {
  if (ecuDemo() || !g_part || g_part->size < ROM_NSLOT * ROM_SIZE || romBusy()) return false;
  if (slot >= ROM_NSLOT) { g_tStart = g_tEnd = 0; g_tRun = false; g_err = ROME_PARAM; g_phase = ROM_FAIL; return false; }
  // ไม่บังคับให้มีไฟล์สำรองจาก ECU ก่อนอีกต่อไป (ผู้ใช้ตัดสินใจเอง : ลบของเดิมแล้วอัดไฟล์ใหม่ได้ทันที)
  if (!g_meta[slot].ok || !g_meta[slot].good || fileCrc != g_meta[slot].crc) { g_tStart = g_tEnd = 0; g_tRun = false; g_err = ROME_BAD_FILE; g_phase = ROM_FAIL; return false; }
  if (!recover && !battOk()) { g_tStart = g_tEnd = 0; g_tRun = false; g_err = ROME_LOW_BATT; g_phase = ROM_FAIL; return false; }   // กู้คืน : ECU ตายจึงไม่รู้แรงดันแบต -> ไม่เช็ค (ผู้ใช้ต้องใช้แบตเต็ม/ไฟนิ่งเอง)
  g_recover = recover;
  g_srcSlot = slot;
  g_err = 0; g_pct = 0; g_cancel = false; g_pastPoint = false; g_phase = ROM_WAIT_ECU;
  g_tStart = millis(); g_tEnd = 0; g_tRun = true; g_mode = 2; g_bytes = 0; g_bps = 0; g_total = ROM_SIZE;
  g_reqWrite = true;
  return true;
}
bool romWriteReq(uint8_t slot, uint32_t fileCrc) { return writeReq(slot, fileCrc, false); }
bool romRecoverReq(uint8_t slot, uint32_t fileCrc) { return writeReq(slot, fileCrc, true); }
void romCancel() { if (!g_pastPoint) g_cancel = true; }
bool romWants() { return g_reqRead || g_reqWrite; }

void romRun() {
  uint8_t err;
  if (g_reqRead) err = doRead();
  else if (g_reqWrite) err = doWrite();
  else return;
  finish(err);
}

bool romSlotInfo(uint8_t n, RomSlot* o) {
  if (n >= ROM_NSLOT || !o) return false;
  o->ok = g_meta[n].ok; o->good = g_meta[n].good; o->src = g_meta[n].src; o->crc = g_meta[n].crc;
  strlcpy(o->label, g_meta[n].label, sizeof o->label);
  return true;
}
bool romSetLabel(uint8_t n, const char* l) {
  if (n >= ROM_NSLOT || !l || romBusy()) return false;
  size_t k = 0;
  for (; l[k] && k < sizeof g_meta[n].label - 1; k++) {
    char c = l[k];
    g_meta[n].label[k] = (isalnum((unsigned char)c) || c == ' ' || c == '_' || c == '.' || c == '-') && (unsigned char)c < 128 ? c : '_';
  }
  g_meta[n].label[k] = 0; metaSave(n);
  return true;
}
bool romDelete(uint8_t n) {
  if (n < 1 || n >= ROM_NSLOT || romBusy()) return false;
  g_meta[n].label[0] = 0; metaSet(n, false, false, 0, 0);
  return slotErase(slotBase(n));                                         // ลบจริง : ล้างข้อมูล 64 KB ของช่องนั้นด้วย (ไม่ใช่แค่ทำเครื่องหมาย)
}
size_t romDumpRead(uint8_t n, uint32_t off, uint8_t* out, size_t len) {
  if (n >= ROM_NSLOT || !g_part || !g_meta[n].ok || off >= ROM_SIZE) return 0;
  if (off + len > ROM_SIZE) len = ROM_SIZE - off;
  return esp_partition_read(g_part, slotBase(n) + off, out, len) == ESP_OK ? len : 0;
}
