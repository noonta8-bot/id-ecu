#pragma once
// ============================================================
//  ข้อมูลเฟิร์มแวร์ (รุ่นบอร์ด / ไดร์เวอร์จอ / เวอร์ชัน)
//  ค่า FW_ENV / FW_LCD / FW_BOARD / FW_CHIP ถูกกำหนดจาก build_flags ของแต่ละ env ใน platformio.ini
//  ระบบ OTA ใช้ป้ายนี้ตรวจว่าไฟล์ .bin ตรงกับรุ่นจอของเกจหรือไม่ ก่อนเขียนทับ
// ============================================================
#define FW_VERSION "1.3.9"          // เพิ่มเลขนี้ทุกครั้งที่ปล่อยเฟิร์มแวร์ใหม่
#ifndef FW_ENV
#define FW_ENV "cyd"                // ชื่อ env ของ PlatformIO (cyd / cyd_ili)
#endif
#ifndef FW_LCD
#define FW_LCD "ST7789"             // ไดร์เวอร์จอที่คอมไพล์เข้าไป
#endif
#ifndef FW_BOARD
#define FW_BOARD "ESP32-2432S028R"  // รุ่นบอร์ด (CYD)
#endif
#ifndef FW_CHIP
#define FW_CHIP "ESP32"             // ชิป (OTA ไม่ยอมรับไฟล์ของชิปอื่น)
#endif

extern const char FW_TAG[];         // ป้ายที่ฝังในไฟล์ .bin (ดู src/ota.cpp)
