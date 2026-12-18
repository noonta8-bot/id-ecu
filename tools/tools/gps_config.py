#!/usr/bin/env python3
"""ตั้งค่าโมดูล GPS ATGM336H / AT6558 ให้อัปเดตถี่ (ทำครั้งเดียว แล้วโมดูลจำค่าไว้เอง)
ต่อโมดูลเข้า USB-TTL (CP2102/CH340): TX โมดูล -> RX ตัวแปลง , RX โมดูล -> TX ตัวแปลง , GND-GND , VCC 3.3V
ใช้:  pip install pyserial   แล้ว   python3 gps_config.py COM5            (Windows)
                                    python3 gps_config.py /dev/ttyUSB0 --hz 10
ทำอะไร: สแกนหา baud เดิมของโมดูล -> ส่งเฉพาะ RMC(ทุกพิกัด)+GGA/GSV(ทุก 5 พิกัด) -> ตั้ง 115200 -> โหมดรถยนต์ -> GPS+BeiDou
        -> ความถี่ที่เลือก -> บันทึกลงโมดูล  (ไม่ส่งคำสั่งรีเซ็ต/สตาร์ทเย็น ดาวเทียมที่โมดูลจำไว้ยังอยู่)
หลังทำแล้วเกจตรวจเจอ 115200 เองตอนเปิดเครื่อง (ไม่ต้องต่อขา TX ของเกจ)"""
import sys, time, argparse
try:
    import serial
except ImportError:
    sys.exit("ต้องติดตั้งก่อน:  pip install pyserial")
BAUDS = [115200, 9600, 38400, 57600, 19200, 4800]
BAUD_CODE = {4800: 0, 9600: 1, 19200: 2, 38400: 3, 57600: 4, 115200: 5}
PERIOD = {1: 1000, 2: 500, 4: 250, 5: 200, 10: 100}
def cs(body): c = 0; [c := c ^ ord(ch) for ch in body]; return c
def pkt(body): return ("$%s*%02X\r\n" % (body, cs(body))).encode()
def valid_lines(buf):
    n = 0
    for ln in buf.split(b"\n"):
        ln = ln.strip()
        if ln.startswith(b"$") and b"*" in ln:
            body, _, c = ln[1:].rpartition(b"*")
            try:
                if cs(body.decode("ascii")) == int(c[:2], 16): n += 1
            except Exception: pass
    return n
def hear(ser, sec):
    ser.reset_input_buffer(); t0 = time.time(); buf = b""
    while time.time() - t0 < sec: buf += ser.read(512)
    return valid_lines(buf), buf
def rmc_rate(ser, sec=3):
    n, buf = hear(ser, sec); r = sum(1 for ln in buf.split(b"\n") if ln[3:6] == b"RMC" or ln[1:6] in (b"GNRMC", b"GPRMC", b"BDRMC"))
    return r / sec
def send(ser, body): ser.write(pkt(body)); ser.flush(); time.sleep(0.12)
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("port"); ap.add_argument("--hz", type=int, default=10, choices=sorted(PERIOD)); a = ap.parse_args()
    ser = serial.Serial(a.port, 9600, timeout=0.1); found = None
    for b in BAUDS:
        ser.baudrate = b
        n, _ = hear(ser, 1.4)
        print("baud %-6d : %s" % (b, "เจอ NMEA %d ประโยค" % n if n else "-"))
        if n: found = b; break
    if not found: sys.exit("ไม่เจอข้อมูลจากโมดูล — เช็คสาย TX/RX สลับกัน ไฟ 3.3V และเสาอากาศ")
    send(ser, "PCAS03,5,0,0,5,1,0,0,0,0,0,,,0,0,,,,0")
    if found != 115200:
        send(ser, "PCAS01,5"); ser.baudrate = 115200
        n, _ = hear(ser, 1.5)
        if not n: ser.baudrate = found; sys.exit("โมดูลไม่ตอบที่ 115200 — ยกเลิก (ค่าเดิมยังใช้ได้ที่ %d)" % found)
    send(ser, "PCAS11,3"); send(ser, "PCAS04,3"); send(ser, "PCAS02,%d" % PERIOD[a.hz]); send(ser, "PCAS00")
    print("วัดความถี่จริง: %.1f ครั้ง/วินาที (ตั้งไว้ %d)" % (rmc_rate(ser), a.hz))
    print("เสร็จ — โมดูลจำค่า 115200 / %d Hz ไว้แล้ว ต่อเข้าเกจ (TX โมดูล -> IO35) ได้เลย" % a.hz)
main()
