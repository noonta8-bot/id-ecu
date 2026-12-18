// ทดสอบตัวถอด GIORNO+/LEAD ด้วยเฟรมตัวอย่างจากเอกสาร REDLINE  (g++ -std=gnu++17 -I src tools/hk_test/hk_test.cpp && ./a.out)
#include "hk_decode.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <initializer_list>
#include <utility>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static bool near(float a, float b, float t = 0.01f) { return fabsf(a - b) <= t; }

// สร้างเฟรมตอบ: 02 <len> 71 <tbl> <data...> <cs>
static size_t mk(uint8_t* f, size_t len, uint8_t tbl, std::initializer_list<std::pair<int,int>> set) {
  memset(f, 0, len); f[0] = 0x02; f[1] = (uint8_t)len; f[2] = 0x71; f[3] = tbl;
  for (auto& p : set) f[p.first] = (uint8_t)p.second;
  uint8_t s = 0; for (size_t i = 0; i < len - 1; i++) s = (uint8_t)(s + f[i]);
  f[len - 1] = (uint8_t)(0x100 - s);
  return len;
}
int main() {
  uint8_t f[48]; HkMain m;

  // 0x17 แบบปกติ 19 ไบต์ : 1500 rpm, TPS 30%, 90C, IAT 32C, 12.5 V
  size_t n = mk(f, 19, 0x17, {{4,0x05},{5,0xDC},{7,0x3C},{9,0x82},{11,0x48},{13,0xFF},{14,0x7D}});
  CHECK(hkFrameOk(f, n, 0x17)); CHECK(!hkFrameOk(f, n, 0x11));
  CHECK(hkDecodeMain(f, n, 0x17, m));
  CHECK(m.rpm == 1500 && near(m.tpsPct, 30) && m.hasTemp && near(m.tempC, 90) && m.hasIat && near(m.iatC, 32) && !m.hasMap && near(m.batt, 12.5f) && !m.hasSpeed);

  // 0x17 D9 = FF, D13 = 82 : 90C ไม่มี IAT/MAP/ความเร็ว
  n = mk(f, 19, 0x17, {{4,0x05},{5,0xDC},{7,0x3C},{9,0xFF},{13,0x82},{14,0x7D}});
  CHECK(hkDecodeMain(f, n, 0x17, m));
  CHECK(m.hasTemp && near(m.tempC, 90) && !m.hasIat && !m.hasMap && !m.hasSpeed && near(m.batt, 12.5f));
  // ...ถ้าเฟรมยาว 21 มี D19 = ความเร็ว
  n = mk(f, 21, 0x17, {{9,0xFF},{13,0x82},{14,0x7D},{19,0x2A}});
  CHECK(hkDecodeMain(f, n, 0x17, m)); CHECK(m.hasSpeed && near(m.speed, 42));

  // 0x11 23 ไบต์ : 3000 rpm, TPS 20%, 90C, IAT 35C, MAP 65 kPa, 13.9 V, 42 km/h
  n = mk(f, 23, 0x11, {{4,0x0B},{5,0xB8},{7,0x28},{9,0x82},{11,0x4B},{13,0x41},{16,0x8B},{17,0x2A}});
  CHECK(hkFrameOk(f, n, 0x11)); CHECK(hkDecodeMain(f, n, 0x11, m));
  CHECK(m.rpm == 3000 && near(m.tpsPct, 20) && near(m.tempC, 90) && near(m.iatC, 35) && m.hasMap && near(m.mapKpa, 65) && near(m.batt, 13.9f) && m.hasSpeed && near(m.speed, 42));
  // 0x10 ใช้เลย์เอาต์เดียวกับ 0x11
  n = mk(f, 23, 0x10, {{4,0x0B},{5,0xB8},{7,0x28},{9,0x82},{11,0x4B},{13,0x41},{16,0x8B},{17,0x2A}});
  CHECK(hkDecodeMain(f, n, 0x10, m) && near(m.mapKpa, 65) && near(m.speed, 42));
  // FF = ไม่มีเซนเซอร์ (ต้องไม่กลายเป็น 215 C)
  n = mk(f, 23, 0x11, {{9,0xFF},{11,0xFF},{13,0xFF},{16,0x8B},{17,0x00}});
  CHECK(hkDecodeMain(f, n, 0x11, m) && !m.hasTemp && !m.hasIat && !m.hasMap);

  // ผิดรูป: สั้นเกิน / เช็กซัมผิด / len ไม่ตรง
  n = mk(f, 18, 0x11, {}); CHECK(!hkDecodeMain(f, n, 0x11, m));
  n = mk(f, 23, 0x11, {}); f[10] ^= 1; CHECK(!hkFrameOk(f, n, 0x11));
  n = mk(f, 23, 0x11, {}); CHECK(!hkFrameOk(f, n - 1, 0x11));

  // Wave 100i เฟรมจริงจากเอกสาร (0x17 ยาว 24 ไบต์) : 1262 rpm, TPS 0, 108C, 11.6 V, ไม่มี IAT/MAP/ความเร็ว
  const uint8_t wave[24] = {0x02,0x18,0x71,0x17,0x04,0xEE,0x18,0x00,0x1D,0x94,0xFF,0xFF,0xFF,0xFF,0x74,0x02,0x13,0x8E,0x60,0x00,0x00,0x00,0x00,0x30};
  CHECK(hkFrameOk(wave, 24, 0x17)); CHECK(hkDecodeMain(wave, 24, 0x17, m));
  CHECK(m.rpm == 1262 && near(m.tpsPct, 0) && near(m.tempC, 108) && !m.hasIat && !m.hasMap && near(m.batt, 11.6f) && m.longFormD9);

  // O2 0x20 (เฟรมจริงสองฝั่ง) : 0xC3 -> 0.76 V, 0x12 -> 0.07 V ; D5 0x80 = trim 0
  float v; uint8_t t;
  const uint8_t o1[8] = {0x02,0x08,0x71,0x20,0xC3,0x80,0x00,0x22}, o2[8] = {0x02,0x08,0x71,0x20,0x12,0x80,0x00,0xD3};
  CHECK(hkFrameOk(o1, 8, 0x20) && hkFrameOk(o2, 8, 0x20));
  CHECK(hkDecodeO2_20(o1, 8, v, t) && near(v, 0.76f) && t == 0x80);
  CHECK(hkDecodeO2_20(o2, 8, v, t) && near(v, 0.07f));
  CHECK(!hkDecodeO2_20(o1, 9, v, t));
  // O2 0xD0 : D16 = 5C -> 0.45 V
  n = mk(f, 18, 0xD0, {{16,0x5C}}); CHECK(hkFrameOk(f, n, 0xD0) && hkDecodeO2_D0(f, n, v) && near(v, 0.45f, 0.01f));
  n = mk(f, 17, 0xD0, {}); CHECK(!hkDecodeO2_D0(f, n, v));

  printf(fails ? "\n%d FAILED\n" : "ALL PASS\n", fails);
  return fails ? 1 : 0;
}
