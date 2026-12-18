#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <deque>
#include <vector>
#include <functional>
#define SERIAL_8N1 0
#define pdMS_TO_TICKS(x) (x)
extern uint32_t g_ms; uint32_t millis(); void delay(uint32_t ms); void vTaskDelay(uint32_t ms);
typedef void (*TaskFunction_t)(void*);
extern TaskFunction_t g_taskFn;
inline void xTaskCreatePinnedToCore(TaskFunction_t f, const char*, int, void*, int, void*, int) { g_taskFn = f; }
struct HardwareSerial { uint32_t baud=0; bool open=false; std::deque<uint8_t> rx;
  void end(){open=false;} void setRxBufferSize(int){} void begin(uint32_t b,int,int,int);
  int available(){ return (int)rx.size(); } int read(){ if(rx.empty()) return -1; int c=rx.front(); rx.pop_front(); return c; }
  size_t write(const uint8_t* p,size_t n); void flush(){} };
extern HardwareSerial Serial1;
