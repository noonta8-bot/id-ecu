#include "mobile.h"
#include "ui.h"
#include "ecu.h"
#include "map.h"
#include "config.h"
#if MOBILE_WEB_UI
#include "web_index.h"
#endif
#include "ota_page.h"
#include "ble.h"
#include "splash_img.h"
#include "rom.h"
#include "ota.h"
#include "fwinfo.h"
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Preferences.h>
#include <stdarg.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

// ---------------- สถานะที่ใช้ร่วมกัน ----------------
static volatile int      g_clients = 0;       // จำนวนมือถือที่ต่ออยู่
static volatile bool     g_enabled = false;   // เปิด Wi-Fi ของเกจไหม (จำใน flash ; ค่าเริ่มต้นปิด — ใช้บลูทูธเป็นหลัก)
static volatile float    g_kmh = 0;           // ความเร็ว GPS ล่าสุดจากมือถือ
static volatile uint32_t g_kmhT = 0;          // เวลาที่รับ (0 = ไม่มีสัญญาณ GPS)
static volatile float    g_fKmh = 0;          // ความเร็วจากพิกัดใหม่ล่าสุด ("F kmh") ใช้จับเวลาหน้า DISTANCE
static volatile uint32_t g_fT = 0, g_fSeq = 0;
static volatile int      g_satVis = -1, g_satUsed = -1, g_satAcc = -1;   // สถานะดาวเทียม ("G ...")
static volatile float    g_satCn0 = 0;
static volatile uint32_t g_satT = 0;

enum EvType : uint8_t { EV_SET, EV_CMD };
struct Ev { uint8_t t; int16_t a, b; };
static QueueHandle_t g_evq = nullptr;         // มือถือ (task เครือข่าย) -> UI (loop)

static WebServer        g_http(80);
static WebSocketsServer g_ws(81);
static Preferences      g_pref;
static bool             g_netUp = false;

// คีย์ตั้งค่าที่มือถือสั่งได้ (ลำดับต้องตรงกับที่ uiRemoteSet รู้จัก)
static const char* const KEYS[] = {"bri", "lang", "veh", "demo", "ecu", "tOn", "tC", "sOn", "sR", "rec", "spd", "mc", "ms"};
constexpr int NKEYS = sizeof(KEYS) / sizeof(KEYS[0]);

// ---------------- API ----------------
int  mobileWifiClients() { return g_clients; }
int  mobileBleClients() { return bleConnected() ? 1 : 0; }
int  mobileClients() { return g_clients + (bleConnected() ? 1 : 0); }
bool mobileEnabled() { return g_enabled; }
void mobileSetEnabled(bool on) {
  g_enabled = on;
  g_pref.putBool("wf", on);
}
bool mobileSpeed(float& kmh) {
  uint32_t t = g_kmhT;
  if (!t || (int32_t)(millis() - t) > 8000) return false;       // ค้างค่าล่าสุด 8 วินาที (GPS มือถือบางครั้งหน่วง/ขาดช่วงสั้น ๆ)
  kmh = g_kmh;
  return true;
}

bool mobileSat(MobSat& s) {
  uint32_t t = g_satT;
  if (!t || (int32_t)(millis() - t) > 5000) return false;
  s.vis = g_satVis; s.used = g_satUsed; s.acc = g_satAcc; s.cn0 = g_satCn0;
  return true;
}
bool mobileFix(float& kmh, uint32_t& tms, uint32_t& seq) {
  uint32_t t = g_fT;
  if (!t) return false;
  kmh = g_fKmh; tms = t; seq = g_fSeq;
  return true;
}

static void postEv(uint8_t t, int a = 0, int b = 0) {
  if (!g_evq) return;
  Ev e = {t, (int16_t)a, (int16_t)b};
  xQueueSend(g_evq, &e, 0);
}

// ---------------- ตัวช่วยประกอบ JSON ----------------
static char g_tx[10240];                       // บัฟเฟอร์ส่งออก (ใช้เฉพาะใน task เครือข่าย)
struct Out {
  char* b; size_t cap, n;
  Out(char* buf, size_t c) : b(buf), cap(c), n(0) { b[0] = 0; }
  void f(const char* fmt, ...) {
    if (n + 1 >= cap) return;
    va_list ap; va_start(ap, fmt);
    int w = vsnprintf(b + n, cap - n, fmt, ap);
    va_end(ap);
    if (w < 0) return;
    n += ((size_t)w < cap - n) ? (size_t)w : (cap - n - 1);
  }
};

static int ecuStateCode() {
  switch (ecuState()) { case ECU_ONLINE: return 2; case ECU_CONNECTING: return 1; case ECU_DEMO: return 3; default: return 0; }
}

// ค่าสดจาก ECU (ส่งถี่)
static size_t buildLive(char* buf, size_t cap) {
  EcuData d; ecuGet(d);
  UiInfo u; uiGetInfo(u);
  Out o(buf, cap);
  o.f("{\"t\":\"d\",\"s\":%d,\"rpm\":%u,\"tps\":%.1f,\"tv\":%.2f,\"eot\":%.1f,\"bat\":%.1f,\"inj\":%.2f,\"duty\":%.1f,"
      "\"spk\":%.1f,\"lt\":%.3f,\"st\":%.3f,\"md\":%u,\"o2\":%.2f,\"af\":%.1f,\"nt\":%d,\"scs\":%d,\"pmp\":%d,"
      "\"bn\":%d,\"ta\":%d,\"sa\":%d",
      ecuStateCode(), (unsigned)d.rpm, d.tpsPct, d.tpsV, d.eotC, d.batt, d.injMs, d.injDuty,
      d.spark, d.ltft, d.stft, (unsigned)d.mode, d.o2V, d.afr, d.neutral ? 1 : 0, d.scsOn ? 1 : 0, d.pump ? 1 : 0,
      u.bounce ? 1 : 0, u.tempAct ? 1 : 0, u.shiftAct ? 1 : 0);
  if (d.hasIat)   o.f(",\"iat\":%.1f", d.iatC);
  if (d.hasMap)   o.f(",\"map\":%.1f", d.mapKpa);
  if (d.hasSpeed) o.f(",\"spd\":%.0f", d.speed);
  o.f("}");
  return o.n;
}

// ค่าสดแบบไบนารี 35 ไบต์ (big-endian) สำหรับบลูทูธ — ข้อมูลเดียวกับ buildLive แต่เล็กกว่า ~10 เท่า (ส่งได้เสถียรแม้ MTU เล็ก)
//  0:0x01  1:state  2-3:rpm  4-5:tps*10  6-7:tpsV*100  8-9:eot*10(i16)  10-11:bat*10  12-13:inj*100  14-15:duty*10
//  16-17:spark*10(i16)  18-19:ltft*1000  20-21:stft*1000  22:mode  23-24:o2*1000  25-26:afr*10
//  27-28:flags(bit0 neutral,1 scs,2 pump,3 bounce,4 tempAct,5 shiftAct,6 hasIat,7 hasMap,8 hasSpeed)  29-30:iat*10(i16)  31-32:map*10  33-34:speed
static inline uint16_t q16(float v, float k) { float x = v * k + 0.5f; if (x < 0) x = 0; if (x > 65535) x = 65535; return (uint16_t)x; }
static inline uint16_t qi16(float v, float k) { long x = lroundf(v * k); if (x < -32768) x = -32768; if (x > 32767) x = 32767; return (uint16_t)(int16_t)x; }
static size_t buildLiveBin(uint8_t* b) {
  EcuData d; ecuGet(d);
  UiInfo u; uiGetInfo(u);
  auto w = [&](int i, uint16_t v) { b[i] = (uint8_t)(v >> 8); b[i + 1] = (uint8_t)v; };
  b[0] = 0x01; b[1] = (uint8_t)ecuStateCode();
  w(2, d.rpm); w(4, q16(d.tpsPct, 10)); w(6, q16(d.tpsV, 100)); w(8, qi16(d.eotC, 10)); w(10, q16(d.batt, 10));
  w(12, q16(d.injMs, 100)); w(14, q16(d.injDuty, 10)); w(16, qi16(d.spark, 10)); w(18, q16(d.ltft, 1000)); w(20, q16(d.stft, 1000));
  b[22] = (uint8_t)d.mode; w(23, q16(d.o2V, 1000)); w(25, q16(d.afr, 10));
  uint16_t fl = (d.neutral ? 1 : 0) | (d.scsOn ? 2 : 0) | (d.pump ? 4 : 0) | (u.bounce ? 8 : 0) | (u.tempAct ? 16 : 0) | (u.shiftAct ? 32 : 0)
              | (d.hasIat ? 64 : 0) | (d.hasMap ? 128 : 0) | (d.hasSpeed ? 256 : 0);
  w(27, fl); w(29, d.hasIat ? qi16(d.iatC, 10) : 0); w(31, d.hasMap ? q16(d.mapKpa, 10) : 0); w(33, d.hasSpeed ? q16(d.speed, 1) : 0);
  return 35;
}

// สถานะ/ค่าตั้งของเกจ (ส่งทุก 1 วินาที)
static size_t buildStatus(char* buf, size_t cap) {
  EcuData d; ecuGet(d);
  UiInfo u; uiGetInfo(u);
  char id[48]; ecuIdText(d, id, sizeof id);
  char idh[12]; ecuIdHex(d, idh, sizeof idh);
  Out o(buf, cap);
  o.f("{\"t\":\"s\",\"rate\":%.1f,\"err\":%lu,\"id\":\"%s\",\"idh\":\"%s\",\"fl\":%d,\"veh\":%u,\"lang\":%u,\"bri\":%u,"
      "\"tOn\":%d,\"tC\":%u,\"sOn\":%d,\"sR\":%u,\"rec\":%d,\"cells\":%lu,\"pts\":%lu,\"spd\":%u,"
      "\"demo\":%d,\"ecuOn\":%d,\"heap\":%lu,\"up\":%lu,\"cl\":%d,\"ssid\":\"%s\",\"fw\":\"%s\",\"env\":\"%s\",\"lcd\":\"%s\",\"brd\":\"%s\",\"wf\":%d,\"bt\":%d,\"hid\":%d,\"hidn\":%d,\"bnd\":%d,\"enc\":%d,\"spl\":%d,\"mtu\":%d}",
      ecuRateHz(), (unsigned long)ecuErrors(), d.hasId ? id : "--", idh, d.hasFlash ? (int)d.flashCount : -1,
      (unsigned)ecuProfile(), (unsigned)u.lang, (unsigned)u.bri,
      u.tempOn ? 1 : 0, (unsigned)u.tempC, u.shiftOn ? 1 : 0, (unsigned)u.shiftRpm, u.rec ? 1 : 0,
      (unsigned long)mapCells(), (unsigned long)mapPoints(), (unsigned)u.spdSrc,
      ecuDemo() ? 1 : 0, ecuEnabled() ? 1 : 0, (unsigned long)ESP.getFreeHeap(), (unsigned long)(millis() / 1000),
      (int)g_clients, MOBILE_SSID, FW_VERSION, FW_ENV, FW_LCD, FW_BOARD, g_netUp ? 1 : 0, bleConnected() ? 1 : 0,
      bleHidOn() ? 1 : 0, bleHidNext() ? 1 : 0, bleBondCount(), bleLinkSecure() ? 1 : 0, splashImgExists() ? 1 : 0, bleMtu());
  return o.n;
}

// รหัสความผิดปกติ (ตอบ "Q d")
static void dtcArr(Out& o, const DtcList& L) {
  o.f("[");
  for (uint8_t i = 0; i < L.count; i++) {
    char code[8]; const char* desc = "";
    dtcFormat(L.code[i], code, &desc);
    o.f("%s{\"v\":%u,\"c\":\"%s\",\"d\":\"%s\"}", i ? "," : "", (unsigned)L.code[i], code, desc);
  }
  o.f("]");
}
static size_t buildDtc(char* buf, size_t cap) {
  DtcInfo di; ecuGetDtc(di);
  Out o(buf, cap);
  o.f("{\"t\":\"dtc\",\"valid\":%d,\"rd\":%d,\"cl\":%d,\"rs\":%d,\"cur\":", di.valid ? 1 : 0,
      (int)ecuDtcStatus(), (int)ecuClearStatus(), (int)ecuResetStatus());
  dtcArr(o, di.cur);
  o.f(",\"his\":");
  dtcArr(o, di.hist);
  o.f("}");
  return o.n;
}

// ตาราง AF/INJ/IGT แบบย่อ 23x16 : RPM 1000..12000 ทุก 500 x TPS (ค่าดิบ ECU) 0..75 ทุก 5 : รวมช่องละเอียดของเกจเป็นช่วง ๆ
constexpr int MAP_NR = 23, MAP_NC = 16;
static inline int dispRpm(int i) { return 1000 + i * 500; }
static inline float dispTps(int j) { return j * 5.0f; }
static size_t buildMap(char* buf, size_t cap) {
  int r0[MAP_NR], r1[MAP_NR], c0[MAP_NC], c1[MAP_NC];
  for (int i = 0; i < MAP_NR; i++) { r0[i] = 9999; r1[i] = -1; }
  for (int j = 0; j < MAP_NC; j++) { c0[j] = 9999; c1[j] = -1; }
  for (int r = 0; r < MAP_ROWS; r++) {                       // แถว RPM ของเกจ -> แถวที่ใกล้ที่สุดในตารางแสดงผล
    int rpm = MAP_RPM_MIN + r * MAP_RPM_STEP, best = 0, bd = 99999;
    for (int i = 0; i < MAP_NR; i++) { int d = abs(rpm - dispRpm(i)); if (d < bd) { bd = d; best = i; } }
        if (r < r0[best]) r0[best] = r;
    if (r > r1[best]) r1[best] = r;
  }
  for (int c = 0; c < MAP_COLS; c++) {                       // คอลัมน์ TPS (ค่าดิบ ECU 0-72.5) -> คอลัมน์ที่ใกล้ที่สุด
    float pct = MAP_TPS_AXIS[c]; int best = 0; float bd = 1e9f;
    for (int i = 0; i < MAP_NC; i++) { float d = fabsf(pct - dispTps(i)); if (d < bd) { bd = d; best = i; } }
    if (c < c0[best]) c0[best] = c;
    if (c > c1[best]) c1[best] = c;
  }
  static MapAgg A[MAP_NR][MAP_NC];
  for (int i = 0; i < MAP_NR; i++)
    for (int j = 0; j < MAP_NC; j++) {
      if (r1[i] < 0 || c1[j] < 0) A[i][j] = MapAgg();
      else mapAggregate(r0[i], r1[i], c0[j], c1[j], A[i][j]);
    }
  Out o(buf, cap);
  o.f("{\"t\":\"map\",\"cells\":%lu,\"pts\":%lu,\"rec\":%d,\"rows\":[", (unsigned long)mapCells(), (unsigned long)mapPoints(), mapReady() ? 1 : 0);
  for (int i = 0; i < MAP_NR; i++) o.f("%s%d", i ? "," : "", dispRpm(i));
  o.f("],\"cols\":[");
  for (int j = 0; j < MAP_NC; j++) o.f("%s%.0f", j ? "," : "", dispTps(j));
  const char* names[4] = {"afr", "inj", "igt", "n"};
  for (int k = 0; k < 4; k++) {
    o.f("],\"%s\":[", names[k]);
    for (int i = 0; i < MAP_NR; i++)
      for (int j = 0; j < MAP_NC; j++) {
        const MapAgg& a = A[i][j];
        if (k == 3) o.f("%s%u", (i || j) ? "," : "", (unsigned)a.cnt);
        else if (!a.cnt) o.f("%s0", (i || j) ? "," : "");
        else o.f("%s%.*f", (i || j) ? "," : "", k == 0 ? 1 : 2, a.v[k]);
      }
  }
  o.f("]}");
  return o.n;
}

// ---------------- ROM : สถานะงานอ่าน/เขียนรอม ----------------
static bool g_dlOn = false; static uint8_t g_dlSlot = 0; static uint32_t g_dlPos = 0, g_dlT = 0;
static uint8_t g_dlNum = BLE_SRC;                                  // ผู้รับไฟล์ที่ดึง : BLE_SRC = บลูทูธ ; อื่น ๆ = เลขไคลเอนต์ WebSocket (Wi-Fi)
static size_t buildRom(char* b, size_t cap) {
  const RomStatus r = romStatus();
  Out o(b, cap);
  o.f("{\"t\":\"rom\",\"ph\":%u,\"pct\":%u,\"err\":%u,\"ecu\":%u,\"bak\":%u,\"bg\":%u,\"sl\":%u,\"w\":%u,\"bc\":%lu,\"el\":%lu}",
      r.phase, r.pct, r.err, r.ecu, r.bak, r.bakGood, r.slots, r.wait, (unsigned long)r.bakCrc, (unsigned long)r.elapsed);
  return o.n;
}
static size_t buildSlots(char* b, size_t cap) {                                     // {"t":"romslots","s":[[ช่อง,มี,CRC,เช็คซัมดี,ที่มา(0แอป 1ECU),"ชื่อ"],...]}
  Out o(b, cap);
  o.f("{\"t\":\"romslots\",\"s\":[");
  for (uint8_t n = 0; n < ROM_NSLOT; n++) {
    RomSlot sl; romSlotInfo(n, &sl);
    o.f("%s[%u,%u,%lu,%u,%u,\"%s\"]", n ? "," : "", n, sl.ok, (unsigned long)sl.crc, sl.good, sl.src, sl.label);
  }
  o.f("]}");
  return o.n;
}
static bool hexPw(const char* h, uint8_t* out) {                                   // 28 ตัวอักษร hex -> 14 ไบต์
  for (int i = 0; i < 14; i++) {
    int v = 0;
    for (int k = 0; k < 2; k++) {
      char c = h[i * 2 + k]; int d;
      if (c >= '0' && c <= '9') d = c - '0'; else if (c >= 'a' && c <= 'f') d = c - 'a' + 10; else if (c >= 'A' && c <= 'F') d = c - 'A' + 10; else return false;
      v = v * 16 + d;
    }
    out[i] = (uint8_t)v;
  }
  return true;
}

// ---------------- WebSocket : รับคำสั่งจากมือถือ (ข้อความธรรมดา) ----------------
static void sendTo(uint8_t num, size_t n) {
  if (!n) return;
  if (num == BLE_SRC) bleSend((const uint8_t*)g_tx, n);                     // ตอบกลับทางบลูทูธ
  else g_ws.sendTXT(num, (const char*)g_tx, n);
}

static void onText(uint8_t num, const char* s) {
  while (*s == ' ') s++;
  switch (s[0]) {
    case 'S': { float v = atof(s + 1); if (v < 0 || v > 400) { g_kmhT = 0; } else { g_kmh = v; g_kmhT = millis() | 1; } } break;
    case 'F': { float v = atof(s + 1); if (v >= 0 && v <= 400) { g_fKmh = v; g_kmh = v; g_kmhT = millis() | 1; g_fT = millis() | 1; g_fSeq = g_fSeq + 1; } } break;   // พิกัดใหม่ (ใช้จับเวลา)
    case 'G': {                                                                          // สถานะดาวเทียม: "G เจอ ใช้ cn0x10 acc"
      int vis = -1, used = -1, cn = 0, acc = -1;
      if (sscanf(s + 1, "%d %d %d %d", &vis, &used, &cn, &acc) >= 2) { g_satVis = vis; g_satUsed = used; g_satCn0 = cn / 10.0f; g_satAcc = acc; g_satT = millis() | 1; }
    } break;
    case 'Q': {
      const char* q = s + 1; while (*q == ' ') q++;
      if (*q == 'd')      sendTo(num, buildDtc(g_tx, sizeof g_tx));
      else if (*q == 'm') sendTo(num, buildMap(g_tx, sizeof g_tx));
      else if (*q == 's') sendTo(num, buildStatus(g_tx, sizeof g_tx));
    } break;
    case 'W': { int v = atoi(s + 1); mobileSetEnabled(v != 0); } break;                // เปิด/ปิด Wi-Fi ของเกจ (ใช้ตอนอัปเดต OTA)
    case 'H': {                                                                         // โปรไฟล์บลูทูธ: "H 1|0" เปิด/ปิด HID (มีผลหลังรีสตาร์ต) ; "H c" ลืมการจับคู่ทั้งหมด ; "H r" รีสตาร์ตเกจ
      const char* q = s + 1; while (*q == ' ') q++;
      if (*q == '1' || *q == '0') { bleSetHid(*q == '1'); sendTo(num, buildStatus(g_tx, sizeof g_tx)); }
      else if (*q == 'c') { bleForgetAll(); sendTo(num, buildStatus(g_tx, sizeof g_tx)); }
      else if (*q == 'r') postEv(EV_CMD, 'R', 0);
    } break;
    case 'I': {                                                                         // โลโก้หน้าบูต: "I b <ขนาด>" เริ่มรับภาพ ; "I e <ผลรวมไบต์>" จบ+บันทึก ; "I d" ลบ (กลับเป็นโลโก้เดิม)
      const char* q = s + 1; while (*q == ' ') q++;
      int n = 0;
      if (*q == 'b')      { bool ok = splashImgBegin((uint32_t)strtoul(q + 1, nullptr, 10)); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"img\",\"ev\":\"b\",\"ok\":%d,\"mtu\":%d}", ok ? 1 : 0, bleMtu()); }
      else if (*q == 'e') { int r = splashImgEnd((uint32_t)strtoul(q + 1, nullptr, 10)); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"img\",\"ev\":\"e\",\"ok\":%d,\"err\":%d}", r == 0 ? 1 : 0, r); }
      else if (*q == 'd') { bool ok = splashImgDelete(); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"img\",\"ev\":\"d\",\"ok\":%d}", ok ? 1 : 0); }
      if (n > 0) sendTo(num, (size_t)n);
    } break;
    case 'R': {                                                                         // รอม ECU (ช่อง 0 = สำรองจาก ECU, 1-4 = ไฟล์ผู้ใช้)
      // "R u <ช่อง> 65536" เริ่มรับไฟล์ ; "R e <crc32>" จบรับ ; "R r [ช่อง] [รหัส 28 hex]" ดูด (+สำเนาไปช่อง) ; "R w <ช่อง> <crc32>" อัด
      // "R x" ยกเลิก ; "R g <ช่อง>" ดึงไฟล์ ; "R n <ช่อง> <ชื่อ>" ตั้งชื่อ ; "R d <ช่อง>" ลบ ; "R l" รายการช่อง ; "R s" สถานะ
      const char* q = s + 1; while (*q == ' ') q++;
      int n = 0; char* e = nullptr;
      const char* a = q + 1; while (*a == ' ') a++;
      if (*q == 'u')      { unsigned sl = (unsigned)strtoul(a, &e, 10); bool ok = romUpBegin((uint8_t)sl, (uint32_t)strtoul(e, nullptr, 10)); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"u\",\"ok\":%d,\"mtu\":%d}", ok ? 1 : 0, bleMtu()); }
      else if (*q == 'e') { int r = romUpEnd((uint32_t)strtoul(a, nullptr, 10)); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"e\",\"ok\":%d,\"err\":%d}", r == 0 ? 1 : 0, r); if (r == 0) { sendTo(num, (size_t)n); n = (int)buildSlots(g_tx, sizeof g_tx); } }
      else if (*q == 'r') { uint8_t pw[14]; unsigned cp = 0; const char* h = a;
        const char* sp = h; while (*sp && *sp != ' ') sp++;
        if (*h && (sp - h) <= 2) { cp = (unsigned)strtoul(h, &e, 10); h = e; while (*h == ' ') h++; }          // คำแรกสั้น (<=2 ตัว) = เลขช่อง
        bool okPw = *h ? (strlen(h) >= 28 && hexPw(h, pw)) : true;
        bool ok = okPw && romReadReq(*h ? pw : nullptr, (uint8_t)cp);
        n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"r\",\"ok\":%d}", ok ? 1 : 0); }
      else if (*q == 'w') { unsigned sl = (unsigned)strtoul(a, &e, 10); bool ok = romWriteReq((uint8_t)sl, (uint32_t)strtoul(e, nullptr, 10)); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"w\",\"ok\":%d}", ok ? 1 : 0); }
      else if (*q == 'x') { romCancel(); n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"x\",\"ok\":1}"); }
      else if (*q == 'g') { unsigned sl = (unsigned)strtoul(a, nullptr, 10); RomSlot si; bool ok = romSlotInfo((uint8_t)sl, &si) && si.ok && !romBusy();
        if (ok) { g_dlSlot = (uint8_t)sl; g_dlPos = 0; g_dlT = 0; g_dlNum = num; g_dlOn = true; }
        n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"g\",\"ok\":%d,\"slot\":%u,\"mtu\":%d}", ok ? 1 : 0, sl, bleMtu()); }
      else if (*q == 'n') { unsigned sl = (unsigned)strtoul(a, &e, 10); while (*e == ' ') e++; bool ok = romSetLabel((uint8_t)sl, e); if (ok) { sendTo(num, (size_t)snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"n\",\"ok\":1}")); n = (int)buildSlots(g_tx, sizeof g_tx); } else n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"n\",\"ok\":0}"); }
      else if (*q == 'd') { bool ok = romDelete((uint8_t)strtoul(a, nullptr, 10)); if (ok) n = (int)buildSlots(g_tx, sizeof g_tx); else n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"d\",\"ok\":0}"); }
      else if (*q == 'l') n = (int)buildSlots(g_tx, sizeof g_tx);
      else if (*q == 's') n = (int)buildRom(g_tx, sizeof g_tx);
      if (n > 0) sendTo(num, (size_t)n);
    } break;
    case 'C': {
      const char* q = s + 1; while (*q == ' ') q++;
      if (*q == 'r' || *q == 'c' || *q == 'e' || *q == 'n') postEv(EV_CMD, *q, 0);
    } break;
    case 'P': {
      char k[8]; int v = 0;
      if (sscanf(s + 1, " %7s %d", k, &v) >= 1)
        for (int i = 0; i < NKEYS; i++) if (!strcmp(k, KEYS[i])) { postEv(EV_SET, i, v); break; }
    } break;
    default: break;
  }
}
static void onWsEvent(uint8_t num, WStype_t type, uint8_t* p, size_t len) {
  switch (type) {
    case WStype_CONNECTED:
      g_ws.sendTXT(num, "{\"t\":\"hello\",\"v\":2}");
      g_clients = g_clients + 1;
      sendTo(num, buildStatus(g_tx, sizeof g_tx));
      break;
    case WStype_DISCONNECTED:
      if (g_dlOn && g_dlNum == num) g_dlOn = false;
      if (g_clients > 0) g_clients = g_clients - 1;
      if (g_clients == 0 && !bleConnected()) { g_kmhT = 0; g_satT = 0; g_fT = 0; }
      break;
    case WStype_TEXT: {
      char buf[48]; size_t n = len < sizeof buf - 1 ? len : sizeof buf - 1;
      memcpy(buf, p, n); buf[n] = 0;
      onText(num, buf);
    } break;
    case WStype_BIN:                                                                    // ไฟล์ไบนารีทาง Wi-Fi : [แท็ก][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...] (แท็กเดียวกับบลูทูธ)
      if (len >= 4 && p[0] == 0xB1) splashImgChunk(((uint32_t)p[1] << 8) | p[2], p + 3, len - 3);
      else if (len >= 4 && p[0] == ROM_CHUNK_TAG) romUpChunk(((uint32_t)p[1] << 8) | p[2], p + 3, len - 3);
      break;
    default: break;
  }
}

// ---------------- เครือข่าย ----------------
static void netStart() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(MOBILE_SSID, MOBILE_PASS, MOBILE_CH, 0, 2);          // สูงสุด 2 เครื่อง
  // (ไม่สั่ง WiFi.setSleep(false): ทำให้ Wi-Fi แย่งคลื่นจน BLE สแกน/เชื่อมไม่ติดเมื่อเปิด Wi-Fi พร้อมบลูทูธ)
#if MOBILE_WEB_UI
  g_http.on("/", HTTP_GET, []() { g_http.sendHeader("Cache-Control", "no-cache"); g_http.sendHeader("Content-Encoding", "gzip"); g_http.send_P(200, "text/html", (PGM_P)INDEX_GZ, INDEX_GZ_LEN); });   // หน้าเว็บแอปแบบบีบอัด gzip (iPhone/Android เปิดได้)
#else
  g_http.on("/", HTTP_GET, []() { g_http.sendHeader("Cache-Control", "no-cache"); g_http.send_P(200, "text/html", OTA_PAGE_HTML); });   // หน้าอัปเดต OTA เล็ก ๆ
#endif
  otaAttach(g_http);                                               // OTA: /info /update
  g_http.onNotFound([]() { g_http.send(404, "text/plain", "not found"); });
  g_http.begin();
  g_ws.begin();
  g_ws.onEvent(onWsEvent);
  g_ws.enableHeartbeat(15000, 3000, 2);                            // ตัดมือถือที่หายเงียบ ๆ
  g_netUp = true;
}
static void netStop() {
  g_clients = 0; g_kmhT = 0; g_satT = 0; g_fT = 0;
  g_ws.close();
  g_http.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  g_netUp = false;
}

static void netPump() {
  if (g_enabled != g_netUp) { if (g_enabled) netStart(); else netStop(); }
  if (g_netUp) { g_http.handleClient(); g_ws.loop(); }

  // ---- บลูทูธ: คำสั่งจากมือถือ + ทักทายตอนเพิ่งต่อ ----
  char cmd[40];
  for (int guard = 0; guard < 8 && bleTake(cmd, sizeof cmd); guard++) onText(BLE_SRC, cmd);
  const bool bc = bleConnected();
  static bool lastBc = false;
  if (bc && bleHelloDue()) {
    static const char HELLO[] = "{\"t\":\"hello\",\"v\":3}";
    bleSend((const uint8_t*)HELLO, sizeof HELLO - 1);
    sendTo(BLE_SRC, buildStatus(g_tx, sizeof g_tx));
  }
  if (!bc && lastBc && g_clients == 0) { g_kmhT = 0; g_satT = 0; g_fT = 0; }
  lastBc = bc;

  // ---- ROM : ส่งความคืบหน้า (~2 ครั้ง/วินาทีตอนมีงาน / ทุกครั้งที่เฟสเปลี่ยน) + ส่งไฟล์สำรองกลับแอปทีละชิ้น ----
  if (bc || g_clients > 0) {
    static uint32_t tRom = 0; static uint8_t lastPh = 255;
    const uint32_t nowR = millis();
    const RomStatus rs = romStatus();
    if ((romBusy() && nowR - tRom >= 500) || rs.phase != lastPh) {
      tRom = nowR; lastPh = rs.phase;
      size_t n = buildRom(g_tx, sizeof g_tx);
      if (n) { if (bc) bleSend((const uint8_t*)g_tx, n); if (g_clients > 0) g_ws.broadcastTXT((const char*)g_tx, n); }
    }
    if (g_dlOn && nowR - g_dlT >= (g_dlNum == BLE_SRC ? 12u : 4u)) {       // บลูทูธ ~200 ไบต์/12 ms ; Wi-Fi ~480 ไบต์/4 ms (ถ้าชิ้นหายแอปตรวจ CRC แล้วขอใหม่)
      g_dlT = nowR;
      const bool viaBle = g_dlNum == BLE_SRC;
      size_t N = viaBle ? (bleMtu() > 40 ? (size_t)bleMtu() - 7 : 0) : 480; if (viaBle && N > 200) N = 200;
      uint8_t buf[3 + 480];
      size_t got = N ? romDumpRead(g_dlSlot, g_dlPos, buf + 3, N) : 0;
      if (!got) {
        g_dlOn = false;
        int n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"dl\",\"ok\":0}"); sendTo(g_dlNum, (size_t)n);
      } else {
        buf[0] = ROM_DL_TAG; buf[1] = (uint8_t)(g_dlPos >> 8); buf[2] = (uint8_t)g_dlPos;
        if (viaBle) bleSend(buf, 3 + got); else g_ws.sendBIN(g_dlNum, buf, 3 + got);
        g_dlPos += got;
        if (g_dlPos >= ROM_SIZE) {
          g_dlOn = false;
          RomSlot si; romSlotInfo(g_dlSlot, &si);
          int n = snprintf(g_tx, sizeof g_tx, "{\"t\":\"rom\",\"ev\":\"dl\",\"ok\":1,\"slot\":%u,\"crc\":%lu}", g_dlSlot, (unsigned long)si.crc); sendTo(g_dlNum, (size_t)n);
        }
      }
    }
  }

  if (g_clients > 0 || bc) {
    static uint32_t tLive = 0, tStat = 0;
    uint32_t now = millis();
    const bool slow = bc && g_clients == 0 && bleMtu() < 100;      // MTU ยังเล็ก (23): ลดอัตราส่งให้ลิงก์ไม่อั้น
    if (now - tLive >= (slow ? 160u : 80u)) {                       // ~12 ครั้ง/วินาที (6 ถ้า MTU เล็ก)
      tLive = now;
      if (g_clients > 0) { size_t n = buildLive(g_tx, sizeof g_tx); if (n) g_ws.broadcastTXT((const char*)g_tx, n); }
      if (bc) { uint8_t lb[40]; bleSend(lb, buildLiveBin(lb)); }
    }
    if (now - tStat >= (slow ? 3000u : 1000u)) {
      tStat = now;
      size_t n = buildStatus(g_tx, sizeof g_tx);
      if (n) {
        if (g_clients > 0) g_ws.broadcastTXT((const char*)g_tx, n);
        if (bc) bleSend((const uint8_t*)g_tx, n);
      }
    }
  }
}
static void netTask(void*) {
  for (;;) { netPump(); vTaskDelay(pdMS_TO_TICKS(5)); }
}

void mobileBegin() {
  g_pref.begin("mobile", false);
  g_enabled = g_pref.getBool("wf", false);
  g_evq = xQueueCreate(24, sizeof(Ev));
  bleBegin();                                                      // บลูทูธเริ่มก่อน (Wi-Fi เปิดเมื่อสั่งเท่านั้น)
  xTaskCreatePinnedToCore(netTask, "mobile", 12288, nullptr, 1, nullptr, 0);   // core 0 (ร่วมกับ Wi-Fi) ความสำคัญต่ำกว่า task ECU ; stack 12 KB เผื่อตอนรับไฟล์ OTA (Update.write/end + ตรวจ SHA ของอิมเมจ)
}

void mobileLoop(uint32_t now) {
  bleSafeTick(now);                                                // กดค้างปุ่ม BOOT 3 วินาทีใน 20 วินาทีแรก = โหมดปลอดภัย
  if (!g_evq) return;
  Ev e;
  while (xQueueReceive(g_evq, &e, 0) == pdTRUE) {
    switch (e.t) {
      case EV_SET:
        if (e.a >= 0 && e.a < NKEYS) uiRemoteSet(KEYS[e.a], e.b);
        break;
      case EV_CMD:
        if (e.a == 'r') ecuReadDtc();
        else if (e.a == 'c') ecuClearDtc();
        else if (e.a == 'e') ecuResetEcu();
        else if (e.a == 'n') ecuReconnect();
        else if (e.a == 'R') { delay(400); ESP.restart(); }                          // รีสตาร์ตเกจ (หลังเปลี่ยนโปรไฟล์ HID)
        break;
    }
  }
}
