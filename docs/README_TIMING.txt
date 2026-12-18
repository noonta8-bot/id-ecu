หน้า "จับเวลาระยะทาง" ของเกจ — ทำตามภาพ NuiProject (จอ 320x240 แนวนอน)
==========================================================================

ไฟล์ที่เพิ่ม (ทั้งหมดอยู่ใน include/)
  timing_ui.h      โค้ดหน้าจับเวลา: ตรรกะนับเวลา + วาดเข็ม/ตัวเลข/แท็บ/ปุ่ม + รับทัช
  timing_bg.h      พื้นหลังสำเร็จรูป 320x240 (ได้จากภาพต้นแบบ ลบส่วนที่ขยับออกแล้ว)   ~150 KB flash
  timing_atlas.h   ฟอนต์ตัวเลข/7-segment/สไปรต์ปุ่ม+แท็บที่เลือก                    ~160 KB flash
  (config.h        เพิ่มค่าปรับแต่ง TIMING_* ท้ายไฟล์)
  tools/timing/    สคริปต์สร้างภาพใหม่ + โปรแกรมจำลองบนคอม (preview.cpp)

วิธีต่อเข้ากับหน้าจอเกจ (include timing_ui.h ใน .cpp เพียงไฟล์เดียว)
------------------------------------------------------------------
  #include "timing_ui.h"
  static nuitime::TimingUI g_timing;                       // ใช้ RAM ~26 KB

  // ฟังก์ชันส่งภาพขึ้นจอ — ตัวอย่างสำหรับ TFT_eSPI (ถ้าใช้ LovyanGFX ใช้ tft.pushImage(x,y,w,h,px) ตรง ๆ)
  static void timingPush(int16_t x,int16_t y,int16_t w,int16_t h,const uint16_t* px,void*){
    tft.setSwapBytes(true);  tft.pushImage(x,y,w,h,(uint16_t*)px);
  }

  void timingPageEnter(){ g_timing.begin(timingPush,nullptr); g_timing.enter(); }   // ตอนสลับเข้าหน้านี้

  void timingPageLoop(){                                                            // เรียกทุกเฟรม (FRAME_MS)
    EcuData d; ecuGet(d);
    nuitime::TimingIn in;
    in.rpm=d.rpm;  in.tps=d.tpsPct;  in.afr=d.afr;          // tpsPct = 0..72.5
    in.speedKmh = gpsSpeedKmh();   in.sats = gpsSats();   in.gpsFix = gpsHasFix();   // <- แทนด้วยฟังก์ชัน GPS จริงของโปรเจกต์
    g_timing.update(in, millis());
  }

  // ในตัวจัดการทัชของหน้า (x,y = พิกัดจอ 0..319 / 0..239 หลังแปลงทัชแล้ว)
  //   nuitime::Action a = g_timing.touch(x,y);   // A_TAB / A_START / A_STOP / A_RESET / A_NONE

วิธีทำงาน
  แตะ 210m/420m/840m/1000m = เลือกระยะ  |  แตะ START = ปุ่มเป็น READY (เหลือง) รอออกตัว
  ความเร็ว GPS >= TIMING_LAUNCH_KMH (2 กม./ชม.) -> เริ่มนับเวลา ปุ่มเป็น STOP (แดง) ช่อง "ระยะทาง" นับระยะที่วิ่งแล้ว
  ครบระยะ -> หยุดเวลา (คำนวณจุดตัดเส้นพอดีระหว่างเฟรม) ค้างผลไว้  |  RESET = ล้างทุกอย่าง
  อ่านผลจากโค้ดได้: g_timing.finished(), g_timing.elapsedSec(), g_timing.distance()

หมายเหตุ
  - เวลานับด้วยการอินทิเกรตความเร็ว GPS ต่อเฟรม ความแม่นขึ้นกับความถี่ GPS (แนะนำ 10 Hz ตามที่ตั้งไว้ใน config.h)
  - ใน zip ที่ส่งมามีแค่ ecu.cpp / ecu.h / config.h จึงยังไม่ได้ผูกเข้ากับระบบหน้าจอ/ทัชเดิม — ส่งโปรเจกต์เต็มมาจะผูกให้

--- บีบภาพให้พอดี flash (v1.3.4) ---
GitHub build ครั้งแรกล้มเพราะโปรแกรมใหญ่ 2,071,301 ไบต์ เกินช่องแอป 1,835,008 ไบต์ -> ภาพพื้นหลังเต็มจอ 3 ภาพ (HOME_BG, TIMING_BG, SPLASH_CUSTOM) และสีของฟอนต์/ปุ่มในหน้าจับเวลา
ถูกเปลี่ยนจาก RGB565 เต็ม เป็น "ดัชนี 256 สี + จานสี" (ประหยัดรวมประมาณ 278 KB) ด้วย tools/pack_pal.py
ถ้าสร้างภาพใหม่ด้วย tools/timing/gen_*.py / make_home_bg.py / img2splash.py (ได้ไฟล์แบบเต็มสี) ให้รัน  python3 tools/pack_pal.py [ภาพบูต.jpg]  ต่ออีกครั้งก่อน build
