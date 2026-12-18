#include <Arduino.h>
#include <esp_partition.h>
#include <deque>
#include <vector>
#include <cstdio>
#include "sim_ecu.h"
#include "ecu.h"
#include "rom.h"
#include "config.h"

static uint32_t g_now = 0;
uint32_t millis() { return g_now; }
void delay(uint32_t ms) { g_now += ms; }
static std::deque<uint8_t> g_q;
int HardwareSerial::available() { return (int)g_q.size(); }
int HardwareSerial::read() { int v = g_q.front(); g_q.pop_front(); return v; }
void HardwareSerial::flush() {}
size_t HardwareSerial::write(const uint8_t* p, size_t n) {
  SimBytes f(p, p + n);
  SimBytes r = Sim().handle(f);
  for (size_t i = 0; i < n; i++) g_q.push_back(p[i]);     // echo
  for (uint8_t b : r) g_q.push_back(b);
  return n;
}
HardwareSerial Serial2;
void kDrain() { g_q.clear(); }
void kInit() { g_q.clear(); Sim().wake_pulse(100); }
bool ecuDemo() { return false; }
static float g_batt = 13.5f; static EcuState g_est = ECU_ONLINE;     // แบต/สถานะ ECU จำลอง (ทดสอบเงื่อนไขแบต >= 11.9 V)
EcuState ecuState() { return g_est; }
void ecuGet(EcuData& o) { o = EcuData(); o.batt = g_batt; }

static uint8_t g_flash[0x60000]; static esp_partition_t g_part = {0x60000};
const esp_partition_t* esp_partition_find_first(int, int, const char*) { memset(g_flash, 0xFF, sizeof g_flash); return &g_part; }
esp_err_t esp_partition_read(const esp_partition_t*, size_t o, void* d, size_t n) { memcpy(d, g_flash + o, n); return 0; }
esp_err_t esp_partition_write(const esp_partition_t*, size_t o, const void* d, size_t n) {
  if (o % 4 || n % 4) { printf("UNALIGNED flash write off=%zu n=%zu\n", o, n); return 1; }
  const uint8_t* s = (const uint8_t*)d; for (size_t i = 0; i < n; i++) g_flash[o + i] &= s[i]; return 0; }
esp_err_t esp_partition_erase_range(const esp_partition_t*, size_t o, size_t n) {
  if (o % 4096 || n % 4096) { printf("UNALIGNED erase\n"); return 1; } memset(g_flash + o, 0xFF, n); return 0; }

static uint8_t sum8h(const uint8_t* d, size_t n) { unsigned s = 0; for (size_t i = 0; i < n; i++) s += d[i]; return (uint8_t)(((s ^ 0xFF) + 1) & 0xFF); }
static uint32_t crc32(const uint8_t* p, size_t n) { uint32_t c = ~0u; for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); } return ~c; }
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } else printf("ok   %s\n", #c); } while (0)

int main() {
  int battTestDone = 0; (void)battTestDone;
  int fails = 0;
  romBegin();
  SimEcu& S = Sim();
  S.start_block = ROM_START_ADDR / 16;
  S.flash.assign(0x18000, 0xFF);                                   // ที่อยู่จริง 0x8000-0x17FFF
  for (uint32_t i = 0; i < ROM_SIZE; i++) S.flash[0x8000 + i] = (uint8_t)(i * 7 + (i >> 8) + 3);
  { unsigned s = 0; for (uint32_t i = 1; i < ROM_SIZE; i++) s += S.flash[0x8000 + i]; S.flash[0x8000] = (uint8_t)(((s ^ 0xFF) + 1) & 0xFF); }
  std::vector<uint8_t> orig(S.flash.begin() + 0x8000, S.flash.end());
  CHECK(sum8h(orig.data(), orig.size()) == 0);

  // ---- ดูด : ECU โหมดปกติ + ส่งรหัสผ่าน ----
  const uint8_t pw[14] = {'H','e','l','l','o','H','o','w','A','r','e','Y','o','u'};
  CHECK(romReadReq(pw, 0));
  CHECK(romWants());
  romRun();
  RomStatus st = romStatus();
  printf("read: phase=%u err=%u pct=%u bak=%u good=%u\n", st.phase, st.err, st.pct, st.bak, st.bakGood);
  CHECK(st.phase == ROM_DONE && st.err == 0 && st.bak == 1 && st.bakGood == 1);
  CHECK(memcmp(g_flash, orig.data(), ROM_SIZE) == 0);
  CHECK(romStatus().slots == 0x01);
  CHECK(st.bakCrc == crc32(orig.data(), ROM_SIZE));
  uint8_t chk[200]; CHECK(romDumpRead(0, 0x1234, chk, 200) == 200 && memcmp(chk, orig.data() + 0x1234, 200) == 0);

  // ---- ดูด โดย ECU ไม่ใช่ SECURE และไม่ส่งรหัส ----
  S.set_power(false); S.set_power(true);
  g_batt = 11.8f; CHECK(!romReadReq(nullptr, 0)); CHECK(romStatus().err == ROME_LOW_BATT);          // แบตต่ำ = ห้ามดูด
  g_est = ECU_OFF; g_batt = 13.5f; CHECK(!romReadReq(nullptr, 0)); CHECK(romStatus().err == ROME_LOW_BATT);   // ไม่ได้เปิดกุญแจ = อ่านแบตไม่ได้ = ห้าม
  g_est = ECU_ONLINE; g_batt = 11.9f;
  CHECK(romReadReq(nullptr, 0)); romRun();                                      // ไม่ระบุรหัส = เกจใช้รหัสมาตรฐานเอง -> ต้องดูดผ่าน
  CHECK(romStatus().phase == ROM_DONE && romStatus().err == 0);
  S.set_power(false); S.set_power(true);
  const uint8_t badpw[14] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14};
  CHECK(romReadReq(badpw, 0)); romRun();                                        // รหัสที่ระบุเองผิด -> ไม่ผ่าน
  CHECK(romStatus().phase == ROM_FAIL && romStatus().err == ROME_NOT_SECURE);

  // ---- อัด : ไม่มีไฟล์ที่ส่งมา ----
  CHECK(!romWriteReq(1, 0));
  CHECK(romStatus().err == ROME_BAD_FILE);

  // ---- ส่งไฟล์ใหม่ (แก้ไบต์แล้วแก้เช็คซัมที่ address 0) ----
  std::vector<uint8_t> nf = orig;
  for (int i = 0x2000; i < 0x2100; i++) nf[i] ^= 0x5A;
  { unsigned s = 0; for (uint32_t i = 1; i < ROM_SIZE; i++) s += nf[i]; nf[0] = (uint8_t)(((s ^ 0xFF) + 1) & 0xFF); }
  CHECK(sum8h(nf.data(), nf.size()) == 0);
  const uint32_t ncrc = crc32(nf.data(), nf.size());
  CHECK(romUpBegin(1, ROM_SIZE));
  for (uint32_t o = 0; o < ROM_SIZE; o += 241) { size_t n = ROM_SIZE - o < 241 ? ROM_SIZE - o : 241; if (!romUpChunk(o, nf.data() + o, n)) { printf("chunk fail at %u\n", o); fails++; break; } }
  CHECK(romUpEnd(ncrc) == 0);
  CHECK(romStatus().slots == 0x03);

  // ---- อัด ----
  S.set_power(false); S.set_power(true);
  CHECK(romWriteReq(1, ncrc)); romRun();
  st = romStatus();
  printf("write: phase=%u err=%u blocks_rejected=%d badcks=%d\n", st.phase, st.err, S.blocks_rejected, S.block_bad_checksum);
  CHECK(st.phase == ROM_DONE && st.err == 0);
  CHECK(memcmp(S.flash.data() + 0x8000, nf.data(), ROM_SIZE) == 0);
  CHECK(!S.write_incomplete);

  // ---- โหมดกู้คืน : อัดสำเร็จเหมือนปกติ + ตั้งธง rec ; อัดปกติครั้งต่อไปต้องล้างธง ----
  S.set_power(false); S.set_power(true);
  CHECK(romRecoverReq(1, ncrc)); CHECK(romStatus().rec == 1); romRun();
  CHECK(romStatus().phase == ROM_DONE && romStatus().err == 0);
  CHECK(memcmp(S.flash.data() + 0x8000, nf.data(), ROM_SIZE) == 0);
  S.set_power(false); S.set_power(true);
  CHECK(romWriteReq(1, ncrc)); CHECK(romStatus().rec == 0); romRun();

  { EcuState keep = g_est; g_est = ECU_CONNECTING;                       // ECU ตาย (เกจเห็นไม่ออนไลน์) : อัดปกติต้องปฏิเสธ แต่กู้คืนต้องรับ
    CHECK(!romWriteReq(1, ncrc)); CHECK(romRecoverReq(1, ncrc)); romCancel(); romRun(); g_est = keep; }
  // ---- อัด กับ ECU ที่รับแค่บล็อก 64 ----
  S.set_power(false); S.set_power(true); S.only64 = true;
  CHECK(romWriteReq(1, ncrc)); romRun();
  printf("write64: err=%u rejected=%d\n", romStatus().err, S.blocks_rejected);
  CHECK(romStatus().phase == ROM_DONE);
  CHECK(memcmp(S.flash.data() + 0x8000, nf.data(), ROM_SIZE) == 0);

  // ---- อัดแบบข้ามบล็อกว่าง (0xFF) ----
  {
    std::vector<uint8_t> nb = nf;                                              // ไฟล์ที่มีส่วนว่างจำนวนมาก (เหมือนรอมจริงที่ท้ายไฟล์ไม่ได้ใช้)
    for (uint32_t i = 0x3000; i < 0x8000; i++) nb[i] = 0xFF;
    for (uint32_t i = 0xC000; i < ROM_SIZE; i++) nb[i] = 0xFF;
    { unsigned s2 = 0; for (uint32_t i = 1; i < ROM_SIZE; i++) s2 += nb[i]; nb[0] = (uint8_t)(((s2 ^ 0xFF) + 1) & 0xFF); }
    const uint32_t bcrc = crc32(nb.data(), nb.size());
    CHECK(romUpBegin(1, ROM_SIZE));
    for (uint32_t o = 0; o < ROM_SIZE; o += 241) { size_t n = ROM_SIZE - o < 241 ? ROM_SIZE - o : 241; romUpChunk(o, nb.data() + o, n); }
    CHECK(romUpEnd(bcrc) == 0);
    // (ก) ECU ยอมรับการข้าม : ส่งน้อยกว่า 512 บล็อก และไฟล์ที่ได้ต้องตรงทุกไบต์
    S.set_power(false); S.set_power(true); S.only64 = false; S.allow_jump = true; S.blocks_written = 0; S.blocks_rejected = 0;
    CHECK(romWriteReq(1, bcrc)); romRun();
    st = romStatus();
    printf("skip-ok: err=%u written=%d total=%u bytes=%u\n", st.err, S.blocks_written, st.total, st.bytes);
    CHECK(st.phase == ROM_DONE && st.err == 0);
    printf("elapsed=%us\n", st.elapsed); CHECK(st.elapsed >= 11 && st.elapsed < 600);      // เวลาที่ใช้แฟลช (รวมรอ 11 วินาทีก่อนลบ)
    CHECK(S.blocks_written < 512 && S.blocks_written > 0 && st.total == (uint32_t)S.blocks_written * 128 && st.bytes == st.total);
    CHECK(memcmp(S.flash.data() + 0x8000, nb.data(), ROM_SIZE) == 0);
    // (ข) ECU ไม่ยอมรับการข้าม : ต้องถอยไปส่งตามลำดับ จนอัดสำเร็จ และไฟล์ตรงทุกไบต์
    S.set_power(false); S.set_power(true); S.allow_jump = false; S.blocks_written = 0; S.blocks_rejected = 0;
    CHECK(romWriteReq(1, bcrc)); romRun();
    st = romStatus();
    printf("skip-strict: err=%u written=%d rejected=%d\n", st.err, S.blocks_written, S.blocks_rejected);
    CHECK(st.phase == ROM_DONE && st.err == 0 && S.blocks_written == 512 && S.blocks_rejected >= 1);
    CHECK(memcmp(S.flash.data() + 0x8000, nb.data(), ROM_SIZE) == 0);
    // (ค) ถูกปฏิเสธครบ 2 ครั้ง -> เลิกข้าม ส่งตามลำดับตรง ๆ ไม่ลองข้ามอีก
    S.set_power(false); S.set_power(true); S.blocks_written = 0; S.blocks_rejected = 0;
    CHECK(romWriteReq(1, bcrc)); romRun();
    CHECK(romStatus().phase == ROM_DONE && S.blocks_written == 512);
    S.set_power(false); S.set_power(true); S.blocks_written = 0; S.blocks_rejected = 0;
    CHECK(romWriteReq(1, bcrc)); romRun();
    printf("skip-disabled: written=%d rejected=%d total=%u\n", S.blocks_written, S.blocks_rejected, romStatus().total);
    CHECK(romStatus().phase == ROM_DONE && S.blocks_written == 512 && S.blocks_rejected == 0 && romStatus().total == ROM_SIZE);
    CHECK(memcmp(S.flash.data() + 0x8000, nb.data(), ROM_SIZE) == 0);
    S.allow_jump = false;
    CHECK(romUpBegin(1, ROM_SIZE));                                            // คืนไฟล์ nf เดิมเข้าช่อง 1 ให้การทดสอบต่อไปเหมือนเดิม
    for (uint32_t o = 0; o < ROM_SIZE; o += 241) { size_t n = ROM_SIZE - o < 241 ? ROM_SIZE - o : 241; romUpChunk(o, nf.data() + o, n); }
    CHECK(romUpEnd(ncrc) == 0);
  }

  // ---- ไฟล์เช็คซัมเสีย / CRC ไม่ตรง ----
  CHECK(romUpBegin(1, ROM_SIZE));
  for (uint32_t o = 0; o < ROM_SIZE; o += 256) romUpChunk(o, orig.data() + o, 256);
  CHECK(romUpEnd(ncrc) == 2);
  CHECK(romUpBegin(1, ROM_SIZE));
  std::vector<uint8_t> bad = orig; bad[100] ^= 1;
  for (uint32_t o = 0; o < ROM_SIZE; o += 256) romUpChunk(o, bad.data() + o, 256);
  CHECK(romUpEnd(crc32(bad.data(), ROM_SIZE)) == 3);
  CHECK(!(romStatus().slots & 0x02));

  // ---- 4 ช่อง ----
  S.flash.assign(0x18000, 0xFF); memcpy(S.flash.data() + 0x8000, orig.data(), ROM_SIZE);
  S.set_power(false); S.set_power(true);
  CHECK(!romUpBegin(0, ROM_SIZE)); CHECK(!romUpBegin(5, ROM_SIZE));          // ช่อง 0 และ 5 ส่งไฟล์เข้าไม่ได้
  CHECK(romReadReq(pw, 3)); romRun();                                          // ดูดแล้วคัดลอกไปช่อง 3
  CHECK(romStatus().phase == ROM_DONE && (romStatus().slots & 0x09) == 0x09);
  CHECK(memcmp(g_flash + 3 * ROM_SIZE, orig.data(), ROM_SIZE) == 0);
  RomSlot si; CHECK(romSlotInfo(3, &si) && si.ok && si.good && si.src == 1 && !strcmp(si.label, "ECU"));
  CHECK(romSetLabel(3, "Stock \"v1\"")); romSlotInfo(3, &si); printf("label=[%s]\n", si.label); CHECK(!strcmp(si.label, "Stock _v1_"));
  CHECK(romUpBegin(2, ROM_SIZE));                                              // ส่งไฟล์ใหม่เข้าช่อง 2 (ช่อง 1 เดิมไม่ถูกแตะ)
  for (uint32_t o = 0; o < ROM_SIZE; o += 241) { size_t n = ROM_SIZE - o < 241 ? ROM_SIZE - o : 241; romUpChunk(o, nf.data() + o, n); }
  CHECK(romUpEnd(ncrc) == 0);
  CHECK((romStatus().slots & 0x0F) == 0x0D);                                   // ช่อง 0,2,3 มี ; ช่อง 1 ถูกลบตอนยกเลิกส่งไฟล์ผิดข้างบน
  S.only64 = false; S.set_power(false); S.set_power(true);
  CHECK(!romWriteReq(1, ncrc)); CHECK(romStatus().err == ROME_BAD_FILE);       // ช่อง 1 ว่าง
  CHECK(romWriteReq(2, ncrc)); romRun(); CHECK(romStatus().phase == ROM_DONE);
  CHECK(memcmp(S.flash.data() + 0x8000, nf.data(), ROM_SIZE) == 0);
  S.set_power(false); S.set_power(true);                                       // กู้คืนจากช่อง 0 (ไฟล์สำรอง)
  CHECK(romWriteReq(0, orig.size() ? crc32(orig.data(), ROM_SIZE) : 0)); romRun(); CHECK(romStatus().phase == ROM_DONE);
  CHECK(memcmp(S.flash.data() + 0x8000, orig.data(), ROM_SIZE) == 0);
  CHECK(romDelete(3) && !(romStatus().slots & 0x08) && !romDelete(0));
  romBegin();                                                                   // รีบูต : ข้อมูลช่องต้องคงอยู่
  CHECK((romStatus().slots & 0x0F) == 0x05 && romSlotInfo(2, &si) && si.crc == ncrc);
  printf(fails ? "\n%d FAILED\n" : "\nALL PASSED\n", fails);
  return fails != 0;
}
