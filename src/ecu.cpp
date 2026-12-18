#include "ecu.h"
#include "rom.h"
#include "hk_decode.h"
#include "ecu_ids.h"
#include "config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <math.h>

// ============================================================
//  Honda PGM-FI K-Line  (10400 8N1, Big-Endian)
//  ทุกคำสั่ง TX สร้างด้วย checksum = (0x100 - sum) & 0xFF
//  ซึ่งตรงกับค่าในเอกสาร (เช่น 72 05 71 17 01)
// ============================================================

static SemaphoreHandle_t g_mtx = nullptr;
static EcuData g_data;
static DtcInfo g_dtc;

static volatile EcuState g_state = ECU_OFF;
static volatile bool g_enabled = true;
static volatile bool g_demo = false;
static volatile bool g_reconnect = false;
static volatile bool g_cmdDtc = false, g_cmdClear = false, g_cmdReset = false;
static volatile CmdResult g_dtcSt = CMD_NONE, g_clrSt = CMD_NONE, g_rstSt = CMD_NONE;
static volatile uint8_t g_profile = VEH_WAVE;      // เปิดสวิตช์กุญแจแล้วอ่านเป็นรุ่นออโต้ทันที (ค่าที่เลือกไว้ถูกโหลดจาก flash ใน uiBegin)
static volatile uint8_t g_eff = VEH_WAVE;         // รุ่นที่ตรวจเจอจริง (ใช้เมื่อ g_profile == VEH_DETECT)
static inline uint8_t effProf() { return g_profile == VEH_DETECT ? g_eff : g_profile; }
static volatile float g_rate = 0;
static volatile uint32_t g_err = 0;

// ---------------- ตาราง ----------------
struct DtcDesc { uint16_t v; const char* d; };
static const DtcDesc DTC_TABLE[] = {
  {257, "MAP LOW"},        {258, "MAP HIGH"},
  {1793, "ECT LOW"},       {1794, "ECT HIGH"},
  {2049, "TPS LOW"},       {2050, "TPS HIGH"},
  {2305, "IAT LOW"},       {2306, "IAT HIGH"},
  {2817, "SPEED SENSOR"},  {3073, "INJECTOR #1"},
  {7425, "IACV"},          {8450, "EPROM"},
  {13825, "BANK ANGLE LOW"}, {14593, "OVER HEATING"},
};

void dtcFormat(uint16_t v, char* codeOut, const char** descOut) {
  snprintf(codeOut, 8, "%u-%u", (unsigned)(v >> 8), (unsigned)(v & 0xFF));
  *descOut = "UNKNOWN (see manual)";
  for (size_t i = 0; i < sizeof(DTC_TABLE) / sizeof(DTC_TABLE[0]); i++)
    if (DTC_TABLE[i].v == v) { *descOut = DTC_TABLE[i].d; break; }
}

const char* ecuIdHex(const EcuData& d, char* buf, size_t n) {
  if (!d.hasId) snprintf(buf, n, "--");
  else snprintf(buf, n, "%02X%02X%02X%02X%02X", d.idRaw[0], d.idRaw[1], d.idRaw[2], d.idRaw[3], d.idRaw[4]);
  return buf;
}
const char* ecuIdText(const EcuData& d, char* buf, size_t n) {
  if (!d.hasId) { snprintf(buf, n, "--"); return buf; }
  int lo = 0, hi = ECU_ID_N - 1;                         // ตารางเรียงตามรหัส -> binary search
  while (lo <= hi) {
    const int mid = (lo + hi) / 2, c = memcmp(d.idRaw, ECU_ID_TABLE[mid].id, 5);
    if (c == 0) { snprintf(buf, n, "%s", ECU_ID_TABLE[mid].name); return buf; }
    if (c < 0) hi = mid - 1; else lo = mid + 1;
  }
  char h[12]; ecuIdHex(d, h, sizeof h);
  snprintf(buf, n, "ID %s", h);
  return buf;
}

// ประมาณ AFR จากแรงดัน O2 (narrowband) — อินเทอร์โพเลตเชิงเส้นตามตารางในภาพ (นอกช่วง 0.00-1.00 V ค้างค่าปลายตาราง)
//   โวลต์ O2 : 0.00 0.10 0.20 0.45 0.60 0.75 0.90 1.00
//   AFR      : 15.8 15.4 15.1 14.7 14.2 13.6 13.0 12.6
static float afrFromVolts(float v) {
  static const float V[]  = {0.00f, 0.10f, 0.20f, 0.45f, 0.60f, 0.75f, 0.90f, 1.00f};
  static const float AF[] = {15.8f, 15.4f, 15.1f, 14.7f, 14.2f, 13.6f, 13.0f, 12.6f};
  constexpr int N = sizeof(V) / sizeof(V[0]);
  if (v <= V[0]) return AF[0];
  if (v >= V[N - 1]) return AF[N - 1];
  for (int i = 1; i < N; i++) {
    if (v <= V[i]) {
      float t = (v - V[i - 1]) / (V[i] - V[i - 1]);
      return AF[i - 1] + t * (AF[i] - AF[i - 1]);
    }
  }
  return AF[N - 1];
}

// ตาราง CTS (จาก Giorno.xml, id "L01"): ไบต์ ADC อุณหภูมิ (0x08) ทุก 16 -> องศา C (interpolate เชิงเส้น)
static float ctsFromRaw(uint8_t x) {
  static const float C[16] = {125.0f, 125.0f, 125.0f, 78.6f, 59.2f, 47.5f, 37.9f, 29.5f,
                              22.0f, 14.0f, 6.2f, -1.8f, -11.8f, -28.7f, -55.0f, -55.0f};
  int i = x >> 4;
  if (i >= 15) return C[15];
  float t = (x - i * 16) / 16.0f;
  return C[i] + t * (C[i + 1] - C[i]);
}

// ตาราง MMODE: 91->4, 96->3, 102->2, 128->1, 135->0 (เลือกค่าที่ใกล้ที่สุด)
static uint8_t modeFromByte(uint8_t x) {
  static const uint8_t K[] = {91, 96, 102, 128, 135};
  static const uint8_t M[] = {4, 3, 2, 1, 0};
  int best = 0, bd = 999;
  for (int i = 0; i < 5; i++) {
    int d = abs((int)x - (int)K[i]);
    if (d < bd) { bd = d; best = i; }
  }
  return M[best];
}

// ---------------- K-Line low level ----------------
static inline uint8_t cks(const uint8_t* d, uint8_t n) {
  uint8_t s = 0;
  for (uint8_t i = 0; i < n; i++) s += d[i];
  return (uint8_t)(0x100 - s);
}

static void mkReq(uint8_t* tx, uint8_t type, uint8_t tbl) {  // 72 05 <type> <tbl> <ck>
  tx[0] = 0x72; tx[1] = 0x05; tx[2] = type; tx[3] = tbl; tx[4] = cks(tx, 4);
}

void kDrain() { while (Serial2.available()) Serial2.read(); }

static void kBegin() {
  Serial2.setRxBufferSize(256);
  Serial2.begin(K_BAUD, SERIAL_8N1, PIN_K_RX, PIN_K_TX);
}

// ส่ง tx แล้วรับ (echo + reply) ใส่ rx; expectTotal = จำนวนไบต์รวมที่คาดหวัง (0 = ความยาวไม่แน่นอน)
// คืนจำนวนไบต์รวม (รวม echo) หรือ -1 ถ้า echo ผิด
static int kTxRx(const uint8_t* tx, uint8_t txLen, uint8_t* rx, uint8_t rxMax, int expectTotal, uint32_t timeoutMs) {
  kDrain();
  Serial2.write(tx, txLen);
  Serial2.flush();
  int n = 0;
#if !K_HAS_ECHO
  memcpy(rx, tx, txLen);
  n = txLen;
#endif
  uint32_t t0 = millis(), tLast = t0;
  for (;;) {
    while (Serial2.available() && n < rxMax) { rx[n++] = (uint8_t)Serial2.read(); tLast = millis(); }
    if (expectTotal > 0 && n >= expectTotal) break;
    if (n >= rxMax) break;
    uint32_t now = millis();
    if (now - t0 > timeoutMs) break;
    if (expectTotal == 0 && n > txLen && now - tLast > 40) break;
    delay(1);
  }
#if K_HAS_ECHO
  if (n >= txLen && memcmp(rx, tx, txLen) != 0) return -1;
#endif
  return n;
}

static bool replyChecksumOk(const uint8_t* rx, int n, uint8_t txLen) {
#if K_STRICT_CHECKSUM
  uint8_t s = 0;
  for (int i = txLen; i < n; i++) s += rx[i];
  return s == 0;
#else
  (void)rx; (void)n; (void)txLen;
  return true;
#endif
}

void kInit() {
  kDrain();
  for (int i = 0; i < 90; i++) Serial2.write((uint8_t)0x00);   // 1) 0x00 x90
  Serial2.flush();
  delay(160);                                                    // 2) silence 160 ms
  kDrain();
  const uint8_t a[] = {0x81, 0x12, 0xF1, 0x81};                  // 3)
  Serial2.write(a, sizeof a); Serial2.flush(); delay(160); kDrain();
  const uint8_t b[] = {0xFE, 0x04, 0x72, 0x8C};                  // 4)
  Serial2.write(b, sizeof b); Serial2.flush(); delay(160); kDrain();
}

static void kDisconnect() {
  const uint8_t d[] = {0x72, 0x05, 0x00, 0xF1, 0x98};
  Serial2.write(d, sizeof d); Serial2.flush(); delay(50); kDrain();
}

// ---------------- อ่านตาราง ----------------
static inline uint16_t be16(const uint8_t* p) { return ((uint16_t)p[0] << 8) | p[1]; }

static bool poll17(EcuData& d) {                 // TX 72 05 71 17 01 | RX 29
  uint8_t tx[5], rx[48]; mkReq(tx, 0x71, 0x17);
  int n = kTxRx(tx, 5, rx, sizeof rx, 29, K_REPLY_TIMEOUT_MS);
  if (n < 29 || !replyChecksumOk(rx, n, 5)) return false;
  d.rpm     = be16(&rx[9]);
  d.tpsV    = rx[11] / 255.0f * 5.0f;
  d.tpsPct  = rx[12] * 0.5f;
  d.tpsRaw  = (uint16_t)(rx[12] * 5);
  d.tps100  = constrain(rx[12] * 5.0f * 0.0969f, 0.0f, 100.0f);
  d.eotV    = rx[13] / 255.0f * 5.0f;
  switch (effProf()) {                                          // ECT ต่างกันตามรุ่นรถ
    case VEH_AUTO:     d.eotC = rx[13] * 0.5f; break;           // ออโต้ Giorno: ไบต์ 0x08 x 0.5
    case VEH_AUTO_CTS: d.eotC = ctsFromRaw(rx[13]); break;      // ออโต้ (ทางเลือก): ตาราง CTS
    case VEH_PCX:      d.eotC = (float)((int)rx[14] - 40) + ECT_OFFSET_PCX_C; break;   // PCX: ตาม ADX ช่างชาญ
    case VEH_WAVE:     d.eotC = (float)((int)rx[14] - 40) + ECT_OFFSET_C; break;   // เวฟ: เหมือน TunerPro (ไบต์ 0x09 - 40)
    default:           d.eotC = (float)((int)rx[14] - 40); break; // เกียร์: ไบต์ 0x09 - 40
  }
  d.batt    = rx[19] * 0.1f;
  d.injMs   = be16(&rx[20]) * 0.003921f;
  d.injDuty = d.injMs * d.rpm * 0.00083333f;
  d.spark   = ((int)rx[22] - 128) * 0.5f;
  d.ltft    = rx[23] / 128.255f;
  d.mode    = modeFromByte(rx[23]);
  return true;
}

static bool poll20(EcuData& d) {                 // TX 72 05 71 20 F8 | RX 13
  uint8_t tx[5], rx[32]; mkReq(tx, 0x71, 0x20);
  int n = kTxRx(tx, 5, rx, sizeof rx, 13, K_REPLY_TIMEOUT_MS);
  if (n < 13 || !replyChecksumOk(rx, n, 5)) return false;
  d.o2V  = constrain(rx[9] * (O2_FULLSCALE_V / 255.0f), 0.0f, 1.0f);     // ไบต์ 0-255 = 0..O2_FULLSCALE_V แล้วจำกัดที่ 1 V (narrowband)
  d.afr  = afrFromVolts(d.o2V);
  d.stft = rx[10] / 128.255f;
  return true;
}

static bool pollD1(EcuData& d) {                 // TX 72 05 71 D1 47 | RX 16
  uint8_t tx[5], rx[32]; mkReq(tx, 0x71, 0xD1);
  int n = kTxRx(tx, 5, rx, sizeof rx, 16, K_REPLY_TIMEOUT_MS);
  if (n < 16 || !replyChecksumOk(rx, n, 5)) return false;
  d.neutral = (rx[9] & 0x01) != 0;
  d.scsOn   = (rx[9] & 0x04) == 0;
  d.pump    = (rx[13] & 0x01) != 0;
  return true;
}

// ============================================================
//  GIORNO+ / LEAD : อ่านตามเอกสาร REDLINE (ตัวถอดค่าอยู่ใน hk_decode.h)
//  แยกจาก poll17 / poll20 / pollD1 ที่เวฟ, PCX, ออโต้, เกียร์ ใช้อยู่ -> รุ่นเดิมไม่ถูกแตะ
//  ลำดับตารางหลัก 0x11 -> 0x10 -> 0x17 -> 0x13 (ตัวแรกที่ตอบถูกเก็บไว้), O2 จาก 0xD0 (หรือ 0x20 ถ้าเป็น 0x17 ยาว)
// ============================================================
static inline bool isHkProfile() { const uint8_t e = effProf(); return e == VEH_GIORNO || e == VEH_LEAD; }

static uint8_t       g_hkFrameLen = 0;       // ความยาวเฟรมของตารางหลักที่ค้นเจอล่าสุด (ใช้แยก 0x17 แบบเวฟ/PCX ที่ยาว 24)
static uint8_t       g_hkTbl = 0;            // ตารางหลักที่ ECU ตอบ (0 = ยังไม่รู้ -> ค้นหาใหม่)
static bool          g_hkLong = false;       // 0x17 ยาว (D9 != FF) -> O2 ใช้ 0x20
static uint8_t       g_hkO2Tbl = 0;          // ตาราง O2 ที่ใช้อยู่ (0x20 / 0xD0)
static uint8_t       g_hkO2Miss = 0;         // นับเงียบติดกัน (ก่อนได้ค่าครั้งแรก)
static bool          g_hkO2Got = false, g_hkO2Swapped = false, g_hkO2Off = false;
static uint32_t      g_hkO2T = 0;
static bool          g_hkWas = false;        // เคยอ่านแบบ GIORNO+/LEAD -> เคลียร์ IAT/MAP/ความเร็วเมื่อสลับกลับรุ่นอื่น
static volatile bool g_hkReset = true;       // ตั้งโดย ecuSetProfile เมื่อเปลี่ยนรุ่น

static void hkReset() {
  g_hkTbl = 0; g_hkLong = false; g_hkO2Tbl = 0; g_hkO2Miss = 0;
  g_hkO2Got = g_hkO2Swapped = g_hkO2Off = false; g_hkO2T = 0;
  g_hkReset = false;
}

// ส่งคำขอแล้วรับเฟรมตอบแบบความยาวไม่แน่นอน : รอ echo + ไบต์ len (D1) แล้วรับต่อให้ครบ
// คืนความยาวเฟรมตอบ (D0..เช็กซัม) ใส่ reply หรือ -1 ถ้า echo ผิด/หมดเวลา
static int kTxRxFrame(const uint8_t* tx, uint8_t txLen, uint8_t* reply, uint8_t replyMax, uint32_t timeoutMs) {
  uint8_t rx[64];
  kDrain();
  Serial2.write(tx, txLen);
  Serial2.flush();
  int n = 0;
#if !K_HAS_ECHO
  memcpy(rx, tx, txLen);
  n = txLen;
#endif
  int need = 0;
  uint32_t t0 = millis();
  for (;;) {
    while (Serial2.available() && n < (int)sizeof rx) rx[n++] = (uint8_t)Serial2.read();
    if (!need && n >= txLen + 2) {
      const int len = rx[txLen + 1];
      if (len < 5 || txLen + len > (int)sizeof rx) return -1;     // len ผิดปกติ (ไม่ใช่เฟรมตอบ)
      need = txLen + len;
    }
    if (need && n >= need) break;
    if (millis() - t0 > timeoutMs) return -1;
    delay(1);
  }
#if K_HAS_ECHO
  if (memcmp(rx, tx, txLen) != 0) return -1;
#endif
  const int len = need - txLen;
  if (len > replyMax) return -1;
  memcpy(reply, rx + txLen, len);
  return len;
}

// ขอตาราง tbl แล้วตรวจเฟรม (addr 0x02, len ตรง, service 0x71, เลขตารางตรง, ผลรวม = 0)
static bool hkReadFrame(uint8_t tbl, uint8_t* f, int& n, uint32_t timeoutMs) {
  uint8_t tx[5]; mkReq(tx, 0x71, tbl);
  n = kTxRxFrame(tx, 5, f, 48, timeoutMs);
  return n > 0 && hkFrameOk(f, (size_t)n, tbl);
}

static void hkApplyMain(EcuData& d, const HkMain& m) {
  d.rpm    = m.rpm;
  d.tpsV   = m.tpsV;
  d.tpsPct = m.tpsPct;                                             // D7 x 0.5 (จำกัด 100) ตามเอกสาร
  d.tpsRaw = (uint16_t)(m.tpsX * 5);                               // สเกล 100% / แกน MAP ใช้สูตรเดิมของ Ting จากไบต์เดียวกัน
  d.tps100 = constrain(m.tpsX * 5.0f * 0.0969f, 0.0f, 100.0f);
  const float off = effProf() == VEH_LEAD ? ECT_OFFSET_LEAD_C : ECT_OFFSET_GIORNO_C;
  d.eotC   = m.hasTemp ? m.tempC + off : 0.0f;                     // FF = ไม่มีเซนเซอร์ -> 0 (ห้ามอ่านเป็น 215 °C แล้วเตือนเครื่องร้อนผิด)
  d.eotV   = m.hasTemp ? (m.tempC + 40.0f) / 255.0f * 5.0f : 0.0f;
  d.batt   = m.batt;
  d.hasIat   = m.hasIat;   d.iatC   = m.iatC;
  d.hasMap   = m.hasMap;   d.mapKpa = m.mapKpa;
  d.hasSpeed = m.hasSpeed; d.speed  = m.speed;
  // ตารางเหล่านี้ไม่มีหัวฉีด/จุดระเบิด/LTFT/โหมด -> ใส่ค่า "ล็อกโหมด" ไว้ เพื่อไม่ให้หน้า HOME เตือนโหมดเด้งผิด
  d.injMs = 0; d.injDuty = 0; d.spark = 0; d.mode = 0;
  d.ltft = BOUNCE_LOCK_VAL;
  g_hkLong = (g_hkTbl == HK_T_17) && m.longFormD9;
  g_hkWas = true;
}

static bool hkDiscover(EcuData& d) {
  uint8_t f[48]; int n = 0; HkMain m;
  for (uint8_t i = 0; i < sizeof HK_MAIN_ORDER_GIORNO; i++) {
    const uint8_t tb = HK_MAIN_ORDER_GIORNO[i];
    if (hkReadFrame(tb, f, n, HK_TBL_TIMEOUT_MS) && hkDecodeMain(f, (size_t)n, tb, m)) {   // สั้นกว่า 19 ไบต์ = ไม่ใช่ตารางหลัก
      g_hkTbl = tb; g_hkFrameLen = (uint8_t)n;
      hkApplyMain(d, m);
      return true;
    }
  }
  return false;
}

// ------------------------------------------------------------
//  เชื่อมต่อ GIORNO+/LEAD ตามเอกสาร REDLINE เท่านั้น (ใช้เฉพาะโปรไฟล์ GIORNO / LEAD)
//   รอ K ว่าง (300 ms x 5 รอบ) -> wake pulse (K ต่ำ 70 ms / สูง 130 ms) -> ping FE 04 72 8C (timeout 300 ms)
//   -> init 72 05 00 F0 99 (ซ้ำได้ 5 ครั้ง เว้น 20 ms, timeout 500 ms) -> ค้นตารางหลัก 0x11 -> 0x10 -> 0x17 -> 0x13 (300 ms ต่อตาราง)
//   ถือว่าต่อติดเมื่อ ping หรือ init ตอบถูกอย่างใดอย่างหนึ่ง ; ถ้า ECU เงียบต่อ ping/init ก็ยังลองค้นตารางต่อ
// ------------------------------------------------------------
static void hkWakePulse() {
  Serial2.flush(); Serial2.end();
  pinMode(PIN_K_RX, INPUT_PULLUP);
  for (int i = 0; i < 5; i++) { if (digitalRead(PIN_K_RX)) break; delay(300); }
  pinMode(PIN_K_TX, OUTPUT);
  digitalWrite(PIN_K_TX, LOW);  delay(70);
  digitalWrite(PIN_K_TX, HIGH); delay(130);          // เริ่ม UART ในช่วงสูง
  kBegin();
  kDrain();
}

static bool hkPingInit() {
  uint8_t rx[16];
  const uint8_t ping[4] = {0xFE, 0x04, 0x72, 0x8C};
  int n = kTxRx(ping, 4, rx, sizeof rx, 8, 300);
  if (n >= 8 && rx[4] == 0x0E && rx[5] == 0x04 && rx[6] == 0x72 && rx[7] == 0x7C) return true;
  const uint8_t ini[5] = {0x72, 0x05, 0x00, 0xF0, 0x99};
  for (int i = 0; i < 5; i++) {
    n = kTxRx(ini, 5, rx, sizeof rx, 9, 500);
    if (n >= 9 && rx[5] == 0x02 && rx[6] == 0x04 && rx[7] == 0x00 && rx[8] == 0xFA) return true;
    delay(20);
  }
  return false;
}

static bool hkConnect(EcuData& d) {
  hkWakePulse();
  hkPingInit();
  hkReset();
  for (int i = 0; i < 2; i++) if (hkDiscover(d)) return true;
  return false;
}

static bool hkPollMain(EcuData& d) {
  if (!g_hkTbl) return hkDiscover(d);
  uint8_t f[48]; int n = 0; HkMain m;
  if (!hkReadFrame(g_hkTbl, f, n, K_REPLY_TIMEOUT_MS) || !hkDecodeMain(f, (size_t)n, g_hkTbl, m)) return false;
  hkApplyMain(d, m);
  return true;
}

static void hkPollO2(EcuData& d) {                // O2 ทุก 250 ms ; เงียบ 3 ครั้งก่อนได้ค่าแรก -> สลับอีกตาราง ; ไม่ตอบทั้งคู่ = ไม่มี O2
  const uint32_t now = millis();
  if (g_hkO2Off || now - g_hkO2T < HK_O2_PERIOD_MS) return;
  g_hkO2T = now;
  if (!g_hkO2Tbl) g_hkO2Tbl = g_hkLong ? HK_T_O2_20 : HK_T_O2_D0;
  delay(20);                                       // เว้น 20 ms ก่อนส่ง (ตามเอกสาร)
  uint8_t f[48]; int n = 0; float v = 0; uint8_t trim = 0x80; bool ok = false;
  if (hkReadFrame(g_hkO2Tbl, f, n, HK_O2_TIMEOUT_MS))
    ok = (g_hkO2Tbl == HK_T_O2_20) ? hkDecodeO2_20(f, (size_t)n, v, trim) : hkDecodeO2_D0(f, (size_t)n, v);
  if (ok) {
    g_hkO2Got = true; g_hkO2Miss = 0;
    d.o2V  = constrain(v, 0.0f, 1.0f);
    d.afr  = afrFromVolts(d.o2V);
    d.stft = (g_hkO2Tbl == HK_T_O2_20) ? trim / 128.255f : BOUNCE_LOCK_VAL;   // 0x80 = 0 % ; 0xD0 ไม่มี trim
  } else if (!g_hkO2Got && ++g_hkO2Miss >= 3) {
    g_hkO2Miss = 0;
    if (!g_hkO2Swapped) { g_hkO2Swapped = true; g_hkO2Tbl = (g_hkO2Tbl == HK_T_O2_20) ? HK_T_O2_D0 : HK_T_O2_20; }
    else { g_hkO2Off = true; d.o2V = 0; d.afr = 0; d.stft = BOUNCE_LOCK_VAL; }   // ไม่มี O2 : ปิด AFR
  }
}

// ============================================================
//  PCX เท่านั้น : ขั้นตอนเชื่อมต่อแบบ ADX ช่างชาญ (TunerPro)
//  ADX ไม่ทำ wake/ping/init แบบ Honda -> ส่งข้อความ ASCII 7 ไบต์ "Fux You" ครั้งเดียว รอเงียบ 3 วินาที แล้วถามตาราง 0x17 เลย
//  (ECU กล่องรีแมพบางตัวอาจต้องรับข้อความนี้ก่อนถึงจะตอบ -> ขึ้น NO ECU ถ้าไม่ส่ง)
//  PCX จะลอง 2 แบบ : แบบเดิม (kInit) และแบบ ADX สลับกัน แล้วจำแบบที่ติดไว้ใช้ก่อนในรอบต่อไป — รุ่นอื่นไม่เกี่ยว
// ============================================================
static const uint8_t kPcxAdxConnect[7] = {0x46, 0x75, 0x78, 0x20, 0x59, 0x6F, 0x75};
static bool g_pcxAdxFirst = false;               // true = ครั้งก่อนติดด้วยแบบ ADX

static void kInitAdx() {
  kDrain();
  Serial2.write(kPcxAdxConnect, sizeof kPcxAdxConnect);
  Serial2.flush();
  delay(3000);                                    // ADX: delay 3000 ms
  kDrain();
}

static bool pcxConnect(EcuData& d) {
  for (int round = 0; round < 2; round++) {
    const bool adx = (round == 0) ? g_pcxAdxFirst : !g_pcxAdxFirst;
    if (adx) kInitAdx(); else kInit();
    for (int i = 0; i < 3; i++) {
      if (poll17(d)) { g_pcxAdxFirst = adx; return true; }
    }
  }
  return false;
}

// ============================================================
//  VEH_DETECT : ตรวจจับรุ่นเอง (ไม่ต้องกดเลือก) — ใช้ตอนต่อ ECU ติดเท่านั้น แล้วจำผลไว้ใน g_eff
//   1) ปลุกแบบ Honda (kInit) แล้วค้นตารางหลัก 0x11 -> 0x10 -> 0x17 -> 0x13
//        - เจอ 0x11/0x10/0x13            -> ตระกูล Giorno+/Lead (ตัวถอด hk_decode)
//        - เจอ 0x17 เฟรมยาว 24 และ poll17 อ่านได้ -> ตระกูลเวฟ/PCX (ตัวถอด poll17 เดิม)
//   2) ไม่ตอบเลย -> ลองแบบ ADX (กล่องรีแมพ PCX ช่างชาญ) ผ่าน pcxConnect
//        - ติดด้วย ADX -> PCX ; ติดด้วยแบบ Honda -> เวฟ
//  หมายเหตุ: Lead ใช้ตารางเดียวกับ Giorno+ แยกจากกันด้วยเฟรมไม่ได้ (ตรวจเจอจะเป็น GIORNO+) ;
//            ออโต้ (Giorno เก่า) / ออโต้-CTS / เกียร์ ก็แยกไม่ได้ -> ยังต้องเลือกเองถ้าค่า ECT ไม่ตรง
// ============================================================
static bool detectConnect(EcuData& d) {
  kInit();
  for (int i = 0; i < 2; i++) {
    hkReset();
    g_eff = VEH_GIORNO; g_hkFrameLen = 0;                    // ระหว่างค้นหา ถอดแบบ hk
    if (!hkDiscover(d)) continue;
    if (g_hkTbl == HK_T_17 && g_hkFrameLen == 24) {          // 0x17 แบบเวฟ/PCX (RX 29 รวม echo)
      g_eff = VEH_WAVE; hkReset();
      if (poll17(d)) return true;
      continue;
    }
    return true;                                             // 0x11 / 0x10 / 0x13 -> Giorno+ / Lead
  }
  g_eff = VEH_PCX;
  if (pcxConnect(d)) { g_eff = g_pcxAdxFirst ? VEH_PCX : VEH_WAVE; return true; }
  return false;
}

static bool readId(EcuData& d) {                 // TX 72 05 71 00 18 | RX 02 0F 71 00 <รหัส 5 ไบต์> ... (15 ไบต์ ; รวม echo 5 = 20)
  uint8_t tx[5], rx[40]; mkReq(tx, 0x71, 0x00);
  int n = kTxRx(tx, 5, rx, sizeof rx, 20, K_REPLY_TIMEOUT_MS);
  if (n < 14 || rx[5] != 0x02 || rx[7] != 0x71 || rx[8] != 0x00) return false;     // ต้องเป็นเฟรมตอบของตาราง 0x00 (ต่ำสุด: echo 5 + 4 หัว + รหัส 5)
  memcpy(d.idRaw, rx + 9, 5);
  d.hasId = true;
  return true;
}

static bool readFlash(EcuData& d) {              // TX 7D 06 01 01 03 78 | RX 15
  const uint8_t tx[6] = {0x7D, 0x06, 0x01, 0x01, 0x03, 0x78};
  uint8_t rx[32];
  int n = kTxRx(tx, 6, rx, sizeof rx, 15, K_REPLY_TIMEOUT_MS);
  if (n < 15) return false;
  d.flashCount = rx[0x0C];
  d.hasFlash = true;
  return true;
}

// DTC: ชุดที่ 1-6 เปลี่ยนไบต์ที่ 4 ของคำสั่ง
static bool readDtcSet(uint8_t type, uint8_t set, uint16_t out[3]) {
  uint8_t tx[5], rx[48]; mkReq(tx, type, set);
  for (int t = 0; t < 3; t++) {                  // ลองซ้ำ 3 ครั้งต่อชุด
    int n = kTxRx(tx, 5, rx, sizeof rx, 0, K_REPLY_TIMEOUT_MS);
    if (n >= 16) {
      out[0] = be16(&rx[0x0A]);
      out[1] = be16(&rx[0x0C]);
      out[2] = be16(&rx[0x0E]);
      return true;
    }
    delay(30);
  }
  return false;
}

static bool readDtcList(uint8_t type, DtcList& L) {
  L.count = 0;
  bool any = false;
  for (uint8_t set = 1; set <= 6; set++) {
    uint16_t c[3];
    if (!readDtcSet(type, set, c)) continue;
    any = true;
    for (int i = 0; i < 3; i++) {
      if (c[i] == 0) continue;
      bool dup = false;
      for (uint8_t k = 0; k < L.count; k++) if (L.code[k] == c[i]) dup = true;
      if (!dup && L.count < 18) L.code[L.count++] = c[i];
    }
    delay(10);
  }
  return any;
}

static bool cmdSimple(uint8_t tbl) {             // 72 05 60 <tbl> ck  -> เช็กไบต์ 0x08 == 1
  uint8_t tx[5], rx[32]; mkReq(tx, 0x60, tbl);
  int n = kTxRx(tx, 5, rx, sizeof rx, 0, K_REPLY_TIMEOUT_MS);
  return n > 8 && rx[8] == 1;
}

// ---------------- Demo ----------------
static bool g_demoDtcInit = false;

static void demoFill(EcuData& d) {
  static float rpm = 1400;
  float t = millis() / 1000.0f;
  float th = 0.5f + 0.5f * sinf(t * 0.45f);
  th = th * th;
  float target = 1400 + th * 10400 + 220.0f * sinf(t * 7.0f) * th;   // เดโมวิ่งได้ถึง 12000 รอบ (เดิมสูงสุด ~9200)
  if (target > RPM_MAX) target = RPM_MAX;
  rpm += (target - rpm) * 0.08f;
  d.rpm = (uint16_t)rpm;
  d.tps100 = constrain(th * 100.0f, 0.0f, 100.0f);
  uint8_t X = (uint8_t)constrain(d.tps100 / 0.4845f, 0.0f, 205.0f);
  d.tpsRaw = X * 5; d.tpsPct = X * 0.5f; d.tpsV = X / 255.0f * 5.0f;
  d.eotC = 40.0f + 58.0f * (1.0f - expf(-t / 90.0f));
  d.eotV = (d.eotC + 40.0f) / 255.0f * 5.0f;
  d.batt = 13.6f + 0.3f * sinf(t * 0.3f);
  d.injMs = 1.8f + th * 5.0f;
  d.injDuty = d.injMs * d.rpm * 0.00083333f;
  d.spark = 10.0f + th * 22.0f;
  d.ltft = 1.0f + 0.02f * sinf(t * 0.2f);
  d.stft = 1.0f + 0.05f * sinf(t * 1.7f);
  if (fmodf(t, 40.0f) >= 28.0f) { d.ltft = d.stft = 128.0f / 128.255f; d.mode = 1; }   // DEMO: ล็อกโหมดแล้ว (ค่านิ่ง 0.998) 12 วิ ทุก 40 วิ
  else d.mode = 2 + ((int)(t * 1.5f)) % 3;                                              // DEMO: โหมดเด้ง = ค่าชดเชยวิ่ง + เลขโหมดเปลี่ยนไปเรื่อย ๆ
  d.o2V = constrain(0.45f + 0.35f * sinf(t * 2.3f), 0.0f, 1.0f);
  d.afr = afrFromVolts(d.o2V);
  d.neutral = fmodf(t, 40.0f) < 6.0f;
  d.scsOn = true; d.pump = true;
  d.speed = d.neutral ? 0.0f : d.rpm * 0.011f; d.hasSpeed = true;
  d.iatC = 31.9f + 4.0f * sinf(t * 0.2f); d.hasIat = true;
  d.mapKpa = 20.0f + d.tpsPct * 1.4f; d.hasMap = true;
  { static const uint8_t dm[5] = {0x01, 0x02, 0x13, 0x0D, 0x01}; memcpy(d.idRaw, dm, 5); } d.hasId = true; d.flashCount = 3; d.hasFlash = true;
}

// ---------------- Task ----------------
static uint32_t g_seq = 0;
static void publish(const EcuData& d) {
  xSemaphoreTake(g_mtx, portMAX_DELAY);
  g_data = d;
  g_data.seq = ++g_seq;
  xSemaphoreGive(g_mtx);
}

static void handleCommands(bool demo, bool online) {
  if (g_cmdDtc) {
    g_cmdDtc = false;
    DtcInfo di; di.valid = false;
    bool ok;
    if (demo) {
      if (!g_demoDtcInit) { g_demoDtcInit = true; }
      ok = true;
      xSemaphoreTake(g_mtx, portMAX_DELAY); di = g_dtc; xSemaphoreGive(g_mtx);
      if (!di.valid) {                       // ตัวอย่างโค้ดสำหรับโหมด Demo
        di.cur.count = 1; di.cur.code[0] = 2305;
        di.hist.count = 2; di.hist.code[0] = 2050; di.hist.code[1] = 257;
      }
      di.valid = true;
      delay(400);
    } else if (online) {
      ok = readDtcList(0x74, di.cur);
      bool ok2 = readDtcList(0x73, di.hist);
      ok = ok || ok2;
      if (!ok) {                             // อ่านไม่ได้ -> เริ่มเซสชัน K-Line ใหม่เอง (แทนการปิด/เปิดสวิตช์) แล้วลองอีกรอบ
        kInit();
        uint8_t tx[5], rx[48]; mkReq(tx, 0x71, 0x17);
        for (int i = 0; i < 3; i++) if (kTxRx(tx, 5, rx, sizeof rx, 29, K_REPLY_TIMEOUT_MS) >= 29) break;
        ok = readDtcList(0x74, di.cur);
        ok2 = readDtcList(0x73, di.hist);
        ok = ok || ok2;
      }
      di.valid = ok;
    } else ok = false;
    if (ok) { xSemaphoreTake(g_mtx, portMAX_DELAY); g_dtc = di; xSemaphoreGive(g_mtx); }
    g_dtcSt = ok ? CMD_OK : CMD_FAIL;
  }
  if (g_cmdClear) {
    g_cmdClear = false;
    bool ok;
    if (demo) { ok = true; delay(300);
      xSemaphoreTake(g_mtx, portMAX_DELAY); g_dtc = DtcInfo(); g_dtc.valid = true; xSemaphoreGive(g_mtx);
    } else ok = online && cmdSimple(0x01);
    g_clrSt = ok ? CMD_OK : CMD_FAIL;
    if (ok && !demo) g_cmdDtc = true;       // อ่านโค้ดใหม่หลังลบ
  }
  if (g_cmdReset) {
    g_cmdReset = false;
    bool ok = demo ? true : (online && cmdSimple(0x03));
    if (demo) delay(300);
    g_rstSt = ok ? CMD_OK : CMD_FAIL;
  }
}

static void ecuTask(void*) {
  kBegin();
  EcuData local;
  bool connected = false;
  uint8_t fails = 0, slow = 0;
  uint32_t nextTry = 0, rateT = millis();
  uint16_t cycles = 0;

  for (;;) {
    if (romWants()) {                                    // งานอ่าน/เขียนรอม : ยึด K-Line จนจบ แล้วต่อ ECU ใหม่
      connected = false; g_state = ECU_CONNECTING;
      romRun();
      local = EcuData(); publish(local);
      nextTry = millis() + 1500; fails = 0;
      continue;
    }
    if (g_demo) {
      if (connected) { connected = false; }
      g_state = ECU_DEMO;
      demoFill(local);
      publish(local);
      handleCommands(true, true);
      vTaskDelay(pdMS_TO_TICKS(30));
      continue;
    }
    if (!g_enabled) {
      if (connected) { kDisconnect(); connected = false; }
      g_state = ECU_OFF;
      local = EcuData(); publish(local);
      handleCommands(false, false);
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    if (g_reconnect) {
      g_reconnect = false;
      if (connected) kDisconnect();
      connected = false; nextTry = 0;
    }

    if (!connected) {
      g_state = ECU_CONNECTING;
      handleCommands(false, false);
      if (millis() < nextTry) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
      bool ok = false;
      bool hk = isHkProfile();
      if (g_profile == VEH_DETECT) { ok = detectConnect(local); hk = isHkProfile(); }          // ตรวจจับรุ่นเอง
      else if (g_profile == VEH_PCX) ok = pcxConnect(local);                                       // PCX : ลองแบบเดิม + แบบ ADX
      else {
        if (hk) ok = hkConnect(local);                                                         // GIORNO+/LEAD : ต่อตามเอกสาร REDLINE
        else { kInit(); for (int i = 0; i < 3 && !ok; i++) ok = poll17(local); }              // รุ่นเดิม : เหมือนเดิมทุกอย่าง
      }
      if (ok) {
        connected = true; fails = 0; g_state = ECU_ONLINE;
        if (!hk) { poll20(local); pollD1(local); }
        readId(local); readFlash(local);
        publish(local);
        g_cmdDtc = true; g_dtcSt = CMD_PENDING;          // อ่าน DTC อัตโนมัติหลังต่อติด
      } else {
        g_err++;
        local = EcuData(); publish(local);
        nextTry = millis() + 1500;
      }
      continue;
    }

    handleCommands(false, true);

    bool ok1, ok2, ok3 = true;
    if (isHkProfile()) {                                  // GIORNO+/LEAD
      if (g_hkReset) hkReset();
      ok1 = hkPollMain(local); ok2 = false;
      if (ok1) hkPollO2(local);
    } else {                                              // เวฟ / PCX / ออโต้ / เกียร์ : เหมือนเดิมทุกอย่าง
      if (g_hkWas) { g_hkWas = false; local.hasIat = local.hasMap = local.hasSpeed = false; local.ltft = local.stft = 1.0f; }   // เพิ่งสลับมาจาก GIORNO+/LEAD
      ok1 = poll17(local);
      ok2 = poll20(local);
      if (++slow >= 5) { slow = 0; ok3 = pollD1(local); }
    }

    if (ok1 || ok2) {
      fails = 0;
      publish(local);
      cycles++;
    } else {
      g_err++;
      if (++fails >= 6) {
        connected = false; nextTry = millis() + 1000;
        local = EcuData(); publish(local);
        continue;
      }
    }
    (void)ok3;

    uint32_t now = millis();
    if (now - rateT >= 1000) {
      g_rate = cycles * 1000.0f / (now - rateT);
      cycles = 0; rateT = now;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

// ---------------- API ----------------
void ecuBegin() {
  g_mtx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(ecuTask, "ecu", 8192, nullptr, 2, nullptr, 0);
}
void ecuGet(EcuData& out) {
  if (!g_mtx) return;
  xSemaphoreTake(g_mtx, portMAX_DELAY); out = g_data; xSemaphoreGive(g_mtx);
}
void ecuGetDtc(DtcInfo& out) {
  if (!g_mtx) return;
  xSemaphoreTake(g_mtx, portMAX_DELAY); out = g_dtc; xSemaphoreGive(g_mtx);
}
EcuState ecuState() { return g_state; }
void ecuSetEnabled(bool en) { g_enabled = en; }
bool ecuEnabled() { return g_enabled; }
void ecuSetProfile(uint8_t p) { const uint8_t np = p < VEH_COUNT ? p : VEH_AUTO; if (np != g_profile) { g_hkReset = true; if (np == VEH_DETECT) g_reconnect = true; } g_profile = np; }
uint8_t ecuProfile() { return g_profile; }
uint8_t ecuEffectiveProfile() { return effProf(); }
void ecuSetDemo(bool on) { g_demo = on; if (on) { g_demoDtcInit = false; xSemaphoreTake(g_mtx, portMAX_DELAY); g_dtc = DtcInfo(); xSemaphoreGive(g_mtx); } }
bool ecuDemo() { return g_demo; }
void ecuReconnect() { g_reconnect = true; }
void ecuReadDtc()  { g_dtcSt = CMD_PENDING; g_cmdDtc = true; }
void ecuClearDtc() { g_clrSt = CMD_PENDING; g_cmdClear = true; }
void ecuResetEcu() { g_rstSt = CMD_PENDING; g_cmdReset = true; }
CmdResult ecuDtcStatus()   { return g_dtcSt; }
CmdResult ecuClearStatus() { return g_clrSt; }
CmdResult ecuResetStatus() { return g_rstSt; }
float ecuRateHz() { return g_rate; }
uint32_t ecuErrors() { return g_err; }
