#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "mirror.h"
#include "ecu.h"

extern MirrorTFT tft;      // = TFT_eSPI (ไม่มีการส่งภาพไปมือถืออีกแล้ว)

void uiBegin();                      // init จอ + โหลดค่าที่บันทึก + splash (NUI ssk Remap)
void uiLoop(uint32_t now);           // เรียกทุก loop (คุมเฟรมเรตภายใน)
void uiTap(int x, int y);
// ปัด: dx,dy = ระยะที่ปัด, x0,y0 = จุดเริ่มแตะ (หน้า MAP ใช้ปัดเลื่อนตาราง, หน้าอื่นใช้เปลี่ยนหน้า)
void uiSwipe(int dx, int dy, int x0, int y0);
void uiForceRedraw();                // วาดหน้าปัจจุบันซ้ำทั้งหน้า (ใช้ตอนมือถือเพิ่งต่อ เพื่อให้ได้ภาพครบ)

// ---- สำหรับแอปมือถือ (mobile.cpp) : อ่าน/ตั้งค่าของเกจ โดยไม่ต้องวาดภาพ ----
struct UiInfo {
  uint8_t  bri, lang, spdSrc, tempC;
  uint16_t shiftRpm;
  bool     tempOn, shiftOn, rec, bounce, tempAct, shiftAct;
};
void uiGetInfo(UiInfo& o);                       // อ่านค่าตั้งค่า/สถานะเตือนปัจจุบัน (เรียกจาก task ไหนก็ได้)
// ตั้งค่าจากมือถือ (เรียกจาก loop() เท่านั้น) key: bri lang veh demo ecu tOn tC sOn sR rec spd mc(ล้างแมพ) ms(เซฟแมพ)
void uiRemoteSet(const char* key, int val);
