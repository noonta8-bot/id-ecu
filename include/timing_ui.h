#pragma once
// ============================================================================
//  NuiProject — หน้า "จับเวลาระยะทาง" ของเกจ (จอ 320x240 แนวนอน)
//  ทำตามภาพต้นแบบทุกรายละเอียด: วงล้อ RPM + เข็ม, แท็บ 210/420/840/1000 m,
//  ตัวเลขจับเวลา 7-segment สีเหลือง, ระยะทาง, ความเร็ว, TPS, AF, GPS, ปุ่ม START/RESET
//
//  - ไม่ผูกกับไลบรารีจอ: วาดลงบัฟเฟอร์ RGB565 แล้วส่งออกผ่านฟังก์ชัน push (pushImage)
//  - พื้นหลังสำเร็จรูปอยู่ใน timing_bg.h (153 KB) ; ฟอนต์/สไปรต์อยู่ใน timing_atlas.h
//  - include ไฟล์นี้ได้ใน .cpp เพียงไฟล์เดียว (เพราะมีตารางภาพ static อยู่ในไฟล์)
// ============================================================================
#if defined(ARDUINO)
  #include <Arduino.h>
  #include "config.h"      // ค่า TIMING_* ใน config.h (ถ้ามี) จะมีผลก่อนค่าเริ่มต้นด้านล่าง
#else
  #include <stdint.h>
  #include <string.h>
  #include <stdio.h>
  #include <math.h>
#endif
#include "timing_bg.h"
#include "timing_atlas.h"

// ---------------------------- ตั้งค่า (แก้ได้) ------------------------------
#ifndef TIMING_LAUNCH_KMH
#define TIMING_LAUNCH_KMH   2.0f   // ความเร็วที่ถือว่า "ออกตัว" -> เริ่มจับเวลา
#endif
#ifndef TIMING_NEEDLE_SMOOTH
#define TIMING_NEEDLE_SMOOTH 0.45f // 0..1 ยิ่งมากเข็มยิ่งตามไว
#endif
#ifndef TIMING_TPS_MAX
#define TIMING_TPS_MAX      72.5f  // เต็มสเกลแถบ TPS (ตรงกับภาพ: 0 … 72.5)
#endif

namespace nuitime {

enum RunState : uint8_t { T_IDLE = 0, T_ARMED, T_RUN, T_DONE };
enum Action   : uint8_t { A_NONE = 0, A_TAB, A_START, A_STOP, A_RESET };

struct TimingIn {
  float   rpm      = 0;     // รอบเครื่อง
  float   tps      = 0;     // 0 … 72.5 (ค่า ECU)
  float   afr      = 0;     // 0 = ไม่มีข้อมูล -> แสดง "--"
  float   speedKmh = 0;     // ความเร็ว GPS
  uint8_t sats     = 0;     // จำนวนดาวเทียม
  bool    gpsFix   = false; // ล็อกสัญญาณแล้ว
};

typedef void (*PushFn)(int16_t x, int16_t y, int16_t w, int16_t h, const uint16_t* px, void* ctx);

// ------------------------------- เลย์เอาต์ ---------------------------------
static const int SW = 320, SH = 240;
struct Rect { int16_t x, y, w, h; };
static const Rect R_DIAL  = {   4,  31, 114, 114 };
static const Rect R_TABS  = { 113,  31, 207,  29 };
static const Rect R_TIMER = { 134,  82, 183,  44 };
static const Rect R_DIST  = { 114, 143,  80,  25 };
static const Rect R_SPEED = { 222, 143,  58,  25 };
static const Rect R_TPS   = {  22, 184,  72,  21 };
static const Rect R_AF    = { 133, 184,  80,  21 };
static const Rect R_TBAR  = {   6, 205, 104,  16 };
static const Rect R_ABAR  = { 123, 205,  98,  16 };
static const Rect R_SATN  = { 264,  14,  18,  14 };
static const Rect R_SATB  = { 296,   7,  22,  20 };
static const Rect R_BTN   = { 243, 194,  77,  23 };

static const int16_t TAB_X[4]  = { 115, 166, 218, 269 };
static const int16_t TAB_Y     = 32;
static const uint16_t TAB_M[4] = { 210, 420, 840, 1000 };
static const Rect HIT_RESET    = { 231, 218, 86, 21 };

static const float DIAL_CX = 60.62f, DIAL_CY = 87.80f;   // จุดหมุนเข็ม (พิกัดจอ)
static const float NEEDLE_R0 = 18.0f, NEEDLE_R1 = 54.0f, NEEDLE_HW = 2.8f;

// สเกลวงล้อ (วัดจากภาพ — สเกลไม่เป็นเส้นตรง) : rpm(x1000) -> องศาจากแนวตั้งขึ้นบน
static const float SC_RPM[8] = { 0, 2, 4, 6, 7, 8, 10, 12 };
static const float SC_DEG[8] = { -131.0f, -97.5f, -64.0f, -27.0f, 0.0f, 26.0f, 70.0f, 128.0f };

// แถบ TPS / AF (พิกัดจอ)
static const float TBAR_X0 = 9.3f,  TBAR_X1 = 105.6f;
static const float ABAR_X0 = 125.7f, ABAR_X1 = 218.6f;
static const int   BAR_Y0 = 207, BAR_Y1 = 219;

class TimingUI {
public:
  // ---------------------------------------------------------------- เริ่มต้น
  void begin(PushFn fn, void* ctx) { push_ = fn; ctx_ = ctx; selIdx_ = 0; resetRun(); invalidate(); }

  // วาดทั้งหน้า (เรียกตอนสลับเข้าหน้านี้)
  void enter() {
    for (int y = 0; y < SH; y += 16) {
      int h = (SH - y < 16) ? SH - y : 16;
      for (int r = 0; r < h; r++) bgRow(buf_ + r * SW, y + r, 0, SW);
      push_(0, y, SW, h, buf_, ctx_);
    }
    invalidate();
    redraw();
  }

  // เรียกทุกเฟรม ส่งข้อมูลสดเข้ามา
  void update(const TimingIn& in, uint32_t nowMs) {
    in_ = in;
    stepRun(nowMs);
    float target = in.rpm < 0 ? 0 : in.rpm;
    if (!needleInit_) { needleRpm_ = target; needleInit_ = true; }
    else needleRpm_ += (target - needleRpm_) * TIMING_NEEDLE_SMOOTH;
    if (fabsf(target - needleRpm_) < 8.0f) needleRpm_ = target;
    redraw();
  }

  // ------------------------------------------------------------------ ทัช
  // ส่งพิกัดจอ (0..319, 0..239) ; คืนค่า action ที่เกิดขึ้น
  Action touch(int x, int y) {
    if (y >= TAB_Y && y < TAB_Y + 27) {
      for (int k = 0; k < 4; k++)
        if (x >= TAB_X[k] - 1 && x < TAB_X[k] + 51) {
          if (state_ == T_IDLE || state_ == T_DONE) selectDistance(k);
          return A_TAB;
        }
    }
    if (inside(R_BTN, x, y)) {
      if (state_ == T_IDLE || state_ == T_DONE) { startArm(); return A_START; }
      stopRun(); return A_STOP;
    }
    if (inside(HIT_RESET, x, y)) { resetRun(); return A_RESET; }
    return A_NONE;
  }

  // --------------------------------------------------------- ควบคุมจากโค้ด
  void selectDistance(uint8_t idx) {
    if (idx > 3) return;
    if (state_ == T_ARMED || state_ == T_RUN) return;
    if (state_ == T_DONE) resetRun();
    selIdx_ = idx; dirtyTabs_ = true; dirtyDist_ = true;
  }
  void startArm()  { resetRun(); state_ = T_ARMED; dirtyBtn_ = dirtyDist_ = true; }
  void stopRun()   { if (state_ == T_RUN || state_ == T_ARMED) { state_ = (state_ == T_RUN) ? T_DONE : T_IDLE; aborted_ = true; dirtyBtn_ = dirtyTimer_ = dirtyDist_ = true; } }
  void resetRun()  { state_ = T_IDLE; elapsedMs_ = 0; distM_ = 0; lastV_ = 0; finishKmh_ = 0; lastMs_ = 0; aborted_ = false; dirtyBtn_ = dirtyTimer_ = dirtyDist_ = true; }

  // อ่านผล
  RunState state()      const { return state_; }
  float    elapsedSec() const { return elapsedMs_ / 1000.0f; }
  float    distance()   const { return distM_; }
  uint16_t targetM()    const { return TAB_M[selIdx_]; }
  bool     finished()   const { return state_ == T_DONE && !aborted_; }
  float    finishSpeedKmh() const { return finishKmh_; }   // ความเร็ว (km/h) ตอนตัดเส้นครบระยะ ; 0 = ยังไม่จบ/ยกเลิก

private:
  PushFn push_ = nullptr; void* ctx_ = nullptr;
  uint16_t buf_[114 * 114];
  TimingIn in_;
  // ---- ตัวจับเวลา
  RunState state_ = T_IDLE; uint8_t selIdx_ = 0; bool aborted_ = false;
  float elapsedMs_ = 0, distM_ = 0, lastV_ = 0, finishKmh_ = 0; uint32_t lastMs_ = 0;
  // ---- แคชค่าที่แสดง
  bool dirtyTabs_ = true, dirtyTimer_ = true, dirtyDist_ = true, dirtyBtn_ = true, force_ = true;
  bool needleInit_ = false; float needleRpm_ = 0;
  int shownAng_ = 99999, shownRpm_ = -1, shownSpeed_ = -1, shownTps_ = -9999, shownAf_ = -9999;
  int shownTbar_ = -1, shownAbar_ = -1, shownSats_ = -1, shownBars_ = -1, shownDistM_ = -1;
  int shownTimerMs_ = -1;

  void invalidate() { force_ = dirtyTabs_ = dirtyTimer_ = dirtyDist_ = dirtyBtn_ = true; }
  static bool inside(const Rect& r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

  // =============================================================== ตรรกะจับเวลา
  void stepRun(uint32_t now) {
    float v = in_.speedKmh > 0 ? in_.speedKmh / 3.6f : 0;   // m/s
    uint32_t dt = (lastMs_ == 0) ? 0 : now - lastMs_;
    if (dt > 250) dt = 250;
    lastMs_ = now;
    if (state_ == T_ARMED) {
      if (in_.gpsFix && in_.speedKmh >= TIMING_LAUNCH_KMH) {
        state_ = T_RUN; elapsedMs_ = 0; distM_ = 0; lastV_ = v;
        dirtyBtn_ = dirtyDist_ = true;
      }
    } else if (state_ == T_RUN) {
      float d0 = distM_, v0 = lastV_;
      distM_ += 0.5f * (lastV_ + v) * (dt / 1000.0f);
      elapsedMs_ += dt; lastV_ = v;
      float tgt = (float)TAB_M[selIdx_];
      if (distM_ >= tgt) {                       // ข้ามเส้น -> ประมาณเวลาที่ตัดเส้นพอดี
        float frac = (distM_ > d0) ? (tgt - d0) / (distM_ - d0) : 1.0f;
        elapsedMs_ += (frac - 1.0f) * dt; distM_ = tgt;
        finishKmh_ = (v0 + frac * (v - v0)) * 3.6f;      // บันทึกความเร็วตรงเส้นที่ตัดพอดี (ประมาณระหว่างสองตัวอย่าง)
        state_ = T_DONE; aborted_ = false; dirtyBtn_ = dirtyDist_ = true;
      }
      if (elapsedMs_ > 99999.0f) elapsedMs_ = 99999.0f;
    }
  }

  // =================================================================== วาดจริง
  struct Cv { uint16_t* px; int x0, y0, w, h; };

  // พื้นหลังเก็บแบบดัชนี 256 สี (TIMING_BG_IDX + TIMING_BG_PAL) ประหยัด flash ครึ่งหนึ่ง -> แปลงกลับเป็น RGB565 ตอนคัดลอก
  static inline void bgRow(uint16_t* dst, int y, int x0, int n) {
    const uint8_t* ix = &TIMING_BG_IDX[y * SW + x0];
    for (int i = 0; i < n; i++) dst[i] = TIMING_BG_PAL[ix[i]];
  }

  Cv open(const Rect& r) {
    Cv c{ buf_, r.x, r.y, r.w, r.h };
    for (int y = 0; y < c.h; y++) bgRow(c.px + y * c.w, c.y0 + y, c.x0, c.w);
    return c;
  }
  void flush(const Cv& c) { push_(c.x0, c.y0, c.w, c.h, c.px, ctx_); }

  static inline uint16_t mix(uint16_t d, uint16_t s, uint8_t a) {
    if (a == 0) return d;
    if (a == 255) return s;
    int dr = d >> 11, dg = (d >> 5) & 63, db = d & 31;
    int sr = s >> 11, sg = (s >> 5) & 63, sb = s & 31;
    dr += ((sr - dr) * a + (sr > dr ? 127 : -127)) / 255; dg += ((sg - dg) * a + (sg > dg ? 127 : -127)) / 255; db += ((sb - db) * a + (sb > db ? 127 : -127)) / 255;
    return (uint16_t)((dr << 11) | (dg << 5) | db);
  }
  static inline int cl(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
  static inline uint16_t c565(int r, int g, int b) { r = cl(r); g = cl(g); b = cl(b); return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }
  static inline void put(Cv& c, int x, int y, uint16_t col, uint8_t a) {
    x -= c.x0; y -= c.y0;
    if (x < 0 || y < 0 || x >= c.w || y >= c.h) return;
    uint16_t* p = c.px + y * c.w + x; *p = mix(*p, col, a);
  }
  void blit(Cv& c, const uint8_t* ci, const uint16_t* pal, const uint8_t* alp, int sw, int sh, int dx, int dy) {
    for (int y = 0; y < sh; y++) {
      int cy = dy + y - c.y0; if (cy < 0 || cy >= c.h) continue;
      for (int x = 0; x < sw; x++) {
        int cx = dx + x - c.x0; if (cx < 0 || cx >= c.w) continue;
        uint8_t a = alp[y * sw + x]; if (!a) continue;
        uint16_t* p = c.px + cy * c.w + cx; *p = mix(*p, pal[ci[y * sw + x]], a);
      }
    }
  }
  void img(Cv& c, const TImg& im, int x, int y) { blit(c, im.ci, im.pal, im.alp, im.w, im.h, x, y); }

  static int textWidth(const TGlyphSet& s, const char* t) {
    int w = 0;
    for (; *t; t++) { const char* q = strchr(s.chars, *t); if (q) w += s.adv[q - s.chars]; }
    return w;
  }
  // align: 0 = ซ้าย, 1 = กลาง, 2 = ขวา ; by = เส้นฐานตัวอักษร ; คืนค่า x ท้ายข้อความ
  int text(Cv& c, const TGlyphSet& s, const char* t, int x, int by, int align, int sp = 0) {
    int tw = textWidth(s, t) + sp * (int)strlen(t);
    int pen = (align == 0) ? x : (align == 1 ? x - tw / 2 : x - tw);
    int endx = pen + tw;
    for (; *t; t++) {
      const char* q = strchr(s.chars, *t); if (!q) continue;
      int i = (int)(q - s.chars);
      blit(c, s.ci + i * s.cw * s.ch, s.pal, s.alp + i * s.cw * s.ch, s.cw, s.ch, pen - s.pad, by - s.bl);
      pen += s.adv[i] + sp;
    }
    return endx;
  }

  void redraw() {
    bool all = force_; force_ = false;

    // ---------- วงล้อ RPM + เข็ม + ตัวเลข ----------
    float deg = rpmToDeg(needleRpm_ / 1000.0f);
    int ang = (int)lroundf(deg * 3.0f);
    int rpmShow = (int)lroundf(in_.rpm / 10.0f) * 10; if (rpmShow < 0) rpmShow = 0;
    if (all || ang != shownAng_ || rpmShow != shownRpm_) {
      shownAng_ = ang; shownRpm_ = rpmShow;
      Cv c = open(R_DIAL);
      drawNeedle(c, deg);
      char b[16]; snprintf(b, sizeof b, "%d", rpmShow);
      text(c, AT_WL, b, 65, 105, 1, rpmShow >= 10000 ? -3 : 0);
      flush(c);
    }

    // ---------- แท็บระยะ ----------
    if (all || dirtyTabs_) {
      dirtyTabs_ = false;
      Cv c = open(R_TABS);
      img(c, IM_TAB_SEL, TAB_X[selIdx_], TAB_Y);
      for (int k = 0; k < 4; k++) {
        char b[8]; snprintf(b, sizeof b, "%um", (unsigned)TAB_M[k]);
        text(c, AT_TB, b, TAB_X[k] + 26, 50, 1);
      }
      flush(c);
    }

    // ---------- ตัวเลขจับเวลา ----------
    int tms = (int)(elapsedMs_ + 0.5f);
    if (all || dirtyTimer_ || tms != shownTimerMs_) {
      dirtyTimer_ = false; shownTimerMs_ = tms;
      Cv c = open(R_TIMER);
      char b[12]; unsigned s = (unsigned)(tms / 1000), m = (unsigned)(tms % 1000);
      if (s > 99) { s = 99; m = 999; }
      snprintf(b, sizeof b, "%02u.%03u", s, m);
      text(c, AT_SEG, b, 141, 124, 0);
      flush(c);
    }

    // ---------- ระยะทาง ----------
    int shownDist = (state_ == T_RUN || state_ == T_DONE) ? (int)distM_ : (int)TAB_M[selIdx_];
    if (all || dirtyDist_ || shownDist != shownDistM_) {
      dirtyDist_ = false; shownDistM_ = shownDist;
      Cv c = open(R_DIST);
      char b[8]; snprintf(b, sizeof b, "%d", shownDist);
      int ex = text(c, AT_WM, b, 116, 165, 0);
      text(c, AT_YU, "m", ex + 4, 165, 0);
      flush(c);
    }

    // ---------- ความเร็ว ----------
    // จบครบระยะแล้ว : ค้างความเร็วที่ตัดเส้นไว้ให้อ่าน (ไม่ใช่ความเร็วสดที่ลดลงตอนเบรก) จนกว่าจะกด RESET / START ใหม่
    const float spdShow = (state_ == T_DONE && !aborted_) ? finishKmh_ : in_.speedKmh;
    int spd = (int)lroundf(spdShow); if (spd < 0) spd = 0; if (spd > 999) spd = 999;
    if (all || spd != shownSpeed_) {
      shownSpeed_ = spd;
      Cv c = open(R_SPEED);
      char b[8]; snprintf(b, sizeof b, "%d", spd);
      text(c, AT_WM, b, 277, 165, 2);
      flush(c);
    }

    // ---------- TPS ----------
    int tps10 = (int)lroundf(in_.tps * 10.0f); if (tps10 < 0) tps10 = 0;
    if (all || tps10 != shownTps_) {
      shownTps_ = tps10;
      Cv c = open(R_TPS);
      char b[24]; snprintf(b, sizeof b, "%d.%d", tps10 / 10, tps10 % 10);
      text(c, AT_WA, b, 88, 201, 2);
      flush(c);
    }
    int tbar = barPos(in_.tps / TIMING_TPS_MAX, TBAR_X0, TBAR_X1);
    if (all || tbar != shownTbar_) {
      shownTbar_ = tbar;
      Cv c = open(R_TBAR); marker(c, tbar); flush(c);
    }

    // ---------- AF ----------
    int af10 = in_.afr > 0 ? (int)lroundf(in_.afr * 10.0f) : -1;
    if (all || af10 != shownAf_) {
      shownAf_ = af10;
      Cv c = open(R_AF);
      if (af10 < 0) text(c, AT_WA, "--", 206, 202, 2);
      else { char b[24]; snprintf(b, sizeof b, "%d.%d", af10 / 10, af10 % 10); text(c, AT_WA, b, 206, 202, 2); }
      flush(c);
    }
    int abar = af10 < 0 ? -1 : barPos((in_.afr - 10.0f) / 9.0f, ABAR_X0, ABAR_X1);
    if (all || abar != shownAbar_) {
      shownAbar_ = abar;
      Cv c = open(R_ABAR); if (abar >= 0) marker(c, abar); flush(c);
    }

    // ---------- GPS ----------
    int sats = in_.gpsFix ? in_.sats : 0; if (sats > 99) sats = 99;
    if (all || sats != shownSats_) {
      shownSats_ = sats;
      Cv c = open(R_SATN);
      char b[6]; snprintf(b, sizeof b, "%d", sats);
      text(c, AT_WS, b, 279, 25, 2);
      flush(c);
    }
    int bars = !in_.gpsFix ? 0 : (in_.sats >= 10 ? 4 : in_.sats >= 8 ? 3 : in_.sats >= 6 ? 2 : in_.sats >= 1 ? 1 : 0);
    if (all || bars != shownBars_) {
      shownBars_ = bars;
      Cv c = open(R_SATB);
      static const int hs[4] = { 5, 8, 11, 15 };
      for (int i = 0; i < 4; i++) {
        int bx = 299 + i * 5, bh = hs[i], by = 25 - bh;
        bool lit = i < bars;
        for (int y = 0; y < bh; y++) {
          uint16_t col = lit ? c565(60 - y * 2, 255 - y * 4, 70 - y) : c565(34, 40, 46);
          for (int x = 0; x < 4; x++) put(c, bx + x, by + y, col, 255);
        }
      }
      flush(c);
    }

    // ---------- ปุ่ม START / READY / STOP ----------
    if (all || dirtyBtn_) {
      dirtyBtn_ = false;
      Cv c = open(R_BTN);
      if (state_ == T_RUN) {
        for (int y = 0; y < 11; y++) for (int x = 0; x < 11; x++) put(c, 250 + x, 200 + y, c565(255, 70 - y * 2, 60 - y * 2), 255);
        img(c, IM_BTN_STOP, 269, 197);
      } else if (state_ == T_ARMED) {
        for (int y = -6; y <= 6; y++) for (int x = -6; x <= 6; x++) {
          float d = sqrtf((float)(x * x + y * y)); float a = 6.4f - d; if (a <= 0) continue; if (a > 1) a = 1;
          put(c, 256 + x, 206 + y, c565(255, 200 - y * 3, 20), (uint8_t)(a * 255));
        }
        img(c, IM_BTN_READY, 266, 197);
      } else {
        for (int y = 0; y < 15; y++) for (int x = 0; x < 14; x++) {   // สามเหลี่ยม ▶ สีเขียว
          float lim = 13.0f * (1.0f - fabsf(y + 0.5f - 7.5f) / 7.5f);
          float a = lim - x + 0.5f; if (a <= 0) continue; if (a > 1) a = 1;
          put(c, 249 + x, 198 + y, c565(40 + y * 2, 255 - y * 5, 50), (uint8_t)(a * 255));
        }
        img(c, IM_BTN_START, 268, 197);
      }
      flush(c);
    }
  }

  // ------------------------------------------------------------------ ชิ้นส่วน
  static float rpmToDeg(float k) {
    if (k <= SC_RPM[0]) return SC_DEG[0];
    for (int i = 1; i < 8; i++)
      if (k <= SC_RPM[i]) { float t = (k - SC_RPM[i - 1]) / (SC_RPM[i] - SC_RPM[i - 1]); return SC_DEG[i - 1] + t * (SC_DEG[i] - SC_DEG[i - 1]); }
    return SC_DEG[7] + 1.5f;
  }
  static int barPos(float frac, float x0, float x1) {
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    return (int)lroundf(x0 + frac * (x1 - x0));
  }
  void marker(Cv& c, int x) {   // เส้นขาว 2px + ขอบดำบาง ๆ + หัวสามเหลี่ยมเล็ก
    for (int y = BAR_Y0 - 1; y <= BAR_Y1 + 1; y++) {
      put(c, x - 2, y, 0x0000, 150); put(c, x + 1, y, 0x0000, 150);
      put(c, x - 1, y, 0xFFFF, 255); put(c, x, y, 0xFFFF, 255);
    }
  }

  // เข็มสามเหลี่ยมเรียว + แสงเรือง + ขอบซ้ายสว่าง (anti-alias จากระยะ)
  void drawNeedle(Cv& c, float deg) {
    float th = deg * 0.017453293f, dx = sinf(th), dy = -cosf(th);
    float bx = DIAL_CX + dx * NEEDLE_R0, by = DIAL_CY + dy * NEEDLE_R0, tx = DIAL_CX + dx * NEEDLE_R1, ty = DIAL_CY + dy * NEEDLE_R1;
    int xa = (int)floorf(fminf(bx, tx) - 5), xb = (int)ceilf(fmaxf(bx, tx) + 5), ya = (int)floorf(fminf(by, ty) - 5), yb = (int)ceilf(fmaxf(by, ty) + 5);
    float len = NEEDLE_R1 - NEEDLE_R0;
    for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) {
      float px = x + 0.5f - DIAL_CX, py = y + 0.5f - DIAL_CY;
      float u = px * dx + py * dy, v = -px * dy + py * dx;
      if (u < NEEDLE_R0 - 2.0f || u > NEEDLE_R1 + 2.0f) continue;
      float hw = NEEDLE_HW * (1.0f - (u - NEEDLE_R0) / len); if (hw < 0) hw = 0;
      float gl = (hw + 1.6f) - fabsf(v);
      if (gl > 0) { float ga = fminf(gl / 1.6f, 1.f) * 0.28f; put(c, x, y, c565(255, 20, 20), (uint8_t)(ga * 255)); }
      float cov = hw - fabsf(v) + 0.5f; if (cov <= 0) continue; if (cov > 1) cov = 1;
      float e = fminf(fmaxf(u - NEEDLE_R0 + 0.5f, 0.f), 1.f) * fminf(fmaxf(NEEDLE_R1 - u + 0.5f, 0.f), 1.f);
      cov *= e; if (cov <= 0) continue;
      float t = hw > 0.2f ? v / hw * 0.5f + 0.5f : 0.5f;       // 0 = ขอบซ้าย (สว่าง) , 1 = ขอบขวา (เข้ม)
      float k = 1.0f - t;
      put(c, x, y, c565((int)(205 + 50 * k), (int)(6 + 120 * k * k), (int)(8 + 100 * k * k)), (uint8_t)(cov * 255));
    }
  }
};

} // namespace nuitime
