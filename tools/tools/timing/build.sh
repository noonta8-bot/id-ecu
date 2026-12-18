#!/bin/sh
# สร้างพื้นหลัง/ฟอนต์ของหน้าจับเวลาใหม่จากภาพต้นแบบ (ต้องมี python3 + opencv-python + pillow + numpy)
# ใช้เมื่ออยากเปลี่ยนภาพต้นแบบ: แก้ mock_timing.jpg แล้วรันสคริปต์นี้ ไฟล์จะถูกเขียนทับที่ ../../include/
set -e
cd "$(dirname "$0")"
python3 gen_bg.py mock_timing.jpg
python3 gen_assets.py ../../include
# ทดสอบบนคอมพิวเตอร์ (ไม่ต้องใช้บอร์ด): สร้างภาพหน้าจอจำลอง s*.ppm
g++ -std=gnu++11 -O2 -I../../include -o /tmp/timing_preview preview.cpp && /tmp/timing_preview
