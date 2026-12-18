#include "ui.h"
#include "config.h"
#include "map.h"
// ภาพบูต/รีบูต : ภาพเดียวตายตัว include/splash_custom.h (RGB565 320x240 ดัชนี 256 สี) ไม่สลับ ไม่สุ่ม
// สร้างภาพใหม่ด้วย:  python3 tools/pack_pal.py --splash ภาพ.jpg   (ใช้ภาพ 320x240 ได้ตรงๆ) แล้วคัดลอก include/splash_1.h ทับ include/splash_custom.h
#if SPLASH_IMAGE_ON
#  include "splash_custom.h"
#endif
#include "thai_font.h"
#include "race_font.h"
#if HOME_USE_BG
#include "home_bg.h"
#include "num_font.h"
#endif
#include "mobile.h"
#include "gps.h"
#include "ble.h"
#include "splash_img.h"
#include <LittleFS.h>
#include "ota.h"
#include "rom.h"
#include "fwinfo.h"
#include <Preferences.h>
#include <math.h>

// ============================================================
//  Dark Racing UI  -  320x240 landscape
//  หน้า: HOME / MAP GRID / PLOT / FLASH / DTC / SYS / MENU   (NUI ssk Remap)
// ============================================================

MirrorTFT tft;
static Preferences prefs;

// ---------------- สี ----------------
constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t C_BG    = 0x0000;
constexpr uint16_t C_PANEL = rgb565(20, 25, 36);
constexpr uint16_t C_EDGE  = rgb565(70, 82, 104);
constexpr uint16_t C_GRID  = rgb565(34, 40, 52);
constexpr uint16_t C_TXT   = rgb565(245, 248, 255);
constexpr uint16_t C_DIM   = rgb565(165, 176, 196);
constexpr uint16_t C_CYAN  = rgb565(2, 240, 253);
constexpr uint16_t C_GREEN = rgb565(42, 249, 51);
constexpr uint16_t C_YEL   = rgb565(253, 238, 3);
constexpr uint16_t C_ORG   = rgb565(254, 144, 2);
constexpr uint16_t C_RED   = rgb565(252, 10, 32);
constexpr uint16_t C_BLUE  = rgb565(0, 163, 252);
constexpr uint16_t C_PURP  = rgb565(199, 26, 249);
constexpr uint16_t C_MAG   = rgb565(250, 14, 252);

static uint16_t lerpc(uint16_t a, uint16_t b, float t) {
  if (t < 0) t = 0; if (t > 1) t = 1;
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) | (int)(ab + (bb - ab) * t));
}
static inline uint16_t dimc(uint16_t c, uint8_t n) { while (n--) c = (c & 0xF7DE) >> 1; return c; }

// ---------------- layout ----------------
constexpr int TOP_H = 22;
constexpr int NAV_Y = 212;
constexpr int CT = TOP_H;            // content top
constexpr int CH = NAV_Y - TOP_H;    // content height = 190
constexpr int NPAGES = 12;     // รวมหน้า MENU, หน้าตั้งค่าแจ้งเตือน และหน้าเชื่อมมือถือ
constexpr int NAVN = 6;        // หน้าที่อยู่ในแถบเมนูล่างและวงปัด (ไม่รวม MENU)
enum { P_HOME = 0, P_GRID, P_RUN, P_DATA, P_DTC, P_SYS, P_MENU, P_ALERT, P_PHONE, P_FW, P_PLOT, P_TRIP };   // v42: วัดระยะ (RUN) อยู่ช่องที่ 3 แทนกราฟ ; กราฟ (PLOT) เข้าได้จาก MENU
static const char* PAGE_NAMES[NPAGES] = {"HOME", "GRID", "DIST", "FLASH", "DTC", "SYS", "MENU", "ALERT", "PHONE", "FIRMWARE", "PLOT", "TRIP"};
static void gotoPage(int p);

// ---------------- สถานะเครื่อง -> สี ----------------
static uint16_t colEot(float c) {
  if (c < EOT_COLD) return c < 40 ? C_BLUE : C_CYAN;
  if (c <= EOT_HOT) return C_GREEN;
  if (c <= EOT_CRIT) return C_YEL;
  return C_RED;
}
static uint16_t colBatt(float v) {
  if (v < 1.0f) return C_DIM;
  if (v < BATT_LOW) return C_RED;
  if (v < BATT_WARN_LOW) return C_ORG;
  if (v <= BATT_HIGH) return C_GREEN;
  return C_RED;
}
static uint16_t colAfr(float a) {
  if (a < 1.0f) return C_DIM;
  if (a < 12.0f) return C_RED;
  if (a < 13.5f) return C_ORG;
  if (a <= 15.5f) return C_GREEN;
  if (a <= 17.0f) return C_YEL;
  return C_ORG;
}
static uint16_t colRpm(float r) {
  if (r >= RPM_REDLINE) return C_RED;
  if (r >= RPM_WARN) return C_ORG;
  return C_TXT;
}


// ============================================================
//  ภาษา EN / TH  : แปลข้อความตอนวาด (txt) ด้วยตารางคำแปล + ฟอนต์ไทยบิตแมป (thai_font.h)
//  ข้อความที่ไม่มีในตาราง (เช่น RPM, TPS, AFR) จะแสดงเป็นอังกฤษตามเดิม
// ============================================================
static uint8_t g_lang = 0;                 // 0 = EN, 1 = TH
static void savePrefs();
static void langApply();

struct ThTr { const char* en; const char* th; };
static const ThTr TH_TR[] = {
  {"DISTANCE", "วัดระยะ"}, {"START", "เริ่ม"}, {"STOP", "หยุด"}, {"RESET", "รีเซ็ต"}, {"STAND", "ออกตัว"}, {"ROLL", "ทันที"},
  {"GPS CONNECTED", "เชื่อมต่อดาวเทียมแล้ว"}, {"GPS 3D", "เชื่อมต่อดาวเทียม 3D"}, {"SEARCHING GPS...", "กำลังค้นหาดาวเทียม..."}, {"LOCKING...", "กำลังล็อกสัญญาณ..."}, {"NO PHONE", "ยังไม่ต่อมือถือ"},
  {"VERY GOOD", "ดีมาก"}, {"GOOD", "ดี"}, {"FAIR", "พอใช้"}, {"WEAK", "อ่อน"}, {"VERY WEAK", "อ่อนมาก"}, {"NO GPS", "ยังไม่มี GPS"}, {"DIST", "ระยะ"}, {"TIME", "เวลา"},
  {"RUN", "วัดระยะ"}, {"GPS READY", "พร้อมวัด"}, {"WAIT SIGNAL", "รอสัญญาณแรง"},
  {"HOME", "หน้าหลัก"}, {"MAP GRID", "กริดแมพ"}, {"PLOT", "กราฟ"}, {"FLASH", "แฟลช"},
  {"SYS", "ระบบ"}, {"MENU", "เมนู"}, {"BACK", "กลับ"}, {"< BACK", "< กลับ"},
  {"SMART GAUGE", "เกจอัจฉริยะ"}, {"GAUGE", "เกจอัจฉริยะ"}, {"SPEED", "ความเร็ว"},
  {"DEMO MODE", "โหมดทดลอง"}, {"DEMO", "ทดลอง"}, {"ONLINE", "ออนไลน์"}, {"CONNECT", "กำลังต่อ"},
  {"CONNECTING", "กำลังเชื่อมต่อ"}, {"CONNECTING...", "กำลังเชื่อมต่อ..."},
  {"ECU CONNECTED", "ECU เชื่อมต่อแล้ว"}, {"ECU OFFLINE", "ECU ออฟไลน์"},
  {"OFF", "ปิด"}, {"ON", "เปิด"}, {"DISABLED", "ปิดใช้งาน"},
  {"NO ECU", "ไม่ต่อ"}, {"READY", "พร้อม"}, {"WAIT", "รอ"},
  {"REC", "บันทึก"}, {"REC  ON", "บันทึก: เปิด"}, {"SAVE", "เซฟ"}, {"CLEAR", "ล้าง"},
  {"SURE?", "แน่ใจ?"}, {"CONFIRM?", "ยืนยัน?"},
  {"LIVE ON", "ตามสด: เปิด"}, {"LIVE OFF", "ตามสด: ปิด"},
  {"RECORDING AFR / INJ / IGT", "กำลังบันทึก AFR / INJ / IGT"},
  {"REC OFF - SAVED", "หยุดบันทึก - เซฟแล้ว"}, {"REC OFF - SAVE FAILED", "หยุดบันทึก - เซฟไม่สำเร็จ"},
  {"MAP CLEARED", "ล้างแมพแล้ว"}, {"SAVING...", "กำลังเซฟ..."}, {"SAVE FAILED", "เซฟไม่สำเร็จ"},
  {"CSV -> SERIAL 115200", "ส่ง CSV ออก Serial 115200"}, {"CSV SENT", "ส่ง CSV แล้ว"},
  {"NO MEMORY FOR GRAPH", "หน่วยความจำไม่พอสำหรับกราฟ"},
  {"MODE", "โหมด"}, {"GEAR", "เกียร์"}, {"NEUTRAL", "เกียร์ว่าง"}, {"IN GEAR", "ติดเกียร์"},
  {"STATUS", "สถานะ"}, {"ECU ID", "รหัส ECU"}, {"FLASH COUNT", "จำนวนแฟลช"}, {"UPDATE RATE", "อัตราอัปเดต"},
  {"ERRORS", "ข้อผิดพลาด"}, {"FREE HEAP", "หน่วยความจำว่าง"}, {"UPTIME", "เวลาเปิดเครื่อง"}, {"LIGHT", "สว่าง"},
  {"DEMO: ON", "ทดลอง: เปิด"}, {"DEMO: OFF", "ทดลอง: ปิด"}, {"RECONNECT", "ต่อใหม่"},
  {"ECU: ON", "ECU: เปิด"}, {"ECU: OFF", "ECU: ปิด"},
  {"CURRENT", "ปัจจุบัน"}, {"HISTORY", "ประวัติ"}, {"READ", "อ่านรหัส"}, {"RESET ECU", "รีเซ็ต ECU"},
  {"PRESS READ", "กดอ่านรหัส"}, {"NO CODES", "ไม่มีรหัสเสีย"},
  {"Reading codes...", "กำลังอ่านรหัส..."}, {"Read failed (no ECU reply)", "อ่านไม่สำเร็จ (ECU ไม่ตอบ)"},
  {"Clearing codes...", "กำลังลบรหัส..."}, {"Codes cleared OK", "ลบรหัสสำเร็จ"}, {"Clear failed", "ลบไม่สำเร็จ"},
  {"Resetting ECU...", "กำลังรีเซ็ต ECU..."}, {"ECU reset OK", "รีเซ็ต ECU สำเร็จ"}, {"Reset failed", "รีเซ็ตไม่สำเร็จ"},
  {"ECU not connected", "ยังไม่ได้ต่อ ECU"},
  {"ALERT SETTINGS", "ตั้งค่าแจ้งเตือน"}, {"HIGH TEMP ALERT (C)", "แจ้งเตือนเครื่องร้อน (C)"},
  {"SHIFT ALERT (RPM)", "แจ้งเตือนเปลี่ยนเกียร์ (รอบ)"}, {"HIGH TEMP", "เครื่องร้อน!"}, {"SHIFT UP!", "เปลี่ยนเกียร์!"},
  {"HOT!", "ร้อน!"}, {"SHIFT!", "เปลี่ยน!"},
  {"PHONE LINK", "เชื่อมมือถือ"}, {"WI-FI", "ไวไฟ"}, {"NAME", "ชื่อ"}, {"PASS", "รหัส"}, {"OPEN", "เปิดที่"},
  {"PHONES", "มือถือที่ต่อ"}, {"GPS SPEED", "ความเร็ว GPS"}, {"AUTO", "อัตโนมัติ"}, {"PHONE", "มือถือ"},
  {"BOUNCE MODE", "โหมดเด้ง"}, {"QUICK LOCK", "ล็อกโหมดด่วน"}, {"BOUNCE", "เด้ง!"}, {"LOCK", "ล็อก"},
  {"MODEL: AUTO", "รุ่น: ออโต้"}, {"MODEL: AUTO-CTS", "รุ่น: ออโต้-CTS"}, {"MODEL: MANUAL", "รุ่น: เกียร์"}, {"ALERT", "แจ้งเตือน"},
};
// แปลทีละคำ (สำหรับข้อความที่มีตัวเลขปนอยู่ เช่น "CEL 0/15914", "SAVED 120 PTS")
static const ThTr TH_WORDS[] = {
  {"CEL", "ช่อง"}, {"PTS", "จุด"}, {"STEP", "ระยะ"}, {"SAVED", "เซฟแล้ว"}, {"ZOOM", "ซูม"},
  {"Read", "อ่าน"}, {"OK:", "สำเร็จ:"}, {"now", "ปัจจุบัน"}, {"history", "ประวัติ"},
};
static const char* PAGE_NAMES_TH[NPAGES]  = {"หลัก", "กริด", "วัดระยะ", "แฟลช", "DTC", "ระบบ", "เมนู", "แจ้งเตือน", "มือถือ", "เฟิร์มแวร์", "กราฟ", "ทริป"};            // แถบเมนูล่าง (ช่องแคบ)
static const char* PAGE_TITLES_TH[NPAGES] = {"หน้าหลัก", "กริดแมพ", "วัดระยะ", "แฟลช ECU", "รหัสเสีย (DTC)", "ระบบ", "เมนู", "ตั้งค่าแจ้งเตือน", "เชื่อมมือถือ", "ข้อมูลเฟิร์มแวร์", "กราฟ", "ระยะทาง TRIP"};   // หัวเรื่อง

static bool thHasNonAscii(const char* s) { for (; *s; s++) if ((uint8_t)*s >= 0x80) return true; return false; }

// true = out มีข้อความไทย (แปลแล้ว หรือ ต้นฉบับเป็นไทยอยู่แล้ว)
static bool thTranslate(const char* s, char* out, size_t n) {
  if (thHasNonAscii(s)) { strncpy(out, s, n - 1); out[n - 1] = 0; return true; }
  for (const ThTr& t : TH_TR) if (!strcmp(s, t.en)) { strncpy(out, t.th, n - 1); out[n - 1] = 0; return true; }
  bool any = false; size_t o = 0; const char* p = s;
  while (*p && o + 1 < n) {
    if (*p == ' ') { out[o++] = ' '; p++; continue; }
    const char* q = p; while (*q && *q != ' ') q++;
    size_t len = (size_t)(q - p); const char* r = nullptr;
    for (const ThTr& t : TH_WORDS) if (strlen(t.en) == len && !strncmp(p, t.en, len)) { r = t.th; break; }
    if (r) { any = true; for (const char* c = r; *c && o + 1 < n; c++) out[o++] = *c; }
    else   { for (const char* c = p; c < q && o + 1 < n; c++) out[o++] = *c; }
    p = q;
  }
  out[o] = 0;
  return any;
}

static uint32_t thNext(const char*& p) {          // UTF-8 -> code point
  uint8_t c = (uint8_t)*p++;
  if (c < 0x80) return c;
  if ((c & 0xE0) == 0xC0 && *p) { uint32_t u = (c & 0x1F) << 6; u |= (uint8_t)*p++ & 0x3F; return u; }
  if ((c & 0xF0) == 0xE0 && p[0] && p[1]) { uint32_t u = (c & 0x0F) << 12; u |= ((uint8_t)*p++ & 0x3F) << 6; u |= (uint8_t)*p++ & 0x3F; return u; }
  return '?';
}
static bool thGlyphOf(const ThFont& f, uint32_t cp, ThGlyph& g) {
  int i;
  if (cp >= 0x20 && cp <= 0x7E) i = (int)cp - 0x20;
  else if (cp >= 0x0E01 && cp <= 0x0E5B) i = 95 + (int)cp - 0x0E01;
  else return false;
  memcpy_P(&g, &f.g[i], sizeof(ThGlyph));
  return true;
}
// ดึงกลิฟ: อังกฤษ/ตัวเลข (ASCII) ใช้ฟอนต์สปอร์ต RF_*  /  ภาษาไทยใช้ฟอนต์ไทยเดิม TH_*
static bool glyphAny(const ThFont& tf, const ThFont& rf, uint32_t cp, ThGlyph& g, const uint8_t*& bmp) {
  if (cp >= 0x20 && cp <= 0x7E) { memcpy_P(&g, &rf.g[cp - 0x20], sizeof(ThGlyph)); bmp = rf.bmp; return true; }
  if (thGlyphOf(tf, cp, g)) { bmp = tf.bmp; return true; }
  return false;
}
static inline bool thAboveVowel(uint32_t c) { return c == 0x0E31 || (c >= 0x0E34 && c <= 0x0E37) || c == 0x0E47 || c == 0x0E33; }
static inline bool thTone(uint32_t c) { return c >= 0x0E48 && c <= 0x0E4B; }

static int thWidth(const ThFont& tf, const ThFont& rf, const char* s) {
  int w = 0; ThGlyph g; const uint8_t* bm;
  while (*s) { uint32_t cp = thNext(s); if (glyphAny(tf, rf, cp, g, bm)) w += g.adv; }
  return w;
}
// ถ้าตั้งไว้ (หน้า HOME) พื้นหลังของข้อความจะดึงจากภาพพื้นหลังแทนสีทึบ
static void (*g_bgHook)(int x, int y, int w, int h, uint16_t* buf) = nullptr;
// วาดข้อความ (อังกฤษ/ตัวเลข = ฟอนต์สปอร์ต, ไทย = ฟอนต์ไทยเดิม) ประกอบลงบัฟเฟอร์แล้วส่งทีเดียว (ไม่กระพริบ)
static void thDraw(int x, int y, const char* s, uint8_t font, uint16_t fg, uint16_t bg, uint8_t datum, int pad) {
  const ThFont& tf = font <= 1 ? TH_S : (font >= 4 ? TH_L : TH_M);
  const ThFont& rf = font <= 1 ? RF_S : (font >= 4 ? RF_L : RF_M);
  const bool hasTh = thHasNonAscii(s);
  ThGlyph g; const uint8_t* bm;
  thGlyphOf(tf, 0x0E01, g);
  const int thCap = g.h, thLow = tf.desc, raise = font <= 1 ? 2 : (font >= 4 ? 4 : 3);
  thGlyphOf(rf, 'H', g);
  const int rfCap = g.h, topPad = font <= 1 ? 0 : (font >= 4 ? 4 : 3);
  const int capH = hasTh ? thCap : rfCap;
  int w = thWidth(tf, rf, s), W = max(w, pad);
  int col = datum % 3, row = datum / 3; if (datum > 8) { col = 0; row = 0; }
  int lowD = hasTh ? thLow : 0;
  int base = row == 0 ? y + (hasTh ? thCap + 2 : topPad + rfCap) : (row == 1 ? y + (capH + 1) / 2 : y - lowD);
  int xBox = col == 0 ? x : (col == 1 ? x - W / 2 : x - W);
  int xTxt = col == 0 ? x : (col == 1 ? x - w / 2 : x - w);

  // ขอบเขตหมึกจริงของข้อความนี้ (กันล้างทับเส้น/กรอบที่อยู่ติดกัน)
  int inkT = base - (hasTh ? thCap : rfCap), inkB = base;   // กล่องล้างพื้นหลังพอดีกับตัวอักษรจริง (ไม่ทับบรรทัด/ปุ่มข้างเคียง)
  { const char* q = s; uint32_t prev = 0;
    while (*q) {
      uint32_t cp = thNext(q);
      if (!glyphAny(tf, rf, cp, g, bm) || !g.w) { prev = cp; continue; }
      int gy = base + g.yo;
      if (cp >= 0x0E00 && thTone(cp) && thAboveVowel(prev)) gy -= raise;
      inkT = min(inkT, gy); inkB = max(inkB, gy + g.h);
      prev = cp;
    } }
  int top = inkT - 1, bot = inkB + 1, H = bot - top;
  if (W <= 0 || H <= 0) return;

  uint16_t* buf = (uint16_t*)malloc((size_t)W * H * sizeof(uint16_t));
  if (!buf) tft.fillRect(xBox, top, W, H, bg);
  else if (g_bgHook) g_bgHook(xBox, top, W, H, buf);
  else for (size_t i = 0, n = (size_t)W * H; i < n; i++) buf[i] = bg;

  int cx = xTxt; uint32_t prev = 0;
  while (*s) {
    uint32_t cp = thNext(s);
    if (!glyphAny(tf, rf, cp, g, bm)) continue;
    if (g.w) {
      int gy = base + g.yo;
      if (cp >= 0x0E00 && thTone(cp) && thAboveVowel(prev)) gy -= raise;   // วรรณยุกต์ซ้อนบนสระ
      if (buf) {
        const int nb = (g.w + 7) / 8;
        for (int j = 0; j < g.h; j++) {
          int py = gy + j - top; if (py < 0 || py >= H) continue;
          for (int i = 0; i < g.w; i++) {
            if (!(pgm_read_byte(bm + g.off + j * nb + (i >> 3)) & (0x80 >> (i & 7)))) continue;
            int px = cx + g.xo + i - xBox; if (px < 0 || px >= W) continue;
            buf[(size_t)py * W + px] = fg;
          }
        }
      } else tft.drawBitmap(cx + g.xo, gy, bm + g.off, g.w, g.h, fg);
    }
    cx += g.adv; prev = cp;
  }
  if (buf) {
    tft.setSwapBytes(true);
    tft.pushImage(xBox, top, W, H, buf);
    tft.setSwapBytes(false);
    free(buf);
  }
}
static const char* pageName(int i)  { return g_lang ? PAGE_NAMES_TH[i]  : PAGE_NAMES[i]; }
static const char* pageTitle(int i) { return g_lang ? PAGE_TITLES_TH[i] : PAGE_NAMES[i]; }

// ---------------- helper วาดข้อความ ----------------
static void txt(int x, int y, const char* s, uint8_t font, uint16_t fg, uint16_t bg,
                uint8_t datum, int pad = 0, uint8_t size = 1) {
  if (size == 1) {                                   // ข้อความปกติ: ฟอนต์สปอร์ต (อังกฤษ/ตัวเลข) + ฟอนต์ไทยเดิม
    if (g_lang) {
      char tb[192];                                  // ข้อความไทย 1 ตัว = 3 ไบต์ : เดิม 96 ไบต์ตัดข้อความยาวกลางตัวอักษรเป็น '?'
      if (thTranslate(s, tb, sizeof tb)) { thDraw(x, y, tb, font, fg, bg, datum, pad); return; }
    }
    thDraw(x, y, s, font, fg, bg, datum, pad);
    return;
  }
  tft.setTextSize(size);
  tft.setTextDatum(datum);
  tft.setTextPadding(pad);
  tft.setTextColor(fg, bg);
  tft.drawString(s, x, y, font);
  tft.setTextPadding(0);
  tft.setTextSize(1);
}

// ช่องข้อความที่วาดใหม่เฉพาะตอนค่าเปลี่ยน (ลดการกระพริบ + ลดโหลด SPI)
struct Field {
  int x = 0, y = 0, pad = 0;
  uint8_t font = 2, datum = TL_DATUM, size = 1;
  uint16_t bg = C_BG, lastFg = 0;
  char last[128] = {0};
  bool valid = false;
  void set(int x_, int y_, int pad_, uint8_t font_, uint8_t datum_, uint16_t bg_ = C_BG, uint8_t size_ = 1) {
    x = x_; y = y_; pad = pad_; font = font_; datum = datum_; bg = bg_; size = size_; valid = false;
  }
  void reset() { valid = false; }
  void draw(const char* s, uint16_t fg) {
    if (valid && fg == lastFg && strcmp(s, last) == 0) return;
    strncpy(last, s, sizeof(last) - 1); last[sizeof(last) - 1] = 0;
    lastFg = fg; valid = true;
    txt(x, y, s, font, fg, bg, datum, pad, size);
  }
};

static void button(int x, int y, int w, int h, const char* label, uint16_t fg, uint16_t fill, uint16_t edge) {
  tft.fillRoundRect(x, y, w, h, 5, fill);
  tft.drawRoundRect(x, y, w, h, 5, edge);
  txt(x + w / 2, y + h / 2 + 1, label, 2, fg, fill, MC_DATUM);
}
static bool hit(int px, int py, int x, int y, int w, int h) {
  return px >= x && px < x + w && py >= y && py < y + h;
}
// ปุ่มสลับภาษา EN | TH  (ครึ่งซ้าย = EN, ครึ่งขวา = TH ; ภาษาที่ใช้อยู่ไฮไลต์สีฟ้า)
static void langButton(int x, int y, int w, int h) {
  int hw = w / 2;
  for (int i = 0; i < 2; i++) {
    bool sel = (i == g_lang); int xx = x + i * hw;
    uint16_t fill = sel ? C_CYAN : C_PANEL;
    tft.fillRect(xx, y, hw, h, fill);
    tft.drawRect(xx, y, hw, h, C_EDGE);
    txt(xx + hw / 2, y + h / 2 + 1, i ? "TH" : "EN", 2, sel ? C_BG : C_TXT, fill, MC_DATUM);
  }
}
static bool langTap(int px, int py, int x, int y, int w, int h) {
  if (!hit(px, py, x, y, w, h)) return false;
  uint8_t nl = (px < x + w / 2) ? 0 : 1;
  if (nl != g_lang) { g_lang = nl; langApply(); }
  return true;
}

// ---------------- Segmented arc (อัปเดตเฉพาะส่วนที่เปลี่ยน) ----------------
typedef uint16_t (*ColorFn)(float frac);

struct SegArc {
  int cx = 0, cy = 0, r0 = 0, r1 = 0, n = 0;
  float a0 = 0, sweep = 0;
  ColorFn fn = nullptr;
  bool tip = false;                 // true = เซกเมนต์ปลายสุดที่ติดเป็นสีขาว (เข็ม)
  uint8_t lit[64];
  void init(int cx_, int cy_, int r0_, int r1_, float a0_, float sweep_, int n_, ColorFn f) {
    cx = cx_; cy = cy_; r0 = r0_; r1 = r1_; a0 = a0_; sweep = sweep_; n = n_ > 64 ? 64 : n_; fn = f;
    invalidate();
  }
  void invalidate() { memset(lit, 255, sizeof lit); }
  static void pt(float cx, float cy, float r, float deg, int& x, int& y) {
    float a = deg * (float)DEG_TO_RAD;
    x = (int)lroundf(cx + r * sinf(a));
    y = (int)lroundf(cy - r * cosf(a));
  }
  void drawSeg(int i, uint8_t st) {
    float step = sweep / n;
    float ga = step > 3.0f ? 0.7f : 0.35f;                 // ช่องว่างระหว่างเซกเมนต์
    float s = a0 + i * step + ga, e = a0 + (i + 1) * step - ga;
    int x0, y0, x1, y1, x2, y2, x3, y3;
    pt(cx, cy, r0, s, x0, y0); pt(cx, cy, r1, s, x1, y1);
    pt(cx, cy, r0, e, x2, y2); pt(cx, cy, r1, e, x3, y3);
    uint16_t zc = fn ? fn((i + 0.5f) / n) : C_CYAN;
    uint16_t c = st == 2 ? 0xFFFF : (st == 1 ? zc : dimc(zc, 3));
    tft.fillTriangle(x0, y0, x1, y1, x3, y3, c);
    tft.fillTriangle(x0, y0, x3, y3, x2, y2, c);
  }
  void set(float f) {
    if (f < 0) f = 0; if (f > 1) f = 1;
    int k = (int)floorf(f * n + 0.5f);
    for (int i = 0; i < n; i++) {
      uint8_t want = i < k ? 1 : 0;
      if (tip && k > 0 && i == k - 1) want = 2;
      if (lit[i] != want) { drawSeg(i, want); lit[i] = want; }
    }
  }
};

// ---------------- สถานะรวม ----------------
static EcuData D;
static EcuState ST = ECU_OFF;
static float sRpm = 0, sTps = 0, sEot = 0, sBatt = 0, sAfr = 0;
static uint8_t g_bri = 200;
static int g_page = 0;
static uint8_t curDtcCount = 0;
static bool g_mapRec = true;            // กำลังบันทึกตาราง MAP อยู่หรือไม่ (ทำงานทุกหน้า)

// ---- แจ้งเตือน (ตั้งค่าได้จากหน้า SYS > ALERT SETTINGS) ----
constexpr int TEMP_ALERT_MIN = 60, TEMP_ALERT_MAX = 150;          // องศา C
constexpr int SHIFT_ALERT_MIN = 3000, SHIFT_ALERT_MAX = 12000;     // รอบ/นาที
static bool     g_tempOn  = true;
static uint8_t  g_tempC   = 110;       // เตือนเมื่ออุณหภูมิเครื่องยนต์ >= ค่านี้
static bool     g_shiftOn = true;
static uint16_t g_shiftRpm = 9000;     // เตือนเปลี่ยนเกียร์เมื่อรอบ >= ค่านี้
static uint8_t  g_spdSrc = 0;                            // แหล่งความเร็ว: 0 = AUTO (GPS มือถือถ้ามี) 1 = ECU 2 = GPS มือถือเท่านั้น
static bool     g_spdPhone = false;                      // ความเร็วที่แสดงอยู่มาจาก GPS มือถือ
// ---- ล็อกสัญญาณดาวเทียม (v42) : เจอสัญญาณ GPS จากมือถือครั้งแรก = ล็อกสถานะ "เชื่อมต่อดาวเทียมแล้ว" ค้างไว้ทันที ไม่กลับไปค้นหาใหม่ตอนสัญญาณสะดุดสั้น ๆ
//  ปล่อยล็อกเมื่อมือถือหลุด หรือไม่มีค่า GPS ต่อเนื่องเกิน GPS_LOCK_HOLD_MS (มือถือเลือกดาวเทียมเองไม่ได้ จึงล็อก "สถานะ" ที่ได้มาแล้ว)
constexpr uint32_t GPS_LOCK_HOLD_MS = 20000;
static bool     g_gpsLock = false;
static uint32_t g_gpsLostT = 0;
static void gpsLockTick(uint32_t now) {
  float k;
  const bool fix = navSpeed(k);                         // true = ได้ค่า GPS สด (มือถือค้างค่าไว้ 8 วินาที / โมดูล 3 วินาที)
  if (!navAvailable()) { g_gpsLock = false; g_gpsLostT = 0; return; }
  if (fix) { g_gpsLock = true; g_gpsLostT = 0; }
  else if (g_gpsLock) {
    if (!g_gpsLostT) g_gpsLostT = now | 1;
    else if (now - g_gpsLostT > GPS_LOCK_HOLD_MS) g_gpsLock = false;
  }
}
static bool     g_tempAct = false, g_shiftAct = false;   // สถานะเตือนขณะนี้ (มี hysteresis กันกระพริบ)
static bool     g_bounceAct = false;                     // โหมดเด้ง = ECU ยังไม่ล็อกโหมด (ค่าชดเชยวิ่ง/เลขโหมดเปลี่ยน) -> เตือนให้ล็อกโหมดด่วน

// ---------------- ประวัติสำหรับกราฟ ----------------
constexpr int HN = 300;
constexpr int HCH = 5;
static uint8_t hist[HCH][HN];
static int histHead = 0;
static uint32_t histT = 0;
static const uint16_t CH_COL[HCH] = {C_CYAN, C_YEL, C_GREEN, C_ORG, C_MAG};
static const char* CH_NAME[HCH] = {"RPM", "TPS", "AFR", "SPARK", "INJ%"};
static bool chOn[HCH] = {true, true, true, false, false};

static uint8_t u8n(float f) { if (f < 0) f = 0; if (f > 1) f = 1; return (uint8_t)(f * 255.0f); }
static void histPush() {
  hist[0][histHead] = u8n(D.rpm / RPM_MAX);
  hist[1][histHead] = u8n(D.tps100 / 100.0f);
  hist[2][histHead] = u8n((D.afr - 10.0f) / 10.0f);
  hist[3][histHead] = u8n((D.spark + 10.0f) / 50.0f);
  hist[4][histHead] = u8n(D.injDuty / 60.0f);
  histHead = (histHead + 1) % HN;
}

// ---------------- Backlight ----------------
static void setBrightness(uint8_t v) { g_bri = v; ledcWrite(0, v); }

// ============================================================
//  TOP BAR / NAV BAR
// ============================================================
static Field fTopState, fTopBatt, fTopDtc, fTopRec;
static uint16_t lastDot = 0;

static void topStatic() {
  tft.fillRect(0, 0, SCREEN_W, TOP_H, C_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, TOP_H - 1, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 1));
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, TOP_H - 2, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 3));
  txt(150, 11, pageTitle(g_page), 2, C_TXT, C_BG, MC_DATUM);
  fTopState.set(20, 11, 70, 2, ML_DATUM);
  fTopDtc.set(238, 11, 64, 2, MC_DATUM);
  fTopBatt.set(316, 11, 56, 2, MR_DATUM);
  fTopRec.set(104, 11, 44, 2, MC_DATUM); fTopRec.reset();
  fTopState.reset(); fTopDtc.reset(); fTopBatt.reset(); lastDot = 0;
}

static void topUpdate(uint32_t now) {
  const char* s = "OFF"; uint16_t c = C_DIM;
  switch (ST) {
    case ECU_ONLINE:     s = "ONLINE";  c = (curDtcCount > 0 || D.eotC >= EOT_CRIT || g_tempAct) ? C_RED : C_GREEN; break;
    case ECU_CONNECTING: s = "CONNECT"; c = ((now / 400) & 1) ? C_YEL : dimc(C_YEL, 2); break;
    case ECU_DEMO:       s = "DEMO";    c = C_PURP; break;
    default: break;
  }
  if (c != lastDot) { tft.fillCircle(10, 11, 5, c); lastDot = c; }
  fTopState.draw(s, c);
  if (g_mapRec) fTopRec.draw(((now / 500) & 1) ? "REC" : "rec", C_RED); else fTopRec.draw("", C_BG);
  char b[16];
  if (g_tempAct || g_shiftAct || g_bounceAct) {          // แจ้งเตือนทุกหน้าที่มีแถบบน (กระพริบ)
    bool on = (now / 250) & 1;
    if (!on) fTopDtc.draw("", C_BG);
    else if (g_tempAct) fTopDtc.draw("HOT!", C_RED);
    else if (g_shiftAct) fTopDtc.draw("SHIFT!", C_YEL);
    else fTopDtc.draw("BOUNCE", C_MAG);
  }
  else if (curDtcCount > 0) { snprintf(b, sizeof b, "DTC %u", curDtcCount); fTopDtc.draw(b, C_RED); }
  else fTopDtc.draw("", C_BG);
  if (ST == ECU_ONLINE || ST == ECU_DEMO) { snprintf(b, sizeof b, "%.1fV", sBatt); fTopBatt.draw(b, colBatt(sBatt)); }
  else fTopBatt.draw("--.-V", C_DIM);
}

static void navDraw() {
  tft.fillRect(0, NAV_Y, SCREEN_W, SCREEN_H - NAV_Y, C_PANEL);
  tft.drawFastHLine(0, NAV_Y, SCREEN_W, C_EDGE);
  for (int i = 0; i < NAVN; i++) {
    int x0 = i * SCREEN_W / NAVN, x1 = (i + 1) * SCREEN_W / NAVN;
    bool sel = (i == g_page);
    if (sel) {
      tft.fillRect(x0 + 1, NAV_Y + 1, x1 - x0 - 2, SCREEN_H - NAV_Y - 1, dimc(C_CYAN, 3));
      tft.fillRect(x0 + 1, NAV_Y + 1, x1 - x0 - 2, 3, C_CYAN);
    }
    txt((x0 + x1) / 2, NAV_Y + 16, pageName(i), 2, sel ? C_TXT : C_DIM, sel ? dimc(C_CYAN, 3) : C_PANEL, MC_DATUM);
  }
}


// ============================================================
//  NUI SMART GAUGE style  (สีดึงจากภาพต้นแบบโดยตรง)
//  พื้นดำ / กรอบตัดมุมซ้ายบน-ขวาล่าง / ตัวเลขเซกเมนต์เอียง
// ============================================================
constexpr uint16_t N_BG    = 0x0000;
constexpr uint16_t N_PANEL = 0x0000;
constexpr uint16_t K_BLUE  = rgb565(0, 163, 252);     // กรอบหลัก / ปุ่ม
constexpr uint16_t K_YEL   = rgb565(253, 238, 3);     // SPEED / ECT label / แถวสด
constexpr uint16_t K_AMBER = rgb565(253, 206, 1);     // ค่า ECT
constexpr uint16_t K_CYAN  = rgb565(2, 240, 253);     // km/h / IAT / BAT
constexpr uint16_t K_SKY   = rgb565(4, 196, 251);     // TPS / AFR label
constexpr uint16_t K_RPM   = rgb565(9, 184, 248);     // RPM / x1000
constexpr uint16_t K_BAT   = rgb565(0, 186, 254);
constexpr uint16_t K_PURP  = rgb565(199, 26, 249);    // ECT border
constexpr uint16_t K_GREEN = rgb565(42, 249, 51);     // AFR value
constexpr uint16_t K_LIME  = rgb565(156, 251, 3);     // READY
constexpr uint16_t K_MAPG  = rgb565(91, 249, 62);     // MAP value
constexpr uint16_t K_MAPB  = rgb565(49, 248, 18);     // MAP border
constexpr uint16_t K_MAG   = rgb565(250, 14, 252);    // INJ label
constexpr uint16_t K_MAGB  = rgb565(178, 26, 242);    // INJ border
constexpr uint16_t K_RED   = rgb565(250, 3, 14);
constexpr uint16_t K_ORG   = rgb565(254, 144, 2);
constexpr uint16_t K_ECU   = rgb565(54, 251, 28);     // ECU CONNECTED
constexpr uint16_t K_HDR   = rgb565(1, 20, 35);       // พื้นหัวตาราง
constexpr uint16_t K_GREY  = rgb565(199, 200, 201);
constexpr uint16_t N_BLUE = K_BLUE, N_YEL = K_YEL, N_GRN = K_GREEN, N_LBLUE = K_RPM;

static uint16_t gradCol(float v, const float* a, const uint16_t* c, int n) {
  if (v <= a[0]) return c[0];
  for (int i = 1; i < n; i++) if (v <= a[i]) return lerpc(c[i - 1], c[i], (v - a[i - 1]) / (a[i] - a[i - 1]));
  return c[n - 1];
}

// กรอบตัดมุมซ้ายบน + ขวาล่าง (ตามภาพ) มีขอบในจาง ๆ
static void chamfer2(int x, int y, int w, int h, int c, uint16_t edge, uint16_t fill = N_PANEL) {
  tft.fillRect(x, y, w, h, fill);
  tft.drawRect(x, y, w, h, edge);
  tft.drawRect(x + 1, y + 1, w - 2, h - 2, dimc(edge, 2));
  tft.fillTriangle(x, y, x + c, y, x, y + c, N_BG);
  tft.fillTriangle(x + w - 1, y + h - 1, x + w - 1 - c, y + h - 1, x + w - 1, y + h - 1 - c, N_BG);
  tft.drawLine(x + c, y, x, y + c, edge);
  tft.drawLine(x + w - 1 - c, y + h - 1, x + w - 1, y + h - 1 - c, edge);
}

// ---------------- ตัวเลข 7 เซกเมนต์แบบเอียง ----------------
static uint8_t segMask(char c) {
  static const uint8_t M[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};  // a=1 b=2 c=4 d=8 e=16 f=32 g=64
  if (c >= '0' && c <= '9') return M[c - '0'];
  if (c == '-') return 0x40;
  return 0;
}
static void segHex(const int* px, const int* py, int cx, int cy, int s, int h, uint16_t col) {
  int X[6], Y[6];
  for (int i = 0; i < 6; i++) { X[i] = cx + px[i] + s * (h - py[i]) / h; Y[i] = cy + py[i]; }
  for (int i = 1; i < 5; i++) tft.fillTriangle(X[0], Y[0], X[i], Y[i], X[i + 1], Y[i + 1], col);
}
static void segH(int cx, int cy, int w, int h, int t, int s, int y0, uint16_t col) {
  int hf = t / 2;
  int px[6] = {0, hf, w - hf, w, w - hf, hf};
  int py[6] = {y0 + hf, y0, y0, y0 + hf, y0 + t, y0 + t};
  segHex(px, py, cx, cy, s, h, col);
}
static void segV(int cx, int cy, int h, int t, int s, int x0, int ya, int yb, uint16_t col) {
  int hf = t / 2;
  int px[6] = {x0 + hf, x0 + t, x0 + t, x0 + hf, x0, x0};
  int py[6] = {ya, ya + hf, yb - hf, yb, yb - hf, ya + hf};
  segHex(px, py, cx, cy, s, h, col);
}
static void segDigit(int cx, int cy, int w, int h, int t, int s, char c, uint16_t col) {
  uint8_t m = segMask(c);
  int mid = h / 2;
  if (m & 1)  segH(cx, cy, w, h, t, s, 0, col);
  if (m & 64) segH(cx, cy, w, h, t, s, mid - t / 2, col);
  if (m & 8)  segH(cx, cy, w, h, t, s, h - t, col);
  if (m & 32) segV(cx, cy, h, t, s, 0, 0, mid, col);
  if (m & 2)  segV(cx, cy, h, t, s, w - t, 0, mid, col);
  if (m & 16) segV(cx, cy, h, t, s, 0, mid, h, col);
  if (m & 4)  segV(cx, cy, h, t, s, w - t, mid, h, col);
}

struct SegLay { int n = 0, t = 3, s = 0, h = 0, dw = 3; int16_t x[12]; char c[12]; };
// จัดวางตัวอักษรให้พอดีกรอบ bw (ความสูงคงที่ bh, ความกว้างตัวเลขปรับตามจำนวนหลัก)
static void segLayout(const char* str, int bx, int bw, int bh, uint8_t align, SegLay& L) {
  L.n = 0;
  int nd = 0, ndot = 0;
  for (const char* p = str; *p && L.n < 11; p++) { L.c[L.n++] = *p; if (*p == '.') ndot++; else nd++; }
  L.h = bh; L.t = max(3, bh * 14 / 100); L.s = bh * 14 / 100;
  int g = max(2, L.t / 2 + 1);
  int usable = bw - L.s;
  int avail = usable - ndot * L.t - (L.n > 1 ? (L.n - 1) * g : 0);
  L.dw = nd > 0 ? avail / nd : 3;
  int maxDw = bh * 60 / 100;
  if (L.dw > maxDw) L.dw = maxDw;
  if (L.dw < 4) L.dw = 4;
  int total = nd * L.dw + ndot * L.t + (L.n > 1 ? (L.n - 1) * g : 0);
  int x0 = align == 0 ? bx : (align == 1 ? bx + (usable - total) / 2 : bx + usable - total);
  for (int i = 0; i < L.n; i++) {
    L.x[i] = x0;
    x0 += (L.c[i] == '.' ? L.t : L.dw) + g;
  }
}

// ช่องแสดงตัวเลขเซกเมนต์ (วาดใหม่เฉพาะหลักที่เปลี่ยน)
struct SegField {
  int x = 0, y = 0, w = 0, h = 0; uint8_t align = 1; uint16_t bg = N_BG, lastCol = 0;
  char last[12] = {0}; bool valid = false;
  void init(int x_, int y_, int w_, int h_, uint8_t a, uint16_t bg_) { x = x_; y = y_; w = w_; h = h_; align = a; bg = bg_; valid = false; }
  void reset() { valid = false; }
  void eraseCh(const SegLay& L, int i) {
    if (L.c[i] == '.') { tft.fillRect(L.x[i], y + h - L.t, L.t, L.t, bg); return; }
    int x0 = L.x[i] - 1, x1 = L.x[i] + L.dw + 1;     // เผื่อ 1 px กันเศษขอบเฉียงค้าง
    tft.fillTriangle(x0, y + h, x1, y + h, x1 + L.s, y, bg);
    tft.fillTriangle(x0, y + h, x1 + L.s, y, x0 + L.s, y, bg);
  }
  void drawCh(const SegLay& L, int i, uint16_t col) {
    if (L.c[i] == '.') { tft.fillRect(L.x[i], y + h - L.t, L.t, L.t, col); return; }
    if (L.c[i] != ' ') segDigit(L.x[i], y, L.dw, L.h, L.t, L.s, L.c[i], col);
  }
  void draw(const char* s, uint16_t col) {
    if (valid && col == lastCol && strcmp(s, last) == 0) return;
    SegLay L; segLayout(s, x, w, h, align, L);
    bool same = valid && col == lastCol && strlen(s) == strlen(last);
    for (int i = 0; same && i < L.n; i++) if ((last[i] == '.') != (s[i] == '.')) same = false;
    if (!same) {
      tft.fillRect(x, y, w, h, bg);
      for (int i = 0; i < L.n; i++) drawCh(L, i, col);
    } else {
      for (int i = 0; i < L.n; i++) if (s[i] != last[i]) { eraseCh(L, i); drawCh(L, i, col); }
    }
    strncpy(last, s, sizeof(last) - 1); last[sizeof(last) - 1] = 0;
    lastCol = col; valid = true;
  }
};

// แถบเซกเมนต์เอียง (RPM bar / BAT / INJ) : st 0=ดับ 1=ติด 2=ปลาย(ขาว)
struct SlantBar {
  int x = 0, y = 0, w = 0, h = 0, n = 0, sl = 0; ColorFn fn = nullptr; uint8_t lit[48];
  void init(int x_, int y_, int w_, int h_, int n_, int sl_, ColorFn f) {
    x = x_; y = y_; w = w_; h = h_; n = n_ > 48 ? 48 : n_; sl = sl_; fn = f; memset(lit, 255, sizeof lit);
  }
  void invalidate() { memset(lit, 255, sizeof lit); }
  void drawSeg(int i, uint8_t st) {
    float pitch = (float)(w - sl) / n;
    int x0 = x + (int)(i * pitch), x1 = x + (int)((i + 1) * pitch) - 2;
    uint16_t zc = fn((i + 0.5f) / n);
    uint16_t c = st == 2 ? 0xFFFF : (st == 1 ? zc : dimc(zc, 3));
    tft.fillTriangle(x0, y + h - 1, x1, y + h - 1, x1 + sl, y, c);
    tft.fillTriangle(x0, y + h - 1, x1 + sl, y, x0 + sl, y, c);
  }
  void set(float f, bool tip) {
    if (f < 0) f = 0; if (f > 1) f = 1;
    int k = (int)floorf(f * n + 0.5f);
    for (int i = 0; i < n; i++) {
      uint8_t st = i < k ? 1 : 0;
      if (tip && k > 0 && i == k - 1) st = 2;
      if (lit[i] != st) { drawSeg(i, st); lit[i] = st; }
    }
  }
};

static uint16_t colAfrN(float a) {            // ค่า AFR สีเขียวตามภาพ; ผอมเกิน = เหลือง/ส้ม
  if (a < 1.0f) return C_DIM;
  if (a < 11.0f) return K_CYAN;
  if (a <= 16.0f) return K_GREEN;
  if (a <= 17.5f) return K_YEL;
  return K_ORG;
}
static float tpsShown() { return TPS_TILE_USE_PCT ? D.tpsPct : D.tps100; }
static void fmtInt(char* b, size_t n, float v) { snprintf(b, n, "%d", (int)(v + (v >= 0 ? 0.5f : -0.5f))); }
static void fmtSpeed(char* b, size_t n) { if (D.hasSpeed) fmtInt(b, n, D.speed); else snprintf(b, n, "--"); }
static uint16_t colSpeed() { return D.hasSpeed ? C_TXT : C_DIM; }

static uint16_t fnLime(float) { return rgb565(83, 251, 3); }
static uint16_t fnMagenta(float) { return K_MAG; }
static uint16_t arcZone(float f) {            // น้ำเงิน -> ฟ้า -> เขียว -> เหลือง -> ส้ม -> แดง (ตามเกจในภาพ)
  static const float a[] = {0.00f, 0.12f, 0.25f, 0.38f, 0.50f, 0.66f, 0.78f, 1.00f};
  static const uint16_t c[] = {rgb565(10, 60, 230), rgb565(0, 150, 255), rgb565(2, 240, 253), rgb565(42, 249, 51),
                               rgb565(253, 238, 3), rgb565(254, 144, 2), rgb565(252, 10, 32), rgb565(230, 15, 30)};
  return gradCol(f, a, c, 8);
}

// ---------------- ไอคอนเล็ก ----------------
static void iconBat(int x, int y, uint16_t c) { tft.drawRect(x, y, 14, 8, c); tft.fillRect(x + 14, y + 2, 2, 4, c); tft.drawFastHLine(x + 3, y + 4, 3, c); tft.drawFastHLine(x + 8, y + 4, 3, c); }
static void iconClock(int cx, int cy, uint16_t c) { tft.drawCircle(cx, cy, 6, c); tft.drawLine(cx, cy, cx, cy - 4, c); tft.drawLine(cx, cy, cx + 3, cy, c); }
static void iconTherm(int x, int y, uint16_t c) { tft.drawRect(x + 2, y, 4, 12, c); tft.fillCircle(x + 4, y + 15, 4, c); }

static void markRec() {}                       // (เก็บไว้ให้เรียกได้) ตัวบอก REC อยู่ที่หัวหน้า HOME / แถบบน

// ---------------- แบนเนอร์แจ้งเตือนหน้า HOME (ใช้ร่วมกันทั้ง 2 แบบ) ----------------
// ชนิด: 0 = ไม่มี, 1 = เครื่องร้อน (แดง), 2 = เปลี่ยนเกียร์ (เหลือง), 3 = โหมดเด้ง (ม่วงชมพู) ; ถ้าเตือนพร้อมกันหลายอย่างจะสลับกันทุก 1.2 วินาที
static uint8_t alertKind(uint32_t now) {
  uint8_t act[3]; uint8_t n = 0;
  if (g_tempAct)   act[n++] = 1;
  if (g_shiftAct)  act[n++] = 2;
  if (g_bounceAct) act[n++] = 3;
  return n == 0 ? 0 : act[n == 1 ? 0 : (now / 1200) % n];
}
static uint32_t alertPeriod(uint8_t k) { return k == 2 ? 120 : (k == 3 ? 300 : 250); }   // เปลี่ยนเกียร์กระพริบถี่สุด
static uint16_t alertColor(uint8_t k)  { return k == 1 ? K_RED : (k == 2 ? K_YEL : K_MAG); }
static const char* alertMsg(uint8_t k, uint32_t now) {
  if (k == 1) return "HIGH TEMP";
  if (k == 2) return "SHIFT UP!";
  return ((now / 1500) & 1) ? "QUICK LOCK" : "BOUNCE MODE";   // โหมดเด้ง ล็อกโหมดด่วน : สลับข้อความทุก 1.5 วินาที
}
static int txtWidth(const char* s, uint8_t font) {            // ความกว้างข้อความตามภาษาที่เลือก (EN/TH) ไว้เลือกขนาดฟอนต์ให้พอดีแบนเนอร์
  char tb[96]; const char* p = s;
  if (g_lang && thTranslate(s, tb, sizeof tb)) p = tb;
  const ThFont& tf = font <= 1 ? TH_S : (font >= 4 ? TH_L : TH_M);
  const ThFont& rf = font <= 1 ? RF_S : (font >= 4 ? RF_L : RF_M);
  return thWidth(tf, rf, p);
}

// ============================================================
//  PAGE 0 : HOME  (แดชบอร์ดหลักตามภาพ)
// ============================================================
#if !HOME_USE_BG
static SegArc hArc;
static SegField hSpeed, hEct, hAfr, hBat, hInj, hRpm, hIat, hTps, hMap;
static SlantBar hAfrBar, hInjBar;
static Field fHdrSt, fHdrClk;
static uint32_t hdrT = 0;
static bool hdrRecDot = false;
static uint8_t hAlK = 0, hAlP = 255;        // แบนเนอร์แจ้งเตือนหน้าแรก: ชนิดที่แสดงอยู่ / เฟสกระพริบ

static void homeEnter() {
  tft.fillScreen(N_BG);
  // ---- หัว: โลโก้ NUI + สถานะ ECU + นาฬิกา(เวลาที่เปิดเครื่อง) ----
  for (int i = 0; i < 3; i++) {
    int x = 2 + i * 5;
    tft.fillTriangle(x + 6, 3, x + 10, 3, x, 22, K_RED);
    tft.fillTriangle(x + 10, 3, x + 4, 22, x, 22, K_RED);
  }
  txt(22, 0, "NUI", 4, C_TXT, N_BG, TL_DATUM);
  txt(68, 15, "GAUGE", 1, C_TXT, N_BG, TL_DATUM);
  chamfer2(138, 3, 104, 20, 6, K_BLUE);
  fHdrSt.set(192, 13, 88, 1, MC_DATUM, N_BG); fHdrSt.reset();
  iconClock(259, 12, C_TXT);
  fHdrClk.set(317, 12, 44, 2, MR_DATUM, N_BG); fHdrClk.reset();
  hdrT = 0; hdrRecDot = false; hAlK = 0; hAlP = 255;

  // ---- SPEED ----
  chamfer2(3, 27, 86, 58, 7, K_BLUE);
  txt(10, 31, "MODE", 2, K_YEL, N_PANEL, TL_DATUM);
  hSpeed.init(8, 50, 74, 26, 0, N_PANEL);
  // ---- ECT ----
  chamfer2(3, 89, 86, 58, 7, K_PURP);
  txt(10, 93, "ECT", 2, K_YEL, N_PANEL, TL_DATUM);
  iconTherm(10, 112, K_PURP);
  hEct.init(26, 111, 56, 24, 2, N_PANEL);
  tft.drawCircle(72, 139, 1, K_AMBER);
  txt(83, 137, "C", 1, K_AMBER, N_PANEL, TR_DATUM);

  // ---- เกจ RPM ตรงกลาง ----
  hArc.init(160, 98, 56, 68, -125, 250, 54, arcZone); hArc.tip = true;
  for (int k = 0; k <= (int)(RPM_MAX / 1000); k++) {
    float ang = -125.0f + 250.0f * k / (RPM_MAX / 1000.0f); int x, y;
    SegArc::pt(160, 98, 46, ang, x, y);
    char b[4]; snprintf(b, sizeof b, "%d", k);
    txt(x, y, b, 1, k * 1000 >= RPM_REDLINE ? K_RED : C_TXT, N_BG, MC_DATUM);
  }
  txt(160, 68, "RPM", 2, K_RPM, N_BG, MC_DATUM);
  hRpm.init(116, 83, 88, 24, 1, N_BG);
  txt(160, 114, "x1000 RPM", 1, K_RPM, N_BG, MC_DATUM);

  // ---- AFR / BAT / INJ ----
  chamfer2(231, 27, 86, 58, 7, K_BLUE);
  txt(238, 31, "AFR", 2, K_SKY, N_PANEL, TL_DATUM);
  hAfr.init(236, 50, 76, 24, 1, N_PANEL);
  hAfrBar.init(238, 77, 70, 5, 10, 0, fnLime);
  chamfer2(231, 89, 86, 26, 6, K_BAT);
  iconBat(237, 98, K_BAT);
  hBat.init(256, 94, 44, 16, 2, N_PANEL);
  txt(312, 102, "V", 1, K_CYAN, N_PANEL, MR_DATUM);
  chamfer2(231, 119, 86, 28, 6, K_MAGB);
  txt(237, 123, "INJ", 1, K_MAG, N_PANEL, TL_DATUM);
  hInj.init(256, 122, 42, 14, 2, N_PANEL);
  txt(312, 130, "ms", 1, K_MAG, N_PANEL, MR_DATUM);
  hInjBar.init(238, 139, 70, 3, 8, 0, fnMagenta);

  // ---- IAT / TPS / MAP ----
  chamfer2(3, 151, 102, 86, 8, K_BAT);
  txt(11, 156, "LTFT", 2, K_CYAN, N_PANEL, TL_DATUM);
  hIat.init(11, 179, 86, 40, 1, N_PANEL);
  chamfer2(109, 151, 102, 86, 8, K_BLUE);
  txt(117, 156, "TPS", 2, K_SKY, N_PANEL, TL_DATUM);
  hTps.init(117, 179, 86, 40, 1, N_PANEL);
  txt(203, 220, "%", 1, K_SKY, N_PANEL, TR_DATUM);
  chamfer2(215, 151, 102, 86, 8, K_MAPB);
  txt(223, 156, "STFT", 2, K_MAPG, N_PANEL, TL_DATUM);
  hMap.init(223, 179, 86, 40, 1, N_PANEL);

  hSpeed.reset(); hEct.reset(); hAfr.reset(); hBat.reset(); hInj.reset(); hRpm.reset(); hIat.reset(); hTps.reset(); hMap.reset();
  hAfrBar.invalidate(); hInjBar.invalidate();
}

// แบนเนอร์แจ้งเตือนใต้เกจ RPM : อุณหภูมิสูง (แดง) / ถึงรอบเปลี่ยนเกียร์ (เหลือง) กระพริบ
static void homeAlert(uint32_t now) {
  const uint8_t kind = alertKind(now);
  const uint8_t ph = (now / alertPeriod(kind)) & 1;                     // เปลี่ยนเกียร์กระพริบถี่กว่า
  if (kind == hAlK && (kind == 0 || ph == hAlP)) return;
  hAlK = kind; hAlP = ph;
  const int bx = 116, by = 130, bw = 88, bh = 19;
  if (!kind) { tft.fillRect(bx, by, bw, bh, N_BG); return; }
  const uint16_t c = alertColor(kind);
  const uint16_t fill = ph ? c : N_BG, fg = ph ? ((kind == 2) ? C_BG : C_TXT) : c;
  const char* msg = alertMsg(kind, now);
  const uint8_t fnt = txtWidth(msg, 2) <= bw - 4 ? 2 : 1;               // ข้อความยาว (เช่น ล็อกโหมดด่วน) ลดเป็นฟอนต์เล็กให้พอดีแบนเนอร์
  tft.fillRect(bx, by, bw, bh, fill);
  tft.drawRect(bx, by, bw, bh, c);
  txt(bx + bw / 2, by + bh / 2 + 1, msg, fnt, fg, fill, MC_DATUM);
}

static void homeUpdate(uint32_t now) {
  char b[16];
  homeAlert(now);
  // หัว (อัปเดตทุก 400 ms)
  if (now - hdrT > 400) {
    hdrT = now;
    const char* s = "ECU OFFLINE"; uint16_t c = C_DIM;
    switch (ST) {
      case ECU_ONLINE:     s = "ECU CONNECTED"; c = (curDtcCount > 0) ? K_RED : K_ECU; break;
      case ECU_CONNECTING: s = "CONNECTING..."; c = K_YEL; break;
      case ECU_DEMO:       s = "DEMO MODE";     c = K_CYAN; break;
      default: break;
    }
    if (g_tempAct) { s = "HIGH TEMP"; c = ((now / 400) & 1) ? K_RED : dimc(K_RED, 1); }
    fHdrSt.draw(s, c);
    uint8_t th, tm, ts;
    if (gpsThaiTime(th, tm, ts)) snprintf(b, sizeof b, "%02u:%02u", th, tm);       // เวลาไทยจาก GPS
    else { uint32_t m = now / 60000; snprintf(b, sizeof b, "%02lu:%02lu", (unsigned long)(m / 60 % 100), (unsigned long)(m % 60)); }   // ยังไม่มี GPS : เวลาที่เปิดเครื่อง
    fHdrClk.draw(b, C_TXT);
    bool rd = g_mapRec && ((now / 500) & 1);
    if (rd != hdrRecDot) { hdrRecDot = rd; tft.fillCircle(146, 13, 3, rd ? K_RED : N_BG); }
  }
  // เกจ + RPM
  hArc.set(sRpm / RPM_MAX);
  int r = (int)(sRpm + 0.5f);                                          // แสดงรอบเต็ม ไม่ปัดหน่วยสิบ เช่น 5433
  snprintf(b, sizeof b, "%d", r); hRpm.draw(b, colRpm((float)r));
  snprintf(b, sizeof b, "%u", D.mode); hSpeed.draw(b, g_bounceAct ? K_RED : K_YEL);          // ช่องความเร็วเดิม = โหมด (เด้งเปลี่ยนไปเรื่อย ๆ / ล็อก = 0 หรือ 1)
  fmtInt(b, sizeof b, sEot);      hEct.draw(b, (sEot >= EOT_CRIT || g_tempAct) ? K_RED : K_AMBER);
  snprintf(b, sizeof b, "%.1f", sAfr);  hAfr.draw(b, colAfrN(sAfr));
  hAfrBar.set((sAfr - 10.0f) / 10.0f, false);
  snprintf(b, sizeof b, "%.1f", sBatt); hBat.draw(b, C_TXT);
  snprintf(b, sizeof b, "%.2f", D.injMs); hInj.draw(b, C_TXT);
  hInjBar.set(D.injMs / 6.0f, false);
  snprintf(b, sizeof b, "%.3f", D.ltft); hIat.draw(b, g_bounceAct ? K_RED : C_TXT);          // ช่อง IAT เดิม = LTFT (ค่าจริงจาก ECU)
  fmtInt(b, sizeof b, tpsShown()); hTps.draw(b, C_TXT);
  snprintf(b, sizeof b, "%.3f", D.stft); hMap.draw(b, g_bounceAct ? K_RED : K_MAPG);         // ช่อง MAP เดิม = STFT (ค่าจริงจาก ECU)
}
static bool homeTap(int x, int y) {
  (void)x; (void)y;
  return false;
}
static void homeLeave() {}
#else   // HOME_USE_BG
// ============================================================
//  PAGE 0 : HOME  —  พื้นหลังสำเร็จรูป (include/home_bg.h) + วาดเฉพาะค่าที่เปลี่ยนทับ
//  ป้ายคงที่ทั้งหมด (โหมด, ECT, AFR, INJ, LTFT, TPS, STFT, °C, %, ms, v, เลข 0-12 บนเกจ) อยู่ในภาพพื้นหลังเหมือนภาพต้นฉบับทุกพิกเซล
//  สร้างพื้นหลังใหม่: python3 tools/make_home_bg.py assets/home_target.png include/home_bg.h
//  ตัวเลขใช้ฟอนต์ anti-alias (include/num_font.h) ผสมกับพื้นหลังจริงทีละพิกเซล -> ไม่มีกล่องสีทึบทับ
// ============================================================
static_assert(RPM_MAX == HB_DIAL_MAXK * 1000.0f, "RPM_MAX (config.h) ต้องตรงกับสเกลเกจ 0-12 ของภาพ home_bg.h");

static int  hRingK = 0;                      // จำนวนขั้นของแถบรอบที่ติดอยู่ตอนนี้ (0..HB_DIAL_NSTEP)

static inline uint16_t hbPx(int x, int y) { return pgm_read_word(&HOME_BG_PAL[pgm_read_byte(&HOME_BG_IDX[y * HB_W + x])]); }   // พื้นหลังเก็บแบบดัชนี 256 สี (ประหยัด flash)
static void hbCopy(int x, int y, int w, int h, uint16_t* buf) {          // คัดลอกพื้นหลังสี่เหลี่ยมลงบัฟเฟอร์
  for (int j = 0; j < h; j++)
    for (int i = 0; i < w; i++) {
      int px = x + i, py = y + j;
      buf[j * w + i] = (px < 0 || px >= HB_W || py < 0 || py >= HB_H) ? 0 : hbPx(px, py);
    }
}
static void hbRestore(int x, int y, int w, int h) {                      // วาดพื้นหลังเดิมกลับลงจอ (ลบของที่วาดทับ)
  static uint16_t line[HB_W];
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > HB_W) w = HB_W - x;
  if (y + h > HB_H) h = HB_H - y;
  if (w <= 0 || h <= 0) return;
  tft.setSwapBytes(true);
  for (int j = 0; j < h; j++) { hbCopy(x, y + j, w, 1, line); tft.pushImage(x, y + j, w, 1, line); }
  tft.setSwapBytes(false);
}
static inline uint16_t hbBlend(uint16_t bg, uint16_t fg, uint8_t a5) {   // a5 = 0..32
  uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81FUL;
  uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81FUL;
  uint32_t r = ((((f - b) * a5) >> 5) + b) & 0x07E0F81FUL;
  return (uint16_t)(r | (r >> 16));
}

// ---- ตัวเลข anti-alias : เลือกฟอนต์ใหญ่สุด (ไม่เกิน pref) ที่ยัดพอดีกล่อง w x h ----
static const NumFont* const HB_NF[5] = {&NF_S, &NF_M, &NF_L, &NF_LL, &NF_XL};
static int nfWidth(const NumFont& f, const char* s) {
  int w = 0; NfGlyph g;
  for (; *s; s++) { int i = nfIndex(*s); if (i < 0) continue; memcpy_P(&g, &f.g[i], sizeof g); w += g.adv; }
  return w;
}
static void nfCompose(uint16_t* buf, int w, int h, uint8_t align, const char* s, uint16_t col, int pref) {   // วาดตัวเลขทับลงบัฟเฟอร์ที่มีพื้นหลังอยู่แล้ว
  int fi = pref;
  while (fi > 0 && (nfWidth(*HB_NF[fi], s) > w || HB_NF[fi]->asc > h)) fi--;
  const NumFont& f = *HB_NF[fi];
  const int tw = nfWidth(f, s);
  int cx = align == 0 ? 0 : (align == 1 ? (w - tw) / 2 : w - tw);
  const int base = (h + f.asc) / 2;
  NfGlyph g;
  for (; *s; s++) {
    int gi = nfIndex(*s); if (gi < 0) continue;
    memcpy_P(&g, &f.g[gi], sizeof g);
    const int nb = (g.w + 1) / 2;
    for (int j = 0; j < g.h; j++) {
      int py = base + g.yo + j; if (py < 0 || py >= h) continue;
      for (int i = 0; i < g.w; i++) {
        int px = cx + g.xo + i; if (px < 0 || px >= w) continue;
        uint8_t v = pgm_read_byte(f.bmp + g.off + j * nb + (i >> 1));
        uint8_t a = (i & 1) ? (v & 15) : (v >> 4);
        if (!a) continue;
        uint16_t& d = buf[py * w + px];
        d = a >= 15 ? col : hbBlend(d, col, (uint8_t)((a * 32 + 7) / 15));
      }
    }
    cx += g.adv;
  }
}
static void nfDraw(int x, int y, int w, int h, uint8_t align, const char* s, uint16_t col, int pref) {   // พื้นหลัง = ภาพ HOME
  uint16_t* buf = (uint16_t*)malloc((size_t)w * h * sizeof(uint16_t));
  if (!buf) return;
  hbCopy(x, y, w, h, buf);
  nfCompose(buf, w, h, align, s, col, pref);
  tft.setSwapBytes(true);
  tft.pushImage(x, y, w, h, buf);
  tft.setSwapBytes(false);
  free(buf);
}
static void nfDrawSolid(int x, int y, int w, int h, uint8_t align, const char* s, uint16_t col, int pref, uint16_t bg) {   // พื้นหลังสีทึบ (หน้าอื่น ๆ)
  uint16_t* buf = (uint16_t*)malloc((size_t)w * h * sizeof(uint16_t));
  if (!buf) return;
  for (int i = 0; i < w * h; i++) buf[i] = bg;
  nfCompose(buf, w, h, align, s, col, pref);
  tft.setSwapBytes(true);
  tft.pushImage(x, y, w, h, buf);
  tft.setSwapBytes(false);
  free(buf);
}

struct HNum {                                  // ช่องตัวเลข (วาดใหม่เฉพาะตอนค่า/สีเปลี่ยน)
  int x = 0, y = 0, w = 0, h = 0, pref = 3; uint8_t align = 2; uint16_t lastCol = 0; char last[12] = {0}; bool valid = false;
  void init(int x_, int y_, int w_, int h_, uint8_t a, int p) { x = x_; y = y_; w = w_; h = h_; align = a; pref = p; valid = false; }
  void reset() { valid = false; }
  void draw(const char* s, uint16_t col) {
    if (valid && col == lastCol && strcmp(s, last) == 0) return;
    nfDraw(x, y, w, h, align, s, col, pref);
    strncpy(last, s, sizeof(last) - 1); last[sizeof(last) - 1] = 0;
    lastCol = col; valid = true;
  }
};
struct HLabel {                                // ข้อความสถานะ (ใช้ฟอนต์สปอร์ต/ไทยเดิม) : ล้างด้วยพื้นหลังจริงก่อนวาด
  int x = 0, y = 0, w = 0, h = 0, tx = 0, ty = 0; uint8_t font = 1, datum = MC_DATUM; uint16_t lastCol = 0; char last[40] = {0}; bool valid = false;
  void init(int x_, int y_, int w_, int h_, int tx_, int ty_, uint8_t font_, uint8_t datum_) { x = x_; y = y_; w = w_; h = h_; tx = tx_; ty = ty_; font = font_; datum = datum_; valid = false; }
  void reset() { valid = false; }
  void draw(const char* s, uint16_t col, uint8_t fnt) {
    if (valid && col == lastCol && fnt == font && strcmp(s, last) == 0) return;
    font = fnt;
    hbRestore(x, y, w, h);
    if (*s) txt(tx, ty, s, font, col, C_BG, datum);
    strncpy(last, s, sizeof(last) - 1); last[sizeof(last) - 1] = 0;
    lastCol = col; valid = true;
  }
};

// ---- แถบรอบ RPM : คัดลอกพิกเซล "ติด" (พิกเซลจริงจากภาพ) จาก HOME_RING_LIT / "ดับ" (หรี่แสง) จากพื้นหลัง เฉพาะขั้นที่เปลี่ยน ----
static void ringSet(int kn) {
  if (kn < 0) kn = 0;
  if (kn > HB_DIAL_NSTEP) kn = HB_DIAL_NSTEP;
  if (kn == hRingK) return;
  int lo = min(hRingK, kn) - 1, hi = max(hRingK, kn);                  // ขั้นที่ต้องวาดใหม่ (รวมปลายเข็มเดิม/ใหม่)
  if (lo < 0) lo = 0;
  if (hi > HB_DIAL_NSTEP - 1) hi = HB_DIAL_NSTEP - 1;
  static uint16_t run[HB_RING_W];
  tft.setSwapBytes(true);
  for (int j = 0; j < HB_RING_H; j++) {
    const int rmin = pgm_read_byte(&HOME_RING_RMIN[j]), rmax = pgm_read_byte(&HOME_RING_RMAX[j]);
    if (rmin > hi || rmax < lo) continue;
    int rs = -1, n = 0;
    for (int i = 0; i <= HB_RING_W; i++) {
      const int idx = i < HB_RING_W ? pgm_read_byte(&HOME_RING_IDX[j * HB_RING_W + i]) : 255;
      if (idx != 255 && idx >= lo && idx <= hi) {
        if (rs < 0) { rs = i; n = 0; }
        const int o = j * HB_RING_W + i;
        uint16_t c;
        if (idx < kn - 1) c = pgm_read_word(&HOME_RING_LIT[o]);
        else if (idx == kn - 1) c = hbBlend(pgm_read_word(&HOME_RING_LIT[o]), 0xFFFF, 18);   // ปลายเข็มสว่างขาวขึ้น
        else c = hbPx(HB_RING_X + i, HB_RING_Y + j);
        run[n++] = c;
      } else if (rs >= 0) {
        tft.pushImage(HB_RING_X + rs, HB_RING_Y + j, n, 1, run);
        rs = -1;
      }
    }
  }
  tft.setSwapBytes(false);
  hRingK = kn;
}

// ---- ไอคอนเครื่องยนต์หน้าข้อความสถานะ : รูปทรงจากภาพ (alpha) ลงสีตามสถานะ ----
static void hbEngine(uint16_t col) {
  static uint16_t buf[HB_ENG_W * HB_ENG_H];
  hbCopy(HB_ENG_X, HB_ENG_Y, HB_ENG_W, HB_ENG_H, buf);
  for (int i = 0; i < HB_ENG_W * HB_ENG_H; i++) {
    const uint8_t a = pgm_read_byte(&HOME_ENG[i]);
    if (a) buf[i] = hbBlend(buf[i], col, (uint8_t)((a * 32 + 127) / 255));
  }
  tft.setSwapBytes(true);
  tft.pushImage(HB_ENG_X, HB_ENG_Y, HB_ENG_W, HB_ENG_H, buf);
  tft.setSwapBytes(false);
}

static HNum hSpd, hEct, hAfr, hBat, hInj, hRpm, hLtft, hTps, hStft;
static HLabel hStatus, hGps;

// ---- v42 : ช่องซ้ายบน = ความเร็ว (เดิมโหมด) ; ช่องขวาบน = สถานะดาวเทียม (เดิมนาฬิกา) ----
constexpr int HS_X = 16, HS_Y = 56, HS_W = 55, HS_H = 33;     // ตัวเลขความเร็ว (ชิดขวา) ; หน่วย km/h อยู่ถัดไปทางขวา
constexpr int HG_X = 246, HG_Y = 10, HG_W = 65, HG_H = 20;    // กรอบสถานะดาวเทียม (แผงขวาบน หลังลบไอคอนนาฬิกาออกจากภาพ)
static void homeSpeedLabel() {                               // ป้ายแทน "โหมด" (ลบจากภาพแล้ว) : SPEED / ความเร็ว
  const char* s = "SPEED";
  const uint8_t fnt = txtWidth(s, 2) <= 52 ? 2 : 1;           // ไทย (กว้างกว่า) ลดเป็นฟอนต์เล็กไม่ให้ชนลายธงหมากรุก
  txt(18, 44, s, fnt, K_YEL, C_BG, ML_DATUM);
  txt(HS_X + HS_W + 3, HS_Y + 25, "km/h", 1, K_CYAN, C_BG, ML_DATUM);
}
// ข้อความสถานะดาวเทียมยาวเกินแผง (ไทย "เชื่อมต่อดาวเทียมแล้ว" กว้าง ~113 px แต่แผงเหลือ ~65 px) -> แบ่งเป็นท่อน สลับทุก 1.3 วินาที
struct GpsMsg { const char* c[3]; uint8_t n; };
static const GpsMsg GPS_EN[3] = {{{"NO GPS"}, 1}, {{"SEARCHING", "GPS..."}, 2}, {{"GPS", "LOCKED"}, 2}};
static const GpsMsg GPS_TH[3] = {{{"ยังไม่มี", "GPS"}, 2}, {{"กำลังค้นหา", "ดาวเทียม..."}, 2}, {{"เชื่อมต่อ", "ดาวเทียม", "แล้ว"}, 3}};
static void homeGps(uint32_t now) {
  const int st = !navAvailable() ? 0 : (g_gpsLock ? 2 : 1);   // 0 ไม่มีแหล่ง GPS (ไม่ต่อมือถือและโมดูลเงียบ)  1 กำลังค้นหา  2 ล็อกดาวเทียมแล้ว
  const GpsMsg& m = (g_lang ? GPS_TH : GPS_EN)[st];
  const char* s = m.c[m.n > 1 ? (now / 1300) % m.n : 0];
  const uint16_t c = st == 2 ? K_ECU : (st == 1 ? K_YEL : C_DIM);
  uint8_t th, tm, ts;                                          // เวลาไทยจากโมดูล GPS : ล็อกแล้วโชว์เวลาตลอด ; ยังไม่ล็อกสลับกับข้อความสถานะ
  if (gpsThaiTime(th, tm, ts) && (st == 2 || ((now / 2600) & 1))) {
    char tb[8]; snprintf(tb, sizeof tb, "%02u:%02u", th, tm);
    if (txtWidth(tb, 2) <= HG_W) { hGps.draw(tb, st == 2 ? K_ECU : C_TXT, 2); return; }
  }
  hGps.draw(s, c, 1);
}
static uint16_t hEngCol = 0;
static uint32_t hdrT = 0;
static uint8_t hAlK = 0, hAlP = 255;        // แบนเนอร์แจ้งเตือน: ชนิดที่แสดงอยู่ / เฟสกระพริบ

static void homeEnter() {
  g_bgHook = hbCopy;
  hRingK = 0; hdrT = 0; hAlK = 0; hAlP = 255; hEngCol = 0;
  tft.setSwapBytes(true);
  { static uint16_t hbRow[HB_W * 8];             // 5 KB : แปลงดัชนี -> RGB565 ทีละ 8 แถว
    for (int y = 0; y < HB_H; y += 8) {
      const uint8_t* ix = &HOME_BG_IDX[(uint32_t)y * HB_W];
      for (int i = 0; i < HB_W * 8; i++) hbRow[i] = pgm_read_word(&HOME_BG_PAL[pgm_read_byte(&ix[i])]);
      tft.pushImage(0, y, HB_W, 8, hbRow);
    } }
  tft.setSwapBytes(false);

  hStatus.init(HB_STATUS_X, HB_STATUS_Y, HB_STATUS_W, HB_STATUS_H, HB_STATUS_X, HB_STATUS_Y + HB_STATUS_H / 2 + 1, 2, ML_DATUM);
  hSpd.init(HS_X, HS_Y, HS_W, HS_H, 2, 4);
  hEct.init(HB_ECT_X, HB_ECT_Y, HB_ECT_W, HB_ECT_H, 2, 4);
  hRpm.init(HB_RPM_X, HB_RPM_Y, HB_RPM_W, HB_RPM_H, 1, 4);
  hAfr.init(HB_AFR_X, HB_AFR_Y, HB_AFR_W, HB_AFR_H, 2, 4);
  hBat.init(HB_BAT_X, HB_BAT_Y, HB_BAT_W, HB_BAT_H, 2, 2);
  hInj.init(HB_INJ_X, HB_INJ_Y, HB_INJ_W, HB_INJ_H, 2, 2);
  hLtft.init(HB_LTFT_X, HB_LTFT_Y, HB_LTFT_W, HB_LTFT_H, 2, 3);
  hTps.init(HB_TPS_X, HB_TPS_Y, HB_TPS_W, HB_TPS_H, 2, 4);
  hStft.init(HB_STFT_X, HB_STFT_Y, HB_STFT_W, HB_STFT_H, 2, 3);
  hGps.init(HG_X, HG_Y, HG_W, HG_H, HG_X + HG_W / 2, HG_Y + HG_H / 2 + 1, 1, MC_DATUM);
  homeSpeedLabel();
}

// แบนเนอร์แจ้งเตือนใต้เกจ RPM : อุณหภูมิสูง (แดง) / ถึงรอบเปลี่ยนเกียร์ (เหลือง) กระพริบ
static void homeAlert(uint32_t now) {
  const uint8_t kind = alertKind(now);
  const uint8_t ph = (now / alertPeriod(kind)) & 1;                     // เปลี่ยนเกียร์กระพริบถี่กว่า
  if (kind == hAlK && (kind == 0 || ph == hAlP)) return;
  hAlK = kind; hAlP = ph;
  const int bw = 84, bh = 19, bx = 167 - bw / 2, by = 136;              // กึ่งกลางใต้ x1000 RPM (ตรงกับภาพ)
  if (!kind) { hbRestore(bx, by, bw, bh); return; }
  const uint16_t c = alertColor(kind);
  const uint16_t fill = ph ? c : N_BG, fg = ph ? ((kind == 2) ? C_BG : C_TXT) : c;
  const char* msg = alertMsg(kind, now);
  const uint8_t fnt = txtWidth(msg, 2) <= bw - 4 ? 2 : 1;               // ข้อความยาว (เช่น ล็อกโหมดด่วน) ลดเป็นฟอนต์เล็กให้พอดีแบนเนอร์
  tft.fillRect(bx, by, bw, bh, fill);
  tft.drawRect(bx, by, bw, bh, c);
  void (*hk)(int, int, int, int, uint16_t*) = g_bgHook; g_bgHook = nullptr;   // ข้อความบนแถบสีทึบ ไม่ใช้พื้นหลังภาพ
  txt(bx + bw / 2, by + bh / 2 + 1, msg, fnt, fg, fill, MC_DATUM);
  g_bgHook = hk;
}

static void homeUpdate(uint32_t now) {
  char b[16];
  homeAlert(now);
  const bool hot = (sEot >= EOT_CRIT || g_tempAct);

  // หัว (อัปเดตทุก 400 ms) : ไอคอนเครื่องยนต์ + ข้อความสถานะ ECU
  if (now - hdrT > 400) {
    hdrT = now;
    const char* s = "ECU OFFLINE"; uint16_t c = C_DIM;
    switch (ST) {
      case ECU_ONLINE:     s = "ECU CONNECTED"; c = (curDtcCount > 0) ? K_RED : K_ECU; break;
      case ECU_CONNECTING: s = "CONNECTING...";  c = K_YEL; break;
      case ECU_DEMO:       s = "DEMO MODE";      c = K_CYAN; break;
      default: break;
    }
    if (g_tempAct) { s = "HIGH TEMP"; c = ((now / 400) & 1) ? K_RED : dimc(K_RED, 1); }
    hStatus.draw(s, c, txtWidth(s, 2) <= HB_STATUS_W ? 2 : 1);
    if (c != hEngCol) { hEngCol = c; hbRestore(HB_ENG_X, HB_ENG_Y, HB_ENG_W, HB_ENG_H); hbEngine(c); }
  }
  homeGps(now);                                                          // สถานะดาวเทียม (ล็อกแล้วค้างไว้) ; วาดใหม่เฉพาะตอนข้อความ/สีเปลี่ยน

  // เกจ + RPM
  ringSet((int)(sRpm / RPM_MAX * HB_DIAL_NSTEP + 0.5f));
  int r = (int)(sRpm + 0.5f);                                          // แสดงรอบเต็ม ไม่ปัดหน่วยสิบ เช่น 5433
  snprintf(b, sizeof b, "%d", r); hRpm.draw(b, colRpm((float)r));
  fmtSpeed(b, sizeof b);          hSpd.draw(b, D.hasSpeed ? K_YEL : C_DIM);                  // ความเร็ว (GPS มือถือ / ECU) ; ไม่มีค่า = "--"
  fmtInt(b, sizeof b, sEot);      hEct.draw(b, hot ? K_RED : K_YEL);
  snprintf(b, sizeof b, "%.1f", sAfr);  hAfr.draw(b, sAfr < 1.0f ? C_TXT : colAfrN(sAfr));
  snprintf(b, sizeof b, "%.1f", sBatt); hBat.draw(b, C_TXT);
  snprintf(b, sizeof b, "%.2f", D.injMs); hInj.draw(b, C_TXT);
  snprintf(b, sizeof b, "%.3f", D.ltft); hLtft.draw(b, g_bounceAct ? K_RED : C_TXT);        // LTFT (ค่าจริงจาก ECU)
  fmtInt(b, sizeof b, tpsShown()); hTps.draw(b, C_TXT);
  snprintf(b, sizeof b, "%.3f", D.stft); hStft.draw(b, g_bounceAct ? K_RED : K_LIME);       // STFT (ค่าจริงจาก ECU)
}
static bool homeTap(int x, int y) {
  (void)x; (void)y;
  return false;
}
static void homeLeave() { g_bgHook = nullptr; }
#endif  // HOME_USE_BG


// ============================================================
//  PAGE 2 : GRID  (ตารางสีเรียลไทม์ INJ / AFR / IGT ตาม RPM x TPS + บันทึกค่า)
//  เก็บที่ความละเอียดสูงสุด 100 rpm x 0.5 TPS  แล้วย่อ/ขยายมุมมองด้วยปุ่ม ZOOM
// ============================================================
// ---- โครงตาราง: แสดงครบหน้าเดียว (25 คอลัมน์ TPS x 12 แถว RPM ทีละ 1000 rpm) ไม่มีซูม/เลื่อน ----
constexpr int MP_NROWS = 12;                         // 1000..12000 (กลุ่มละ 1000 rpm : 1000 = 1200-1900, 2000 = 2000-2900 ...)
constexpr int MP_SPAN  = 1000;
constexpr int MP_X0 = 18, MP_CW = 12;                // ช่องกว้าง 12 px x 25 คอลัมน์ = 300 px
constexpr int MP_Y0 = 55, MP_RH = 10;                // ช่องสูง 10 px x 12 แถว = 120 px
constexpr int MP_LBL_A = 38, MP_LBL_B = 46;          // ป้าย TPS 2 แถวสลับกัน (คู่/คี่) ให้อ่านได้ครบทั้ง 25 ค่า
constexpr int MP_TABS_Y = 20, MP_STAT_Y = 178;
constexpr int MP_BTN_Y = 206, MP_BTN_H = 30;
static const int MP_BX[3] = {3, 109, 215};           // แท็บ INJ / AFR / IGT
constexpr int MP_BW = 102;
static const int MP_KX[5] = {2, 56, 110, 176, 244};  // ปุ่มล่าง: BACK / SAVE / CLEAR / ZOOM / REC
static const int MP_KW[5] = {52, 52, 64, 66, 74};

// ---- มุมมองซูม: 8 คอลัมน์ TPS x 8 แถว RPM (ทีละ 100 rpm) ช่องใหญ่ อ่านค่าจริงทศนิยมได้ ; หน้าต่างเลื่อนตามเคอร์เซอร์ (รอบเครื่อง/TPS) เอง ----
constexpr int MZ_C = 8, MZ_R = 8;                    // จำนวนคอลัมน์ / แถวที่เห็นพร้อมกัน
constexpr int MZ_X0 = 26, MZ_CW = 36;                // ป้าย RPM กว้าง 26 px + 8 x 36 px = 314 px
constexpr int MZ_Y0 = 54, MZ_RH = 15, MZ_LBL_Y = 42; // ช่องสูง 15 px x 8 แถว = 120 px
static bool mapZoom = true;                          // true = ซูม (ค่าเริ่มต้น)  false = เห็นทั้งตาราง 25 x 12
static int  mzR0 = 0, mzC0 = 0;                      // มุมของหน้าต่างซูม (แถว RPM ดิบ 0..108 , คอลัมน์ TPS 0..24)

static uint8_t mapTab = 1;            // 0 = INJ, 1 = AFR, 2 = IGT
static int mapCurGi = -1, mapCurGc = -1;           // ช่องที่ตรงกับค่าสดตอนนี้
static int mapSelGi = -1, mapSelGc = -1;           // ช่องที่แตะดูค่า
static uint32_t mapSelUntil = 0; static char mapInfo[72] = "";
static bool mapRecOk = false;                      // ตัวอย่างล่าสุดถูกบันทึกหรือไม่
static uint8_t mapArmClr = 0; static uint32_t mapArmUntil = 0;
static char mapMsg[32] = ""; static uint16_t mapMsgCol = C_DIM; static uint32_t mapMsgUntil = 0;
static uint32_t mapSeenSeq = 0;
static bool mapDirtyAll = true;
static int mapPrevPage = 0;
static Field fMpState, fMpCell, fMpLive, fMpPts, fMpMsg, fMpHdr, fMpBat, fMpRec;

static void mapRowRange(int gi, int& r0, int& r1) {
  int lo = MP_SPAN * (MAP_RPM_MIN / MP_SPAN + gi);
  r0 = lo <= MAP_RPM_MIN ? 0 : (lo - MAP_RPM_MIN) / MAP_RPM_STEP;
  r1 = (lo + MP_SPAN - MAP_RPM_STEP - MAP_RPM_MIN) / MAP_RPM_STEP;
  if (r1 > MAP_ROWS - 1) r1 = MAP_ROWS - 1;
  if (r0 > r1) r0 = r1;
}
static int mapRowRpm(int gi) { return MP_SPAN * (MAP_RPM_MIN / MP_SPAN + gi); }

// ---- ตัวเลขจิ๋ว 3x7 พิกเซล (ใช้เฉพาะในตาราง ให้ค่าทศนิยมพอดีช่องกว้าง 12 px) ----
static const uint8_t MG[12][7] = {
  {7,5,5,5,5,5,7}, {2,6,2,2,2,2,7}, {7,1,1,7,4,4,7}, {7,1,1,7,1,1,7}, {5,5,5,7,1,1,1}, {7,4,4,7,1,1,7},
  {7,4,4,7,5,5,7}, {7,1,1,2,2,2,2}, {7,5,5,7,5,5,7}, {7,5,5,7,1,1,7}, {0,0,0,0,0,0,1}, {0,0,0,7,0,0,0}};
static int microW(const char* t) {
  int w = 0;
  for (; *t; t++) { w += (*t == '.') ? 1 : 3; if (t[1] && *t != '.') w += 1; }
  return w;
}
static void microPut(uint16_t* buf, int bw, int bh, int ox, int oy, const char* t, uint16_t fg) {
  int x = ox;
  for (; *t; t++) {
    char c = *t; int gi = (c >= '0' && c <= '9') ? c - '0' : (c == '.' ? 10 : (c == '-' ? 11 : -1));
    if (gi < 0) continue;
    int gw = (c == '.') ? 1 : 3;
    for (int r = 0; r < 7; r++) for (int k = 0; k < gw; k++) {
      bool on = gw == 1 ? (MG[gi][r] & 1) : (MG[gi][r] & (4 >> k));
      int px = x + k, py = oy + r;
      if (on && px >= 0 && px < bw && py >= 0 && py < bh) buf[py * bw + px] = fg;
    }
    x += gw; if (c != '.') x += 1;
  }
}
static void microBlit(int x, int y, int w, int h, uint16_t* buf) {
  tft.setSwapBytes(true); tft.pushImage(x, y, w, h, buf); tft.setSwapBytes(false);
}

// ---- สีของตาราง ----
static uint16_t mapColor(int tab, float v) {
  if (tab == 1) {            // AFR : ม่วง/น้ำเงิน(รวย) -> ฟ้า -> ฟ้าอ่อน -> เขียว -> เหลือง -> ส้ม -> แดง(ผอม)  (สีตามภาพ)
    static const float a[] = {10.0f, 11.5f, 12.4f, 12.9f, 13.1f, 14.7f, 16.0f, 18.0f};
    static const uint16_t c[] = {rgb565(110, 50, 255), rgb565(30, 110, 255), rgb565(0, 184, 254), rgb565(0, 251, 254),
                                 rgb565(64, 251, 32), rgb565(253, 238, 3), rgb565(254, 144, 2), rgb565(252, 10, 32)};
    return gradCol(v, a, c, 8);
  }
  if (tab == 0) {            // INJ ms : ส้ม -> ส้มแดง -> แดง
    static const float a[] = {0.0f, 3.0f, 6.0f, 12.0f};
    static const uint16_t c[] = {rgb565(254, 190, 2), rgb565(254, 144, 2), rgb565(253, 86, 9), rgb565(252, 10, 32)};
    return gradCol(v, a, c, 4);
  }
  static const float a[] = {0.0f, 15.0f, 30.0f, 45.0f};   // IGT deg : ฟ้า -> เขียว -> เหลือง -> แดง
  static const uint16_t c[] = {rgb565(0, 184, 254), rgb565(64, 251, 32), rgb565(253, 238, 3), rgb565(252, 10, 32)};
  return gradCol(v, a, c, 4);
}
static const uint8_t MP_VIDX[3] = {1, 0, 2};   // แท็บ -> ดัชนีใน MapAgg.v

// ---- วาดตาราง ----
// ตัวเลขในช่อง = ค่า x10 เป็นจำนวนเต็ม (AFR 14.7 -> 147) เพื่อให้พอดีช่อง 12 px ; ค่าจริงทศนิยมดูได้โดยแตะที่ช่อง
static void mapFmt(char* b, size_t n, float v) {
  int t = (int)lroundf(v * 10.0f);
  if (t > 999) t = 999;
  if (t < -99) t = -99;
  snprintf(b, n, "%d", t);
}
static void mapFmtReal(char* b, size_t n, float v) { snprintf(b, n, mapTab == 0 ? "%.2f" : "%.1f", v); }
static void mapCell(int gi, int gc) {
  if (gi < 0 || gi >= MP_NROWS || gc < 0 || gc >= MAP_COLS) return;
  int x = MP_X0 + gc * MP_CW, y = MP_Y0 + (MP_NROWS - 1 - gi) * MP_RH;
  int r0, r1; mapRowRange(gi, r0, r1);
  MapAgg a; mapAggregate(r0, r1, gc, gc, a);
  static uint16_t cb[MP_CW * MP_RH];
  uint16_t bg = rgb565(9, 19, 38);
  if (a.cnt) bg = mapColor(mapTab, a.v[MP_VIDX[mapTab]]);
  for (int i = 0; i < MP_CW * MP_RH; i++) cb[i] = bg;
  if (a.cnt) {
    char b[10]; mapFmt(b, sizeof b, a.v[MP_VIDX[mapTab]]);
    microPut(cb, MP_CW, MP_RH, (MP_CW - 1 - microW(b)) / 2, 1, b, C_BG);
    for (int j = 0; j < MP_RH; j++) cb[j * MP_CW + MP_CW - 1] = rgb565(9, 19, 38);     // เส้นคั่นช่อง 1 px
  } else {                                           // ช่องว่าง: เส้นตารางจาง ๆ
    uint16_t gl = rgb565(24, 40, 74);
    for (int i = 0; i < MP_CW; i++) cb[(MP_RH - 1) * MP_CW + i] = gl;
    for (int j = 0; j < MP_RH; j++) cb[j * MP_CW + MP_CW - 1] = gl;
  }
  uint16_t oc = 0; bool ol = false;
  if (gi == mapSelGi && gc == mapSelGc) { oc = N_YEL; ol = true; }
  if (gi == mapCurGi && gc == mapCurGc) { oc = 0xFFFF; ol = true; }
  if (ol) {
    for (int i = 0; i < MP_CW; i++) { cb[i] = oc; cb[(MP_RH - 1) * MP_CW + i] = oc; }
    for (int j = 0; j < MP_RH; j++) { cb[j * MP_CW] = oc; cb[j * MP_CW + MP_CW - 1] = oc; }
  }
  microBlit(x, y, MP_CW, MP_RH, cb);
}
static void mapDrawLabels() {
  static uint16_t lb[24 * 8];
  for (int c = 0; c < MAP_COLS; c++) {                 // ป้าย TPS ครบทุกคอลัมน์ (คู่อยู่แถวบน คี่อยู่แถวล่าง)
    char b[8]; snprintf(b, sizeof b, "%.1f", MAP_TPS_AXIS[c]);
    int w = microW(b), xc = MP_X0 + c * MP_CW + MP_CW / 2, y = (c & 1) ? MP_LBL_B : MP_LBL_A;
    uint16_t col = (c == mapCurGc) ? N_GRN : ((c & 1) ? C_DIM : C_TXT);
    for (int i = 0; i < w * 7; i++) lb[i] = N_BG;
    microPut(lb, w, 7, 0, 0, b, col);
    microBlit(xc - w / 2, y, w, 7, lb);
    if (!(c & 1)) tft.drawFastVLine(xc, MP_LBL_A + 8, MP_Y0 - MP_LBL_A - 8, dimc(N_LBLUE, 2));   // เส้นนำของป้ายแถวบน
  }
  static uint16_t rb[17 * 10];
  for (int gi = 0; gi < MP_NROWS; gi++) {              // ป้าย RPM (หน่วยพัน)
    char b[6]; snprintf(b, sizeof b, "%d", mapRowRpm(gi) / 1000);
    int w = microW(b), y = MP_Y0 + (MP_NROWS - 1 - gi) * MP_RH;
    for (int i = 0; i < 17 * 10; i++) rb[i] = N_BG;
    microPut(rb, 17, 10, 16 - w, 1, b, gi == mapCurGi ? N_YEL : C_TXT);
    microBlit(0, y, 17, 10, rb);
  }
}
// ---- วาดมุมมองซูม ----
static void mapZCell(int r, int c) {
  if (r < mzR0 || r >= mzR0 + MZ_R || c < mzC0 || c >= mzC0 + MZ_C) return;
  const int x = MZ_X0 + (c - mzC0) * MZ_CW, y = MZ_Y0 + (MZ_R - 1 - (r - mzR0)) * MZ_RH;
  MapAgg a; mapAggregate(r, r, c, c, a);
  const uint16_t gap = rgb565(9, 19, 38);
  uint16_t bg = gap;
  if (a.cnt) bg = mapColor(mapTab, a.v[MP_VIDX[mapTab]]);
  tft.fillRect(x, y, MZ_CW, MZ_RH, gap);
  tft.fillRect(x, y, MZ_CW - 1, MZ_RH - 1, bg);
  if (a.cnt) { char b[10]; mapFmtReal(b, sizeof b, a.v[MP_VIDX[mapTab]]); txt(x + (MZ_CW - 1) / 2, y + (MZ_RH - 1) / 2, b, 1, C_BG, bg, MC_DATUM); }
  else tft.drawRect(x, y, MZ_CW - 1, MZ_RH - 1, rgb565(24, 40, 74));
  uint16_t oc = 0; bool ol = false;
  if (r == mapSelGi && c == mapSelGc) { oc = N_YEL; ol = true; }
  if (r == mapCurGi && c == mapCurGc) { oc = 0xFFFF; ol = true; }
  if (ol) { tft.drawRect(x, y, MZ_CW - 1, MZ_RH - 1, oc); tft.drawRect(x + 1, y + 1, MZ_CW - 3, MZ_RH - 3, oc); }
}
static void mapZLabels() {
  tft.fillRect(0, 38, SCREEN_W, MZ_Y0 - 38, N_BG);
  tft.fillRect(0, MZ_Y0, MZ_X0, MZ_R * MZ_RH, N_BG);
  txt(1, MZ_LBL_Y + 4, "x1k", 1, dimc(N_LBLUE, 0), N_BG, ML_DATUM);                           // หน่วยแกน RPM = หลักพัน
  char b[8];
  for (int i = 0; i < MZ_C; i++) {                                                         // แกน TPS (ค่าเดิม)
    int c = mzC0 + i; snprintf(b, sizeof b, "%.1f", MAP_TPS_AXIS[c]);
    txt(MZ_X0 + i * MZ_CW + (MZ_CW - 1) / 2, MZ_LBL_Y + 4, b, 1, c == mapCurGc ? N_GRN : C_TXT, N_BG, MC_DATUM);
  }
  for (int j = 0; j < MZ_R; j++) {                                                         // แกน RPM หลักพัน เช่น 5.4
    int r = mzR0 + j, rpm = MAP_RPM_MIN + r * MAP_RPM_STEP;
    snprintf(b, sizeof b, "%d.%d", rpm / 1000, (rpm % 1000) / 100);
    txt(MZ_X0 - 3, MZ_Y0 + (MZ_R - 1 - j) * MZ_RH + (MZ_RH - 1) / 2, b, 1, r == mapCurGi ? N_YEL : C_TXT, N_BG, MR_DATUM);
  }
}
static void mapZDraw() {
  tft.fillRect(0, 38, SCREEN_W, MP_STAT_Y - 38, N_BG);
  mapZLabels();
  for (int j = 0; j < MZ_R; j++) for (int i = 0; i < MZ_C; i++) mapZCell(mzR0 + j, mzC0 + i);
}
// เลื่อนหน้าต่างซูมให้เคอร์เซอร์อยู่ในกรอบ (เว้นขอบ 1 ช่อง) ; true = หน้าต่างขยับ ต้องวาดใหม่ทั้งตาราง
static bool mapZFollow(int r, int c) {
  int r0 = mzR0, c0 = mzC0;
  if (r < r0 + 1) r0 = r - 1;
  if (r > r0 + MZ_R - 2) r0 = r - (MZ_R - 2);
  if (c < c0 + 1) c0 = c - 1;
  if (c > c0 + MZ_C - 2) c0 = c - (MZ_C - 2);
  r0 = constrain(r0, 0, MAP_ROWS - MZ_R); c0 = constrain(c0, 0, MAP_COLS - MZ_C);
  bool ch = (r0 != mzR0 || c0 != mzC0);
  mzR0 = r0; mzC0 = c0;
  return ch;
}
static void mapCellAny(int a, int b)  { if (mapZoom) mapZCell(a, b); else mapCell(a, b); }

static void mapDrawTable() {
  if (mapZoom) { mapZDraw(); return; }
  tft.fillRect(0, 38, SCREEN_W, MP_STAT_Y - 38, N_BG);
  mapDrawLabels();
  for (int gi = 0; gi < MP_NROWS; gi++) for (int gc = 0; gc < MAP_COLS; gc++) mapCell(gi, gc);
}

// ---- ส่วนหัว / แท็บ / ปุ่ม ----
static void nButton(int x, int y, int w, int h, const char* label, uint16_t fg, uint16_t fill, uint16_t acc) {
  chamfer2(x, y, w, h, 6, acc, fill);
  txt(x + w / 2, y + h / 2, label, 2, fg, fill, MC_DATUM);
}
static void mapHeaderStatic() {
  tft.fillRect(0, 0, SCREEN_W, 20, N_BG);
  tft.fillTriangle(3, 19, 11, 2, 61, 2, N_YEL);
  tft.fillTriangle(3, 19, 61, 2, 53, 19, N_YEL);
  txt(32, 11, "GRID", 2, C_BG, N_YEL, MC_DATUM);
  fMpHdr.set(262, 10, 54, 1, MR_DATUM, N_BG);  fMpHdr.reset();
  fMpBat.set(316, 10, 40, 1, MR_DATUM, N_BG);  fMpBat.reset();
  fMpRec.set(72, 10, 80, 2, ML_DATUM, N_BG);   fMpRec.reset();
}
static void mapTabs() {
  static const char* N[3] = {"INJ", "AFR", "IGT"};
  for (int i = 0; i < 3; i++) {
    bool sel = i == mapTab;
    int x = MP_BX[i];
    tft.fillRect(x, MP_TABS_Y, MP_BW, 17, N_PANEL);
    tft.fillRect(x, MP_TABS_Y + 15, MP_BW, 2, sel ? N_GRN : dimc(N_BLUE, 2));
    txt(x + MP_BW / 2, MP_TABS_Y + 7, N[i], 2, sel ? N_GRN : C_TXT, N_PANEL, MC_DATUM);
  }
}
static void mapButtons() {
  nButton(MP_KX[0], MP_BTN_Y, MP_KW[0], MP_BTN_H, "BACK", C_TXT, N_PANEL, K_BLUE);
  nButton(MP_KX[1], MP_BTN_Y, MP_KW[1], MP_BTN_H, "SAVE", C_TXT, N_PANEL, K_BLUE);
  if (mapArmClr) nButton(MP_KX[2], MP_BTN_Y, MP_KW[2], MP_BTN_H, "SURE?", C_BG, K_ORG, K_ORG);
  else           nButton(MP_KX[2], MP_BTN_Y, MP_KW[2], MP_BTN_H, "CLEAR", C_TXT, N_PANEL, K_BLUE);
  nButton(MP_KX[3], MP_BTN_Y, MP_KW[3], MP_BTN_H, "ZOOM", C_TXT, mapZoom ? dimc(C_CYAN, 2) : N_PANEL, mapZoom ? C_CYAN : K_BLUE);
  nButton(MP_KX[4], MP_BTN_Y, MP_KW[4], MP_BTN_H, g_mapRec ? "REC ON" : "REC", C_TXT, g_mapRec ? rgb565(150, 10, 25) : N_PANEL, K_RED);
}
static void mapSetMsg(const char* m, uint16_t c) {
  snprintf(mapMsg, sizeof mapMsg, "%s", m); mapMsgCol = c; mapMsgUntil = millis() + 3500; fMpMsg.reset();
}

static void recToggle() {
  g_mapRec = !g_mapRec; mapRecOk = false; savePrefs();
  if (g_mapRec) mapSetMsg("RECORDING AFR / INJ / IGT", C_RED);
  else { bool ok = mapSave(); mapSetMsg(ok ? "REC OFF - SAVED" : "REC OFF - SAVE FAILED", ok ? N_GRN : C_RED); }
}

static void mapEnter() {
  tft.fillScreen(N_BG);
  mapHeaderStatic(); mapTabs(); mapButtons();
  fMpState.set(4, MP_STAT_Y, 48, 1, TL_DATUM, N_BG);
  fMpLive.set(56, MP_STAT_Y, 116, 1, TL_DATUM, N_BG);
  fMpCell.set(176, MP_STAT_Y, 90, 1, TL_DATUM, N_BG);
  fMpMsg.set(4, MP_STAT_Y + 11, 262, 1, TL_DATUM, N_BG);
  fMpPts.set(316, MP_STAT_Y + 11, 64, 1, TR_DATUM, N_BG);
  fMpState.reset(); fMpCell.reset(); fMpLive.reset(); fMpPts.reset(); fMpMsg.reset();
  mapArmClr = 0; mapSelGi = mapSelGc = -1; mapDirtyAll = true; mapCurGi = mapCurGc = -1; mapSeenSeq = mapRecSeq();
}
static void mapLeave() { mapArmClr = 0; }

// ---- ตำแหน่งสดบนกริด ----
static bool mapLiveGroup(int& gi, int& gc) {
  int r = mapRowOfRpm((float)D.rpm);
  bool live = (ST == ECU_ONLINE || ST == ECU_DEMO);
  if (r < 0 || !live) return false;
  gc = mapColOfTps(D.tpsPct);
  if (mapZoom) { gi = r; return true; }                 // ซูม: gi = แถว RPM ดิบ (ทีละ 100 rpm)
  gi = (MAP_RPM_MIN + r * MAP_RPM_STEP) / MP_SPAN - MAP_RPM_MIN / MP_SPAN;
  return gi >= 0 && gi < MP_NROWS;
}

static void mapUpdate(uint32_t now) {
  int gi = -1, gc = -1;
  if (!mapLiveGroup(gi, gc)) { gi = -1; gc = -1; }
  if (mapZoom && gi >= 0 && mapZFollow(gi, gc)) mapDirtyAll = true;     // เคอร์เซอร์ออกใกล้ขอบ -> เลื่อนหน้าต่างตามรอบ/TPS
  if (mapArmClr && now > mapArmUntil) { mapArmClr = 0; mapButtons(); }
  if (mapSelGi >= 0 && now > mapSelUntil) { int og = mapSelGi, oc = mapSelGc; mapSelGi = mapSelGc = -1; mapCellAny(og, oc); }

  if (mapDirtyAll) {
    mapDirtyAll = false; mapCurGi = gi; mapCurGc = gc; mapSeenSeq = mapRecSeq();
    mapDrawTable();
  } else {
    bool moved = (gi != mapCurGi || gc != mapCurGc);
    int og = mapCurGi, oc = mapCurGc;
    if (moved) {
      mapCurGi = gi; mapCurGc = gc;
      if (og >= 0) mapCellAny(og, oc);
      if (gi >= 0) mapCellAny(gi, gc);
      if (mapZoom) mapZLabels(); else mapDrawLabels();
    }
    uint32_t sq = mapRecSeq();
    if (sq != mapSeenSeq) {                      // มีการบันทึกใหม่ -> วาดช่องนั้นใหม่
      mapSeenSeq = sq;
      int lr = mapLastRow(), lc = mapLastCol();
      if (lr >= 0) {
        mapCellAny(mapZoom ? lr : (MAP_RPM_MIN + lr * MAP_RPM_STEP) / MP_SPAN - MAP_RPM_MIN / MP_SPAN, lc);
        if (mapCurGi >= 0) mapCellAny(mapCurGi, mapCurGc);   // ให้กรอบเคอร์เซอร์อยู่บนสุดเสมอ
      } else mapDirtyAll = true;                          // หลัง CLEAR / LOAD
    }
  }

  // ---- ส่วนหัว ----
  bool live = (ST == ECU_ONLINE || ST == ECU_DEMO);
  const char* hs = ST == ECU_DEMO ? "DEMO" : (ST == ECU_ONLINE ? "ONLINE" : (ST == ECU_CONNECTING ? "CONNECT" : "OFF"));
  uint16_t hc = ST == ECU_DEMO ? C_CYAN : (ST == ECU_ONLINE ? N_GRN : (ST == ECU_CONNECTING ? C_YEL : C_DIM));
  static uint16_t lastDot = 0;
  if (hc != lastDot) { tft.fillCircle(216, 10, 3, hc); lastDot = hc; }
  fMpHdr.draw(hs, hc);
  char b[80];
  if (live) { snprintf(b, sizeof b, "%.1fV", sBatt); fMpBat.draw(b, colBatt(sBatt)); } else fMpBat.draw("--.-V", C_DIM);
  if (g_mapRec) { snprintf(b, sizeof b, "%s REC", ((now / 500) & 1) ? "*" : " "); fMpRec.draw(b, C_RED); } else fMpRec.draw("", N_BG);

  // ---- สถานะ ----
  const char* st; uint16_t sc;
  if (!live) { st = "NO ECU"; sc = C_ORG; }
  else if (g_mapRec) { st = mapRecOk ? "REC" : "WAIT"; sc = mapRecOk ? C_RED : C_YEL; }
  else { st = "READY"; sc = N_GRN; }
  fMpState.draw(st, sc);
  snprintf(b, sizeof b, "RPM %u TPS %.1f", D.rpm, D.tpsPct);
  fMpLive.draw(b, colRpm((float)D.rpm));            // ส้มตั้งแต่ RPM_WARN แดงตั้งแต่ RPM_REDLINE ไปจนถึง 12000
  snprintf(b, sizeof b, "CEL %lu/%lu", (unsigned long)mapCells(), (unsigned long)((uint32_t)MAP_ROWS * MAP_COLS));
  fMpCell.draw(b, C_TXT);
  if (mapMsg[0] && now < mapMsgUntil) { fMpMsg.draw(mapMsg, mapMsgCol); fMpPts.draw("", N_BG); }
  else if (mapSelGi >= 0) { fMpMsg.draw(mapInfo, N_YEL); fMpPts.draw("", N_BG); }
  else {
    static const char* LEG[3] = {"INJ ms x10  ROW RPM/1000  COL TPS%", "AFR x10  ROW RPM/1000  COL TPS%", "IGT deg x10  ROW RPM/1000  COL TPS%"};
    static const char* LEGZ[3] = {"INJ ms  ROW RPM x1000  COL TPS%", "AFR  ROW RPM x1000  COL TPS%", "IGT deg  ROW RPM x1000  COL TPS%"};
    fMpMsg.draw((mapZoom ? LEGZ : LEG)[mapTab], dimc(N_LBLUE, 0));
    snprintf(b, sizeof b, "PTS %lu", (unsigned long)mapPoints());
    fMpPts.draw(b, C_TXT);
  }
}

// ---- ทัช ----
static bool mapSwipe(int dx, int dy, int x0, int y0) { return false; }   // ไม่มีการเลื่อนแล้ว: ปัดซ้ายขวา = เปลี่ยนหน้า

static void mapSelectCell(int gi, int gc) {
  static const char* NM[3] = {"INJ", "AFR", "IGT"};
  int r0, r1, lo, hi;
  if (mapZoom) { r0 = r1 = gi; lo = hi = MAP_RPM_MIN + gi * MAP_RPM_STEP; }
  else { mapRowRange(gi, r0, r1); lo = mapRowRpm(gi); hi = lo + MP_SPAN - MAP_RPM_STEP; if (hi > MAP_RPM_MAX) hi = MAP_RPM_MAX; if (lo < MAP_RPM_MIN) lo = MAP_RPM_MIN; }
  MapAgg a; mapAggregate(r0, r1, gc, gc, a);
  char rs[16]; if (lo == hi) snprintf(rs, sizeof rs, "%d", lo); else snprintf(rs, sizeof rs, "%d-%d", lo, hi);
  if (a.cnt) {
    char v[10]; mapFmtReal(v, sizeof v, a.v[MP_VIDX[mapTab]]);
    snprintf(mapInfo, sizeof mapInfo, "RPM %s  TPS %.1f  %s %s  N=%u", rs, MAP_TPS_AXIS[gc], NM[mapTab], v, (unsigned)a.cnt);
  } else snprintf(mapInfo, sizeof mapInfo, "RPM %s  TPS %.1f  NO DATA", rs, MAP_TPS_AXIS[gc]);
  int og = mapSelGi, oc = mapSelGc;
  mapSelGi = gi; mapSelGc = gc; mapSelUntil = millis() + 8000;
  if (og >= 0) mapCellAny(og, oc);
  mapCellAny(gi, gc);
}
static bool mapTap(int x, int y) {
  // แท็บ
  if (y >= MP_TABS_Y && y < MP_TABS_Y + 17) {
    for (int i = 0; i < 3; i++) if (hit(x, y, MP_BX[i], MP_TABS_Y, MP_BW, 17)) {
      if (mapTab != i) { mapTab = i; mapSelGi = mapSelGc = -1; mapTabs(); mapDirtyAll = true; }
      return true;
    }
    return true;
  }
  // ป้าย GRID (มุมซ้ายบน) -> ส่ง CSV ออก Serial
  if (y < 20 && x < 64) { mapSetMsg("CSV -> SERIAL 115200", C_CYAN); mapDumpCsv(Serial); mapSetMsg("CSV SENT", N_GRN); return true; }
  // แตะที่ช่องตาราง = ดูค่าของช่องนั้น
  if (mapZoom) {
    if (x >= MZ_X0 && x < MZ_X0 + MZ_CW * MZ_C && y >= MZ_Y0 && y < MZ_Y0 + MZ_RH * MZ_R) {
      mapSelectCell(mzR0 + (MZ_R - 1 - (y - MZ_Y0) / MZ_RH), mzC0 + (x - MZ_X0) / MZ_CW);
      return true;
    }
  } else if (x >= MP_X0 && x < MP_X0 + MP_CW * MAP_COLS && y >= MP_Y0 && y < MP_Y0 + MP_RH * MP_NROWS) {
    mapSelectCell(MP_NROWS - 1 - (y - MP_Y0) / MP_RH, (x - MP_X0) / MP_CW);
    return true;
  }
  if (hit(x, y, MP_KX[0], MP_BTN_Y, MP_KW[0], MP_BTN_H)) { gotoPage(mapPrevPage == P_GRID ? P_HOME : mapPrevPage); return true; }   // BACK
  if (hit(x, y, MP_KX[1], MP_BTN_Y, MP_KW[1], MP_BTN_H)) {        // SAVE
    mapSetMsg("SAVING...", C_YEL); bool ok = mapSave();
    char b[32]; snprintf(b, sizeof b, ok ? "SAVED %lu PTS" : "SAVE FAILED", (unsigned long)mapPoints());
    mapSetMsg(b, ok ? N_GRN : C_RED); return true;
  }
  if (hit(x, y, MP_KX[2], MP_BTN_Y, MP_KW[2], MP_BTN_H)) {        // CLEAR (กด 2 ครั้ง)
    if (mapArmClr) { mapArmClr = 0; mapClear(true); mapDirtyAll = true; mapButtons(); mapSetMsg("MAP CLEARED", C_ORG); }
    else { mapArmClr = 1; mapArmUntil = millis() + 3000; mapButtons(); }
    return true;
  }
  if (hit(x, y, MP_KX[3], MP_BTN_Y, MP_KW[3], MP_BTN_H)) {        // ZOOM <-> ทั้งตาราง
    mapZoom = !mapZoom; mapSelGi = mapSelGc = -1; mapCurGi = mapCurGc = -1; mapDirtyAll = true; mapButtons(); return true;
  }
  if (hit(x, y, MP_KX[4], MP_BTN_Y, MP_KW[4], MP_BTN_H)) { recToggle(); mapButtons(); return true; }   // REC
  return false;
}


// ============================================================
//  PAGE 6 : MENU
// ============================================================
static void menuEnter() {
  tft.fillScreen(N_BG);
  txt(160, 12, "MENU", 2, C_TXT, N_BG, MC_DATUM);
  langButton(256, 3, 60, 20);
  static const char* L[10] = {"HOME", "MAP GRID", "DISTANCE", "FLASH", "DTC", "SYS", "PHONE LINK", "PLOT", "TRIP", "< BACK"};
  static const char* LT[10] = {"หน้าหลัก", "กริดแมพ", "วัดระยะ", "แฟลช", "รหัสเสีย (DTC)", "ระบบ", "เชื่อมมือถือ", "กราฟ", "ระยะทาง TRIP", "< กลับ"};
  for (int i = 0; i < 10; i++) {
    bool wide = i >= 8;                                   // TRIP และ BACK เต็มแถว
    int row = wide ? i - 4 : i / 2;
    int x = wide ? 5 : 5 + (i % 2) * 158, y = 26 + row * 35, w = wide ? 310 : 152;
    chamfer2(x, y, w, 31, 8, i == 9 ? K_RED : K_BLUE);
    txt(x + w / 2, y + 16, g_lang ? LT[i] : L[i], 2, C_TXT, N_PANEL, MC_DATUM);
  }
}
static void menuUpdate(uint32_t) {}
static void menuLeave() {}
static bool menuTap(int x, int y) {
  if (langTap(x, y, 256, 3, 60, 20)) return true;
  if (y < 26) return false;
  int row = (y - 26) / 35;
  if (row > 5 || (y - 26) % 35 > 31) return false;
  int i = row >= 4 ? row + 4 : row * 2 + (x < 160 ? 0 : 1);
  static const int T[10] = {P_HOME, P_GRID, P_RUN, P_DATA, P_DTC, P_SYS, P_PHONE, P_PLOT, P_TRIP, -1};
  if (T[i] < 0) gotoPage(mapPrevPage == P_MENU ? P_HOME : mapPrevPage); else gotoPage(T[i]);
  return true;
}


// ============================================================
//  PAGE 3 : PLOT  (กราฟ real-time 5 ช่อง, แตะเพื่อเปิด/ปิดเส้น)
// ============================================================
constexpr int PLOT_X = 10, PLOT_Y = 64, PLOT_W = 300, PLOT_H = 130;
static TFT_eSprite* plotSpr = nullptr;
static Field fPlot[HCH];
static uint32_t plotT = 0;

static void plotButtons() {
  for (int i = 0; i < HCH; i++) {
    int x = 4 + i * 63;
    uint16_t c = chOn[i] ? CH_COL[i] : dimc(CH_COL[i], 3);
    tft.fillRoundRect(x, 24, 60, 34, 4, C_PANEL);
    tft.drawRoundRect(x, 24, 60, 34, 4, chOn[i] ? CH_COL[i] : C_EDGE);
    txt(x + 5, 29, CH_NAME[i], 1, c, C_PANEL, TL_DATUM);
    fPlot[i].set(x + 55, 47, 50, 2, MR_DATUM, C_PANEL);
    fPlot[i].reset();
  }
}
static void plotEnter() {
  tft.fillRect(0, CT, SCREEN_W, CH, C_BG);
  plotButtons();
  if (!plotSpr) {
    plotSpr = new TFT_eSprite(&tft);
    plotSpr->setColorDepth(16);
    if (!plotSpr->createSprite(PLOT_W, PLOT_H)) {
      plotSpr->setColorDepth(8);
      if (!plotSpr->createSprite(PLOT_W, PLOT_H)) { delete plotSpr; plotSpr = nullptr; }
    }
  }
  if (!plotSpr) txt(160, 120, "NO MEMORY FOR GRAPH", 2, C_RED, C_BG, MC_DATUM);
  txt(PLOT_X, PLOT_Y + PLOT_H + 6, "-15 s", 1, C_DIM, C_BG, TL_DATUM);
  txt(PLOT_X + PLOT_W, PLOT_Y + PLOT_H + 6, "now", 1, C_DIM, C_BG, TR_DATUM);
  plotT = 0;
}
static void plotUpdate(uint32_t now) {
  char b[16];
  float vals[HCH] = {sRpm, sTps, sAfr, D.spark, D.injDuty};
  static uint32_t legT = 0;
  if (now - legT > 150) {
    legT = now;
    for (int i = 0; i < HCH; i++) {
      if (i == 0) snprintf(b, sizeof b, "%d", (int)(vals[i] + 0.5f));
      else if (i == 1) snprintf(b, sizeof b, "%d", (int)(vals[i] + 0.5f));
      else snprintf(b, sizeof b, "%.1f", vals[i]);
      fPlot[i].draw(b, chOn[i] ? CH_COL[i] : dimc(CH_COL[i], 2));
    }
  }
  if (!plotSpr) return;
  plotSpr->fillSprite(C_BG);
  for (int k = 1; k < 4; k++) plotSpr->drawFastHLine(0, PLOT_H * k / 4, PLOT_W, C_GRID);
  for (int x = 0; x < PLOT_W; x += 60) plotSpr->drawFastVLine(x, 0, PLOT_H, C_GRID);
  plotSpr->drawRect(0, 0, PLOT_W, PLOT_H, C_EDGE);
  for (int c = 0; c < HCH; c++) {
    if (!chOn[c]) continue;
    int py = 0, y = 0;
    for (int i = 0; i < HN; i++) {
      int idx = (histHead + i) % HN;
      y = PLOT_H - 3 - (int)hist[c][idx] * (PLOT_H - 6) / 255;
      if (i > 0) {
        plotSpr->drawLine(i - 1, py, i, y, CH_COL[c]);
        plotSpr->drawLine(i - 1, py + 1, i, y + 1, CH_COL[c]);
      }
      py = y;
    }
  }
  plotSpr->pushSprite(PLOT_X, PLOT_Y);
}
static bool plotTap(int x, int y) {
  if (y >= 24 && y < 58) {
    int i = (x - 4) / 63;
    if (i >= 0 && i < HCH) { chOn[i] = !chOn[i]; plotButtons(); return true; }
  }
  return false;
}
static void plotLeave() {
  if (plotSpr) { plotSpr->deleteSprite(); delete plotSpr; plotSpr = nullptr; }
}

// ============================================================
//  PAGE 4 : FLASH  (เต็มจอ 320x240 ตามภาพต้นแบบ "ใส่ข้อมูล ECU")
//  หัว: สถานะต่อ / REC / ชื่องาน / แบตเตอรี่ ; ช่อง 0 = ไฟล์สำรองจาก ECU ; ช่อง 1-4 = ไฟล์ของผู้ใช้
//  แผงความคืบหน้า : แถบ % + ความเร็วจริง + ไบต์ที่ดูด/อัดแล้วจริง ; ปุ่ม ดูด / อัด / ลบไฟล์ / ออก (ขณะทำงาน = ลบไฟล์ / ยกเลิก)
//  ความปลอดภัย : แบต < 11.9V หรือไม่ได้เปิดกุญแจ = ห้ามดูด/อัด ; ขณะทำงานเตือน "ห้ามปิดสวิตช์กุญแจ" ;
//                อัดไม่สำเร็จ = จำไว้แม้เกจรีบูต และกด "อัดซ้ำ" ได้ทันที
//  ปุ่ม READ/WRITE/DELETE ต้องแตะ 2 ครั้งภายใน 4 วินาที (ยกเว้น อัดซ้ำ ช่องที่ค้างอยู่)
// ============================================================
constexpr int FL_R1_Y = 27, FL_R2_Y = 47, FL_Y0 = 67, FL_RH = 21;     // แถว 1-2 = ช่อง 0 ; ช่อง n (1-4) อยู่ที่ y = FL_Y0 + (n-1)*FL_RH
constexpr int FL_PN_Y = 153, FL_PN_H = 37, FL_D1 = 162, FL_D2 = 238;  // แผงความคืบหน้า + เส้นแบ่ง ความเร็ว / ไบต์
constexpr int FL_MS_Y = 192, FL_MS_H = 18;                             // แถบข้อความ / คำเตือน
constexpr int FL_BY = 212, FL_BH = 26;                                 // แถวปุ่มล่าง
constexpr int FL_BX[5] = {3, 66, 129, 192, 255}, FL_BW = 62;            // ปุ่ม 5 ปุ่มตอนว่าง : ดูด / อัด / ลบไฟล์ / กู้คืน / ออก
constexpr int FL_WX0 = 4, FL_WX1 = 166, FL_WW = 150;                   // ปุ่ม 2 ปุ่มตอนทำงาน : ลบไฟล์ / ยกเลิก
#define FLT(en, th) (g_lang ? (th) : (en))                          // เลือกข้อความตามภาษา (g_lang = 1 ไทย)
static const char* FL_ECUS_T[7]  = {"ดับ", "?", "ปกติ", "แฟลช", "ล็อก", "กู้คืน", "กู้คืน"};
static const char* FL_ECUS[7]    = {"OFF", "?", "OK", "FLASH", "SECURE", "RECOVER", "RECOVER"};
static const char* FL_ERR[14] = {"", "NO ECU - CHECK K-LINE", "SECURITY ACCESS REFUSED", "READ FAILED", "ERASE FAILED", "WRITE FAILED - WRITE AGAIN",
                                 "FINISH FAILED", "CANCELLED", "BAD COMMAND", "READ ECU FIRST", "BAD FILE", "GAUGE FLASH ERROR", "BATT < 11.9V / KEY OFF - BLOCKED", "KEY OFF/ON THEN WRITE AGAIN"};
static const char* FL_ERR_T[14] = {"", "ไม่พบ ECU ตรวจสาย K-Line", "ECU ไม่รับรหัส SECURITY ACCESS", "อ่านรอมไม่สำเร็จ", "ลบ ECU ไม่สำเร็จ", "เขียนไม่สำเร็จ",
                                   "ปิดงานไม่ผ่าน", "ยกเลิกแล้ว", "คำสั่งไม่ถูกต้อง", "ต้องดูด ECU ก่อน", "ไฟล์ใช้ไม่ได้", "เขียนหน่วยความจำเกจผิดพลาด", "แบต<11.9V/ปิดกุญแจ ห้ามทำ", "ปิด-เปิดกุญแจ แล้วอัดใหม่"};
static uint32_t flT = 0, flConfAt = 0, flNoteAt = 0;
static int flSel = 1, flConf = 0;                                  // flConf: 0 ไม่มี, 1 รอยืนยันดูด, 2 รอยืนยันอัด, 3 รอยืนยันลบไฟล์
static uint8_t flRot = 0, flLastWp = 0;
static char flNote[160] = "";
static uint32_t flSgHdr, flSgR0, flSgBadge, flSgSlot[ROM_NSLOT], flSgPn, flSgSp, flSgBy, flSgMs, flSgBt;

static uint32_t hmix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t hstr(uint32_t h, const char* s) { while (*s) h = hmix(h, (uint8_t)*s++); return h; }
static int txtW(const char* s, uint8_t font) {
  const ThFont& tf = font <= 1 ? TH_S : (font >= 4 ? TH_L : TH_M);
  const ThFont& rf = font <= 1 ? RF_S : (font >= 4 ? RF_L : RF_M);
  return thWidth(tf, rf, s);
}
// ข้อความ 2 สี : ส่วนแรกสีขาว + "ECU" สีฟ้า (เหมือนตัวอักษรในภาพต้นแบบ)
static void flEcuText(int x, int y, const char* pre, uint16_t fg, uint16_t bg, uint8_t datum) {
  const int wp = txtW(pre, 2), we = txtW("ECU", 2), tot = wp + we;
  int x0 = datum == ML_DATUM ? x : (datum == MC_DATUM ? x - tot / 2 : x - tot);
  if (wp) txt(x0, y, pre, 2, fg, bg, ML_DATUM);
  txt(x0 + wp, y, "ECU", 2, K_CYAN, bg, ML_DATUM);
}

// ---------------- ไอคอน ----------------
static void icoFolder(int x, int y) {
  tft.fillRoundRect(x, y, 9, 6, 2, K_AMBER);
  tft.fillRoundRect(x, y + 3, 19, 12, 2, K_YEL);
  tft.fillRect(x + 2, y + 6, 15, 1, K_AMBER);
}
static void icoDoc(int x, int y, uint16_t bg) {
  tft.fillRect(x, y, 12, 15, C_TXT);
  tft.fillTriangle(x + 7, y, x + 12, y, x + 12, y + 5, bg);
  tft.fillTriangle(x + 7, y, x + 7, y + 5, x + 12, y + 5, C_DIM);
  for (int k = 0; k < 3; k++) tft.drawFastHLine(x + 2, y + 7 + k * 3, 8, K_BLUE);
}
static void icoInfo(int cx, int cy) {
  tft.fillCircle(cx, cy, 8, K_BLUE); tft.fillCircle(cx, cy, 6, K_HDR);
  tft.fillRect(cx - 1, cy - 1, 2, 5, K_CYAN); tft.fillRect(cx - 1, cy - 4, 2, 2, K_CYAN);
}
static void icoSpin(int cx, int cy, int r, int rot, uint16_t col) {          // ลูกศรวนสีเขียว 2 เส้น (หมุนตอนทำงาน)
  tft.fillRect(cx - r - 3, cy - r - 3, 2 * r + 7, 2 * r + 7, N_BG);
  for (int k = 0; k < 2; k++) {
    const int base = rot + k * 180;
    for (int a = 0; a <= 120; a += 10) {
      const float t = (base + a) * 0.0174533f;
      tft.fillCircle(cx + (int)lroundf(r * cosf(t)), cy + (int)lroundf(r * sinf(t)), 1, col);
    }
    const float te = (base + 130) * 0.0174533f, cs = cosf(te), sn = sinf(te);
    const int px = cx + (int)lroundf(r * cs), py = cy + (int)lroundf(r * sn);
    tft.fillTriangle(px - (int)lroundf(4 * cs), py - (int)lroundf(4 * sn), px + (int)lroundf(4 * cs), py + (int)lroundf(4 * sn),
                     px - (int)lroundf(5 * sn), py + (int)lroundf(5 * cs), col);
  }
}
static void icoGauge(int cx, int cy, int r, float frac) {                    // เกจครึ่งวงเหลือง->แดง + เข็ม (ตามความเร็วจริง)
  tft.fillRect(cx - r - 2, cy - r - 2, 2 * r + 5, r + 6, N_BG);
  for (int a = 180; a >= 0; a -= 6) {
    const float t = a * 0.0174533f; const uint16_t c = lerpc(K_YEL, K_RED, (180 - a) / 180.0f);
    tft.fillCircle(cx + (int)lroundf(r * cosf(t)), cy - (int)lroundf(r * sinf(t)), 1, c);
  }
  if (frac < 0) frac = 0; if (frac > 1) frac = 1;
  const float t = (180.0f - frac * 180.0f) * 0.0174533f;
  tft.drawLine(cx, cy, cx + (int)lroundf((r - 2) * cosf(t)), cy - (int)lroundf((r - 2) * sinf(t)), C_TXT);
  tft.fillCircle(cx, cy, 2, C_TXT);
}
static void icoDb(int x, int y) {                                            // กระบอกฐานข้อมูล สีฟ้า
  tft.fillRect(x, y + 3, 15, 11, K_SKY);
  tft.fillEllipse(x + 7, y + 13, 7, 3, K_SKY);
  tft.drawFastHLine(x, y + 7, 15, K_HDR); tft.drawFastHLine(x, y + 11, 15, K_HDR);
  tft.fillEllipse(x + 7, y + 3, 7, 3, K_CYAN);
}
static void icoTrash(int cx, int cy, uint16_t c) {
  tft.fillRect(cx - 6, cy - 6, 12, 2, c); tft.fillRect(cx - 2, cy - 8, 5, 2, c);
  tft.drawRect(cx - 5, cy - 3, 10, 11, c); tft.drawFastVLine(cx - 2, cy - 1, 7, c); tft.drawFastVLine(cx + 1, cy - 1, 7, c);
}
static void icoCancel(int cx, int cy, uint16_t c) {
  tft.drawCircle(cx, cy, 8, c); tft.drawCircle(cx, cy, 7, c);
  tft.drawLine(cx - 4, cy - 4, cx + 4, cy + 4, c); tft.drawLine(cx - 4, cy + 4, cx + 4, cy - 4, c);
  tft.drawLine(cx - 3, cy - 4, cx + 5, cy + 4, c); tft.drawLine(cx - 3, cy + 4, cx + 5, cy - 4, c);
}
static void flBtn(int x, int y, int w, int h, const char* label, bool en, uint16_t acc, uint16_t fill, int ico) {   // ico: 0 ไม่มี 1 ถังขยะ 2 ยกเลิก
  const uint16_t fg = en ? C_TXT : C_DIM, edge = en ? acc : C_EDGE, bg = en ? fill : N_BG;
  chamfer2(x, y, w, h, 7, edge, bg);
  if (en) tft.drawRect(x + 2, y + 2, w - 4, h - 4, dimc(acc, 2));
  const int iw = ico ? 20 : 0, fs = txtW(label, 2) + iw > w - 6 ? 1 : 2, tw = txtW(label, fs), x0 = x + (w - tw - iw) / 2;   // ข้อความยาวเกินปุ่ม -> ลดเป็นตัวเล็ก
  if (ico == 1) icoTrash(x0 + 8, y + h / 2, fg);
  if (ico == 2) icoCancel(x0 + 8, y + h / 2, fg);
  txt(x0 + iw, y + h / 2, label, fs, fg, bg, ML_DATUM);
}

// ---------------- สถานะ / ข้อความ ----------------
static bool flBattLow() { return ST == ECU_ONLINE && D.batt < ROM_MIN_BATT_V; }
static bool flKeyOff()  { return ST != ECU_ONLINE; }
static const char* flPhaseText(const RomStatus& rs, uint16_t* col) {
  const int ph = rs.phase < 9 ? rs.phase : 0; *col = C_DIM;
  switch (ph) {
    case ROM_WAIT_ECU:   *col = K_YEL;   return FLT("WAITING ECU...", "รอ ECU ตอบ...");
    case ROM_READ:       *col = K_GREEN; return FLT("READING...", "กำลังดูดไฟล์...");
    case ROM_WAIT_ERASE: *col = K_YEL;   return FLT("WAIT ERASE...", "รอก่อนลบ ECU...");
    case ROM_ERASE:      *col = K_RED;   return FLT("ERASING ECU...", "กำลังลบ ECU...");
    case ROM_WRITE:      *col = K_GREEN; return FLT("WRITING...", "กำลังอัดไฟล์...");
    case ROM_POST:       *col = K_YEL;   return FLT("FINISHING...", "กำลังปิดงาน...");
    case ROM_DONE:       *col = K_GREEN; return FLT("DONE", "เสร็จแล้ว");
    case ROM_FAIL:       *col = K_RED;   return FLT("FAILED", "ไม่สำเร็จ");
    default:             return FLT("READY", "พร้อมใช้งาน");
  }
}
static void flNoteSet(const char* s) { strncpy(flNote, s, sizeof flNote - 1); flNote[sizeof flNote - 1] = 0; flNoteAt = millis(); flSgMs = 0; }

// ---------------- วาดแต่ละส่วน ----------------
static void flHeader(uint32_t now, const RomStatus& rs, bool busy) {
  uint16_t sc = C_DIM; const char* ss;
  switch (ST) {
    case ECU_ONLINE:     ss = FLT("ONLINE", "ต่อแล้ว");   sc = K_GREEN; break;
    case ECU_CONNECTING: ss = FLT("CONNECT", "กำลังต่อ"); sc = ((now / 400) & 1) ? K_YEL : dimc(K_YEL, 2); break;
    case ECU_DEMO:       ss = FLT("DEMO", "ทดลอง");       sc = K_PURP; break;
    default:             ss = FLT("OFF", "ไม่ต่อ");
  }
  const bool rec = g_mapRec, rb = rec && ((now / 500) & 1);
  const char* pre = rs.mode == 1 ? FLT("READ ", "ดูดข้อมูล ") : (rs.mode == 2 ? FLT("WRITE ", "ใส่ข้อมูล ") : FLT("FLASH ", "แฟลช "));
  char bt[12]; uint16_t bc;
  if (ST == ECU_ONLINE) { snprintf(bt, sizeof bt, "%.1f V", D.batt); bc = D.batt < ROM_MIN_BATT_V ? K_RED : K_CYAN; }
  else { strcpy(bt, "--.- V"); bc = C_DIM; }
  uint32_t sg = hmix(hstr(hstr(hstr(2166136261u, ss), bt), pre), (uint32_t)sc ^ ((uint32_t)rb << 20) ^ ((uint32_t)rec << 21) ^ ((uint32_t)bc << 1));
  if (sg == flSgHdr) return; flSgHdr = sg;
  tft.fillRect(0, 0, SCREEN_W, 24, N_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 23, dimc(lerpc(K_CYAN, K_PURP, x / (float)SCREEN_W), 1));
  tft.fillCircle(11, 11, 5, sc);                                       // จุดสถานะการต่อ
  txt(21, 11, ss, 2, sc, N_BG, ML_DATUM);
  tft.drawLine(74, 3, 69, 20, K_BLUE); tft.drawLine(75, 3, 70, 20, dimc(K_BLUE, 1));
  tft.fillCircle(84, 11, 4, rec ? (rb ? K_RED : dimc(K_RED, 2)) : C_EDGE);   // REC
  thDraw(92, 11, "REC", 2, rec ? K_RED : C_DIM, N_BG, ML_DATUM, 0);        // ไม่แปลคำว่า REC
  tft.drawLine(124, 3, 119, 20, K_BLUE); tft.drawLine(125, 3, 120, 20, dimc(K_BLUE, 1));
  flEcuText(130, 11, pre, C_TXT, N_BG, ML_DATUM);                      // ชื่องาน (ECU สีฟ้า)
  chamfer2(236, 1, 82, 21, 6, K_BLUE);                                 // แบตเตอรี่
  txt(277, 11, bt, 2, bc, N_BG, MC_DATUM);
}
static void flRow0(const RomSlot& si, bool sel, uint32_t now) {
  // แถว 1 : โฟลเดอร์ + สถานะไฟล์สำรอง ; แถว 2 : "0 ไฟล์สำรองจาก ECU" (แตะเพื่อเลือกช่อง 0)
  tft.fillRect(0, FL_R1_Y, 230, 18, N_BG);
  icoFolder(8, FL_R1_Y + 1);
  char b[48];
  if (si.ok) snprintf(b, sizeof b, "CRC %08lX  %s", (unsigned long)si.crc, si.good ? FLT("OK", "ผ่าน") : FLT("BAD", "เสีย"));
  else snprintf(b, sizeof b, "%s", FLT("EMPTY", "ว่าง"));
  txt(34, FL_R1_Y + 9, b, 2, si.ok ? (si.good ? K_GREEN : K_RED) : C_TXT, N_BG, ML_DATUM);
  const uint16_t bg = sel ? dimc(K_BLUE, 2) : N_BG;
  tft.fillRect(0, FL_R2_Y, SCREEN_W, 19, bg);
  if (sel) { tft.drawRect(1, FL_R2_Y, SCREEN_W - 2, 19, K_CYAN); tft.drawRect(2, FL_R2_Y + 1, SCREEN_W - 4, 17, K_BLUE); }
  icoInfo(15, FL_R2_Y + 9);
  txt(32, FL_R2_Y + 9, FLT("0 BACKUP FROM ", "0 ไฟล์สำรองจาก "), 2, C_TXT, bg, ML_DATUM);
  txt(32 + txtW(FLT("0 BACKUP FROM ", "0 ไฟล์สำรองจาก "), 2), FL_R2_Y + 9, "ECU", 2, K_CYAN, bg, ML_DATUM);
  (void)now;
}
static void flBadge(const RomStatus& rs) {
  const int e = rs.ecu < 7 ? rs.ecu : 0;
  const uint16_t c = e == 2 ? K_GREEN : (e == 0 ? C_TXT : K_YEL);
  chamfer2(232, 26, 86, 20, 6, K_BLUE);
  const char* st = (g_lang ? FL_ECUS_T : FL_ECUS)[e];
  const int wE = txtW("ECU ", 2), w = wE + txtW(st, 2), x0 = 275 - w / 2;
  txt(x0, 36, "ECU", 2, K_CYAN, N_BG, ML_DATUM);
  txt(x0 + wE, 36, st, 2, c, N_BG, ML_DATUM);
}
static void flSlotRow(int n, bool sel) {
  RomSlot si = {}; romSlotInfo((uint8_t)n, &si);
  const int y = FL_Y0 + (n - 1) * FL_RH; const uint16_t bg = sel ? dimc(K_BLUE, 2) : N_BG;
  tft.fillRect(0, y, SCREEN_W, FL_RH - 1, bg);
  icoDoc(8, y + 3, bg);
  char b[40]; snprintf(b, sizeof b, "%d", n);
  txt(30, y + 10, b, 2, C_TXT, bg, ML_DATUM);
  if (si.ok) txt(50, y + 10, si.label[0] ? si.label : "FILE", 2, C_TXT, bg, ML_DATUM);
  else txt(50, y + 10, FLT("EMPTY", "ว่าง"), 2, C_DIM, bg, ML_DATUM);
  if (si.ok) {
    snprintf(b, sizeof b, "%08lX %s", (unsigned long)si.crc, si.good ? FLT("OK", "ผ่าน") : FLT("BAD", "เสีย"));
    txt(314, y + 10, b, 2, si.good ? K_GREEN : K_RED, bg, MR_DATUM);
  }
  if (sel) { tft.drawRect(1, y, SCREEN_W - 2, FL_RH - 1, K_CYAN); tft.drawRect(2, y + 1, SCREEN_W - 4, FL_RH - 3, K_BLUE); }   // กรอบ/เส้นแบ่งวาดหลังข้อความ (กันข้อความลบทับ)
  else tft.drawFastHLine(4, y + FL_RH - 1, SCREEN_W - 8, dimc(K_BLUE, 2));
  if (n > 1 && flSel != n - 1) tft.drawFastHLine(4, y - 1, SCREEN_W - 8, dimc(K_BLUE, 2));   // เส้นแบ่งบนแถวนี้ (ข้อความอาจลบทับ)
}
static void flBar(int pct, uint16_t col, const char* tm) {
  constexpr int bx = 8, by = 175, bw = FL_D1 - 12, bh = 13;
  tft.fillRect(bx, by, bw, bh, N_BG);
  const int fw = pct * (bw - 2) / 100;
  if (fw > 0) {
    tft.fillRect(bx + 1, by + 1, fw, bh - 2, col);
    for (int x = 0; x < fw; x += 7) {                                  // ลายเฉียงของแถบ (ตามภาพ)
      const int x2 = x + bh - 2 > fw ? fw : x + bh - 2;
      tft.drawLine(bx + 1 + x, by + bh - 2, bx + 1 + x2, by + 1 + (x + bh - 2 - x2), dimc(col, 2));
    }
  }
  tft.drawRoundRect(bx, by, bw, bh, 4, K_GREY);
  char b[24]; if (tm[0]) snprintf(b, sizeof b, "%d%% - %s", pct, tm); else snprintf(b, sizeof b, "%d%%", pct);   // 52% - 01:23 (เวลาที่ใช้แฟลช)
  txt(bx + bw / 2, by + bh / 2, b, 1, C_TXT, N_BG, MC_DATUM, tm[0] ? 66 : 30);
}
static void flPanelStatic() {
  chamfer2(3, FL_PN_Y, 314, FL_PN_H, 7, dimc(K_BLUE, 1));
  tft.drawFastVLine(FL_D1, FL_PN_Y + 5, FL_PN_H - 10, K_BLUE); tft.drawFastVLine(FL_D2, FL_PN_Y + 5, FL_PN_H - 10, K_BLUE);
  icoDb(FL_D2 + 5, FL_PN_Y + 5);
}
static void flSpeedFmt(uint32_t bps, char* v, size_t n, const char** unit) {
  if (bps == 0) { snprintf(v, n, "--"); *unit = "B/s"; }
  else if (bps >= 1048576u) { snprintf(v, n, "%.1f", bps / 1048576.0f); *unit = "MB/s"; }
  else if (bps >= 1024u) { snprintf(v, n, "%.1f", bps / 1024.0f); *unit = "KB/s"; }
  else { snprintf(v, n, "%u", (unsigned)bps); *unit = "B/s"; }
}

static void flEnter() {
  tft.fillScreen(N_BG);
  flSgHdr = flSgR0 = flSgBadge = flSgPn = flSgSp = flSgBy = flSgMs = flSgBt = 0;
  for (int i = 0; i < ROM_NSLOT; i++) flSgSlot[i] = 0xFFFFFFFFu;
  flConf = 0; flT = 0; flNote[0] = 0; flLastWp = 0;
  flPanelStatic();
  const RomStatus rs = romStatus();
  if (rs.wpend && rs.wslot < ROM_NSLOT) flSel = rs.wslot;               // อัดค้างอยู่ : เลือกช่องที่ค้างให้เลย
}
static void flUpdate(uint32_t now) {
  if (now - flT < 120) return;
  flT = now;
  if (flConf && now - flConfAt > 4000) flConf = 0;                     // ไม่ยืนยันภายใน 4 วินาที = ยกเลิก
  const RomStatus rs = romStatus(); const bool busy = romBusy(); const int ph = rs.phase < 9 ? rs.phase : 0;
  if (rs.wpend && !flLastWp && rs.wslot < ROM_NSLOT) flSel = rs.wslot;
  flLastWp = rs.wpend;
  flHeader(now, rs, busy);
  // ---- ช่องไฟล์ ----
  RomSlot s0 = {}; romSlotInfo(0, &s0);
  uint32_t g0 = hmix(hmix(hmix(s0.crc, s0.ok), s0.good), flSel == 0);
  if (g0 != flSgR0) { flSgR0 = g0; flRow0(s0, flSel == 0, now); }
  uint32_t gb = hmix(rs.ecu, 77u) ^ ((uint32_t)g_lang << 9);
  if (gb != flSgBadge) { flSgBadge = gb; flBadge(rs); }
  for (int i = 1; i < ROM_NSLOT; i++) {
    RomSlot si = {}; romSlotInfo((uint8_t)i, &si);
    uint32_t sg = hmix(hmix(hmix(hmix(si.crc, si.ok), si.good), i == flSel), ((uint32_t)si.label[0] << 8) ^ si.label[1] ^ ((uint32_t)g_lang << 20));
    if (sg != flSgSlot[i]) { flSgSlot[i] = sg; flSlotRow(i, i == flSel); }
  }
  // ---- แผงความคืบหน้า ----
  const bool rw = ph == ROM_READ || ph == ROM_WRITE, shown = rw || ph == ROM_DONE || (ph == ROM_FAIL && rs.bytes);
  uint16_t pc; const char* pt = flPhaseText(rs, &pc);
  const int pct = (busy || ph == ROM_DONE || ph == ROM_FAIL) ? rs.pct : 0;
  uint16_t barc = (ph == ROM_ERASE) ? K_RED : (ph == ROM_WAIT_ERASE || ph == ROM_WAIT_ECU || ph == ROM_POST ? K_YEL : (ph == ROM_FAIL ? K_RED : K_GREEN));
  if (busy) {                                                          // ลูกศรหมุน
    flRot = (uint8_t)((flRot + 24) % 180);
    icoSpin(20, FL_PN_Y + 12, 8, flRot, pc == K_RED ? K_RED : K_GREEN);
  } else if (flSgPn == 0 || flSgBt != 0xA5) { icoSpin(20, FL_PN_Y + 12, 8, 20, ph == ROM_FAIL ? K_RED : (ph == ROM_DONE ? K_GREEN : C_DIM)); flSgBt = 0xA5; }
  char tm[8] = ""; if (rs.mode && (busy || ph == ROM_DONE || ph == ROM_FAIL) && rs.elapsed) snprintf(tm, sizeof tm, "%02u:%02u", (unsigned)(rs.elapsed / 60 % 100), (unsigned)(rs.elapsed % 60));
  uint32_t gp = hmix(hmix(hstr(hstr(hmix(2166136261u, pct), pt), tm), (uint32_t)pc), (uint32_t)barc);
  if (gp != flSgPn) {
    flSgPn = gp;
    tft.fillRect(34, FL_PN_Y + 4, FL_D1 - 38, 17, N_BG);
    txt(36, FL_PN_Y + 14, pt, 2, pc, N_BG, ML_DATUM);
    flBar(pct, barc, tm);
    flSgBt = 0;
  }
  char v[14]; const char* unit; flSpeedFmt(shown ? rs.bps : 0, v, sizeof v, &unit);
  char kb[14]; snprintf(kb, sizeof kb, "%.1f", shown ? rs.bytes / 1024.0f : 0.0f);
  const uint32_t tot = (rs.mode == 2 && rs.total) ? rs.total : ROM_SIZE;            // อัดแบบข้ามบล็อกว่าง : ยอดรวม = เฉพาะที่ส่งจริง
  char tk[16]; snprintf(tk, sizeof tk, "/ %.1f KB", tot / 1024.0f);
  const float frac = shown ? (float)rs.bps / 4096.0f : 0;               // เข็มเกจ : 0-4 KB/s
  uint32_t gs = hstr(hstr(hstr(hmix(2166136261u, (uint32_t)(frac * 20)), v), kb), tk) ^ ((uint32_t)rs.mode << 25) ^ ((uint32_t)g_lang << 27);
  if (gs != flSgSp) {
    flSgSp = gs;
    tft.fillRect(FL_D1 + 2, FL_PN_Y + 2, FL_D2 - FL_D1 - 3, FL_PN_H - 4, N_BG);
    icoGauge(FL_D1 + 12, FL_PN_Y + 28, 8, frac);
    txt(FL_D1 + 23, FL_PN_Y + 9, FLT("SPEED", "ความเร็ว"), 1, C_TXT, N_BG, ML_DATUM);
    txt(FL_D1 + 23, FL_PN_Y + 22, v, 2, shown ? K_YEL : C_DIM, N_BG, ML_DATUM);
    txt(FL_D1 + 23 + txtW(v, 2) + 2, FL_PN_Y + 26, unit, 1, K_YEL, N_BG, ML_DATUM);
    tft.fillRect(FL_D2 + 2, FL_PN_Y + 2, 316 - FL_D2 - 3, FL_PN_H - 4, N_BG);
    icoDb(FL_D2 + 5, FL_PN_Y + 5);
    txt(FL_D2 + 23, FL_PN_Y + 9, rs.mode == 2 ? FLT("WRITTEN", "อัดแล้ว") : FLT("READ", "อ่านแล้ว"), 1, C_TXT, N_BG, ML_DATUM);
    txt(FL_D2 + 23, FL_PN_Y + 20, kb, 2, shown ? K_YEL : C_DIM, N_BG, ML_DATUM);
    txt(FL_D2 + 23 + txtW(kb, 2) + 2, FL_PN_Y + 24, "KB", 1, K_YEL, N_BG, ML_DATUM);
    txt(FL_D2 + 23, FL_PN_Y + 31, tk, 1, C_TXT, N_BG, ML_DATUM);
  }
  // ---- แถบข้อความ / คำเตือน ----
  const char* m = ""; uint16_t mc = C_DIM; bool warn = false, blink = false; char mb[160];
  const bool low = flBattLow(), off = flKeyOff();
  if (busy && (ph >= ROM_ERASE && ph <= ROM_POST)) {
    if (low) snprintf(mb, sizeof mb, FLT("LOW BATT %.1fV! KEEP KEY ON - DON'T STOP", "แบตต่ำ %.1fV! ห้ามปิดกุญแจ รอจนเสร็จ"), D.batt);
    else snprintf(mb, sizeof mb, "%s", FLT("DON'T TURN KEY OFF / UNPLUG!", "ห้ามปิดสวิตช์กุญแจ! ห้ามดับไฟ/ถอดสาย"));
    m = mb; warn = blink = true;
  }
  else if (busy && ph == ROM_READ)       { m = FLT("KEEP KEY ON - READING", "ห้ามปิดสวิตช์กุญแจ กำลังดูด"); mc = K_YEL; warn = true; blink = true; }
  else if (busy && ph == ROM_WAIT_ERASE) { snprintf(mb, sizeof mb, FLT("ERASE IN %us - CANCEL NOW?", "ลบ ECU ใน %u วิ ยกเลิกตอนนี้ได้"), (unsigned)rs.wait); m = mb; mc = K_YEL; }
  else if (busy && rs.rec)               { m = FLT("RECOVERY: KEY OFF-ON UNTIL ECU ANSWERS", "กู้คืน: ปิด-เปิดกุญแจ จนกว่า ECU จะตอบ"); mc = K_YEL; warn = true; blink = true; }
  else if (busy)                         { m = FLT("KEY ON (DON'T START) - WAIT ECU", "เปิดกุญแจ (ห้ามสตาร์ต) รอ ECU ตอบ"); mc = K_YEL; }
  else if (flNote[0] && now - flNoteAt < 3000) { m = flNote; mc = K_YEL; }
  else if (flConf == 1) { m = FLT("TAP READ AGAIN TO START", "แตะ ดูด อีกครั้งเพื่อเริ่ม"); mc = K_YEL; }
  else if (flConf == 3) { snprintf(mb, sizeof mb, FLT("TAP DELETE AGAIN: ERASE SLOT %d", "แตะ ลบไฟล์ อีกครั้งเพื่อลบช่อง %d"), flSel); m = mb; mc = K_YEL; }
  else if (flConf == 4) { m = FLT("TAP RECOVER AGAIN - USE FULL BATTERY", "แตะ กู้คืน อีกครั้ง ใช้แบตเต็ม/ไฟนิ่ง"); mc = K_YEL; }
  else if (flConf == 2) { m = FLT("TAP WRITE AGAIN - DON'T TURN KEY OFF", "แตะ อัด อีกครั้ง แล้วห้ามปิดกุญแจ"); mc = K_YEL; }
  else if (ph == ROM_DONE) { m = rs.mode == 2 ? FLT("DONE! KEY OFF, WAIT 10s, KEY ON", "สำเร็จ! ปิดกุญแจ รอ 10 วิ แล้วเปิดใหม่") : FLT("READ DONE - SAVED TO SLOT 0", "ดูดสำเร็จ เก็บไว้ช่อง 0 แล้ว"); mc = K_GREEN; }
  else if (ph == ROM_FAIL) {
    const char* e = (g_lang ? FL_ERR_T : FL_ERR)[rs.err < 14 ? rs.err : 0];
    if (rs.wpend && ((now / 1800) & 1)) { m = FLT("WRITE FAILED! KEEP KEY ON - TAP WRITE AGAIN", "อัดไม่สำเร็จ! ห้ามปิดกุญแจ แตะ อัดซ้ำ"); }
    else m = e;
    mc = K_RED; warn = true; blink = true;
  }
  else if (rs.wpend) { snprintf(mb, sizeof mb, FLT("LAST WRITE FAILED! TAP WRITE %d AGAIN", "อัดครั้งก่อนไม่สำเร็จ! แตะ อัดซ้ำ ช่อง %d"), rs.wslot); m = mb; mc = K_RED; warn = true; blink = true; }
  else if (low)  { snprintf(mb, sizeof mb, FLT("BATT %.1fV < 11.9V - NO READ/WRITE!", "แบต %.1fV ต่ำ ห้ามดูด/อัดเด็ดขาด!"), D.batt); m = mb; mc = K_RED; warn = true; blink = true; }
  else if (off)  { m = FLT("TURN KEY ON & WAIT FOR ECU", "เปิดกุญแจ แล้วรอเชื่อมต่อ ECU"); mc = K_YEL; }
  else if (!rs.bak) { m = FLT("NO BACKUP - TAP READ FIRST", "ยังไม่มีไฟล์สำรอง แนะนำให้ดูดก่อน"); mc = K_YEL; }
  else { m = FLT("SELECT SLOT, THEN WRITE", "เลือกช่อง แล้วกดอัด"); mc = C_DIM; }
  const bool bon = blink && ((now / 450) & 1);
  uint32_t gm = hmix(hstr(2166136261u, m), (uint32_t)mc ^ ((uint32_t)warn << 20) ^ ((uint32_t)bon << 21));
  if (gm != flSgMs) {
    flSgMs = gm;
    const uint16_t bg = warn ? (bon ? K_RED : dimc(K_RED, 3)) : N_BG;
    tft.fillRect(0, FL_MS_Y, SCREEN_W, FL_MS_H, bg);
    txt(160, FL_MS_Y + FL_MS_H / 2, m, txtW(m, 2) > 312 ? 1 : 2, warn ? (bon ? C_TXT : K_YEL) : mc, bg, MC_DATUM);
  }
  // ---- ปุ่มล่าง ----
  RomSlot ss = {}; romSlotInfo((uint8_t)flSel, &ss);
  const bool retry = rs.wpend && flSel == rs.wslot;
  uint32_t gbt = hmix(hmix(hmix(hmix(busy, flConf), flSel), ss.ok), (rs.phase <= ROM_WAIT_ERASE) ^ ((uint32_t)retry << 4) ^ ((uint32_t)(low || off) << 5) ^ ((uint32_t)g_lang << 6) ^ ((uint32_t)ss.good << 7));
  if (gbt != flSgBy) {
    flSgBy = gbt;
    tft.fillRect(0, FL_BY - 1, SCREEN_W, SCREEN_H - FL_BY + 1, N_BG);
    char b[24];
    if (busy) {
      const bool canCancel = rs.phase <= ROM_WAIT_ERASE;
      flBtn(FL_WX0, FL_BY, FL_WW, FL_BH, FLT("DELETE", "ลบไฟล์"), false, K_RED, dimc(K_RED, 2), 1);
      flBtn(FL_WX1, FL_BY, FL_WW, FL_BH, FLT("CANCEL", "ยกเลิก"), canCancel, K_BLUE, dimc(K_BLUE, 3), 2);
    } else {
      const bool can = !(low || off);
      flBtn(FL_BX[0], FL_BY, FL_BW, FL_BH, flConf == 1 ? FLT("SURE?", "ยืนยัน?") : FLT("READ", "ดูด"), can, flConf == 1 ? K_YEL : K_BLUE, dimc(K_BLUE, 3), 0);
      if (flConf == 2) snprintf(b, sizeof b, "%s", FLT("SURE?", "ยืนยัน?"));
      else snprintf(b, sizeof b, "%s %d", retry ? FLT("RETRY", "อัดซ้ำ") : FLT("WRITE", "อัด"), flSel);
      flBtn(FL_BX[1], FL_BY, FL_BW, FL_BH, b, can && ss.ok && ss.good, flConf == 2 ? K_YEL : K_RED, dimc(K_RED, 2), 0);
      flBtn(FL_BX[2], FL_BY, FL_BW, FL_BH, flConf == 3 ? FLT("SURE?", "ยืนยัน?") : FLT("DELETE", "ลบไฟล์"), flSel >= 1 && ss.ok, flConf == 3 ? K_YEL : K_RED, dimc(K_RED, 2), 0);
      flBtn(FL_BX[3], FL_BY, FL_BW, FL_BH, flConf == 4 ? FLT("SURE?", "ยืนยัน?") : FLT("RECOVER", "กู้คืน"), ss.ok && ss.good, flConf == 4 ? K_YEL : K_YEL, dimc(K_YEL, 3), 0);   // กู้คืน : ใช้ได้แม้ ECU ไม่ออนไลน์
      flBtn(FL_BX[4], FL_BY, FL_BW, FL_BH, FLT("EXIT", "ออก"), true, K_BLUE, dimc(K_BLUE, 3), 0);
    }
  }
}
static bool flTap(int x, int y) {
  const RomStatus rs = romStatus(); const bool busy = romBusy();
  if (y >= FL_R1_Y && y < FL_Y0) { if (flSel != 0) { flSel = 0; flConf = 0; flT = 0; } return true; }   // เลือกช่อง 0
  if (y >= FL_Y0 && y < FL_Y0 + (ROM_NSLOT - 1) * FL_RH) {                                               // เลือกช่อง 1-4
    int n = 1 + (y - FL_Y0) / FL_RH; if (n != flSel) { flSel = n; flConf = 0; flT = 0; } return true;
  }
  if (y < FL_BY - 2) return false;
  if (busy) {
    if (hit(x, y, FL_WX1, FL_BY, FL_WW, FL_BH)) {
      if (rs.phase <= ROM_WAIT_ERASE) { romCancel(); flNoteSet(FLT("CANCEL SENT", "สั่งยกเลิกแล้ว")); }
      else flNoteSet(FLT("CAN'T CANCEL: ECU ERASED - KEY ON!", "ยกเลิกไม่ได้ ECU ถูกลบแล้ว ห้ามปิดกุญแจ!"));
    } else if (hit(x, y, FL_WX0, FL_BY, FL_WW, FL_BH)) flNoteSet(FLT("CAN'T DELETE WHILE BUSY", "กำลังทำงาน ลบไฟล์ไม่ได้"));
    return true;
  }
  const bool low = flBattLow(), off = flKeyOff();
  RomSlot si = {}; romSlotInfo((uint8_t)flSel, &si);
  if (hit(x, y, FL_BX[4], FL_BY, FL_BW, FL_BH)) { gotoPage(P_HOME); return true; }                     // ออก
  if (hit(x, y, FL_BX[3], FL_BY, FL_BW, FL_BH)) {                                                      // กู้คืน (Recovery) : อัดไฟล์ในช่องที่เลือกเข้า ECU ที่ตาย
    if (ST == ECU_DEMO) { flNoteSet(FLT("DEMO MODE: CAN'T RECOVER", "โหมดทดลอง กู้คืนไม่ได้")); return true; }
    if (!si.ok) { flNoteSet(FLT("SELECT A SLOT WITH A FILE", "เลือกช่องที่มีไฟล์ก่อน")); return true; }
    if (!si.good) { flNoteSet(FLT("FILE CHECKSUM BAD", "เช็คซัมไฟล์ไม่ผ่าน")); return true; }
    if (flConf != 4) { flConf = 4; flConfAt = millis(); flT = 0; return true; }
    flConf = 0; flT = 0;
    if (!romRecoverReq((uint8_t)flSel, si.crc)) flNoteSet(FLT("REFUSED BY GAUGE", "เกจไม่รับคำสั่ง"));
    return true;
  }
  if (hit(x, y, FL_BX[0], FL_BY, FL_BW, FL_BH)) {                                                      // ดูด
    if (low) { flNoteSet(FLT("BATT < 11.9V - READ BLOCKED!", "แบตต่ำกว่า 11.9V ห้ามดูด!")); return true; }
    if (off) { flNoteSet(ST == ECU_DEMO ? FLT("DEMO MODE: CAN'T READ", "โหมดทดลอง ดูดไม่ได้") : FLT("TURN KEY ON FIRST", "เปิดกุญแจก่อน")); return true; }
    if (flConf != 1) { flConf = 1; flConfAt = millis(); flT = 0; return true; }
    flConf = 0; flT = 0;
    if (!romReadReq(nullptr, 0) && romStatus().err != ROME_LOW_BATT) flNoteSet(FLT("REFUSED BY GAUGE", "เกจไม่รับคำสั่ง"));
    return true;
  }
  if (hit(x, y, FL_BX[2], FL_BY, FL_BW, FL_BH)) {                                                      // ลบไฟล์ (ช่องที่เลือก)
    if (flSel < 1) { flNoteSet(FLT("SLOT 0 (ECU BACKUP) CAN'T BE DELETED", "ช่อง 0 (ไฟล์สำรอง ECU) ลบไม่ได้")); return true; }
    if (!si.ok) { flNoteSet(FLT("SLOT IS EMPTY", "ช่องนี้ว่าง")); return true; }
    if (flConf != 3) { flConf = 3; flConfAt = millis(); flT = 0; return true; }
    flConf = 0; flT = 0;
    flNoteSet(FLT("ERASING FILE...", "กำลังลบไฟล์..."));
    if (romDelete((uint8_t)flSel)) { char b[64]; snprintf(b, sizeof b, FLT("SLOT %d DELETED", "ลบไฟล์ช่อง %d แล้ว"), flSel); flNoteSet(b); }
    else flNoteSet(FLT("DELETE FAILED", "ลบไม่สำเร็จ"));
    return true;
  }
  if (hit(x, y, FL_BX[1], FL_BY, FL_BW, FL_BH)) {                                                      // อัด / อัดซ้ำ
    if (low) { flNoteSet(FLT("BATT < 11.9V - WRITE BLOCKED!", "แบตต่ำกว่า 11.9V ห้ามอัดเด็ดขาด!")); return true; }
    if (off) { flNoteSet(ST == ECU_DEMO ? FLT("DEMO MODE: CAN'T WRITE", "โหมดทดลอง อัดไม่ได้") : FLT("TURN KEY ON FIRST", "เปิดกุญแจก่อน")); return true; }
    if (!si.ok) { flNoteSet(FLT("SLOT IS EMPTY", "ช่องนี้ว่าง")); return true; }
    if (!si.good) { flNoteSet(FLT("FILE CHECKSUM BAD", "เช็คซัมไฟล์ไม่ผ่าน")); return true; }
    const bool retry = rs.wpend && flSel == rs.wslot;                                                  // อัดซ้ำช่องที่ค้าง : แตะครั้งเดียว (ECU ถูกลบอยู่แล้ว ต้องรีบ)
    if (!retry && flConf != 2) { flConf = 2; flConfAt = millis(); flT = 0; return true; }
    flConf = 0; flT = 0;
    if (!romWriteReq((uint8_t)flSel, si.crc) && romStatus().err != ROME_LOW_BATT) flNoteSet(FLT("REFUSED BY GAUGE", "เกจไม่รับคำสั่ง"));
    return true;
  }
  return false;
}
static bool flSwipe(int, int, int, int) { return romBusy(); }             // ระหว่างดูด/อัด ไม่ให้ปัดออกจากหน้านี้
static void flLeave() {}

// ============================================================
//  PAGE 5 : DTC
// ============================================================
static bool dtcHist = false;
static int dtcScroll = 0;
static DtcInfo dtcInfo;
static uint32_t dtcPollT = 0;
static uint32_t dtcSig = 0xFFFFFFFF;
static uint8_t armed = 0;               // 1 = CLEAR, 2 = RESET
static uint32_t armedUntil = 0;
static char dtcMsg[40] = "";
static uint16_t dtcMsgCol = C_DIM;
static CmdResult pDtc = CMD_NONE, pClr = CMD_NONE, pRst = CMD_NONE;
static Field fDtcMsg;

static void dtcTabs() {
  button(4, 24, 152, 22, "CURRENT", dtcHist ? C_DIM : C_TXT, dtcHist ? C_PANEL : dimc(C_RED, 2), dtcHist ? C_EDGE : C_RED);
  button(164, 24, 152, 22, "HISTORY", dtcHist ? C_TXT : C_DIM, dtcHist ? dimc(C_YEL, 2) : C_PANEL, dtcHist ? C_YEL : C_EDGE);
}
static void dtcButtons() {
  button(4, 184, 100, 26, "READ", C_TXT, dimc(C_CYAN, 2), C_CYAN);
  if (armed == 1) button(110, 184, 100, 26, "CONFIRM?", C_BG, C_ORG, C_ORG);
  else button(110, 184, 100, 26, "CLEAR", C_TXT, dimc(C_ORG, 2), C_ORG);
  if (armed == 2) button(216, 184, 100, 26, "CONFIRM?", C_BG, C_ORG, C_ORG);
  else button(216, 184, 100, 26, "RESET ECU", C_TXT, dimc(C_RED, 2), C_RED);
}
static const DtcList& dtcCur() { return dtcHist ? dtcInfo.hist : dtcInfo.cur; }

static void dtcDrawList() {
  tft.fillRect(0, 50, SCREEN_W, 114, C_BG);
  const DtcList& L = dtcCur();
  if (!dtcInfo.valid) {
    txt(160, 107, "PRESS READ", 4, C_DIM, C_BG, MC_DATUM);
    return;
  }
  if (L.count == 0) {
    txt(160, 107, "NO CODES", 4, C_GREEN, C_BG, MC_DATUM);
    return;
  }
  for (int r = 0; r < 6; r++) {
    int i = dtcScroll + r;
    if (i >= L.count) break;
    char code[8]; const char* desc;
    dtcFormat(L.code[i], code, &desc);
    int y = 50 + r * 19;
    txt(12, y + 9, code, 2, dtcHist ? C_YEL : C_RED, C_BG, ML_DATUM);
    txt(78, y + 9, desc, 2, C_TXT, C_BG, ML_DATUM);
    tft.drawFastHLine(8, y + 18, 270, C_GRID);
  }
  if (L.count > 6) {
    tft.fillTriangle(298, 56, 286, 76, 310, 76, dtcScroll > 0 ? C_CYAN : C_EDGE);
    tft.fillTriangle(298, 156, 286, 136, 310, 136, (dtcScroll + 6 < L.count) ? C_CYAN : C_EDGE);
  }
}
static void dtcSetMsg(const char* m, uint16_t c) {
  snprintf(dtcMsg, sizeof dtcMsg, "%s", m); dtcMsgCol = c;
  tft.fillRect(2, 164, 316, 19, C_BG);      // ล้างข้อความเดิม (ตัวอักษรมีหาง g/y/p)
  fDtcMsg.reset();
}
static void dtcEnter() {
  tft.fillRect(0, CT, SCREEN_W, CH, C_BG);
  dtcTabs(); dtcButtons();
  fDtcMsg.set(160, 174, 316, 2, MC_DATUM);
  dtcSig = 0xFFFFFFFF; dtcPollT = 0; armed = 0;
  pDtc = ecuDtcStatus(); pClr = ecuClearStatus(); pRst = ecuResetStatus();
  ecuGetDtc(dtcInfo);
}
static void dtcUpdate(uint32_t now) {
  if (now - dtcPollT > 250) { dtcPollT = now; ecuGetDtc(dtcInfo); }
  if (armed && now > armedUntil) { armed = 0; dtcButtons(); }

  CmdResult d = ecuDtcStatus(), c = ecuClearStatus(), r = ecuResetStatus();
  char b[40];
  if (d != pDtc) {
    pDtc = d;
    if (d == CMD_PENDING) dtcSetMsg("Reading codes...", C_CYAN);
    else if (d == CMD_OK) { snprintf(b, sizeof b, "Read OK: %u now / %u history", dtcInfo.cur.count, dtcInfo.hist.count); dtcSetMsg(b, C_GREEN); }
    else if (d == CMD_FAIL) dtcSetMsg("Read failed (no ECU reply)", C_RED);
  }
  if (c != pClr) {
    pClr = c;
    if (c == CMD_PENDING) dtcSetMsg("Clearing codes...", C_CYAN);
    else if (c == CMD_OK) dtcSetMsg("Codes cleared OK", C_GREEN);
    else if (c == CMD_FAIL) dtcSetMsg("Clear failed", C_RED);
  }
  if (r != pRst) {
    pRst = r;
    if (r == CMD_PENDING) dtcSetMsg("Resetting ECU...", C_CYAN);
    else if (r == CMD_OK) dtcSetMsg("ECU reset OK", C_GREEN);
    else if (r == CMD_FAIL) dtcSetMsg("Reset failed", C_RED);
  }
  fDtcMsg.draw(dtcMsg, dtcMsgCol);

  const DtcList& L = dtcCur();
  uint32_t sig = (dtcInfo.valid ? 1 : 0) | (L.count << 1) | (dtcScroll << 8) | ((dtcHist ? 1 : 0) << 12);
  for (int i = 0; i < L.count; i++) sig = sig * 31 + L.code[i];
  if (sig != dtcSig) { dtcSig = sig; dtcDrawList(); }
}
static bool dtcTap(int x, int y) {
  bool live = (ST == ECU_ONLINE || ST == ECU_DEMO);
  if (hit(x, y, 4, 24, 152, 22))   { dtcHist = false; dtcScroll = 0; dtcTabs(); dtcSig = 0xFFFFFFFF; return true; }
  if (hit(x, y, 164, 24, 152, 22)) { dtcHist = true;  dtcScroll = 0; dtcTabs(); dtcSig = 0xFFFFFFFF; return true; }
  if (hit(x, y, 280, 50, 40, 55)) { if (dtcScroll > 0) { dtcScroll--; dtcSig = 0xFFFFFFFF; } return true; }
  if (hit(x, y, 280, 110, 40, 55)) { if (dtcScroll + 6 < dtcCur().count) { dtcScroll++; dtcSig = 0xFFFFFFFF; } return true; }
  if (hit(x, y, 4, 184, 100, 26)) {
    armed = 0; dtcButtons();
    if (!live) dtcSetMsg("ECU not connected", C_RED); else ecuReadDtc();
    return true;
  }
  if (hit(x, y, 110, 184, 100, 26)) {
    if (!live) { dtcSetMsg("ECU not connected", C_RED); return true; }
    if (armed == 1) { armed = 0; dtcButtons(); ecuClearDtc(); }
    else { armed = 1; armedUntil = millis() + 3000; dtcButtons(); }
    return true;
  }
  if (hit(x, y, 216, 184, 100, 26)) {
    if (!live) { dtcSetMsg("ECU not connected", C_RED); return true; }
    if (armed == 2) { armed = 0; dtcButtons(); ecuResetEcu(); }
    else { armed = 2; armedUntil = millis() + 3000; dtcButtons(); }
    return true;
  }
  return false;
}
static void dtcLeave() { armed = 0; }

// ============================================================
//  PAGE 6 : SYS
// ============================================================
constexpr int SYS_N = 6;                    // แถวข้อมูล (แถวสุดท้าย = รหัสกล่อง ECU)
constexpr int SYS_RH = 16;                  // ความสูงต่อแถว
static Field fSys[SYS_N];
static uint32_t sysT = 0;
static const char* SYSL[SYS_N] = {"STATUS", "UPDATE RATE", "ERRORS", "FREE HEAP", "UPTIME", "ECU ID"};

// จัดปุ่มเป็นตาราง : แถวข้อมูล -> LIGHT -> ปุ่มแถวที่ 1 (ALERT | MODEL) -> ปุ่มแถวที่ 2 (DEMO | RECONNECT | PHONE)
constexpr int SYS_LY = 126;                 // แถวสลับภาษา (ตัดแถว LIGHT ออก : ปรับความสว่างได้จากแอป)
constexpr int SYS_ALERT_Y = 150;            // ปุ่มแถวที่ 1 : ALERT SETTINGS + MODEL
constexpr int SYS_BH = 26;                  // ความสูงปุ่มทุกปุ่ม
constexpr int SYS_BTN2_Y = 182;             // ปุ่มแถวที่ 2
static void sysButtons() {
  button(4, SYS_BTN2_Y, 100, SYS_BH, ecuDemo() ? "DEMO: ON" : "DEMO: OFF", C_TXT, ecuDemo() ? dimc(C_PURP, 1) : C_PANEL, ecuDemo() ? C_PURP : C_EDGE);
  button(110, SYS_BTN2_Y, 100, SYS_BH, "RECONNECT", C_TXT, dimc(C_CYAN, 2), C_CYAN);
  button(216, SYS_BTN2_Y, 100, SYS_BH, "PHONE", C_TXT, dimc(C_GREEN, 2), C_GREEN);          // ปุ่มเชื่อมมือถือ (แทนปุ่ม ECU ON/OFF)
}
static const char* vehShort(uint8_t p) {
  return p == VEH_WAVE ? "WAVE" : p == VEH_PCX ? "PCX" : p == VEH_GIORNO ? "GIORNO+" : p == VEH_LEAD ? "LEAD" :
         p == VEH_MANUAL ? "MANUAL" : p == VEH_AUTO_CTS ? "AUTO-CTS" : "AUTO";
}
static void sysModel() {                    // ปุ่มเลือกรุ่นรถ : วิธีอ่านอุณหภูมิเครื่องยนต์ (ECT)
  const uint8_t p = ecuProfile();
  char s[24];
  if (p == VEH_DETECT) { if (ecuState() == ECU_ONLINE) { strcpy(s, "AUTO > "); strncat(s, vehShort(ecuEffectiveProfile()), 12); } else strcpy(s, "AUTO-DETECT"); }
  else { strcpy(s, "MODEL: "); strncat(s, vehShort(p), 14); }
  nButton(162, SYS_ALERT_Y, 154, SYS_BH, s, C_TXT, N_PANEL, (p == VEH_MANUAL || p == VEH_WAVE || p == VEH_PCX) ? K_CYAN : K_ECU);
}
static void sysEnter() {
  tft.fillRect(0, CT, SCREEN_W, CH, C_BG);
  for (int i = 0; i < SYS_N; i++) {
    int y = 26 + i * SYS_RH;
    txt(8, y + 8, SYSL[i], 2, C_DIM, C_BG, ML_DATUM);
    fSys[i].set(312, y + 8, 190, 2, MR_DATUM);
  }
  langButton(270, SYS_LY, 46, 20);
  nButton(4, SYS_ALERT_Y, 154, SYS_BH, "ALERT SETTINGS", C_TXT, N_PANEL, K_ORG);
  sysModel();
  sysButtons(); sysT = 0;
}
static void sysUpdate(uint32_t now) {
  if (now - sysT < 400) return;
  sysT = now;
  char b[32];
  const char* s = ST == ECU_ONLINE ? "ONLINE" : ST == ECU_CONNECTING ? "CONNECTING" : ST == ECU_DEMO ? "DEMO MODE" : "DISABLED";
  uint16_t c = ST == ECU_ONLINE ? C_GREEN : ST == ECU_CONNECTING ? C_YEL : ST == ECU_DEMO ? C_PURP : C_DIM;
  fSys[0].draw(s, c);
  snprintf(b, sizeof b, "%.1f Hz", ecuRateHz()); fSys[1].draw(b, C_TXT);
  snprintf(b, sizeof b, "%lu", (unsigned long)ecuErrors()); fSys[2].draw(b, ecuErrors() ? C_ORG : C_TXT);
  snprintf(b, sizeof b, "%u KB", (unsigned)(ESP.getFreeHeap() / 1024)); fSys[3].draw(b, C_TXT);
  { char nm[48], sh[20]; ecuIdText(D, nm, sizeof nm);                              // รหัสกล่อง ECU (ชื่อชิ้นส่วนจากตาราง ; ถ้ามี " / " ตัดเหลือชื่อแรก)
    char* sl = strstr(nm, " / "); if (sl) *sl = 0;
    snprintf(sh, sizeof sh, "%.17s", nm); fSys[5].draw(sh, D.hasId ? C_GREEN : C_DIM); }
  uint32_t sec = now / 1000;
  snprintf(b, sizeof b, "%02lu:%02lu:%02lu", (unsigned long)(sec / 3600), (unsigned long)(sec / 60 % 60), (unsigned long)(sec % 60));
  fSys[4].draw(b, C_TXT);
}
static void savePrefs() {
  prefs.putUChar("bri", g_bri);
  prefs.putUChar("pg2", (uint8_t)g_page);
  prefs.putBool("demo", ecuDemo());
  prefs.putBool("ecu", ecuEnabled());
  prefs.putUChar("lang", g_lang);
  prefs.putBool("rec", g_mapRec);
  prefs.putBool("tOn", g_tempOn);
  prefs.putUChar("tC", g_tempC);
  prefs.putBool("sOn", g_shiftOn);
  prefs.putUShort("sR", g_shiftRpm);
  prefs.putUChar("veh2", ecuProfile());
  prefs.putUChar("spd", g_spdSrc);
}
static bool sysTap(int x, int y) {
  if (langTap(x, y, 270, SYS_LY, 46, 20)) return true;
  if (hit(x, y, 4, SYS_ALERT_Y, 154, SYS_BH)) { gotoPage(P_ALERT); return true; }
  if (hit(x, y, 162, SYS_ALERT_Y, 154, SYS_BH)) { ecuSetProfile((ecuProfile() + 1) % VEH_COUNT); sysModel(); savePrefs(); return true; }
  if (hit(x, y, 4, SYS_BTN2_Y, 100, SYS_BH))  { ecuSetDemo(!ecuDemo()); sysButtons(); savePrefs(); return true; }
  if (hit(x, y, 110, SYS_BTN2_Y, 100, SYS_BH)) { ecuReconnect(); return true; }
  if (hit(x, y, 216, SYS_BTN2_Y, 100, SYS_BH)) { gotoPage(P_PHONE); return true; }          // เปิดหน้า PHONE LINK
  return false;
}
static void sysLeave() {}

// ============================================================
//  PAGE 7 : ALERT SETTINGS  (ตั้งค่าแจ้งเตือนอุณหภูมิเครื่องยนต์สูง + แจ้งเตือนเปลี่ยนเกียร์)
//  เข้าจาก SYS > ALERT SETTINGS ; แจ้งเตือนแสดงที่หน้า HOME (แบนเนอร์กระพริบ) และแถบบนของหน้าอื่น
// ============================================================
static const int AL_Y[2] = {24, 102};          // 0 = อุณหภูมิ, 1 = เปลี่ยนเกียร์
constexpr int AL_H = 74;
static const int AL_BX[4] = {8, 58, 216, 266};
static Field fAlVal[2], fAlNow;
static uint32_t alNowT = 0;

static void alertToggle(int sec) {
  bool on = sec ? g_shiftOn : g_tempOn; int y = AL_Y[sec];
  button(232, y + 6, 76, 22, on ? "ON" : "OFF", C_TXT, on ? dimc(C_GREEN, 2) : C_PANEL, on ? C_GREEN : C_EDGE);
}
static void alertValue(int sec) {
  char b[12]; bool on = sec ? g_shiftOn : g_tempOn;
  if (sec) snprintf(b, sizeof b, "%u", (unsigned)g_shiftRpm); else snprintf(b, sizeof b, "%u", (unsigned)g_tempC);
  fAlVal[sec].draw(b, on ? (sec ? K_YEL : K_RED) : C_DIM);
}
static void alertSection(int sec) {
  static const char* LB[2][4] = {{"-5", "-1", "+1", "+5"}, {"-500", "-100", "+100", "+500"}};
  int y = AL_Y[sec]; uint16_t acc = sec ? K_YEL : K_RED;
  chamfer2(4, y, 312, AL_H, 8, acc);
  txt(14, y + 17, sec ? "SHIFT ALERT (RPM)" : "HIGH TEMP ALERT (C)", 2, C_TXT, N_BG, ML_DATUM);
  for (int i = 0; i < 4; i++) button(AL_BX[i], y + 34, 46, 34, LB[sec][i], C_TXT, C_PANEL, acc);
  fAlVal[sec].set(160, y + 51, 100, 4, MC_DATUM, N_BG);
  alertToggle(sec); fAlVal[sec].reset(); alertValue(sec);
}
static void alertEnter() {
  tft.fillScreen(N_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 20, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 1));
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 21, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 3));
  txt(160, 10, "ALERT SETTINGS", 2, C_TXT, N_BG, MC_DATUM);
  alertSection(0); alertSection(1);
  fAlNow.set(160, 185, 300, 1, MC_DATUM, N_BG); fAlNow.reset();
  nButton(5, 194, 310, 38, "< BACK", C_TXT, N_PANEL, K_RED);
  alNowT = 0;
}
static void alertUpdate(uint32_t now) {            // แสดงค่าสดไว้ช่วยตัดสินใจตั้งค่า
  if (now - alNowT < 250) return;
  alNowT = now;
  char b[40];
  if (ST == ECU_ONLINE || ST == ECU_DEMO) snprintf(b, sizeof b, "NOW  ECT %.0f C   RPM %u", D.eotC, D.rpm);
  else snprintf(b, sizeof b, "NOW  --");
  fAlNow.draw(b, C_DIM);
}
static bool alertTap(int x, int y) {
  if (hit(x, y, 5, 194, 310, 38)) { gotoPage(P_SYS); return true; }
  for (int sec = 0; sec < 2; sec++) {
    int y0 = AL_Y[sec];
    if (hit(x, y, 232, y0 + 4, 80, 26)) {
      if (sec) g_shiftOn = !g_shiftOn; else g_tempOn = !g_tempOn;
      alertToggle(sec); alertValue(sec); savePrefs(); return true;
    }
    if (y >= y0 + 34 && y < y0 + 68) {
      static const int STEP[2][4] = {{-5, -1, 1, 5}, {-500, -100, 100, 500}};
      for (int i = 0; i < 4; i++) {
        if (x < AL_BX[i] || x >= AL_BX[i] + 46) continue;
        if (sec) g_shiftRpm = (uint16_t)constrain((int)g_shiftRpm + STEP[1][i], SHIFT_ALERT_MIN, SHIFT_ALERT_MAX);
        else     g_tempC    = (uint8_t)constrain((int)g_tempC + STEP[0][i], TEMP_ALERT_MIN, TEMP_ALERT_MAX);
        alertValue(sec); savePrefs(); return true;
      }
    }
  }
  return false;
}
static void alertLeave() {}


// ============================================================
//  PAGE 8 : PHONE LINK  (เชื่อมแอปมือถือ iOS/Android ผ่าน Wi-Fi ของเกจ)
//  เข้าจาก SYS > PHONE LINK ; มือถือเห็นหน้าจอเหมือนเกจ + ใช้เมนูได้ + ส่งความเร็ว GPS มาที่ช่อง SPEED
// ============================================================
static Field fPh[3];
static uint32_t phT = 0;
static void phoneToggle() {
  bool on = mobileEnabled();
  button(232, 24, 76, 22, on ? "ON" : "OFF", C_TXT, on ? dimc(C_GREEN, 2) : C_PANEL, on ? C_GREEN : C_EDGE);
}
static void phoneSrc() {
  static const char* L[3] = {"AUTO", "ECU", "PHONE"};
  for (int i = 0; i < 3; i++) {
    bool on = g_spdSrc == i;
    button(100 + i * 72, 128, 68, 24, L[i], C_TXT, on ? dimc(C_GREEN, 2) : C_PANEL, on ? C_GREEN : C_EDGE);
  }
}
static void phoneEnter() {
  tft.fillScreen(N_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 20, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 1));
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 21, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 3));
  txt(160, 10, "PHONE LINK", 2, C_TXT, N_BG, MC_DATUM);
  txt(8, 36, "WI-FI", 2, C_DIM, N_BG, ML_DATUM);   phoneToggle();
  txt(8, 60, "NAME", 2, C_DIM, N_BG, ML_DATUM);    txt(312, 60, MOBILE_SSID, 2, C_TXT, N_BG, MR_DATUM);
  txt(8, 78, "PASS", 2, C_DIM, N_BG, ML_DATUM);    txt(312, 78, MOBILE_PASS, 2, C_TXT, N_BG, MR_DATUM);
  txt(8, 96, "OPEN", 2, C_DIM, N_BG, ML_DATUM);    txt(312, 96, "192.168.4.1", 2, C_TXT, N_BG, MR_DATUM);
  txt(8, 114, "PHONES", 2, C_DIM, N_BG, ML_DATUM); fPh[0].set(312, 114, 110, 2, MR_DATUM, N_BG);
  txt(8, 140, "SPEED", 2, C_DIM, N_BG, ML_DATUM);  phoneSrc();
  txt(8, 166, "GPS SPEED", 2, C_DIM, N_BG, ML_DATUM); fPh[1].set(312, 166, 120, 2, MR_DATUM, N_BG);
  txt(8, 184, "HID", 2, C_DIM, N_BG, ML_DATUM);   fPh[2].set(312, 184, 250, 2, MR_DATUM, N_BG);   // สถานะโปรไฟล์บลูทูธ HID + จำนวนเครื่องที่จับคู่ (แตะแถวนี้ = ลืมการจับคู่)
  nButton(5, 194, 152, 38, "FW INFO", C_TXT, N_PANEL, K_BLUE);           // รุ่นบอร์ด / ไดร์เวอร์จอ / เวอร์ชัน (ใช้เช็กก่อนอัปเดต OTA)
  nButton(163, 194, 152, 38, "< BACK", C_TXT, N_PANEL, K_RED);
  fPh[0].reset(); fPh[1].reset(); fPh[2].reset(); phT = 0;
}
static void phoneUpdate(uint32_t now) {
  if (now - phT < 300) return;
  phT = now;
  char b[24];
  {                                                          // จำนวนมือถือที่ต่ออยู่: บลูทูธ (หลัก) / Wi-Fi (เปิดเฉพาะตอนอัปเดต OTA)
    char w[8];
    if (mobileEnabled()) snprintf(w, sizeof w, "%d", mobileWifiClients()); else strcpy(w, "OFF");
    snprintf(b, sizeof b, "BT:%d WIFI:%s", mobileBleClients(), w);
    fPh[0].draw(b, mobileClients() ? C_GREEN : C_DIM);
  }
  float kmh;
  if (mobileSpeed(kmh)) { snprintf(b, sizeof b, "%.0f km/h", kmh); fPh[1].draw(b, C_GREEN); }
  else fPh[1].draw("--", C_DIM);
  snprintf(b, sizeof b, "%s B:%d v%s", bleHidOn() ? "ON" : "OFF", bleBondCount(), FW_VERSION);
  fPh[2].draw(b, bleHidOn() ? C_GREEN : C_DIM);
}
static bool phoneTap(int x, int y) {
  if (hit(x, y, 5, 194, 152, 38)) { gotoPage(P_FW); return true; }
  if (hit(x, y, 163, 194, 152, 38)) { gotoPage(P_SYS); return true; }
  if (y >= 175 && y < 193) { bleForgetAll(); return true; }                            // แตะแถว HID = ลืมการจับคู่ทั้งหมด
  if (hit(x, y, 228, 20, 84, 30)) { mobileSetEnabled(!mobileEnabled()); phoneToggle(); return true; }
  if (y >= 126 && y < 154) {
    for (int i = 0; i < 3; i++) if (x >= 100 + i * 72 && x < 100 + i * 72 + 68) { g_spdSrc = (uint8_t)i; phoneSrc(); savePrefs(); return true; }
  }
  return false;
}
static void phoneLeave() {}


// ============================================================
//  PAGE 9 : FIRMWARE  (รุ่นบอร์ด / ไดร์เวอร์จอ / เวอร์ชัน) — เปิดจาก SYS > PHONE > FW INFO
//  ใช้ดูก่อนอัปเดตเฟิร์มแวร์ (OTA หรือ USB) เพื่อไม่ให้เลือกไฟล์ผิดรุ่นจอ
// ============================================================
static void fwRow(int i, const char* k, const char* v, uint16_t c = C_TXT) {
  int y = 34 + i * 17;
  txt(8, y, k, 2, C_DIM, N_BG, ML_DATUM);
  txt(312, y, v, 2, c, N_BG, MR_DATUM);
}
static void fwEnter() {
  tft.fillScreen(N_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 20, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 1));
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 21, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 3));
  txt(160, 10, "FIRMWARE", 2, C_TXT, N_BG, MC_DATUM);
  char b[48], c[40];
  fwChipText(c, sizeof c);
  fwRow(0, "BOARD", FW_BOARD);
  fwRow(1, "CHIP", c);
  snprintf(b, sizeof b, "%u MB  %u MHz", (unsigned)(ESP.getFlashChipSize() / 1048576), (unsigned)ESP.getCpuFreqMHz());
  fwRow(2, "FLASH / CPU", b);
  fwRow(3, "LCD DRIVER", FW_LCD, C_YEL);                       // ตัวสำคัญที่สุด: ต้องเลือกไฟล์ให้ตรงตัวนี้
  fwRow(4, "ENV", FW_ENV, C_YEL);
  fwRow(5, "VERSION", FW_VERSION);
  fwRow(6, "BUILD", __DATE__);
  uint32_t used = ESP.getSketchSize() / 1024, slot = (ESP.getSketchSize() + ESP.getFreeSketchSpace()) / 1024;
  snprintf(b, sizeof b, "%u / %u KB", (unsigned)used, (unsigned)slot);
  fwRow(7, "APP SLOT", b);
  snprintf(b, sizeof b, "USE FILE: firmware-%s", FW_ENV);
  txt(160, 178, b, 2, C_CYAN, N_BG, MC_DATUM);
  nButton(5, 194, 310, 38, "< BACK", C_TXT, N_PANEL, K_RED);
}
static void fwUpdate(uint32_t) {}
static bool fwTap(int x, int y) {
  if (hit(x, y, 5, 194, 310, 38)) { gotoPage(P_PHONE); return true; }
  return false;
}
static void fwLeave() {}

// ---- หน้าจอระหว่างอัปเดต OTA (วาดจาก loop เท่านั้น; ข้อมูลมาจาก task เครือข่าย) ----
static bool g_otaShown = false;
static void otaOverlay(int os, int pct) {
  static int lastOs = -1, lastPct = -1;
  if (os != lastOs) {
    lastOs = os; lastPct = -1; g_otaShown = true;
    tft.fillScreen(N_BG);
    if (os == 1) {
      txt(160, 70, "UPDATING FIRMWARE", 2, C_CYAN, N_BG, MC_DATUM);
      txt(160, 170, "DO NOT POWER OFF", 2, C_YEL, N_BG, MC_DATUM);
      tft.drawRoundRect(20, 100, 280, 24, 5, C_EDGE);
    } else if (os == 2) {
      txt(160, 100, "UPDATE OK", 4, C_GREEN, N_BG, MC_DATUM);
      txt(160, 140, "REBOOTING...", 2, C_TXT, N_BG, MC_DATUM);
    } else {
      txt(160, 90, "UPDATE FAILED", 4, C_RED, N_BG, MC_DATUM);
      txt(160, 130, "OLD FIRMWARE KEPT", 2, C_TXT, N_BG, MC_DATUM);
      txt(160, 152, "SEE PHONE FOR DETAILS", 2, C_DIM, N_BG, MC_DATUM);
    }
  }
  if (os == 1 && pct != lastPct) {
    lastPct = pct;
    int w = constrain(pct, 0, 100) * 274 / 100;
    tft.fillRoundRect(23, 103, 274, 18, 3, C_BG);
    if (w > 0) tft.fillRoundRect(23, 103, w, 18, 3, C_GREEN);
    char b[8]; snprintf(b, sizeof b, "%d%%", pct);
    txt(160, 140, b, 2, C_TXT, N_BG, MC_DATUM, 60);
  }
}



// ============================================================
//  PAGE 10 : RUN / DISTANCE  —  หน้า "จับเวลาระยะทาง" (include/timing_ui.h ตามภาพ NuiProject)
//  แทนหน้าวัดระยะเดิม : แท็บ 210/420/840/1000 m + START/RESET ; ความเร็ว/ดาวเทียมจาก GPS (navSpeed/navSat ใช้ได้ทั้งมือถือและโมดูล)
//  ออกจากหน้า : แตะโลโก้มุมซ้ายบน (ตอนไม่ได้จับเวลา) หรือปัดซ้าย/ขวา ; ระหว่างรอออกตัว/กำลังวัด ปัดไม่ออก (กันข้อมูลขาดช่วง)
// ============================================================
#include "timing_ui.h"
static nuitime::TimingUI g_timing;              // RAM ~26 KB (บัฟเฟอร์วาดภาพ)
static void timingPush(int16_t x, int16_t y, int16_t w, int16_t h, const uint16_t* px, void*) {
  tft.setSwapBytes(true);
  tft.pushImage(x, y, w, h, (uint16_t*)px);
  tft.setSwapBytes(false);
}
static void rnEnter() { g_timing.begin(timingPush, nullptr); g_timing.enter(); }
static void rnUpdate(uint32_t now) {
  nuitime::TimingIn in;
  in.rpm = D.rpm;
  in.tps = D.tpsPct;                             // 0..72.5
  in.afr = D.afr;                                // 0 = ไม่มีข้อมูล -> "--"
  float kmh = 0; const bool fix = navSpeed(kmh);
  in.gpsFix = fix;  in.speedKmh = fix ? kmh : 0;
  MobSat sat; in.sats = (navSat(sat) && sat.used > 0) ? (uint8_t)(sat.used > 99 ? 99 : sat.used) : 0;
  const bool wasRun = (g_timing.state() == nuitime::T_RUN);
  g_timing.update(in, now);
  if (wasRun && g_timing.finished())                                  // ครบระยะ : ส่งผลออกซีเรียล (เวลา + ความเร็วตอนตัดเส้น)
    Serial.printf("RUN %um  time=%.3f s  speed=%.1f km/h\n", (unsigned)g_timing.targetM(), g_timing.elapsedSec(), g_timing.finishSpeedKmh());
}
static bool rnBusy() { return g_timing.state() == nuitime::T_ARMED || g_timing.state() == nuitime::T_RUN; }
static bool rnTap(int x, int y) {
  if (y < 30 && x < 190 && !rnBusy()) { gotoPage(P_MENU); return true; }      // โลโก้ NuiProject = ย้อนกลับเมนู
  float kmh = 0;
  if (!rnBusy() && x >= nuitime::R_BTN.x && y >= nuitime::R_BTN.y && y < nuitime::R_BTN.y + nuitime::R_BTN.h && !navSpeed(kmh)) return true;   // ยังไม่มี GPS : ไม่ให้เริ่ม (ไฟดาวเทียมบนหน้าจอแจ้งสถานะอยู่แล้ว)
  g_timing.touch(x, y);
  return true;
}
static void rnLeave() { if (g_timing.state() == nuitime::T_ARMED) g_timing.stopRun(); }
static bool rnSwipe(int, int, int, int) { return rnBusy(); }


// ============================================================
//  PAGE 11 : TRIP  (ระยะทาง TRIP A / TRIP B + ความเร็ว / รอบ / ความร้อน + ปุ่มรีเซ็ตสถานะดาวเทียม GPS)
//  เข้าจาก MENU > TRIP ; ระยะทางสะสมจากความเร็วทุกหน้า (แม้ไม่ได้เปิดหน้านี้) ใช้ความเร็วจาก GPS มือถือ/โมดูล หรือ ECU ; ไม่นับตอนโหมด DEMO
//  บันทึกลง flash ทุก ~300 m หรือเมื่อจอดนิ่ง 5 วินาที (ไม่เขียนถี่) -> ดับเครื่องกลางทางเสียระยะไม่เกิน ~300 m
//  กดรีเซ็ต TRIP ต้องแตะ 2 ครั้งใน 3 วินาที (กันแตะพลาดตอนขับ)
// ============================================================
constexpr double TRIP_MAX_M = 9999950.0;                 // 9999.9 km แล้ววนกลับ 0
static double g_trip[2] = {0, 0};                        // เมตร
static double g_tripDirty = 0;
static void tripSave() {
  prefs.putUInt("tripA", (uint32_t)g_trip[0]);
  prefs.putUInt("tripB", (uint32_t)g_trip[1]);
  g_tripDirty = 0;
}
static void tripTick(uint32_t now) {                     // เรียกจาก uiLoop ทุกเฟรม
  static uint32_t t0 = 0, stopT = 0;
  const uint32_t dtm = t0 ? now - t0 : 0;
  t0 = now;
  const bool moving = D.hasSpeed && !ecuDemo() && D.speed >= 2.0f;
  if (moving) {
    stopT = 0;
    if (dtm > 0 && dtm <= 1000) {                        // ช่วงที่ loop สะดุดนานกว่า 1 วินาที ไม่นับ
      const double d = (double)D.speed / 3.6 * (double)dtm / 1000.0;
      for (int i = 0; i < 2; i++) { g_trip[i] += d; if (g_trip[i] >= TRIP_MAX_M) g_trip[i] -= TRIP_MAX_M; }
      g_tripDirty += d;
    }
  } else if (!stopT) stopT = now | 1;
  if (g_tripDirty >= 300.0 || (g_tripDirty > 0.0 && stopT && now - stopT > 5000)) tripSave();
}

static Field fTr[5];                                     // 0 ความเร็ว 1 รอบ 2 ความร้อน 3 TRIP A 4 TRIP B
static Field fTrSat;
static uint32_t trT = 0, trArmUntil = 0, trGpsMsgUntil = 0;
static int trArm = -1;                                   // ปุ่ม RESET ที่รอแตะยืนยัน (-1 = ไม่มี)
constexpr int TR_RY[2] = {88, 142};
static void trResetBtn(int i) {
  const bool arm = trArm == i;
  nButton(236, TR_RY[i], 78, 48, arm ? (g_lang ? "แน่ใจ?" : "SURE?") : (g_lang ? "รีเซ็ต" : "RESET"), C_TXT, arm ? dimc(C_RED, 2) : N_PANEL, arm ? C_RED : K_BLUE);
}
static void tripEnter() {
  tft.fillScreen(N_BG);
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 20, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 1));
  for (int x = 0; x < SCREEN_W; x++) tft.drawPixel(x, 21, dimc(lerpc(C_CYAN, C_PURP, x / (float)SCREEN_W), 3));
  txt(160, 10, g_lang ? "ระยะทาง TRIP" : "TRIP", 2, C_TXT, N_BG, MC_DATUM);
  static const char* LB[3] = {"KM/H", "RPM", "TEMP C"};
  static const char* LBT[3] = {"กม./ชม.", "รอบ", "ความร้อน"};
  for (int i = 0; i < 3; i++) {
    const int x = 4 + i * 106;
    chamfer2(x, 26, 102, 56, 6, K_BLUE);
    txt(x + 8, 31, g_lang ? LBT[i] : LB[i], 2, C_DIM, N_PANEL, TL_DATUM);
    fTr[i].set(x + 51, 62, 90, 4, MC_DATUM, N_PANEL);
  }
  for (int i = 0; i < 2; i++) {
    chamfer2(4, TR_RY[i], 228, 48, 6, K_BLUE);
    txt(12, TR_RY[i] + 6, i ? "TRIP B" : "TRIP A", 2, K_YEL, N_PANEL, TL_DATUM);
    fTr[3 + i].set(224, TR_RY[i] + 30, 190, 4, MR_DATUM, N_PANEL);
    trResetBtn(i);
  }
  fTrSat.set(8, 217, 138, 2, ML_DATUM, N_BG);
  nButton(150, 198, 104, 38, g_lang ? "รีเซ็ต GPS" : "RESET GPS", C_TXT, N_PANEL, K_BLUE);
  nButton(258, 198, 58, 38, g_lang ? "กลับ" : "BACK", C_TXT, N_PANEL, K_RED);
  for (int i = 0; i < 5; i++) fTr[i].reset();
  fTrSat.reset();
  trT = 0; trArm = -1;
}
static void tripUpdate(uint32_t now) {
  if (trArm >= 0 && (int32_t)(now - trArmUntil) > 0) { const int a = trArm; trArm = -1; trResetBtn(a); }
  if (now - trT < 200) return;
  trT = now;
  char b[28];
  const bool live = (ST == ECU_ONLINE || ST == ECU_DEMO);
  if (D.hasSpeed) { snprintf(b, sizeof b, "%.0f", D.speed); fTr[0].draw(b, C_TXT); } else fTr[0].draw("--", C_DIM);
  if (live) { snprintf(b, sizeof b, "%u", (unsigned)(sRpm + 0.5f)); fTr[1].draw(b, colRpm(sRpm)); } else fTr[1].draw("--", C_DIM);
  if (live) { snprintf(b, sizeof b, "%.0f", sEot); fTr[2].draw(b, colEot(sEot)); } else fTr[2].draw("--", C_DIM);
  for (int i = 0; i < 2; i++) { snprintf(b, sizeof b, "%.1f km", g_trip[i] / 1000.0); fTr[3 + i].draw(b, C_TXT); }
  if ((int32_t)(trGpsMsgUntil - now) > 0) { fTrSat.draw(g_lang ? "รีเซ็ต GPS แล้ว" : "GPS RESET", C_YEL); return; }
  MobSat s; float k = 0;
  const bool fix = navSpeed(k);
  if (navSat(s) && s.used >= 0) snprintf(b, sizeof b, "SAT %d/%d %s", s.used, s.vis < 0 ? 0 : s.vis, fix ? "FIX" : "--");
  else snprintf(b, sizeof b, "SAT -- %s", fix ? "FIX" : "--");
  fTrSat.draw(b, fix ? C_GREEN : C_DIM);
}
static bool tripTap(int x, int y) {
  if (hit(x, y, 258, 198, 58, 38)) { gotoPage(P_MENU); return true; }
  if (hit(x, y, 150, 198, 104, 38)) { gpsResetStatus(); trGpsMsgUntil = millis() + 2500; trT = 0; return true; }
  for (int i = 0; i < 2; i++) {
    if (!hit(x, y, 236, TR_RY[i], 78, 48)) continue;
    if (trArm == i) { g_trip[i] = 0; tripSave(); trArm = -1; fTr[3 + i].reset(); trResetBtn(i); trT = 0; }
    else { const int o = trArm; trArm = i; trArmUntil = millis() + 3000; if (o >= 0) trResetBtn(o); trResetBtn(i); }
    return true;
  }
  return false;
}
static void tripLeave() { if (g_tripDirty > 0.0) tripSave(); trArm = -1; }


// ============================================================
//  Page table / manager
// ============================================================
struct PageDef {
  void (*enter)();
  void (*update)(uint32_t);
  bool (*tap)(int, int);
  void (*leave)();
  bool (*swipe)(int, int, int, int);   // dx, dy, x0, y0 -> true = หน้าจัดการเอง (เช่น เลื่อนตาราง)
  bool fs;                             // เต็มจอ (ไม่มีแถบบน/แถบเมนูล่าง)
};
static const PageDef PAGES[NPAGES] = {
  {homeEnter,  homeUpdate,  homeTap,  homeLeave,  nullptr, true},
  {mapEnter,   mapUpdate,   mapTap,   mapLeave,   mapSwipe, true},
  {rnEnter,    rnUpdate,    rnTap,    rnLeave,    rnSwipe, true},
  {flEnter,    flUpdate,    flTap,    flLeave,    flSwipe, true},
  {dtcEnter,   dtcUpdate,   dtcTap,   dtcLeave,   nullptr, false},
  {sysEnter,   sysUpdate,   sysTap,   sysLeave,   nullptr, false},
  {menuEnter,  menuUpdate,  menuTap,  menuLeave,  nullptr, true},
  {alertEnter, alertUpdate, alertTap, alertLeave, nullptr, true},
  {phoneEnter, phoneUpdate, phoneTap, phoneLeave, nullptr, true},
  {fwEnter,    fwUpdate,    fwTap,    fwLeave,    nullptr, true},
  {plotEnter,  plotUpdate,  plotTap,  plotLeave,  nullptr, false},
  {tripEnter,  tripUpdate,  tripTap,  tripLeave,  nullptr, true},
};

static void gotoPage(int p) {
  p = (p % NPAGES + NPAGES) % NPAGES;
  if (p != g_page && !(g_page == P_PHONE && p == P_MENU)) mapPrevPage = g_page;   // กลับจากหน้า PHONE ไป MENU ไม่ทับหน้าก่อนหน้า (ปุ่ม BACK ของ MENU ไม่วนกลับมา PHONE)
  PAGES[g_page].leave();
  g_page = p;
  if (!PAGES[g_page].fs) { topStatic(); navDraw(); }
  PAGES[g_page].enter();
  savePrefs();
}

void uiForceRedraw() {             // วาดหน้าปัจจุบันซ้ำทั้งหน้า (มือถือเพิ่งต่อ -> ต้องได้ภาพเต็มโดยไม่ต้องเปลี่ยนหน้า)
  if (!PAGES[g_page].fs) { topStatic(); navDraw(); }
  PAGES[g_page].enter();
}

static void langApply() {          // เปลี่ยนภาษาแล้ววาดหน้าปัจจุบันใหม่ทั้งหน้า
  savePrefs();
  if (!PAGES[g_page].fs) { topStatic(); navDraw(); }
  PAGES[g_page].enter();
}

void uiSwipe(int dx, int dy, int x0, int y0) {
  if (otaStatus(nullptr, nullptr)) return;                   // ระหว่างอัปเดต OTA ไม่รับการสัมผัส
  if (PAGES[g_page].swipe && PAGES[g_page].swipe(dx, dy, x0, y0)) return;
  if (abs(dx) <= abs(dy)) return;
  if (!PAGES[g_page].fs && y0 >= NAV_Y) return;
  if (g_page == P_ALERT) { gotoPage(P_SYS); return; }
  if (g_page == P_PHONE) { gotoPage(P_SYS); return; }
  if (g_page == P_FW) { gotoPage(P_PHONE); return; }
  if (g_page == P_TRIP) { gotoPage(P_MENU); return; }
  if (g_page == P_PLOT) { gotoPage(P_MENU); return; }          // กราฟเข้าจาก MENU -> ปัดกลับ MENU
  if (g_page >= NAVN) { gotoPage(P_HOME); return; }
  gotoPage((g_page + (dx < 0 ? 1 : NAVN - 1)) % NAVN);
}

void uiTap(int x, int y) {
  if (otaStatus(nullptr, nullptr)) return;
  if (!PAGES[g_page].fs && y >= NAV_Y) {
    int i = x * NAVN / SCREEN_W;
    if (i != g_page) gotoPage(i);
    return;
  }
  // ทางเข้าหน้า MENU (เดิมไม่มีปุ่มไหนเข้าได้): แตะที่แถบบน (หน้าที่มีแถบ) หรือแตะที่หน้า HOME
  if (g_page == P_HOME) { gotoPage(P_MENU); return; }
  if (!PAGES[g_page].fs && y < CT) { gotoPage(P_MENU); return; }
  if (PAGES[g_page].fs || y >= CT) PAGES[g_page].tap(x, y);
}

// ============================================================
//  Splash  (หน้าบูต / รีบูต)  :  NUI ssk Remap
// ============================================================
static void splash() {
  tft.fillScreen(C_BG);
  char b[40];
#if !SPLASH_IMAGE_ON
  // หน้าบูต/รีบูตแบบไม่มีภาพ : ตัวหนังสืออย่างเดียว
  txt(160, 88, "NUI ssk Remap", 4, C_TXT, C_BG, MC_DATUM);
  txt(160, 118, "SMART GAUGE", 2, K_BLUE, C_BG, MC_DATUM);
  if (mapReady()) snprintf(b, sizeof b, "AFR MAP %lu", (unsigned long)mapCells()); else snprintf(b, sizeof b, "AFR MAP --");
  txt(160, 150, b, 2, N_LBLUE, C_BG, MC_DATUM);
  snprintf(b, sizeof b, "v%s", FW_VERSION);
  txt(160, 222, b, 1, C_DIM, C_BG, MC_DATUM);
#else
  // ภาพบูตภาพเดียว (เต็ม 320x240 เก็บใน flash แบบดัชนี 256 สี)
  {
    static_assert(SPLASH_CUSTOM_W == 320 && SPLASH_CUSTOM_H == 240, "ภาพบูตต้องเป็น 320x240");
    uint16_t line[SPLASH_CUSTOM_W];
    tft.setSwapBytes(true);
    for (int y = 0; y < SPLASH_CUSTOM_H && y < SCREEN_H; y++) {
      const uint8_t* ix = &SPLASH_CUSTOM_IDX[(uint32_t)y * SPLASH_CUSTOM_W];
      for (int x = 0; x < SPLASH_CUSTOM_W; x++) line[x] = pgm_read_word(&SPLASH_CUSTOM_PAL[pgm_read_byte(&ix[x])]);
      tft.pushImage(0, y, SPLASH_CUSTOM_W, 1, line);
    }
    tft.setSwapBytes(false);
  }
#if SPLASH_MAP_LABEL
  if (mapReady()) snprintf(b, sizeof b, "AFR MAP %lu", (unsigned long)mapCells());
  else snprintf(b, sizeof b, "AFR MAP --");
  tft.fillRect(0, 0, 86, 11, C_BG);
  txt(43, 6, b, 1, N_LBLUE, C_BG, MC_DATUM);
#endif
  if (splashImgExists()) splashImgDelete();           // ล้างโลโก้เก่าที่เคยส่งจากแอปค้างใน flash ของเกจ (ภาพบูตใช้ภาพในเฟิร์มแวร์เท่านั้น)
#endif
  // ค่อย ๆ สว่างขึ้น แล้วค้างไว้ครู่หนึ่ง
  const uint32_t t0 = millis();
  for (;;) {
    uint32_t e = millis() - t0;
    if (e >= 400) break;
    ledcWrite(0, (uint32_t)g_bri * e / 400);
    delay(8);
  }
  ledcWrite(0, g_bri);
  delay(1800);
}

// ============================================================
//  Begin / Loop
// ============================================================
void uiBegin() {
  prefs.begin("gauge", false);
  g_bri = prefs.getUChar("bri", 200);
  int savedPage = prefs.getUChar("pg2", 0);
  bool demo = prefs.getBool("demo", false);
  bool en = prefs.getBool("ecu", true);
  g_tempOn   = prefs.getBool("tOn", true);
  g_tempC    = (uint8_t)constrain((int)prefs.getUChar("tC", 110), TEMP_ALERT_MIN, TEMP_ALERT_MAX);
  g_shiftOn  = prefs.getBool("sOn", true);
  g_shiftRpm = (uint16_t)constrain((int)prefs.getUShort("sR", 9000), SHIFT_ALERT_MIN, SHIFT_ALERT_MAX);
  ecuSetProfile(prefs.getUChar("veh2", VEH_DETECT));   // รุ่นรถ: ค่าเริ่มต้น = ตรวจจับเอง (ค่าที่เคยเซฟไว้ยังใช้เหมือนเดิม)
  g_spdSrc = (uint8_t)constrain((int)prefs.getUChar("spd", 0), 0, 2);
  g_trip[0] = (double)prefs.getUInt("tripA", 0);
  g_trip[1] = (double)prefs.getUInt("tripB", 0);
  g_mapRec = prefs.getBool("rec", true);       // บันทึกตาราง AFR อัตโนมัติเมื่อมีข้อมูลจาก ECU

  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_BL, 0);
  ledcWrite(0, 0);

  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.invertDisplay(SCREEN_INVERT ? true : false);   // กำหนดการกลับขั้วสีจอเอง (ทับค่าเริ่มต้นของไดรเวอร์)
  tft.fillScreen(C_BG);
  ledcWrite(0, 0);             // ให้ไฟจอดับไว้ก่อน แล้ว splash จะค่อย ๆ เปิดขึ้น
  mapBegin();                  // จองหน่วยความจำ + โหลดตาราง AFR ที่เคยบันทึกไว้
  splash();
  g_lang = prefs.getUChar("lang", 0);          // โหลดภาษาหลัง splash (splash เป็นโลโก้อยู่แล้ว)

  ecuSetDemo(demo);
  ecuSetEnabled(en);

  g_page = (savedPage >= 0 && savedPage < NAVN) ? savedPage : 0;
  if (!PAGES[g_page].fs) { topStatic(); navDraw(); }
  PAGES[g_page].enter();
}

void uiLoop(uint32_t now) {
  static uint32_t last = 0;
  static uint32_t lastSeq = 0;
  if (now - last < FRAME_MS) return;
  float dt = (now - last) / 1000.0f;
  if (dt > 0.2f) dt = 0.2f;
  last = now;

  {                                                            // กำลังอัปเดต OTA: วาดหน้าจอสถานะแทนทุกอย่าง
    int pct = 0; const int os = otaStatus(&pct, nullptr);
    if (os) { otaOverlay(os, pct); return; }
    if (g_otaShown) { g_otaShown = false; uiForceRedraw(); }
  }

  ecuGet(D);
  ST = ecuState();
  {                                                            // ความเร็ว: GPS จากมือถือ (ถ้าต่ออยู่และสด) ไม่งั้นใช้ค่าจาก ECU
    float kmh = 0; bool ph = navSpeed(kmh);
    if (g_spdSrc == 2 || (g_spdSrc == 0 && ph)) { D.hasSpeed = ph; D.speed = ph ? kmh : 0; g_spdPhone = ph; }
    else g_spdPhone = false;
  }
  gpsLockTick(now);
  tripTick(now);

  // เลื่อนค่าให้ลื่น (exponential smoothing)
  float aR = 1.0f - expf(-dt / 0.065f);
  float aS = 1.0f - expf(-dt / 0.12f);
  float aT = 1.0f - expf(-dt / 0.35f);
  sRpm  += ((float)D.rpm - sRpm) * aR;
  sTps  += (D.tps100 - sTps) * aS;
  sAfr  += (D.afr - sAfr) * aS;
  sEot  += (D.eotC - sEot) * aT;
  sBatt += (D.batt - sBatt) * aT;
  if (sRpm < 1.0f && D.rpm == 0) sRpm = 0;

  // แจ้งเตือนอุณหภูมิสูง / เปลี่ยนเกียร์ (มี hysteresis กันกระพริบเปิด-ปิดรัว)
  {
    bool live = (ST == ECU_ONLINE || ST == ECU_DEMO);
    g_tempAct  = g_tempOn  && live && (g_tempAct  ? D.eotC >= (float)g_tempC - 2.0f : D.eotC >= (float)g_tempC);
    g_shiftAct = g_shiftOn && live && (g_shiftAct ? sRpm >= (float)g_shiftRpm - 300.0f : sRpm >= (float)g_shiftRpm);
    // โหมดเด้ง = ECU ยังไม่ล็อกโหมด (ค่าชดเชย LTFT/STFT วิ่งขึ้นลง เลขโหมดเปลี่ยนไปเรื่อย ๆ) -> แจ้งเตือนให้ล็อกโหมดด่วน
    // ล็อกแล้ว = LTFT และ STFT (ค่าจริงจาก ECU) นิ่งที่ ~0.998 และ MODE เป็น 0 หรือ 1 -> ไม่เตือน ; ต้องเข้าเงื่อนไขนิ่ง 300 ms (กันกระพริบ) และเครื่องติดอยู่
    static uint32_t bnT = 0;
    const bool locked = D.mode <= 1 && fabsf(D.ltft - BOUNCE_LOCK_VAL) <= BOUNCE_LOCK_TOL && fabsf(D.stft - BOUNCE_LOCK_VAL) <= BOUNCE_LOCK_TOL;
    if (live && D.rpm >= 500 && !locked) { if (!bnT) bnT = now ? now : 1; g_bounceAct = (now - bnT) >= 300; }
    else { bnT = 0; g_bounceAct = false; }
  }

  if (now - histT >= HIST_MS) { histT = now; histPush(); }

  // บันทึกตาราง MAP ตามอัตราข้อมูลจริงของ ECU (ทำงานทุกหน้า ไม่ใช่เฉพาะหน้า MAP)
  if (D.seq != lastSeq) {
    lastSeq = D.seq;
    if (g_mapRec && (ST == ECU_ONLINE || ST == ECU_DEMO)) mapRecOk = mapRecord(D);
  }

  // บันทึกตาราง AFR ลง flash อัตโนมัติทุก 2 นาที ขณะกำลัง REC (กันข้อมูลหายตอนดับเครื่อง)
  static uint32_t saveT = 0, savePts = 0;
  if (g_mapRec && now - saveT > 120000) {
    saveT = now;
    if (mapPoints() != savePts) { savePts = mapPoints(); mapSave(); }
  }

  static uint32_t dtcT = 0;
  if (now - dtcT > 400) {
    dtcT = now;
    DtcInfo di; ecuGetDtc(di);
    curDtcCount = di.valid ? di.cur.count : 0;
  }

  if (!PAGES[g_page].fs) topUpdate(now);
  PAGES[g_page].update(now);
}


// ============================================================
//  ตัวช่วยสำหรับแอปมือถือ : อ่าน/ตั้งค่าเกจจากระยะไกล (ไม่ส่งภาพ ส่งเฉพาะค่า)
// ============================================================
void uiGetInfo(UiInfo& o) {
  o.bri = g_bri; o.lang = g_lang; o.spdSrc = g_spdSrc; o.tempC = g_tempC; o.shiftRpm = g_shiftRpm;
  o.tempOn = g_tempOn; o.shiftOn = g_shiftOn; o.rec = g_mapRec;
  o.bounce = g_bounceAct; o.tempAct = g_tempAct; o.shiftAct = g_shiftAct;
}

void uiRemoteSet(const char* k, int v) {
  bool redraw = false;
  if      (!strcmp(k, "bri"))  setBrightness((uint8_t)constrain(v, 10, 255));
  else if (!strcmp(k, "lang")) { g_lang = v ? 1 : 0; langApply(); return; }       // langApply บันทึก + วาดหน้าใหม่เอง
  else if (!strcmp(k, "veh"))  { ecuSetProfile((uint8_t)constrain(v, 0, (int)VEH_COUNT - 1)); redraw = true; }
  else if (!strcmp(k, "demo")) { ecuSetDemo(v != 0); redraw = true; }
  else if (!strcmp(k, "ecu"))  { ecuSetEnabled(v != 0); }
  else if (!strcmp(k, "tOn"))  { g_tempOn = v != 0; redraw = true; }
  else if (!strcmp(k, "tC"))   { g_tempC = (uint8_t)constrain(v, TEMP_ALERT_MIN, TEMP_ALERT_MAX); redraw = true; }
  else if (!strcmp(k, "sOn"))  { g_shiftOn = v != 0; redraw = true; }
  else if (!strcmp(k, "sR"))   { g_shiftRpm = (uint16_t)constrain(v, SHIFT_ALERT_MIN, SHIFT_ALERT_MAX); redraw = true; }
  else if (!strcmp(k, "rec"))  { if ((v != 0) != g_mapRec) recToggle(); redraw = true; }
  else if (!strcmp(k, "spd"))  { g_spdSrc = (uint8_t)constrain(v, 0, 2); redraw = true; }
  else if (!strcmp(k, "mc"))   { mapClear(true); mapDirtyAll = true; redraw = true; }
  else if (!strcmp(k, "ms"))   { mapSave(); return; }
  else return;
  savePrefs();
  if (redraw && (g_page == P_SYS || g_page == P_ALERT || g_page == P_PHONE || g_page == P_GRID)) uiForceRedraw();
}
