# วิธีทำไฟล์ .bin (เฟิร์มแวร์เกจ) และแอป Android (.apk) ผ่าน GitHub

## 0) อัปโหลดโปรเจกต์ขึ้น GitHub (ทำครั้งเดียว / ทุกครั้งที่มีไฟล์ใหม่)
1. แตก `Ting_final.zip` ได้โฟลเดอร์ `Ting`
2. github.com -> repository ของคุณ -> **Add file -> Upload files**
3. ลากไฟล์/โฟลเดอร์ **ที่อยู่ข้างใน** `Ting` ทั้งหมดขึ้นไป (วางทับของเดิม) รวมโฟลเดอร์ `.github`
   - ถ้าลาก `.github` ไม่ติด: Add file -> Create new file -> ตั้งชื่อ `.github/workflows/firmware.yml` แล้ววางเนื้อหาจากไฟล์เดียวกัน (ทำเช่นเดียวกับ `android.yml`)
4. กด **Commit changes**

## 1) ทำไฟล์ .bin (เฟิร์มแวร์เกจ)
1. แท็บ **Actions** -> **Build Firmware** -> **Run workflow** (ถ้า Commit แล้วมันรันเองอยู่แล้ว ไม่ต้องกดซ้ำ) รอ ~10 นาที
2. เปิดงานที่ขึ้นเครื่องหมายถูกเขียว -> ท้ายหน้า Artifacts โหลด
   - **firmware-cyd**  (จอ ST7789 - ลองตัวนี้ก่อน) หรือ
   - **firmware-cyd_ili** (จอ ILI9341 - ถ้าตัวแรกจอขาว/สีเพี้ยน)
3. แตก zip จะได้ `merged.bin` (ใช้ตัวนี้ตัวเดียว)

## 2) อัปโหลด .bin เข้าบอร์ด
1. ต่อบอร์ดด้วย USB -> Chrome/Edge -> https://espressif.github.io/esptool-js/
2. Connect เลือกพอร์ต COM ของบอร์ด
3. Flash Mode `DIO` / Flash Frequency `40m` / Flash Size `4MB`
4. เลือก Erase all flash (ถ้ามี)
5. ใส่ `merged.bin` ที่ address **0x0** -> Program -> กด RESET ที่บอร์ด

## 3) ทำแอป Android (.apk)
1. แท็บ **Actions** -> **Build Android APK** -> **Run workflow** รอ ~10 นาที
2. โหลด artifact **nui-gauge-apk** -> แตก zip ได้ `app-debug.apk`
3. ส่งเข้ามือถือ -> เปิดไฟล์ -> อนุญาต "ติดตั้งจากแหล่งที่ไม่รู้จัก" -> ติดตั้ง (ทับแอปเดิมได้)
4. เปิดแอปครั้งแรกอนุญาต "ตำแหน่ง" -> "ขณะใช้แอป"

## 4) ใช้งาน
- มือถือต่อ Wi-Fi **NUI-GAUGE** (รหัส **12345678**) ก่อน แล้วเปิดแอป NUI Gauge
- หรือเปิดเว็บ http://192.168.4.1 (ใช้ได้ทุกอย่างยกเว้น GPS)
- บนเกจ: ปัดไปหน้า **SYS** -> กดปุ่มเขียว **PHONE** = หน้าเชื่อมมือถือ
- แตะหน้า HOME หรือแตะแถบบนสุดของหน้า PLOT/DATA/DTC/SYS = เข้าหน้า MENU

## ถ้าจอดำ/มีปัญหา
- ต้องใช้ `merged.bin` ที่ 0x0 เท่านั้น (ไม่ใช่ firmware.bin)
- เปิด Serial Monitor 115200 กด RESET แล้วดูข้อความ [BOOT]


## 4) อัปเดตเกจครั้งต่อไปผ่าน Wi-Fi (OTA) — ไม่ต้องต่อสาย
1. ดับเครื่องยนต์ -> เปิดแอป (ต่อบลูทูธอยู่) -> ตั้งค่า -> **เฟิร์มแวร์เกจ / อัปเดต OTA** ดูว่าเกจใช้จอรุ่นไหน (ST7789 = env `cyd`, ILI9341 = env `cyd_ili`)
2. กด **เปิด Wi-Fi** -> มือถือต่อ Wi-Fi **NUI-GAUGE** (รหัส 12345678) -> เปิดเบราว์เซอร์ไป **http://192.168.4.1**
3. โหลด artifact **ที่ตรงกับจอ** จาก GitHub Actions -> แตก zip -> เลือกไฟล์ **firmware.bin** (ไม่ใช่ merged.bin) -> อัปเดตเกจ
4. รอจอเกจขึ้น UPDATE OK แล้วรีสตาร์ต -> กลับไปแอป กด **ปิด Wi-Fi**
หมายเหตุ: เฟิร์มแวร์เวอร์ชันก่อนมีระบบ OTA ต้องแฟลช `merged.bin` ทาง USB (ข้อ 2) ครั้งแรกก่อน
