#include "ota.h"
#include "fwinfo.h"
#include "ecu.h"
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <string.h>
#include <stdio.h>

// ป้ายที่ฝังในไฟล์ .bin : OTA อ่านป้ายนี้จากไฟล์ที่อัปโหลดเพื่อรู้ว่าเป็นของ env / จอ / ชิป ไหน
// (ตัวตรวจหารูปแบบนี้ด้วยตัวอักษรที่เข้ารหัส XOR ไว้ จึงไม่มีรูปแบบเดียวกันซ้ำในไฟล์ นอกจากป้ายนี้อันเดียว)
extern const char FW_TAG[];
const char FW_TAG[] __attribute__((used)) = "@@NUIFW@@env=" FW_ENV ";lcd=" FW_LCD ";chip=" FW_CHIP ";ver=" FW_VERSION ";@@";

static const uint8_t PX[9] = {'@' ^ 0x5A, '@' ^ 0x5A, 'N' ^ 0x5A, 'U' ^ 0x5A, 'I' ^ 0x5A, 'F' ^ 0x5A, 'W' ^ 0x5A, '@' ^ 0x5A, '@' ^ 0x5A};
constexpr uint16_t CHIP_ID_ALLOWED = 0;          // รหัสชิปในหัวไฟล์ภาพ: 0 = ESP32
constexpr uint32_t SLOT_FALLBACK = 0x1C0000;     // ขนาดช่องแอปใน partitions_ota.csv (1.75 MB) ; ค่าจริงอ่านจากตารางพาร์ทิชันตอนทำงาน
static uint32_t slotBytes() {                    // ขนาดช่อง OTA ถัดไปจริง ๆ (กันค่าในโค้ดไม่ตรงกับตารางพาร์ทิชัน)
  const esp_partition_t* np = esp_ota_get_next_update_partition(nullptr);
  return np ? np->size : SLOT_FALLBACK;
}

static WebServer* g_s = nullptr;

struct OtaState {
  volatile int state;            // 0 ว่าง 1 รับ 2 สำเร็จ 3 ล้มเหลว
  volatile uint32_t got, total;
  uint32_t doneAt;
  bool begun, force;
  bool hdrDone; uint8_t hdr[40]; int hl;
  int k; bool cap; bool tagDone; char tag[112]; int tl;
  char msg[120];
};
static OtaState O;

static void setMsg(const char* m) { strlcpy(O.msg, m, sizeof O.msg); }
static void fail(const char* m) { if (O.state != 3) { setMsg(m); Serial.printf("OTA FAIL: %s (got %lu / %lu)\n", m, (unsigned long)O.got, (unsigned long)O.total); } O.state = 3; O.doneAt = millis(); }

int otaStatus(int* percent, const char** msg) {
  if (O.state == 3 && millis() - O.doneAt > 8000) O.state = 0;        // ข้อความผิดพลาดแสดง 8 วินาที
  if (percent) *percent = O.total ? (int)((uint64_t)O.got * 100 / O.total) : 0;
  if (msg) *msg = O.msg;
  return O.state;
}

void fwChipText(char* out, size_t n) {
  snprintf(out, n, "%s r%d", ESP.getChipModel(), (int)ESP.getChipRevision());
}

// ---- ตัวสแกนหาป้ายรุ่นในสตรีมไฟล์ (ทีละไบต์ ข้ามขอบ chunk ได้) ----
static void scanByte(uint8_t c) {
  if (O.tagDone) return;
  if (O.cap) {
    if (O.tl < (int)sizeof O.tag - 1) O.tag[O.tl++] = (char)c;
    if (c == '@' && O.tl >= 2 && O.tag[O.tl - 2] == '@') {
      O.tag[O.tl] = 0;
      if (strstr(O.tag, "env=") && strstr(O.tag, "chip=")) O.tagDone = true;           // ป้ายจริงต้องมี env= และ chip=
      else { O.cap = false; O.tl = 0; O.k = 0; }                                       // ข้อความเลียนแบบ: ข้ามไปหาอันถัดไป
    }
    else if (O.tl >= (int)sizeof O.tag - 1) { O.cap = false; O.tl = 0; O.k = 0; }      // ยาวเกิน = ไม่ใช่ป้ายจริง
    return;
  }
  if (c == (uint8_t)(PX[O.k] ^ 0x5A)) { if (++O.k == 9) { O.cap = true; O.tl = 0; O.k = 0; } }
  else O.k = (c == '@') ? (O.k == 2 ? 2 : 1) : 0;
}
static bool tagGet(const char* key, char* out, size_t n) {     // ดึงค่า key=... ; จากป้าย
  out[0] = 0;
  const char* p = strstr(O.tag, key);
  if (!p) return false;
  p += strlen(key);
  size_t i = 0;
  while (p[i] && p[i] != ';' && p[i] != '@' && i + 1 < n) { out[i] = p[i]; i++; }
  out[i] = 0;
  return i > 0;
}

static void cors() {
  g_s->sendHeader("Access-Control-Allow-Origin", "*");
  g_s->sendHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
  g_s->sendHeader("Access-Control-Allow-Headers", "*");
  g_s->sendHeader("Cache-Control", "no-store");
}

static void otaReset() { memset(&O, 0, sizeof O); }

static void onUpload() {
  HTTPUpload& u = g_s->upload();
  if (u.status == UPLOAD_FILE_START) {
    otaReset();
    O.state = 1;
    O.force = g_s->arg("force") == "1";
    O.total = (uint32_t)g_s->header("Content-Length").toInt();
    EcuData d; ecuGet(d);
    if (ecuState() == ECU_ONLINE && d.rpm >= 500) { fail("เครื่องยนต์กำลังติดอยู่ — ดับเครื่องก่อนอัปเดต"); return; }
    if (O.total > slotBytes() + 4096) {                          // Content-Length รวมหัว multipart เล็กน้อย ; ใหญ่กว่าช่องแน่ ๆ -> บอกก่อนเขียน ไม่ต้องรอเขียนจนเต็ม
      char m[sizeof O.msg]; snprintf(m, sizeof m, "ไฟล์ใหญ่เกินช่อง OTA (%lu KB > %lu KB)", (unsigned long)(O.total / 1024), (unsigned long)(slotBytes() / 1024)); fail(m); return;
    }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) { fail("เริ่มอัปเดตไม่ได้ — ต้องแฟลชเฟิร์มแวร์แบบมี OTA ผ่านสาย USB (merged.bin ที่ 0x0) ก่อน 1 ครั้ง"); return; }
    O.begun = true;
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (O.state != 1) return;                                    // ผิดพลาดไปแล้ว: อ่านทิ้งให้จบ
    const uint8_t* b = u.buf;
    for (size_t i = 0; i < u.currentSize; i++) {
      if (O.hl < (int)sizeof O.hdr) O.hdr[O.hl++] = b[i];
      scanByte(b[i]);
    }
    if (!O.hdrDone && O.hl >= (int)sizeof O.hdr) {               // ตรวจหัวไฟล์ครั้งเดียว
      O.hdrDone = true;
      uint16_t chip = (uint16_t)(O.hdr[12] | (O.hdr[13] << 8));
      if (O.hdr[0] != 0xE9 || O.hdr[32] != 0x32 || O.hdr[33] != 0x54 || O.hdr[34] != 0xCD || O.hdr[35] != 0xAB) {
        fail("ไฟล์นี้ไม่ใช่เฟิร์มแวร์แอป — ใช้ไฟล์ firmware.bin ห้ามใช้ merged.bin หรือ bootloader.bin"); Update.abort(); O.begun = false; return;
      }
      if (chip != CHIP_ID_ALLOWED) { fail("ไฟล์นี้สร้างสำหรับชิปอื่น (ไม่ใช่ ESP32)"); Update.abort(); O.begun = false; return; }
    }
    if (Update.write(u.buf, u.currentSize) != u.currentSize) {
      fail(Update.getError() == UPDATE_ERROR_SIZE || Update.getError() == UPDATE_ERROR_SPACE ? "ไฟล์ใหญ่เกินช่อง OTA" : "เขียนแฟลชไม่สำเร็จ");
      Update.abort(); O.begun = false; return;
    }
    O.got += u.currentSize;
    if (O.total < O.got) O.total = O.got;
  } else if (u.status == UPLOAD_FILE_END) {
    if (O.state != 1) { if (O.begun) Update.abort(); return; }
    char env[24], lcd[16], chip[16], ver[16];
    bool hasTag = O.tagDone;
    if (hasTag) { tagGet("env=", env, sizeof env); tagGet("lcd=", lcd, sizeof lcd); tagGet("chip=", chip, sizeof chip); tagGet("ver=", ver, sizeof ver); }
    char m[sizeof O.msg];
    if (!hasTag) { fail("ไม่พบป้ายรุ่นในไฟล์ — เป็นเฟิร์มแวร์รุ่นเก่า (ก่อนมีระบบ OTA) หรือไม่ใช่ไฟล์ของโปรเจกต์นี้"); }
    else if (strcmp(chip, FW_CHIP) != 0) { snprintf(m, sizeof m, "ชิปไม่ตรง: ไฟล์เป็น %s แต่เกจเป็น %s", chip, FW_CHIP); fail(m); }
    else if (strcmp(env, FW_ENV) != 0 && !O.force) {
      snprintf(m, sizeof m, "ไฟล์นี้สำหรับจอ %s (%s) แต่เกจใช้จอ %s (%s) — ไม่ได้อัปเดต", lcd, env, FW_LCD, FW_ENV); fail(m);
    }
    if (O.state == 1) {
      if (Update.end(true)) {
        snprintf(m, sizeof m, "อัปเดตสำเร็จ: %s (%s) v%s — เกจกำลังรีสตาร์ต", lcd, env, ver);
        setMsg(m); O.state = 2; O.doneAt = millis();
      } else fail("ตรวจไฟล์หลังเขียนไม่ผ่าน — เกจยังใช้เฟิร์มแวร์เดิม");
    } else if (O.begun) Update.abort();
    O.begun = false;
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    if (O.begun) Update.abort();
    O.begun = false;
    fail("การอัปโหลดถูกตัดกลางคัน — เกจยังใช้เฟิร์มแวร์เดิม");
  }
}

static void onDone() {
  cors();
  char b[300];
  const bool ok = O.state == 2;
  if (O.state == 0 || O.state == 1) { fail("ไม่ได้รับไฟล์"); }
  snprintf(b, sizeof b, "{\"ok\":%d,\"msg\":\"%s\"}", ok ? 1 : 0, O.msg);
  g_s->sendHeader("Connection", "close");
  g_s->send(200, "application/json", b);
  if (ok) { delay(1500); ESP.restart(); }
}

static void onInfo() {
  cors();
  char chip[40]; fwChipText(chip, sizeof chip);
  const esp_partition_t* rp = esp_ota_get_running_partition();
  char b[640];
  snprintf(b, sizeof b,
           "{\"board\":\"%s\",\"chip\":\"%s\",\"cores\":%d,\"mhz\":%d,\"flashKB\":%lu,\"mac\":\"%s\",\"env\":\"%s\",\"lcd\":\"%s\","
           "\"ver\":\"%s\",\"build\":\"%s %s\",\"tag\":\"%s\",\"slot\":\"%s\",\"slotKB\":%lu,\"appKB\":%lu,\"nextKB\":%lu,\"max\":%lu}",
           FW_BOARD, chip, (int)ESP.getChipCores(), (int)ESP.getCpuFreqMHz(), (unsigned long)(ESP.getFlashChipSize() / 1024),
           WiFi.softAPmacAddress().c_str(), FW_ENV, FW_LCD, FW_VERSION, __DATE__, __TIME__, FW_TAG,
           rp ? rp->label : "?", rp ? (unsigned long)(rp->size / 1024) : 0UL, (unsigned long)(ESP.getSketchSize() / 1024),
           (unsigned long)(ESP.getFreeSketchSpace() / 1024), (unsigned long)slotBytes());
  g_s->send(200, "application/json", b);
}

void otaAttach(WebServer& s) {
  if (g_s == &s) return;                                          // ลงทะเบียนครั้งเดียว (เปิด/ปิด Wi-Fi ซ้ำไม่ทำซ้ำ)
  g_s = &s;
  static const char* hk[] = {"Content-Length"};
  s.collectHeaders(hk, 1);
  s.on("/info", HTTP_GET, onInfo);
  s.on("/update", HTTP_OPTIONS, []() { cors(); g_s->send(204); });
  s.on("/update", HTTP_GET, []() { g_s->sendHeader("Location", "/"); g_s->send(302); });
  s.on("/update", HTTP_POST, onDone, onUpload);
}
