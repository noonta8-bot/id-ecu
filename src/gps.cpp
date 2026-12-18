#include "gps.h"
#include <ctype.h>
#include "config.h"

// ---------------- ค่าล่าสุดจากโมดูล (เขียนจาก task บน core 0 / อ่านจากจอ core 1) ----------------
static volatile float    g_kmh = 0;
static volatile uint32_t g_kmhT = 0;           // เวลาที่ได้ RMC สถานะ A ล่าสุด (0 = ยังไม่ล็อก)
static volatile uint32_t g_seq = 0;            // เพิ่มทุกครั้งที่ได้พิกัดใหม่ (RMC A)
static volatile uint32_t g_nmeaT = 0;          // เวลาที่ได้ประโยค NMEA ที่ checksum ถูกล่าสุด
static volatile int      g_used = -1, g_vis = -1, g_acc = -1;
static volatile float    g_cn0 = 0;
static volatile uint32_t g_satT = 0;
static volatile uint32_t g_baud = 0, g_rmcN = 0;   // baud ที่เจอจริง / จำนวนประโยค RMC ที่ผ่าน checksum (ไว้วัดความถี่)
static volatile float    g_hz = 0;
// เวลา UTC จาก RMC : g_tBase = มิลลิวินาทีของวัน (UTC) ณ ตอนรับประโยค , g_tAt = millis() ตอนนั้น -> เดินต่อเองระหว่างประโยค/ตอนสัญญาณหาย
static volatile uint32_t g_tBase = 0, g_tAt = 0;
static volatile bool     g_tOk = false;

// GSV : เก็บแยกตามระบบดาวเทียม (GP/GL/GA/GB...) แล้วรวม
constexpr int NTALK = 5;
static int   visT[NTALK], finSum[NTALK], finCnt[NTALK], accSum[NTALK], accCnt[NTALK];
static volatile bool g_resetReq = false;
// ชนิดโมดูล : -1 = ยังไม่รู้ (รับอย่างเดียว ไม่ส่งคำสั่งตั้งค่า) , 0 = AT6558/ATGM336H (CASIC $PCAS) , 1 = u-blox NEO-6M (UBX)
// GPS_CHIP 2 = ตรวจเอง (ค่าเริ่มต้น : ใช้ได้ทั้งสองแบบโดยไม่ต้อง build ใหม่) ; 0 / 1 = บังคับชนิด
static volatile int8_t g_chip = (GPS_CHIP == 2) ? -1 : GPS_CHIP;
static volatile bool   g_ubxSeen = false;      // เห็นกรอบ UBX (B5 62) ตอบกลับจากโมดูล = u-blox       // ขอรีเซ็ตสถานะดาวเทียม (ทำในเธรด GPS เพื่อไม่ชนกับตัวแยกประโยค)

static int talkerIdx(const char* f0) {         // f0 = "GPGSV" ...
  switch (f0[0]) {
    case 'G': return f0[1] == 'P' ? 0 : (f0[1] == 'L' ? 1 : (f0[1] == 'A' ? 2 : (f0[1] == 'B' ? 3 : 4)));
    case 'B': return 3;
    default:  return 4;
  }
}
static void gsvTotals() {
  int vis = 0, sum = 0, cnt = 0;
  for (int i = 0; i < NTALK; i++) { vis += visT[i]; sum += finSum[i]; cnt += finCnt[i]; }
  g_vis = vis; g_cn0 = cnt ? (float)sum / cnt : 0; g_satT = millis() | 1;
}

static void handle(char* s) {                  // s = "$GPRMC,....*hh"
  char* star = strchr(s, '*');
  if (!star) return;
  uint8_t cs = 0;
  for (char* p = s + 1; p < star; p++) cs ^= (uint8_t)*p;
  if (cs != (uint8_t)strtoul(star + 1, nullptr, 16)) return;
  *star = 0;
  g_nmeaT = millis() | 1;
  char* f[24]; int n = 0;                       // แยกฟิลด์ (ฟิลด์ว่างยังนับ)
  f[n++] = s + 1;
  for (char* p = s + 1; *p && n < 24; p++) if (*p == ',') { *p = 0; f[n++] = p + 1; }
  if (strlen(f[0]) < 5) return;
  const char* ty = f[0] + 2;
  if (g_chip < 0) {                             // ตรวจชนิดโมดูลจากประโยคที่ได้
    if ((f[0][0] == 'G' && (f[0][1] == 'N' || f[0][1] == 'B')) || (f[0][0] == 'B' && f[0][1] == 'D')) g_chip = 0;   // ตัวพูด GN/GB/BD = ระบบหลายดาวเทียมของ AT6558 (NEO-6M พูด GP อย่างเดียว)
    else if (!strcmp(ty, "TXT") && n > 4 && strstr(f[4], "u-blox")) g_chip = 1;                                      // ข้อความตอนบูตของ u-blox
    else if (!strcmp(ty, "TXT") && n > 4 && strstr(f[4], "ANTENNA")) g_chip = 0;                                     // ข้อความสถานะเสาของ AT6558
  }
  if (!strcmp(ty, "RMC") && n > 7) {            // 2 = สถานะ A/V , 7 = ความเร็ว (knot)
    if (f[2][0] == 'A') {
      const char* ts = f[1];                     // 1 = เวลา UTC "hhmmss.sss"
      if (strlen(ts) >= 6 && isdigit((uint8_t)ts[0]) && isdigit((uint8_t)ts[1]) && isdigit((uint8_t)ts[2]) && isdigit((uint8_t)ts[3]) && isdigit((uint8_t)ts[4]) && isdigit((uint8_t)ts[5])) {
        const int hh = (ts[0] - '0') * 10 + (ts[1] - '0'), mm = (ts[2] - '0') * 10 + (ts[3] - '0'), ss = (ts[4] - '0') * 10 + (ts[5] - '0');
        uint32_t ms = 0;
        if (ts[6] == '.') { int d = 100; for (const char* q = ts + 7; *q && d && isdigit((uint8_t)*q); q++, d /= 10) ms += (uint32_t)(*q - '0') * d; }
        if (hh < 24 && mm < 60 && ss < 61) { g_tBase = ((uint32_t)(hh * 60 + mm) * 60 + ss) * 1000UL + ms; g_tAt = millis(); g_tOk = true; }
      }
      float kmh = atof(f[7]) * 1.852f;
      if (kmh < GPS_SPEED_FLOOR) kmh = 0;                  // กันค่าแกว่งตอนจอดนิ่ง
      g_kmh = kmh; g_kmhT = millis() | 1; g_seq = g_seq + 1;
    }                                           // สถานะ V (ยังไม่ล็อก) : ไม่ล้างค่า — ค่าเก่าหมดอายุเองใน 3 วินาที (กันความเร็วหายวูบตอนประโยคเดียวพลาดที่ 10 Hz)
    g_rmcN = g_rmcN + 1;
  } else if (!strcmp(ty, "GGA") && n > 8) {     // 6 = คุณภาพ , 7 = จำนวนดาวเทียมที่ใช้ , 8 = HDOP
    g_used = atoi(f[7]);
    g_acc = (atoi(f[6]) > 0 && f[8][0]) ? (int)(atof(f[8]) * 3.0f + 0.5f) : -1;   // ประมาณความแม่นยำ (m) ~ HDOP x 3
    g_satT = millis() | 1;
  } else if (!strcmp(ty, "GSV") && n > 3) {     // 1 = จำนวนข้อความ , 2 = ลำดับ , 3 = ดาวเทียมที่เห็น , 4.. = (prn,elev,az,snr) x4
    const int t = talkerIdx(f[0]), tot = atoi(f[1]), num = atoi(f[2]);
    visT[t] = atoi(f[3]);
    if (num == 1) { accSum[t] = 0; accCnt[t] = 0; }
    for (int i = 4; i + 3 < n; i += 4) { int snr = atoi(f[i + 3]); if (snr > 0) { accSum[t] += snr; accCnt[t]++; } }
    if (num >= tot) { finSum[t] = accSum[t]; finCnt[t] = accCnt[t]; gsvTotals(); }
  }
}

static void feed(char c) {
  static char buf[128]; static uint8_t len = 0; static uint8_t prev = 0;
  if (prev == 0xB5 && (uint8_t)c == 0x62) g_ubxSeen = true;            // กรอบ UBX จากโมดูล
  prev = (uint8_t)c;
  if (c == '$') { len = 0; buf[len++] = c; return; }
  if (!len) return;
  if (c == '\r' || c == '\n') { buf[len] = 0; handle(buf); len = 0; return; }
  if (len < sizeof buf - 1) buf[len++] = c; else len = 0;
}
// ---------------- เปิดพอร์ต / สแกน baud / ตั้งค่าโมดูล ----------------
constexpr uint32_t BAUD_UBX = 38400, BAUD_CASIC = 115200;           // baud ที่ตั้งให้เมื่อมีขา PIN_GPS_TX
static void gpsOpen(uint32_t baud) {
  Serial1.end();
  Serial1.setRxBufferSize(1024);
  Serial1.begin(baud, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);        // PIN_GPS_TX = -1 -> รับอย่างเดียว
  g_baud = baud;
}
static void gpsDrain() { while (Serial1.available()) feed((char)Serial1.read()); }
static bool gpsHear(uint32_t ms) {                                // true = ได้ประโยค NMEA ที่ checksum ถูกอย่างน้อย 1 ประโยคภายใน ms
  const uint32_t t0 = millis(), seen = g_nmeaT;
  while ((uint32_t)(millis() - t0) < ms) { gpsDrain(); if (g_nmeaT != seen) return true; delay(5); }
  return false;
}
static void ubxSend(uint8_t cls, uint8_t id, const uint8_t* pl, uint16_t n) {   // กรอบ UBX : B5 62 cls id lenL lenH payload ckA ckB
  if (PIN_GPS_TX < 0) return;
  uint8_t b[64]; if (n > 40) return;
  b[0] = 0xB5; b[1] = 0x62; b[2] = cls; b[3] = id; b[4] = n & 0xFF; b[5] = n >> 8;
  for (uint16_t i = 0; i < n; i++) b[6 + i] = pl[i];
  uint8_t a = 0, c = 0; for (uint16_t i = 2; i < 6 + n; i++) { a += b[i]; c += a; }
  b[6 + n] = a; b[7 + n] = c;
  Serial1.write(b, 8 + n); Serial1.flush(); delay(90);
}
static void ubxMsg(uint8_t msgId, uint8_t rate) { const uint8_t p[3] = {0xF0, msgId, rate}; ubxSend(0x06, 0x01, p, 3); }   // CFG-MSG : NMEA (0xF0) 00=GGA 01=GLL 02=GSA 03=GSV 04=RMC 05=VTG
static void gpsSend(const char* body) {                           // body = "PCAS02,100" -> "$PCAS02,100*1E\r\n"
  if (PIN_GPS_TX < 0) return;
  uint8_t cs = 0; for (const char* p = body; *p; p++) cs ^= (uint8_t)*p;
  char b[96]; const int n = snprintf(b, sizeof b, "$%s*%02X\r\n", body, cs);
  Serial1.write((const uint8_t*)b, n); Serial1.flush(); delay(90);
}
static uint32_t chipFastBaud() { return g_chip == 1 ? BAUD_UBX : BAUD_CASIC; }
static int      chipHz()       { return g_chip == 1 ? GPS_HZ_UBX : GPS_HZ_CASIC; }
static int gpsPeriodMs() { const int hz = chipHz(); return hz >= 10 ? 100 : hz >= 5 ? 200 : hz >= 4 ? 250 : hz >= 2 ? 500 : 1000; }
static bool gpsScan() {                                           // ลองทุก baud ที่โมดูลอาจตั้งไว้ จนได้ NMEA ที่ถูกต้อง
  static const uint32_t B[] = {GPS_BAUD, 115200, 38400, 57600, 19200, 4800};   // ค่าโรงงานก่อน
  for (int i = 0; i < 6; i++) { gpsOpen(B[i]); if (gpsHear(1300)) return true; }
  gpsOpen(GPS_BAUD); return false;
}
static void gpsProbeChip() {                                      // ยังไม่รู้ชนิด + มีขา TX : ถาม u-blox ด้วย UBX-MON-VER (AT6558 เมินคำสั่งนี้) ; ไม่มีขา TX ก็ไม่ต้องรู้ (ไม่มีอะไรจะตั้ง)
  if (g_chip >= 0 || PIN_GPS_TX < 0) return;
  g_ubxSeen = false;
  ubxSend(0x0A, 0x04, nullptr, 0);
  const uint32_t t0 = millis();
  while ((uint32_t)(millis() - t0) < 600 && !g_ubxSeen) { gpsDrain(); delay(5); }
  if (g_ubxSeen) g_chip = 1;
}
static void gpsConfigure() {                                      // ต้องมีขา PIN_GPS_TX และรู้ชนิดโมดูล ; ทำตอนเปิดเครื่อง ถ้าโมดูลยังไม่เป็นค่าที่ต้องการ
  if (PIN_GPS_TX < 0 || g_chip < 0) return;
  const uint32_t FAST = chipFastBaud();
  if (g_chip == 1) {
    // u-blox NEO-6M (UBX) : ตั้งที่ baud ปัจจุบันก่อน -> ค่อยเปลี่ยน baud เป็นขั้นสุดท้าย -> ฟังได้ค่อยบันทึก (ถ้าไม่ได้ ไม่บันทึก รีสตาร์ตแล้วโมดูลกลับค่าเดิม)
    const int hz = GPS_HZ_UBX > 5 ? 5 : (GPS_HZ_UBX < 1 ? 1 : GPS_HZ_UBX);
    const uint16_t per = (uint16_t)(gpsPeriodMs() < 200 ? 200 : gpsPeriodMs());
    ubxMsg(0x01, 0); ubxMsg(0x02, 0); ubxMsg(0x05, 0);               // ปิด GLL / GSA / VTG
    ubxMsg(0x04, 1);                                                // RMC ทุกพิกัด
    ubxMsg(0x00, (uint8_t)hz); ubxMsg(0x03, (uint8_t)hz);           // GGA / GSV ทุก ~1 วินาที
    { const uint8_t p[6] = {(uint8_t)(per & 0xFF), (uint8_t)(per >> 8), 1, 0, 1, 0}; ubxSend(0x06, 0x08, p, 6); }          // CFG-RATE
    { uint8_t p[36] = {0}; p[0] = 0x01; p[2] = 4; ubxSend(0x06, 0x24, p, 36); }                                              // CFG-NAV5 : โหมดรถยนต์ (dynModel 4)
    if (g_baud != FAST) {
      uint8_t p[20] = {0}; p[0] = 1; p[4] = 0xD0; p[5] = 0x08;       // CFG-PRT UART1 , 8N1
      p[8] = FAST & 0xFF; p[9] = (FAST >> 8) & 0xFF; p[10] = (FAST >> 16) & 0xFF; p[11] = FAST >> 24;
      p[12] = 0x07; p[14] = 0x03;                                    // เข้า UBX+NMEA+RTCM / ออก UBX+NMEA
      ubxSend(0x06, 0x00, p, 20);
      gpsOpen(FAST);
      if (!gpsHear(1500)) { gpsScan(); return; }                      // ไม่ตอบที่ baud ใหม่ -> หา baud เดิมให้เจอ ไม่บันทึก ใช้งานต่อได้
    }
    { uint8_t p[13] = {0}; p[4] = 0xFF; p[5] = 0xFF; p[12] = 0x17; ubxSend(0x06, 0x09, p, 13); }                             // CFG-CFG : บันทึกลง BBR/EEPROM ของโมดูล
  } else {
    // AT6558 / ATGM336H (CASIC $PCAS)
    gpsSend("PCAS03,5,0,0,5,1,0,0,0,0,0,,,0,0,,,,0");              // ส่งเฉพาะ RMC (ทุกพิกัด) + GGA/GSV (ทุก 5 พิกัด) ลดภาระสาย
    if (g_baud != FAST) {
      gpsSend("PCAS01,5");                                          // 115200
      gpsOpen(FAST);
      if (!gpsHear(1500)) { gpsScan(); return; }
    }
    gpsSend("PCAS11,3");                                            // โหมดรถยนต์
    gpsSend("PCAS04,3");                                            // GPS + BeiDou
    char b[24]; snprintf(b, sizeof b, "PCAS02,%d", gpsPeriodMs()); gpsSend(b);
    gpsSend("PCAS00");                                              // บันทึกลงโมดูล
  }
}
static float gpsMeasure(uint32_t ms) {                            // วัดความถี่ RMC (ครั้ง/วินาที) ในช่วง ms
  const uint32_t n0 = g_rmcN, t0 = millis();
  while ((uint32_t)(millis() - t0) < ms) { gpsDrain(); delay(5); }
  return (float)(g_rmcN - n0) * 1000.0f / (float)(millis() - t0);
}
static void gpsAdopt() {                                          // เจอโมดูลแล้ว : ถ้ายังไม่ได้ baud/ความถี่ที่ต้องการ ค่อยตั้งค่า (ตั้งแล้วโมดูลจำไว้ ครั้งต่อไปไม่ต้องเขียนซ้ำ)
  const float hz = gpsMeasure(2200);
  gpsProbeChip();
  if (g_chip < 0 || PIN_GPS_TX < 0) return;                       // ไม่รู้ชนิด หรือไม่มีขา TX : รับอย่างเดียวตามที่โมดูลส่งมา
  if (g_baud != chipFastBaud() || hz < chipHz() * 0.8f) gpsConfigure();
}
static void gpsTask(void*) {
  if (gpsScan()) gpsAdopt();
  uint32_t tHz = millis(), nHz = g_rmcN, tScan = millis();
  for (;;) {
    gpsDrain();
    if (g_resetReq) {                                              // รีเซ็ตสถานะดาวเทียม
      g_resetReq = false;
      g_kmhT = 0; g_kmh = 0; g_used = g_vis = g_acc = -1; g_cn0 = 0; g_satT = 0;
      for (int i = 0; i < NTALK; i++) visT[i] = finSum[i] = finCnt[i] = accSum[i] = accCnt[i] = 0;
      if (g_chip == 1) { const uint8_t p[4] = {0x00, 0x00, 0x02, 0x00}; ubxSend(0x06, 0x04, p, 4); }   // UBX-CFG-RST : สตาร์ตร้อน (เก็บ almanac/ephemeris) รีสตาร์ตเฉพาะส่วน GNSS
      else if (g_chip == 0) gpsSend("PCAS10,0");                                                        // สตาร์ตร้อน
    }
    const uint32_t now = millis();
    if (now - tHz >= 2000) { g_hz = (float)(g_rmcN - nHz) * 1000.0f / (float)(now - tHz); tHz = now; nHz = g_rmcN; }
    if (!gpsModuleAlive() && now - tScan > 15000) {               // ไม่มีข้อมูลเกิน 15 วินาที (โมดูลเพิ่งได้ไฟ/ถูกรีเซ็ต/baud เปลี่ยน) -> สแกนใหม่
      tScan = now; if (gpsScan()) gpsAdopt();
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
void gpsBegin() {
#if GPS_MODULE
  gpsOpen(GPS_BAUD);
  xTaskCreatePinnedToCore(gpsTask, "gps", 4096, nullptr, 1, nullptr, 0);
#endif
}
void gpsResetStatus() { g_resetReq = true; }
float gpsRateHz() { return g_hz; }                                // ความถี่ RMC ที่วัดได้จริง (พิกัด/วินาที)
uint32_t gpsBaud() { return g_baud; }

// ---------------- โมดูล ----------------
bool gpsModuleAlive() { uint32_t t = g_nmeaT; return t && (int32_t)(millis() - t) < 3000; }
bool gpsModuleSpeed(float& kmh) {
  uint32_t t = g_kmhT;
  if (!t || (int32_t)(millis() - t) > 3000) return false;
  kmh = g_kmh; return true;
}

// ---------------- เวลาไทย (UTC + TIME_ZONE_MIN) จากโมดูล GPS ----------------
bool gpsThaiTime(uint8_t& h, uint8_t& m, uint8_t& s) {
  if (!g_tOk) return false;                       // ยังไม่เคยล็อกดาวเทียมเลย
  uint32_t b, a;
  do { b = g_tBase; a = g_tAt; } while (b != g_tBase || a != g_tAt);   // อ่านคู่ค่าให้ตรงกัน (เขียนจากอีก core)
  uint64_t ms = (uint64_t)b + (uint32_t)(millis() - a) + (uint64_t)((TIME_ZONE_MIN + 1440) % 1440) * 60000ULL;
  ms %= 86400000ULL;
  const uint32_t sec = (uint32_t)(ms / 1000);
  h = sec / 3600; m = (sec / 60) % 60; s = sec % 60;
  return true;
}

// ---------------- เลือกแหล่ง : มือถือก่อน (ถ้าต่ออยู่และมีค่า GPS สด) ไม่งั้นโมดูล ----------------
static bool phoneSpeed(float& k) { return mobileClients() > 0 && mobileSpeed(k); }
int  navSource() {
  float k;
  if (phoneSpeed(k)) return NAV_PHONE;
  if (gpsModuleSpeed(k)) return NAV_MODULE;
  return NAV_NONE;
}
bool navAvailable() { return mobileClients() > 0 || gpsModuleAlive(); }
bool navSpeed(float& kmh) { return phoneSpeed(kmh) || gpsModuleSpeed(kmh); }
bool navSat(MobSat& s) {
  if (mobileClients() > 0 && mobileSat(s)) return true;
  uint32_t t = g_satT;
  if (!t || (int32_t)(millis() - t) > 5000) return false;
  s.vis = g_vis; s.used = g_used; s.acc = g_acc; s.cn0 = g_cn0;
  return true;
}
bool navFix(float& kmh, uint32_t& tms, uint32_t& seq) {
  float k;
  if (phoneSpeed(k) || !gpsModuleSpeed(k)) {    // มือถือมีค่า (หรือไม่มีทั้งคู่) -> ตามมือถือ
    if (mobileClients() > 0 && mobileFix(kmh, tms, seq)) return true;
    if (!gpsModuleSpeed(k)) return false;
  }
  uint32_t t = g_kmhT;
  if (!t) return false;
  kmh = g_kmh; tms = t; seq = 0x80000000UL | g_seq;
  return true;
}
