#pragma once
#include <Arduino.h>

// ============================================================
//  ROM : "ดูด" (อ่านรอมจาก ECU เก็บลงเกจ) และ "อัด" (เขียนไฟล์ที่ส่งมาทาง BLE เข้า ECU)
//  โปรโตคอลพอร์ตจาก HondaECU 3.3.0 (Ryan Hope) ผ่านโปรเจกต์ TunerPro-HondaECU  — GNU GPL v3
//  รองรับเฉพาะรอม 64 KB ที่ Start Offset 0x8000 (เช่น CRF110F / MSX125 รุ่น 64 KB)
//
//  พาร์ทิชันข้อมูล "rom" 384 KB แบ่งเป็นช่องละ 64 KB (ใช้ 5 ช่อง)
//    ช่อง 0 = ไฟล์ที่ดูดจาก ECU ล่าสุด (สำรองอัตโนมัติ)   ช่อง 1-4 = ไฟล์ของผู้ใช้ (ส่งจากแอป หรือสำเนาของที่ดูดมา)
//  การเขียน ECU ทำจากช่องที่เลือกในเกจเอง จึงไม่พึ่งสัญญาณ BLE ระหว่างแฟลช
//
//  ชิ้นไฟล์ไบนารีจากแอป (BLE RX) : [0xB2][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...]  ส่งเรียงตำแหน่ง
//  เกจส่งไฟล์สำรองกลับ (BLE TX)   : ข้อความ [0x02][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...]
// ============================================================
#ifndef ROM_SIZE
#define ROM_SIZE        0x10000u      // 64 KB เท่านั้น
#endif
#ifndef ROM_START_ADDR
#define ROM_START_ADDR  0x8000u       // Start Offset บนกล่อง
#endif
#define ROM_MIN_BATT_V  11.9f         // แบตรถต่ำกว่านี้ (หรืออ่านแบตไม่ได้) = ห้ามดูด/อัด
#define ROM_NSLOT       5             // ช่อง 0 = ไฟล์สำรองที่ดูดจาก ECU ล่าสุด (อัตโนมัติ) ; ช่อง 1-4 = ไฟล์ของผู้ใช้
#define ROM_CHUNK_TAG   0xB2
#define ROM_DL_TAG      0x02

enum RomPhase : uint8_t {
  ROM_IDLE = 0, ROM_WAIT_ECU, ROM_READ, ROM_WAIT_ERASE, ROM_ERASE, ROM_WRITE, ROM_POST, ROM_DONE, ROM_FAIL
};
enum RomErr : uint8_t {
  ROME_NONE = 0, ROME_NO_ECU, ROME_NOT_SECURE, ROME_READ, ROME_ERASE, ROME_WRITE, ROME_POST,
  ROME_CANCEL, ROME_PARAM, ROME_NO_BACKUP, ROME_BAD_FILE, ROME_FLASH, ROME_LOW_BATT, ROME_STILL_SECURE
};
struct RomStatus {
  uint8_t phase;      // RomPhase
  uint8_t pct;        // 0-100
  uint8_t err;        // RomErr (ใช้เมื่อ phase = ROM_FAIL)
  uint8_t ecu;        // สถานะ ECU ที่ตรวจเจอล่าสุด (0 ปิด/ไม่ตอบ 1 ไม่รู้ 2 ปกติ 3 FLASH 4 SECURE 5 RECOVER_OLD 6 RECOVER_NEW)
  uint8_t bak;        // 1 = มีไฟล์สำรองที่ดูดครบ 64 KB แล้ว (ช่อง 0)
  uint8_t bakGood;    // 1 = ไฟล์สำรองผลรวมเช็คซัมถูกต้อง
  uint8_t slots;      // บิต n = ช่อง n มีไฟล์ที่ตรวจผ่านแล้ว (n = 0-4)
  uint8_t wait;       // วินาทีที่เหลือก่อนลบ (ROM_WAIT_ERASE)
  uint32_t bakCrc;    // CRC32 ไฟล์สำรอง
  uint32_t bytes;     // จำนวนไบต์ที่ดูด/อัดไปแล้วจริง (0-64 KB) ในงานล่าสุด
  uint32_t total;     // จำนวนไบต์ที่ต้องส่งจริงในงานนี้ (อัดแบบข้ามบล็อกว่าง = น้อยกว่า 64 KB)
  uint32_t elapsed;   // วินาทีที่ใช้ในงานล่าสุด (ขณะทำงาน = เดินอยู่ ; จบแล้ว = เวลารวมที่ค้างไว้)
  uint32_t bps;       // ความเร็วจริง ไบต์/วินาที (วัดจากเวลาจริง เฉลี่ยต่อเนื่อง ; ท้ายงาน = เฉลี่ยทั้งงาน)
  uint8_t  mode;      // งานล่าสุด : 0 ยังไม่เคย, 1 ดูด, 2 อัด
  uint8_t  slot;      // ช่องที่ใช้อัด (mode = 2)
  uint8_t  wpend;     // 1 = การอัดครั้งก่อนเริ่มลบ ECU แล้วแต่ไม่สำเร็จ -> ต้องอัดซ้ำ (จำข้ามการรีบูตเกจ)
  uint8_t  wslot;     // ช่องที่อัดค้างอยู่ (เมื่อ wpend = 1)
  uint8_t  rec;       // 1 = งานอัดปัจจุบัน/ล่าสุดเป็นโหมดกู้คืน (Recovery)
};
struct RomSlot {
  uint8_t  ok;        // 1 = มีไฟล์ที่ตรวจผ่านแล้ว
  uint8_t  good;      // 1 = ผลรวมเช็คซัม Honda = 0 (เขียนเข้า ECU ได้)
  uint8_t  src;       // 0 = ส่งมาจากแอป, 1 = ดูดจาก ECU
  uint32_t crc;       // CRC32 ทั้งไฟล์
  char     label[16]; // ชื่อ (ASCII)
};

void     romBegin();                                   // เรียกใน setup(): หาพาร์ทิชัน + โหลดสถานะไฟล์สำรอง
RomStatus romStatus();
bool     romBusy();                                    // มีงานอ่าน/เขียนรออยู่หรือกำลังทำ

// ---- ไฟล์ที่แอปส่งมา (ช่อง 1-4) ----
bool romUpBegin(uint8_t slot, uint32_t size);                        // ลบช่อง 1 (ใช้เวลา ~0.5 วินาที) ; เรียกจาก task เครือข่ายเท่านั้น
bool romUpChunk(uint32_t off, const uint8_t* d, size_t n);   // เรียกจาก callback BLE ; ต้องส่งเรียงตำแหน่ง
int  romUpEnd(uint32_t crc32);                         // 0 = ผ่าน, 1 = ไม่ได้เปิดรับ, 2 = CRC ไม่ตรง/ไฟล์ไม่ครบ, 3 = เช็คซัม Honda ของไฟล์ไม่ถูกต้อง

// ---- งานกับ ECU (ทำใน task ECU) ----
bool romReadReq(const uint8_t* pw14, uint8_t copyTo);                  // ดูด (เก็บช่อง 0) ; pw14 = รหัสผ่าน 14 ไบต์ หรือ nullptr ; copyTo = 1-4 คัดลอกไปช่องนั้นด้วย (0 = ไม่คัดลอก)
bool romRecoverReq(uint8_t slot, uint32_t fileCrc);                // โหมดกู้คืน : อัดไฟล์ในช่องเข้า ECU ที่ตายแล้ว (ไม่ต้องให้ ECU ออนไลน์ก่อน, รอ ECU ได้ 5 นาที ระหว่างนั้นปิด-เปิดกุญแจได้) ; ใช้ลำดับเดียวกับอัดปกติ
bool romWriteReq(uint8_t slot, uint32_t fileCrc);                  // อัด ; ต้องมีไฟล์สำรอง + ไฟล์ที่ส่งมาตรวจผ่าน + CRC ตรงกัน
void romCancel();                                      // ยกเลิกได้จนถึงก่อนเริ่มลบ ECU เท่านั้น
bool romWants();                                       // task ECU เรียก: มีงานรอไหม
void romRun();                                         // task ECU เรียก: ทำงานจนจบ (บล็อก)

// ---- ดึงไฟล์สำรองกลับไปแอป ----
bool   romSlotInfo(uint8_t slot, RomSlot* out);
bool   romSetLabel(uint8_t slot, const char* label);       // ASCII [A-Za-z0-9 _.-] ยาวไม่เกิน 15 ; ตัวอื่นแทนด้วย _
bool   romDelete(uint8_t slot);                            // ลบไฟล์ในช่อง 1-4 (ทำเครื่องหมายว่าว่าง)
size_t romDumpRead(uint8_t slot, uint32_t off, uint8_t* out, size_t n);   // อ่านไฟล์ในช่อง
