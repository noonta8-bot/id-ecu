#pragma once
#include <Arduino.h>

// ข้อมูลเครื่องยนต์ที่แปลงเป็นค่าจริงแล้วทั้งหมด
struct EcuData {
  // TABLE 17
  uint16_t rpm = 0;
  float tpsV = 0;        // V
  float tpsPct = 0;      // X*0.5  (0-72.5)
  float tps100 = 0;      // สเกล 100%
  uint16_t tpsRaw = 0;   // 0-1024
  float eotV = 0;        // V
  float eotC = 0;        // C
  float batt = 0;        // V
  float injMs = 0;       // ms
  float injDuty = 0;     // %
  float spark = 0;       // deg TDC
  float ltft = 1.0f;     // ratio
  uint8_t mode = 0;      // MMODE
  // TABLE 20
  float o2V = 0;         // V
  float afr = 0;         // AF (จากตาราง Lookup)
  float stft = 1.0f;
  // TABLE D1
  bool neutral = false;
  bool scsOn = false;
  bool pump = false;
  // อื่นๆ
  uint8_t idRaw[5] = {0, 0, 0, 0, 0}; bool hasId = false;   // รหัสกล่อง ECU 5 ไบต์ (ตอบ 72 05 71 00 18 : D4..D8) ; ชื่อดูจาก ecuIdText()
  uint8_t flashCount = 0; bool hasFlash = false;
  // ความเร็ว (km/h): ยังไม่มีไบต์ความเร็วใน TABLE ที่อ่านอยู่ -> hasSpeed=false จะแสดง "--" (โหมด DEMO จำลองให้)
  float speed = 0; bool hasSpeed = false;
  // IAT / MAP : ยังไม่ได้ map ไบต์จาก ECU -> hasIat/hasMap=false แสดง "--" (โหมด DEMO จำลองให้)
  float iatC = 0, mapKpa = 0; bool hasIat = false, hasMap = false;
  uint32_t seq = 0;      // เพิ่มทุกครั้งที่ได้ข้อมูลชุดใหม่จาก ECU (ใช้บันทึกตาราง MAP ตามอัตราจริง)
};

// โปรไฟล์รุ่นรถ (กำหนดวิธีอ่านอุณหภูมิเครื่องยนต์ ECT ซึ่งแต่ละรุ่นใช้ไบต์ไม่เหมือนกัน)
//   VEH_MANUAL   : รุ่นเกียร์ (เดิม)   ECT = ไบต์ 0x09 - 40            (rx[14])
//   VEH_AUTO     : รุ่นออโต้ Giorno    ECT = ไบต์ 0x08 x 0.5           (rx[13]) ตามแดชบอร์ดใน Giorno.xml
//   VEH_AUTO_CTS : รุ่นออโต้ (ทางเลือก) ECT = ไบต์ 0x08 -> ตาราง CTS ใน Giorno.xml (แรงดันเซ็นเซอร์ -> C)
//   VEH_WAVE     : รุ่นเวฟ (ค่าเริ่มต้น)  ECT = ไบต์ 0x09 - 40 + ECT_OFFSET_C   ตรงกับ TunerPro (ADX ช่อง ECT(C) สูตร X-40)
//   VEH_PCX      : รุ่น PCX (แยกจากเวฟ)  ECT = ไบต์ 0x09 - 40 + ECT_OFFSET_PCX_C   ตามไฟล์ ADX ของช่างชาญ (EOT-C สูตร X-40)
//   VEH_GIORNO   : Giorno+ (ใหม่)  อ่านตารางตามเอกสาร REDLINE : ลอง 0x11 -> 0x10 -> 0x17 -> 0x13, O2 จาก 0xD0 (หรือ 0x20 ถ้า 0x17 ยาว) ; ถอดค่าใน src/hk_decode.h ; ECT ชดเชยที่ ECT_OFFSET_GIORNO_C
//   VEH_LEAD     : Lead (ใหม่)     ใช้ตัวถอดชุดเดียวกับ GIORNO+ แต่แยกรุ่น/แยกค่าชดเชย ECT_OFFSET_LEAD_C
//   VEH_DETECT   : ตรวจจับเอง (ไม่ต้องเลือกรุ่น) ต่อ ECU แล้วดูว่าตอบตารางแบบไหน -> เลือกวิธีอ่านให้ ; ดู detectConnect() ใน ecu.cpp
//   (เลข 0-4 เดิมไม่เปลี่ยน -> ค่ารุ่นที่เซฟไว้ในเกจ/แอปยังตรงเดิม ; เวฟ/PCX ไม่ถูกแตะ)
enum VehProfile : uint8_t { VEH_MANUAL = 0, VEH_AUTO = 1, VEH_AUTO_CTS = 2, VEH_WAVE = 3, VEH_PCX = 4, VEH_GIORNO = 5, VEH_LEAD = 6, VEH_DETECT = 7, VEH_COUNT };
void    ecuSetProfile(uint8_t p);
uint8_t ecuProfile();
uint8_t ecuEffectiveProfile();   // รุ่นที่ใช้อ่านจริง (ถ้าเลือก VEH_DETECT = รุ่นที่ตรวจเจอตอนต่อ ECU ติดล่าสุด)

enum EcuState : uint8_t { ECU_OFF, ECU_CONNECTING, ECU_ONLINE, ECU_DEMO };
enum CmdResult : int8_t { CMD_NONE = 0, CMD_PENDING, CMD_OK, CMD_FAIL };

struct DtcList { uint8_t count = 0; uint16_t code[18] = {0}; };
struct DtcInfo { bool valid = false; DtcList cur; DtcList hist; };

void     ecuBegin();                       // สร้าง task อ่าน ECU (core 0)
void     ecuGet(EcuData& out);
EcuState ecuState();
void     ecuSetEnabled(bool en);
bool     ecuEnabled();
void     ecuSetDemo(bool on);
bool     ecuDemo();
void     ecuReconnect();

void     ecuReadDtc();
void     ecuClearDtc();
void     ecuResetEcu();
void     ecuGetDtc(DtcInfo& out);
CmdResult ecuDtcStatus();
CmdResult ecuClearStatus();
CmdResult ecuResetStatus();

float    ecuRateHz();
uint32_t ecuErrors();

void        dtcFormat(uint16_t v, char* codeOut /*>=8*/, const char** descOut);
// รหัสกล่อง ECU -> ข้อความ : เจอในตาราง (src/ecu_ids.h) = เลขชิ้นส่วน เช่น 38770-K26-B02 ; ไม่เจอ = "ID 0102130D01" ; ยังไม่อ่าน = "--"
const char* ecuIdText(const EcuData& d, char* buf, size_t n);
const char* ecuIdHex(const EcuData& d, char* buf, size_t n);   // รหัส 5 ไบต์เป็น hex เช่น 0102130D01
