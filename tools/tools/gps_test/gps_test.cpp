// ทดสอบตรรกะ GPS ของเกจ (src/gps.cpp) กับโมดูลจำลองแบบ ATGM336H : สแกน baud, ตั้งค่า 10 Hz/115200, ไม่เขียนซ้ำเมื่อโมดูลตั้งไว้แล้ว, ถอยกลับเมื่อโมดูลไม่ตอบ
// build: g++ -std=gnu++17 -I. -I../../include -I../../src gps_test.cpp -o gps_test && ./gps_test   (เพิ่ม -DPIN_GPS_TX=17 สำหรับกรณีต่อขา TX)
#include "Arduino.h"
#include <string>
uint32_t g_ms = 0; TaskFunction_t g_taskFn = nullptr; HardwareSerial Serial1;
struct Mod {                                                  // โมดูลจำลอง
  uint32_t baud = 9600, period = 1000; bool saved = false, deaf_to_baud = false, fixA = true, isU = false, txt = false; int cmds = 0, pcas = 0; std::string line; std::vector<std::string> log; int cnt = 0, tick = 0;
  static uint8_t cs(const std::string& b) { uint8_t c = 0; for (char ch : b) c ^= (uint8_t)ch; return c; }
  void emit(const std::string& body) { char b[160]; int n = snprintf(b, sizeof b, "$%s*%02X\r\n", body.c_str(), cs(body)); push((const uint8_t*)b, n); }
  void push(const uint8_t* p, int n);
  void rx(uint8_t c) {
    if (c == '$') line.clear(); line += (char)c;
    if (c == '\n') {
      size_t st = line.find('*'); if (line[0] == '$' && st != std::string::npos) {
        std::string body = line.substr(1, st - 1); if (cs(body) == (uint8_t)strtoul(line.c_str() + st + 1, nullptr, 16)) {
          if (isU) { line.clear(); return; }                  // u-blox ไม่รู้จักคำสั่ง $PCAS
          cmds++; log.push_back(body);
          if (body.rfind("PCAS01,", 0) == 0 && !deaf_to_baud) { static const uint32_t B[] = {4800, 9600, 19200, 38400, 57600, 115200}; int i = atoi(body.c_str() + 7); if (i >= 0 && i < 6) baud = B[i]; }
          if (body.rfind("PCAS02,", 0) == 0) period = atoi(body.c_str() + 7);
          if (body == "PCAS00") saved = true;
        }
      }
      line.clear();
    }
  }
  void step() {                                                // 1 ms
    if (++tick % period) return; cnt++;
    const std::string T = isU ? "GP" : "GN";
    if (isU && txt && cnt == 1) emit("GPTXT,01,01,02,u-blox ag - www.u-blox.com");
    emit(T + std::string("RMC,123519.00,") + (fixA ? "A" : "V") + ",1345.0000,N,10030.0000,E,10.0,84.4,230394,,,A");
    if (cnt % 5 == 0) { emit(T + "GGA,123519.00,1345.0000,N,10030.0000,E,1,12,0.9,10.0,M,0.0,M,,"); emit("GPGSV,1,1,04,01,40,083,41,02,17,308,43,03,07,344,36,04,22,190,40"); }
  }
} mod;
void Mod::push(const uint8_t* p, int n) { if (!Serial1.open) return; for (int i = 0; i < n; i++) Serial1.rx.push_back(Serial1.baud == baud ? p[i] : (uint8_t)(p[i] ^ 0xA5 ^ (i * 37))); }   // baud ไม่ตรง = ขยะ
void HardwareSerial::begin(uint32_t b, int, int, int) { baud = b; open = true; rx.clear(); }
std::vector<uint8_t> g_ubx; std::vector<std::vector<uint8_t>> g_frames; bool g_ubxBad = false;
void ubxFeed(const uint8_t* p, size_t n) {            // โมดูล u-blox จำลอง : ตรวจ checksum ของกรอบ UBX ที่ได้รับ แล้วทำตามคำสั่ง CFG-PRT / CFG-RATE / CFG-CFG
  for (size_t i = 0; i < n; i++) g_ubx.push_back(p[i]);
  while (g_ubx.size() >= 8) {
    if (g_ubx[0] != 0xB5 || g_ubx[1] != 0x62) { g_ubx.erase(g_ubx.begin()); continue; }
    size_t len = g_ubx[4] | (g_ubx[5] << 8); if (g_ubx.size() < 8 + len) return;
    uint8_t a = 0, c = 0; for (size_t i = 2; i < 6 + len; i++) { a += g_ubx[i]; c += a; }
    if (a != g_ubx[6 + len] || c != g_ubx[7 + len]) g_ubxBad = true;
    std::vector<uint8_t> f(g_ubx.begin(), g_ubx.begin() + 8 + len);
    if (!mod.isU) { g_ubx.erase(g_ubx.begin(), g_ubx.begin() + 8 + len); continue; }   // AT6558 เมินกรอบ UBX
    g_frames.push_back(f);
    if (f[2] == 0x0A && f[3] == 0x04) { uint8_t r[48] = {0xB5, 0x62, 0x0A, 0x04, 40, 0}; uint8_t a = 0, c = 0; for (int i = 2; i < 46; i++) { a += r[i]; c += a; } r[46] = a; r[47] = c; mod.push(r, 48); }   // MON-VER ตอบกลับ
    if (f[2] == 6 && f[3] == 0 && len == 20 && !mod.deaf_to_baud) mod.baud = f[14] | (f[15] << 8) | (f[16] << 16) | ((uint32_t)f[17] << 24);
    if (f[2] == 6 && f[3] == 8) mod.period = f[6] | (f[7] << 8);
    if (f[2] == 6 && f[3] == 9) mod.saved = true;
    g_ubx.erase(g_ubx.begin(), g_ubx.begin() + 8 + len);
  }
}
int g_writes = 0, g_ubxWrites = 0;
size_t HardwareSerial::write(const uint8_t* p, size_t n) { if (!open) return 0; g_writes++; if (n && p[0] == 0xB5) g_ubxWrites++; if (baud == mod.baud) { ubxFeed(p, n); for (size_t i = 0; i < n; i++) mod.rx(p[i]); } return n; }
struct Done {}; uint32_t g_limit = 0;
uint32_t millis() { return g_ms; }
void delay(uint32_t ms) { while (ms--) { g_ms++; mod.step(); } }
void vTaskDelay(uint32_t ms) { delay(ms); if (g_ms > g_limit) throw Done(); }
bool mobileClients_ = false; int mobileClients() { return 0; } bool mobileSpeed(float&) { return false; } bool mobileSat(struct MobSat&) { return false; } bool mobileFix(float&, uint32_t&, uint32_t&) { return false; }
#include "../../src/gps.cpp"
static int fails = 0; static void ok(bool c, const char* m) { printf("%s %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static void spin(uint32_t ms) { uint32_t t0 = g_ms; while (g_ms - t0 < ms) { delay(5); gpsDrain(); } }   // เดินต่อเนื่องแบบ task จริง (ไม่รีสตาร์ตการสแกน)
static void run(uint32_t sec) { g_limit = g_ms + sec * 1000; try { if (g_taskFn) g_taskFn(nullptr); } catch (Done&) {} }
static void fresh(uint32_t baud, uint32_t period, bool saved = false) { g_ubx.clear(); g_frames.clear(); g_ubxBad = false; g_writes = g_ubxWrites = 0; g_chip = (GPS_CHIP == 2) ? -1 : GPS_CHIP; g_ms = 100000; mod = Mod(); mod.baud = baud; mod.period = period; mod.saved = saved; Serial1 = HardwareSerial(); g_rmcN = 0; g_nmeaT = 0; g_kmhT = 0; g_hz = 0; g_baud = 0; }
static int cls6() { int n = 0; for (auto& f : g_frames) if (f[2] == 6) n++; return n; }
static void scenarioNoTx(bool u) {
  const char* N = u ? "[u-blox]" : "[ATGM336H]";
  fresh(9600, 1000); mod.isU = u; gpsBegin(); run(40);
  printf("%s ", N); ok(g_baud == 9600 && g_hz > 0.8f && g_hz < 1.2f && g_writes == 0, "ไม่มีขา TX : หา baud 9600 เจอ วัด ~1 Hz ไม่ส่งอะไรออกสายเลย");
  fresh(115200, 100, true); mod.isU = u; gpsBegin(); run(40);
  printf("%s ", N); ok(g_baud == 115200 && g_hz > 9.0f && g_writes == 0, "ตั้งล่วงหน้าไว้ 115200 / 10 Hz : เจอเอง ใช้ได้เลย");
  fresh(38400, 200, true); mod.isU = u; gpsBegin(); run(40);
  printf("%s ", N); ok(g_baud == 38400 && g_hz > 4.0f && g_writes == 0, "ตั้งล่วงหน้าไว้ 38400 / 5 Hz : เจอเอง ใช้ได้เลย");
}
static void scenarioCasicTx() {
  printf("[ATGM336H + ต่อขา TX]\n");
  fresh(9600, 1000); gpsBegin(); run(40);
  ok(g_chip == 0, "ตรวจเจอว่าเป็น AT6558/ATGM336H จากตัวพูด GN");
  ok(g_baud == 115200 && mod.baud == 115200 && mod.period == 100 && mod.saved && g_hz > 9.0f && g_hz < 11.0f, "ตั้ง 115200 + 10 Hz + บันทึกลงโมดูล");
  bool a = false, b = false, c = false, d = false; for (auto& l : mod.log) { a |= l.rfind("PCAS03,", 0) == 0; b |= l == "PCAS11,3"; c |= l == "PCAS04,3"; d |= l.rfind("PCAS10", 0) == 0; }
  ok(a && b && c && !d, "ส่ง PCAS03/11/04 ครบ และไม่ส่งสตาร์ตร้อน (PCAS10) ตอนบูต");
  ok(g_ubxWrites == 0, "ไม่ส่งกรอบ UBX ใส่ ATGM336H เลย");
  float k; ok(gpsModuleSpeed(k) && fabsf(k - 18.52f) < .1f, "อ่านความเร็วจาก RMC ได้ 10 kn = 18.52 km/h");
  uint32_t b0 = mod.baud, p0 = mod.period; fresh(b0, p0, true); gpsBegin(); run(30);
  ok(mod.cmds == 0 && g_baud == 115200 && g_hz > 9.0f, "เปิดเครื่องรอบสอง : ไม่ส่งคำสั่งซ้ำ");
  fresh(9600, 1000); mod.deaf_to_baud = true; gpsBegin(); run(60);
  ok(g_baud == 9600 && gpsModuleAlive() && g_hz > .8f, "โมดูลไม่ตอบเปลี่ยน baud : ถอยกลับ 9600 ใช้ต่อได้");
  fresh(38400, 1000); gpsBegin(); run(60); ok(gpsModuleAlive() && mod.baud == 115200, "โมดูลตั้งไว้ 38400 : สแกนเจอแล้วตั้งเป็น 115200");
  fresh(9600, 1000); gpsBegin(); run(40); gpsResetStatus(); run(2);
  bool r = false; for (auto& l : mod.log) r |= l == "PCAS10,0"; ok(r, "ปุ่มรีเซ็ตสถานะดาวเทียม : ส่งสตาร์ตร้อน PCAS10,0");
}
static void scenarioUbxTx(bool txtSeen) {
  printf("[NEO-6M + ต่อขา TX%s]\n", txtSeen ? " (เห็นข้อความบูต)" : " (พลาดข้อความบูต -> ถามด้วย MON-VER)");
  fresh(9600, 1000); mod.isU = true; mod.txt = txtSeen; gpsBegin(); run(40);
  ok(g_chip == 1, "ตรวจเจอว่าเป็น u-blox");
  ok(!g_ubxBad, "กรอบ UBX ทุกกรอบ checksum ถูกต้อง");
  ok(g_baud == 38400 && mod.baud == 38400 && mod.period == 200 && mod.saved && g_hz > 4.0f && g_hz < 6.0f, "ตั้ง 38400 + 5 Hz + บันทึก (CFG-CFG)");
  ok(g_frames.size() && g_frames.back()[2] == 6 && g_frames.back()[3] == 9, "CFG-CFG (บันทึก) เป็นคำสั่งสุดท้าย หลังยืนยันว่าฟังที่ baud ใหม่ได้");
  ok(mod.cmds == 0, "ไม่ส่งคำสั่ง $PCAS ใส่ NEO-6M เลย");
  size_t f0 = g_frames.size(); (void)f0; uint32_t b0 = mod.baud, p0 = mod.period; fresh(b0, p0, true); mod.isU = true; mod.txt = txtSeen; gpsBegin(); run(30);
  ok(cls6() == 0 && g_baud == 38400 && g_hz > 4.0f, "เปิดเครื่องรอบสอง : ไม่ส่งคำสั่งตั้งค่าซ้ำ");
  fresh(9600, 1000); mod.isU = true; mod.txt = txtSeen; mod.deaf_to_baud = true; gpsBegin(); run(60);
  ok(g_baud == 9600 && gpsModuleAlive(), "โมดูลไม่ยอมเปลี่ยน baud : ถอยกลับ 9600 ใช้ต่อได้ (ไม่บันทึก)");
  fresh(9600, 1000); mod.isU = true; mod.txt = txtSeen; gpsBegin(); run(40); gpsResetStatus(); run(2);
  bool r = false; for (auto& f : g_frames) r |= f[2] == 6 && f[3] == 4; ok(r, "ปุ่มรีเซ็ตสถานะดาวเทียม : ส่ง UBX-CFG-RST (สตาร์ตร้อน)");
}
int main() {
  const bool TX = PIN_GPS_TX >= 0; printf("PIN_GPS_TX=%d GPS_CHIP=%d\n", (int)PIN_GPS_TX, (int)GPS_CHIP);
  if (!TX) { scenarioNoTx(false); scenarioNoTx(true); }
  else {
    if (GPS_CHIP != 1) scenarioCasicTx();
    if (GPS_CHIP != 0) { scenarioUbxTx(true); scenarioUbxTx(false); }
  }
  // 6) สถานะ V ไม่ล้างความเร็วทันที (กันวูบ) และหมดอายุใน 3 วินาที
  fresh(GPS_BAUD, 100, true); mod.isU = (GPS_CHIP == 1); gpsBegin(); g_limit = g_ms + 15000; try { g_taskFn(nullptr); } catch (Done&) {}
  float k = 0; ok(gpsModuleSpeed(k), "ล็อกอยู่ : มีความเร็ว");
  mod.fixA = false; spin(1000);
  ok(gpsModuleSpeed(k), "ประโยค V 1 วินาที : ความเร็วยังไม่หายวูบ");
  spin(3000);
  ok(!gpsModuleSpeed(k), "เสียล็อกนานเกิน 3 วินาที : ไม่ส่งค่าเก่า");
  printf("%s\n", fails ? "FAILED" : "ALL PASSED"); return fails ? 1 : 0;
}
