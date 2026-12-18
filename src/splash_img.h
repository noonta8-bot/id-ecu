#pragma once
#include <Arduino.h>

// ============================================================
//  โลโก้หน้าบูตที่ผู้ใช้ตั้งเองผ่านแอป (เก็บใน LittleFS : /splash.bin)
//  ภาพ 160x120 แบบจานสี 256 สี (palette RGB565) แล้วเกจขยาย 2 เท่าเต็มจอ 320x240 ตอนบูต
//  ข้อมูลที่แอปส่งมา (SPL_DATA_BYTES) = จานสี 256 x 2 ไบต์ (little-endian RGB565) + ดัชนีสี 160*120 ไบต์
//  ทำไมไม่เก็บ RGB565 เต็ม : พาร์ทิชัน LittleFS มีแค่ 64 KB และต้องแบ่งให้ตาราง AFR (~11 KB) ด้วย
//  ขั้นตอนส่ง (ดู mobile.cpp คำสั่ง "I"):  I b <ขนาด> -> ส่งชิ้นไบนารี (ble.cpp, หัว 0xB1) -> I e <ผลรวมไบต์>
// ============================================================
constexpr int      SPL_W = 160;
constexpr int      SPL_H = 120;
constexpr uint32_t SPL_DATA_BYTES = 512 + (uint32_t)SPL_W * SPL_H;     // 19712
#define SPLASH_IMG_FILE "/splash.bin"

struct __attribute__((packed)) SplHdr {
  char     magic[4];      // "NSPL"
  uint8_t  ver;           // 1
  uint8_t  flags;
  uint16_t w, h;
  uint16_t pad;
  uint32_t sum;           // ผลรวมไบต์ของข้อมูล (ไว้ตรวจ)
};                        // 16 ไบต์

bool splashImgExists();                                        // มีโลโก้ที่ตั้งเองและไฟล์ถูกต้อง (จำค่าไว้ ไม่เปิดไฟล์ทุกครั้ง)
bool splashImgBegin(uint32_t size);                            // เริ่มรับภาพ : จองบัฟเฟอร์ (false = ขนาดไม่ตรง/หน่วยความจำไม่พอ)
bool splashImgChunk(uint32_t off, const uint8_t* d, size_t n); // รับชิ้นข้อมูลที่ตำแหน่ง off (เรียกจากเธรด BLE ได้)
int  splashImgEnd(uint32_t sum);                               // ตรวจผลรวม + เขียนไฟล์ : 0 = สำเร็จ, 1 = ยังไม่ได้เริ่ม, 2 = ผลรวมไม่ตรง (ข้อมูลขาด), 3 = เขียนไฟล์ไม่สำเร็จ
void splashImgAbort();                                         // ทิ้งภาพที่รับค้างอยู่ (ตอนหลุดการเชื่อมต่อ)
bool splashImgDelete();                                        // ลบโลโก้ที่ตั้งเอง -> กลับไปใช้ภาพในเฟิร์มแวร์
