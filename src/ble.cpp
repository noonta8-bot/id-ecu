#include "ble.h"
#include "config.h"
#include "splash_img.h"
#include "rom.h"
#include <NimBLEDevice.h>
#include <Preferences.h>
#if BLE_HID_PROFILE
#include <NimBLEHIDDevice.h>
#endif
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <string>

static const char* SVC_UUID = "7a6f0001-2f4a-4b8e-9c3d-4e5549474147";
static const char* TX_UUID  = "7a6f0002-2f4a-4b8e-9c3d-4e5549474147";
static const char* RX_UUID  = "7a6f0003-2f4a-4b8e-9c3d-4e5549474147";

static NimBLECharacteristic* g_tx = nullptr;
static volatile bool     g_conn = false, g_sub = false, g_hello = false;
static volatile uint16_t g_mtu = 23;
static QueueHandle_t     g_q = nullptr;
static uint8_t           g_seq = 0;
static volatile bool     g_enc = false;                              // ลิงก์ที่ต่ออยู่เข้ารหัส/จับคู่แล้ว
static bool              g_hidRun = false, g_hidNext = (BLE_HID_DEFAULT != 0);   // HID ที่รันอยู่ตอนนี้ / ค่าที่จำไว้สำหรับบูตครั้งหน้า
static bool              g_safeDone = false;

struct Cmd { char s[40]; };

class SrvCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* s, ble_gap_conn_desc* d) override {
    g_conn = true; g_sub = false; g_mtu = 23; g_enc = d && d->sec_state.encrypted;
    (void)s;                                               // ไม่ขอเปลี่ยนจังหวะตอนเพิ่งต่อ (บางรุ่นหลุดทันที) -> ไปขอหลังมือถือเปิดรับข้อมูลแล้ว
    NimBLEDevice::startAdvertising();                              // ยังโฆษณาต่อ: ถ้าระบบมือถือต่อ HID ไว้ก่อน แอปจะยังสแกนเจอเกจ/ต่อซ้อนได้
  }
  void onDisconnect(NimBLEServer*) override {
    g_conn = false; g_sub = false; g_mtu = 23; g_enc = false;
    splashImgAbort();                                              // หลุดกลางทางตอนส่งโลโก้ : ทิ้งภาพที่รับค้าง คืนหน่วยความจำ
    NimBLEDevice::startAdvertising();                              // ให้มือถือต่อใหม่ได้ทันที
  }
  void onAuthenticationComplete(ble_gap_conn_desc* d) override {   // จับคู่/เข้ารหัสเสร็จ (หรือล้มเหลว) : ใช้ดูว่าค้างตอนไหน ผ่านสาย USB (Serial monitor)
    g_enc = d && d->sec_state.encrypted;
    Serial.printf("[BLE] pairing done: encrypted=%d bonded=%d authenticated=%d\n", d ? d->sec_state.encrypted : -1, d ? d->sec_state.bonded : -1, d ? d->sec_state.authenticated : -1);
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc*) override { g_mtu = mtu; }
  // ไม่ใช้รหัสจับคู่: ถ้ามือถือเริ่มขอจับคู่มาเอง ให้ตอบรับอัตโนมัติ (Just Works) ไม่ต้องกรอก/ยืนยัน PIN
  uint32_t onPassKeyRequest() override { return 0; }
  bool onConfirmPIN(uint32_t) override { return true; }
};
class TxCb : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic*, ble_gap_conn_desc* d, uint16_t subValue) override {
    g_sub = (subValue & 1) != 0;
    if (g_sub) {
      g_hello = true;
      NimBLEServer* sv = NimBLEDevice::getServer();
      if (sv) sv->updateConnParams(d->conn_handle, 12, 24, 0, 400);   // interval 15-30 ms : ส่งค่าสดได้ถี่ + ความหน่วงต่ำ
    }
  }
};
class RxCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    if (!g_q) return;
    const std::string v = c->getValue();
    // ชิ้นภาพโลโก้บูต (ไบนารี) : [0xB1][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...] -> เก็บลงบัฟเฟอร์ตรง ๆ ไม่ผ่านคิวคำสั่งข้อความ (คิวข้อความตัดที่ไบต์ 0 และสั้น 39 ตัว)
    if (v.size() >= 4 && (uint8_t)v[0] == 0xB1) {
      splashImgChunk(((uint32_t)(uint8_t)v[1] << 8) | (uint8_t)v[2], (const uint8_t*)v.data() + 3, v.size() - 3);
      return;
    }
    // ชิ้นไฟล์รอม (ไบนารี) : [0xB2][ตำแหน่ง สูง][ตำแหน่ง ต่ำ][ข้อมูล...] -> เขียนลงพาร์ทิชัน rom ช่อง 1 (ดู rom.h)
    if (v.size() >= 4 && (uint8_t)v[0] == ROM_CHUNK_TAG) {
      romUpChunk(((uint32_t)(uint8_t)v[1] << 8) | (uint8_t)v[2], (const uint8_t*)v.data() + 3, v.size() - 3);
      return;
    }
    Cmd m; size_t n = v.size() < sizeof m.s - 1 ? v.size() : sizeof m.s - 1;
    memcpy(m.s, v.data(), n); m.s[n] = 0;
    xQueueSend(g_q, &m, 0);                                         // ไปประมวลผลใน task เครือข่าย (ไม่ทำในเธรดของ BLE)
  }
};
#if BLE_HID_PROFILE
// รายงาน HID แบบ Consumer Control (ปุ่มมีเดีย) 1 รายงาน 16 บิต — ใช้แค่ให้ระบบมือถือรู้จักเกจเป็นอุปกรณ์ HID ; เกจไม่ส่งปุ่มใด ๆ
// (ไม่ใช้ Keyboard เพราะ Android จะซ่อนแป้นพิมพ์บนจอเมื่อมีคีย์บอร์ดบลูทูธต่ออยู่)
static const uint8_t HID_MAP[] = {
  0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x01,
  0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03,
  0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0 };
#endif
static SrvCb g_srvCb; static TxCb g_txCb; static RxCb g_rxCb;

void bleBegin() {
  g_q = xQueueCreate(16, sizeof(Cmd));
  {
    Preferences pf; pf.begin("ble", false);
    g_hidNext = pf.getBool("hid", BLE_HID_DEFAULT != 0);
    pf.end();
  }
  g_hidRun = BLE_HID_PROFILE && g_hidNext;
  NimBLEDevice::init(BLE_NAME);
  if (g_hidRun) {
    // โปรไฟล์ HID ต้อง "จับคู่แล้วเข้ารหัส" : ใช้ชุดที่ทำงานกับ Android ได้ดี = bonding + Secure Connections, ไม่มีหน้าจอ/ปุ่ม -> Just Works (ไม่ต้องใส่ PIN)
    // แจกกุญแจ ENC+ID (0x03) ทั้งสองฝั่ง เพื่อให้มือถือจำเกจได้และต่อกลับเองหลังจับคู่
    NimBLEDevice::setSecurityAuth(true, true, true);
    NimBLEDevice::setSecurityInitKey(0x03);
    NimBLEDevice::setSecurityRespKey(0x03);
  } else {
    // BLE ล้วน : แอปต่อได้เลยไม่ต้องจับคู่ (ช่อง GATT ของเกจไม่ได้ตั้งให้เข้ารหัส)
    NimBLEDevice::setSecurityAuth(true, false, false);
  }
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  NimBLEDevice::setMTU(247);
  NimBLEDevice::setPower(ESP_PWR_LVL_P6);
  NimBLEServer* srv = NimBLEDevice::createServer();
  srv->setCallbacks(&g_srvCb);
#if BLE_HID_PROFILE
  if (g_hidRun) {
    static NimBLEHIDDevice hid(srv);                                 // สร้าง HID ก่อนบริการของเรา (ลำดับเดียวกับไลบรารีคีย์บอร์ดบลูทูธที่ใช้ได้กับ Android)
    hid.manufacturer()->setValue(std::string("Nui Racing"));        // ใช้ std::string (ไม่ใส่ตัวจบ \0 ติดไปกับค่า)
    hid.pnp(0x02, 0x1209, 0x0001, 0x0100);                          // รหัสผู้ผลิต 0x1209 (pid.codes สำหรับงานโอเพนซอร์ส) ; ไม่ใช้รหัส Apple เดิม กันมือถือเข้าใจผิดว่าเป็นอุปกรณ์ของ Apple
    hid.hidInfo(0x00, 0x01);
    hid.reportMap((uint8_t*)HID_MAP, sizeof HID_MAP);
    hid.inputReport(1);                                              // สร้างรายงานเข้า id 1 (ไม่ส่งข้อมูล)
    hid.setBatteryLevel(100);
    hid.startServices();
  }
#endif
  NimBLEService* svc = srv->createService(SVC_UUID);
  g_tx = svc->createCharacteristic(TX_UUID, NIMBLE_PROPERTY::NOTIFY);
  g_tx->setCallbacks(&g_txCb);
  NimBLECharacteristic* rx = svc->createCharacteristic(RX_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  rx->setCallbacks(&g_rxCb);
  svc->start();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
#if BLE_HID_PROFILE
  if (g_hidRun) {
    adv->setAppearance(0x03C0);                                      // Generic HID
    adv->addServiceUUID((uint16_t)0x1812);
  }
#endif
  adv->addServiceUUID(SVC_UUID);
  adv->setScanResponse(true);
  adv->setMinInterval(32);                                           // โฆษณาถี่ 20-40 ms : มือถือเจอ/ต่อกลับเร็ว (โดยเฉพาะ HID ที่จับคู่ไว้)
  adv->setMaxInterval(64);
  adv->start();
  Serial.printf("[BLE] start: HID=%d bonds=%d\n", g_hidRun ? 1 : 0, NimBLEDevice::getNumBonds());
}

bool bleConnected() { return g_conn && g_sub; }
int  bleMtu() { return g_mtu; }
bool bleHelloDue() { if (g_hello) { g_hello = false; return true; } return false; }
bool bleTake(char* out, size_t n) {
  if (!g_q) return false;
  Cmd m;
  if (xQueueReceive(g_q, &m, 0) != pdTRUE) return false;
  strlcpy(out, m.s, n);
  return true;
}

bool bleSend(const uint8_t* p, size_t n) {
  if (!g_tx || !bleConnected() || !n) return false;
  size_t pay = g_mtu > 3 ? (size_t)g_mtu - 3 : 20;
  if (pay > 244) pay = 244;
  pay -= 1;                                                          // เหลือที่ให้ข้อมูลหลังไบต์หัว
  uint8_t buf[245];
  size_t off = 0; bool first = true;
  while (off < n) {
    size_t k = n - off < pay ? n - off : pay;
    buf[0] = (uint8_t)((g_seq << 4) | (first ? 1 : 0) | (off + k >= n ? 2 : 0));
    g_seq = (g_seq + 1) & 15;
    memcpy(buf + 1, p + off, k);
    g_tx->setValue(buf, k + 1);
    g_tx->notify();                                                  // NimBLE-Arduino 1.4 : notify() ไม่คืนค่า -> คุมจังหวะเองด้านล่าง
    if (!bleConnected()) return false;
    off += k; first = false;
    if (off < n) vTaskDelay(pdMS_TO_TICKS(10));                      // ข้อความหลาย chunk (JSON/แมพ): เว้นจังหวะไม่ให้คิว BLE ล้น
  }
  return true;
}

bool bleHidOn() { return g_hidRun; }
bool bleHidNext() { return g_hidNext; }
void bleSetHid(bool on) {
  g_hidNext = on;
  Preferences pf; pf.begin("ble", false); pf.putBool("hid", on); pf.end();
}
int  bleBondCount() { return NimBLEDevice::getNumBonds(); }
bool bleLinkSecure() { return g_enc; }
void bleForgetAll() {
  NimBLEDevice::deleteAllBonds();
  NimBLEServer* sv = NimBLEDevice::getServer();
  if (sv) { std::vector<uint16_t> peers = sv->getPeerDevices(); for (size_t i = 0; i < peers.size(); i++) sv->disconnect(peers[i]); }
  g_enc = false;
}
void bleSafeTick(uint32_t now) {                                     // โหมดปลอดภัย : กดค้างปุ่ม BOOT 3 วินาที ภายใน 20 วินาทีแรกหลังเปิดเครื่อง -> ปิด HID + ล้างการจับคู่ + รีสตาร์ต
  static uint32_t down = 0, armed = 0;
  if (g_safeDone) return;
  if (!armed) { armed = now | 1; pinMode(PIN_SAFE_BTN, INPUT_PULLUP); }
  if (now - armed > 20000) { g_safeDone = true; return; }
  if (digitalRead(PIN_SAFE_BTN) == LOW) {
    if (!down) down = now | 1;
    else if (now - down > 3000) {
      g_safeDone = true;
      Serial.println("[BLE] SAFE MODE: HID off + clear bonds");
      bleSetHid(false); NimBLEDevice::deleteAllBonds();
      delay(200); ESP.restart();
    }
  } else down = 0;
}
