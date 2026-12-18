#include "splash_img.h"
#include <LittleFS.h>

static uint8_t*       g_buf  = nullptr;
static volatile bool  g_open = false;
static int            g_has  = -1;                   // -1 = ยังไม่ตรวจ

static uint32_t sumBytes(const uint8_t* p, size_t n) { uint32_t s = 0; for (size_t i = 0; i < n; i++) s += p[i]; return s; }

bool splashImgExists() {
  if (g_has >= 0) return g_has == 1;
  g_has = 0;
  if (!LittleFS.begin(true)) return false;
  File f = LittleFS.open(SPLASH_IMG_FILE, "r");
  if (!f) return false;
  SplHdr h;
  bool ok = f.read((uint8_t*)&h, sizeof h) == sizeof h && memcmp(h.magic, "NSPL", 4) == 0 && h.ver == 1
         && h.w == SPL_W && h.h == SPL_H && (uint32_t)f.size() == sizeof h + SPL_DATA_BYTES;
  f.close();
  g_has = ok ? 1 : 0;
  return ok;
}

void splashImgAbort() {
  g_open = false;
  uint8_t* b = g_buf; g_buf = nullptr;
  if (b) free(b);
}

bool splashImgBegin(uint32_t size) {
  splashImgAbort();
  if (size != SPL_DATA_BYTES) return false;
  if (ESP.getFreeHeap() < 45000) return false;       // เหลือพอให้ BLE/จอทำงานต่อ
  g_buf = (uint8_t*)malloc(SPL_DATA_BYTES);
  if (!g_buf) return false;
  memset(g_buf, 0, SPL_DATA_BYTES);
  g_open = true;
  return true;
}

bool splashImgChunk(uint32_t off, const uint8_t* d, size_t n) {
  if (!g_open || !g_buf || !d || off + n > SPL_DATA_BYTES) return false;
  memcpy(g_buf + off, d, n);
  return true;
}

int splashImgEnd(uint32_t sum) {
  if (!g_open || !g_buf) return 1;
  g_open = false;
  const uint32_t got = sumBytes(g_buf, SPL_DATA_BYTES);
  if (got != sum) { splashImgAbort(); return 2; }
  if (!LittleFS.begin(true)) { splashImgAbort(); return 3; }
  LittleFS.remove(SPLASH_IMG_FILE);                  // ลบของเก่าก่อน (พื้นที่มีน้อย ต้องมีที่ว่างพอสำหรับไฟล์ใหม่)
  g_has = 0;
  File f = LittleFS.open(SPLASH_IMG_FILE, "w");
  if (!f) { splashImgAbort(); return 3; }
  SplHdr h; memcpy(h.magic, "NSPL", 4); h.ver = 1; h.flags = 0; h.w = SPL_W; h.h = SPL_H; h.pad = 0; h.sum = got;
  bool ok = f.write((const uint8_t*)&h, sizeof h) == sizeof h && f.write(g_buf, SPL_DATA_BYTES) == SPL_DATA_BYTES;
  f.close();
  splashImgAbort();
  if (!ok) { LittleFS.remove(SPLASH_IMG_FILE); g_has = 0; return 3; }
  g_has = -1;                                        // ให้ตรวจไฟล์ใหม่ทั้งหัว/ขนาดอีกครั้ง
  return splashImgExists() ? 0 : 3;
}

bool splashImgDelete() {
  splashImgAbort();
  g_has = 0;
  if (!LittleFS.begin(true)) return false;
  if (LittleFS.exists(SPLASH_IMG_FILE)) return LittleFS.remove(SPLASH_IMG_FILE);
  return true;
}
