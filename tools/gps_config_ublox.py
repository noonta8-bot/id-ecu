#!/usr/bin/env python3
"""ตั้งค่าโมดูล u-blox NEO-6M (GY-GPS6MV2) ให้อัปเดต 5 Hz (ทำครั้งเดียว โมดูลจำค่าไว้เองใน EEPROM/แบตสำรอง)
ต่อโมดูลเข้า USB-TTL : TX โมดูล -> RX ตัวแปลง , RX โมดูล -> TX ตัวแปลง , GND-GND , VCC 3.3V-5V
ใช้:  pip install pyserial   แล้ว   python3 gps_config_ublox.py COM5   (เลือก --hz 1/2/4/5)
ทำอะไร: สแกน baud -> ปิด GLL/GSA/VTG -> RMC ทุกพิกัด + GGA/GSV ~1 วิ -> โหมดรถยนต์ -> 38400 -> ความถี่ -> บันทึก (ไม่รีเซ็ต/สตาร์ทเย็น)
หลังทำแล้วต่อ TX โมดูล -> IO35 ของเกจได้เลย (เกจสแกนเจอ 38400 เอง)"""
import sys, time, argparse, struct
try: import serial
except ImportError: sys.exit("ต้องติดตั้งก่อน:  pip install pyserial")
BAUDS = [9600, 38400, 115200, 57600, 19200, 4800]
def ubx(cls, id_, pl=b""):
    body = bytes([cls, id_]) + struct.pack("<H", len(pl)) + pl; a = c = 0
    for x in body: a = (a + x) & 255; c = (c + a) & 255
    return b"\xb5\x62" + body + bytes([a, c])
def nmea_ok(buf):
    n = 0
    for ln in buf.split(b"\n"):
        ln = ln.strip()
        if ln.startswith(b"$") and b"*" in ln:
            body, _, c = ln[1:].rpartition(b"*"); x = 0
            for ch in body: x ^= ch
            try:
                if x == int(c[:2], 16): n += 1
            except ValueError: pass
    return n
def hear(ser, sec):
    ser.reset_input_buffer(); t0 = time.time(); buf = b""
    while time.time() - t0 < sec: buf += ser.read(512)
    return nmea_ok(buf), buf
def send(ser, cls, id_, pl=b""): ser.write(ubx(cls, id_, pl)); ser.flush(); time.sleep(0.12)
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("port"); ap.add_argument("--hz", type=int, default=5, choices=[1, 2, 4, 5]); a = ap.parse_args()
    per = {1: 1000, 2: 500, 4: 250, 5: 200}[a.hz]
    ser = serial.Serial(a.port, 9600, timeout=0.1); found = None
    for b in BAUDS:
        ser.baudrate = b; n, _ = hear(ser, 1.4)
        print("baud %-6d : %s" % (b, "เจอ NMEA %d ประโยค" % n if n else "-"))
        if n: found = b; break
    if not found: sys.exit("ไม่เจอข้อมูลจากโมดูล — เช็คสาย TX/RX ไฟ และเสาอากาศ")
    for m in (1, 2, 5): send(ser, 6, 1, bytes([0xF0, m, 0]))            # ปิด GLL GSA VTG
    send(ser, 6, 1, bytes([0xF0, 4, 1]))                                # RMC ทุกพิกัด
    send(ser, 6, 1, bytes([0xF0, 0, a.hz])); send(ser, 6, 1, bytes([0xF0, 3, a.hz]))   # GGA/GSV ~1 วินาที
    send(ser, 6, 8, struct.pack("<HHH", per, 1, 1))                     # CFG-RATE
    send(ser, 6, 0x24, struct.pack("<HB", 1, 4) + bytes(33))            # CFG-NAV5 รถยนต์
    send(ser, 6, 0, struct.pack("<BBHIIHHHH", 1, 0, 0, 0x08D0, 38400, 7, 3, 0, 0)); ser.baudrate = 38400   # CFG-PRT
    n, _ = hear(ser, 1.5)
    if not n: ser.baudrate = found; sys.exit("โมดูลไม่ตอบที่ 38400 — ยกเลิก ไม่บันทึก (ค่าเดิมยังใช้ได้ที่ %d)" % found)
    send(ser, 6, 9, struct.pack("<IIIB", 0, 0xFFFF, 0, 0x17))           # CFG-CFG บันทึก
    n, buf = hear(ser, 3); r = sum(1 for ln in buf.split(b"\n") if ln[3:6] == b"RMC")
    print("วัดความถี่จริง: %.1f ครั้ง/วินาที (ตั้งไว้ %d) — เสร็จ ต่อ TX โมดูล -> IO35 ได้เลย" % (r / 3, a.hz))
main()
