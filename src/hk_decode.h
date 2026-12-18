#pragma once
// ============================================================
//  ตัวถอดค่าตาราง Honda HDS (K-Line) ตามเอกสาร "REDLINE Gauge: K-Line โปรโตคอลและไลฟ์ดาต้า (Honda)"
//  ใช้เฉพาะรุ่น GIORNO+ และ LEAD เท่านั้น  (เวฟ / PCX / ออโต้ / เกียร์ ใช้ poll17 + poll20 เดิม ไม่เกี่ยวกับไฟล์นี้)
//
//  ไฟล์นี้ไม่พึ่ง Arduino -> ทดสอบบนคอมได้ (tools/hk_test/hk_test.cpp)
//
//  การนับไบต์: D[n] = ไบต์ที่ n ของ "เฟรมตอบกลับทั้งเฟรม" เริ่มที่ D0 = 0x02 (addr), D1 = ความยาวเฟรมรวมเช็กซัม,
//              D2 = 0x71, D3 = เลขตาราง, ข้อมูลเริ่มที่ D4, ไบต์สุดท้าย = เช็กซัม
//              (ฟังก์ชันที่นี่รับพอยน์เตอร์ที่ D0 -> ไม่รวม echo ของคำขอ)
// ============================================================
#include <stdint.h>
#include <stddef.h>

// ---- ตาราง (ตามเอกสาร) ----
#define HK_T_10    0x10
#define HK_T_11    0x11
#define HK_T_13    0x13
#define HK_T_17    0x17
#define HK_T_O2_20 0x20     // O2 แบบ 0x17 ยาว (D9 != FF) เช่น Wave 100i  : D4 / 256 V
#define HK_T_O2_D0 0xD0     // O2 ของรุ่นอื่นทั้งหมด                      : D16 x 1.25 / 255 V

#define HK_MAIN_MIN_LEN   19      // ตารางหลักต้องยาว >= 19 ไบต์ (ข้อมูล 14 + หัว 4 + เช็กซัม 1) ไม่งั้นไม่ถือเป็นตารางหลัก
#define HK_O2_20_LEN      8       // เฟรม 0x20 ยาว 8 ไบต์พอดี
#define HK_O2_D0_MIN_LEN  18      // เฟรม 0xD0 ต้องยาว >= 18 ไบต์

// ลำดับค้นหาตารางหลักของรุ่น GIORNO+/LEAD (HK_MAIN_ORDER_OTHER ในเอกสาร)
static const uint8_t HK_MAIN_ORDER_GIORNO[4] = {HK_T_11, HK_T_10, HK_T_17, HK_T_13};

struct HkMain {
  uint16_t rpm = 0;
  uint8_t  tpsX = 0;          // D7 ดิบ
  float    tpsPct = 0;        // D7 x 0.5 (จำกัดที่ 100)
  float    tpsV = 0;          // D6 / 255 x 5  (เกจในเอกสารไม่ใช้ไบต์นี้ ; เก็บไว้ให้ตรงกับ Ting เดิม)
  bool     hasTemp = false;  float tempC = 0;
  bool     hasIat = false;   float iatC = 0;
  bool     hasMap = false;   float mapKpa = 0;
  float    batt = 0;
  bool     hasSpeed = false; float speed = 0;
  bool     longFormD9 = false;   // D9 != FF  (ใช้เลือกตาราง O2 : 0x17 + D9 != FF -> 0x20)
};

// เฟรมตอบถูกต้องเมื่อ: addr 0x02, len(D1) เท่ากับความยาวจริง, service 0x71, เลขตารางตรง, ผลรวมทั้งเฟรม = 0 (mod 256)
static inline bool hkFrameOk(const uint8_t* f, size_t n, uint8_t tbl) {
  if (n < 5 || f[0] != 0x02 || f[1] != n || f[2] != 0x71 || f[3] != tbl) return false;
  uint8_t s = 0;
  for (size_t i = 0; i < n; i++) s = (uint8_t)(s + f[i]);
  return s == 0;
}

// ถอดตารางหลัก  (tbl = 0x11 / 0x10 / 0x17 / 0x13)  คืน false ถ้าเฟรมสั้นเกินไป
static inline bool hkDecodeMain(const uint8_t* D, size_t n, uint8_t tbl, HkMain& o) {
  if (n < HK_MAIN_MIN_LEN) return false;
  o = HkMain();
  o.rpm    = (uint16_t)(((uint16_t)D[4] << 8) | D[5]);
  o.tpsX   = D[7];
  o.tpsPct = D[7] * 0.5f; if (o.tpsPct > 100.0f) o.tpsPct = 100.0f;
  o.tpsV   = D[6] / 255.0f * 5.0f;
  o.longFormD9 = D[9] != 0xFF;

  if (tbl == HK_T_11 || tbl == HK_T_10) {                 // เลย์เอาต์ 0x11 / 0x10   (23 ไบต์ในเอกสาร ; ขั้นต่ำ 19)
    if (D[9]  != 0xFF) { o.hasTemp = true; o.tempC = (float)((int)D[9] - 40); }
    if (D[11] != 0xFF) { o.hasIat  = true; o.iatC  = (float)((int)D[11] - 40); }
    if (D[13] != 0xFF) { o.hasMap  = true; o.mapKpa = (float)D[13]; }
    o.batt = D[16] / 10.0f;
    o.hasSpeed = true; o.speed = (float)D[17];
  } else if (D[9] != 0xFF) {                              // 0x17 / 0x13 แบบปกติ (D9 != FF)
    o.hasTemp = true; o.tempC = (float)((int)D[9] - 40);
    if (D[11] != 0xFF) { o.hasIat = true; o.iatC = (float)((int)D[11] - 40); }
    if (D[13] != 0xFF) { o.hasMap = true; o.mapKpa = (float)D[13]; }
    o.batt = D[14] / 10.0f;                               // ไม่มีความเร็ว
  } else {                                                // 0x17 / 0x13 แบบสั้น (D9 = FF) : อุณหภูมิย้ายไป D13
    if (D[13] != 0xFF) { o.hasTemp = true; o.tempC = (float)((int)D[13] - 40); }
    o.batt = D[14] / 10.0f;                               // ไม่มี IAT / MAP
    if (n >= 21) { o.hasSpeed = true; o.speed = (float)D[19]; }   // ความเร็ว D19 เฉพาะเมื่อข้อมูลมากกว่า 15 ไบต์ (เฟรม >= 21)
  }
  return true;
}

// O2 ตาราง 0x20 : เฟรม 8 ไบต์พอดี, D4 = FF -> ไม่มีเซนเซอร์, โวลต์ = D4 / 256, D5 = fuel trim (0x80 = 0 %)
static inline bool hkDecodeO2_20(const uint8_t* D, size_t n, float& volts, uint8_t& trimRaw) {
  if (n != HK_O2_20_LEN || D[4] == 0xFF) return false;
  volts = D[4] / 256.0f; trimRaw = D[5];
  return true;
}

// O2 ตาราง 0xD0 : เฟรมยาว >= 18, โวลต์ = D16 x 1.25 / 255
static inline bool hkDecodeO2_D0(const uint8_t* D, size_t n, float& volts) {
  if (n < HK_O2_D0_MIN_LEN) return false;
  volts = D[16] * 1.25f / 255.0f;
  return true;
}
