#pragma once
// ---------------------------------------------------------------------------
// Minimal Arduino.h stub for PlatformIO native (host-PC) unit tests.
// Provides only the types, constants, and function signatures that the
// modules under test (AlertManager, AppTypes, ButtonManager) actually use.
// ---------------------------------------------------------------------------

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

// --------------------------------------------------------------------------
// Pin constants – must match the ESP32S3 XIAO board values used in AppConfig
// --------------------------------------------------------------------------
#ifndef LED_BUILTIN
#define LED_BUILTIN 21
#endif
#define D0   1
#define D1   2
#define D6  43
#define D7  44

#ifndef SDA
#define SDA  5
#endif
#ifndef SCL
#define SCL  6
#endif

// --------------------------------------------------------------------------
// GPIO mode / state constants
// --------------------------------------------------------------------------
#define INPUT_PULLUP  0x02
#define OUTPUT        0x03

#ifndef HIGH
#define HIGH 1
#endif
#ifndef LOW
#define LOW  0
#endif

// --------------------------------------------------------------------------
// Mock function declarations
// Test files provide the definitions so each test suite can control behaviour.
// --------------------------------------------------------------------------
#ifdef __cplusplus
extern "C" {
#endif

uint32_t millis(void);
void     pinMode(uint8_t pin, uint8_t mode);
int      digitalRead(uint8_t pin);
void     digitalWrite(uint8_t pin, uint8_t val);
void     yield(void);

#ifdef __cplusplus
}
#endif
