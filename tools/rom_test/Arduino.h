#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>
uint32_t millis(); void delay(uint32_t);
struct HardwareSerial { int available(); int read(); size_t write(const uint8_t*, size_t); void flush(); };
extern HardwareSerial Serial2;
