#pragma once
// ---------------------------------------------------------------------------
// Test-only AppConfig.hpp — mirrors include/AppConfig.hpp but uses
// C++14-compatible nested-namespace syntax (GCC 5.x on native/Windows).
// Real firmware builds still use the src file with C++17 inline namespaces.
// ---------------------------------------------------------------------------

#include <Arduino.h>
#include <stdint.h>

#ifndef APP_ENABLE_SENSOR_SIMULATION
#define APP_ENABLE_SENSOR_SIMULATION 0
#endif

namespace app {
namespace config {

constexpr uint32_t kUsbSerialBaud = 115200;
constexpr uint32_t kHalowUartBaud = 115200;
constexpr uint32_t kI2cFrequencyHz = 400000;

constexpr uint8_t kLedPin = LED_BUILTIN;
constexpr uint8_t kNavButtonPin = D0;
constexpr uint8_t kSosButtonPin = D1;
constexpr uint8_t kHalowTxPin = D6;
constexpr uint8_t kHalowRxPin = D7;
constexpr uint8_t kI2cSdaPin = SDA;
constexpr uint8_t kI2cSclPin = SCL;

constexpr uint8_t kPulseOxAddress = 0x57;
constexpr uint8_t kOledAddress = 0x3C;
constexpr uint8_t kOledWidth = 128;
constexpr uint8_t kOledHeight = 32;

constexpr uint32_t kDebounceMs = 35;
constexpr uint32_t kLongPressMs = 1200;
constexpr uint32_t kInputTaskPeriodMs = 20;
constexpr uint32_t kSensorTaskPeriodMs = 1000;
constexpr uint32_t kUiTaskPeriodMs = 250;
constexpr uint32_t kNetworkTaskPeriodMs = 100;
constexpr uint32_t kPortalTaskPeriodMs = 20;
constexpr uint32_t kCameraTaskPeriodMs = 100;
constexpr uint32_t kDiagnosticsTaskPeriodMs = 5000;
constexpr uint32_t kHeartbeatIntervalMs = 2000;
constexpr uint32_t kHeartbeatTimeoutMs = 8000;
constexpr uint32_t kAlertHoldMs = 15000;
constexpr uint32_t kCameraPollMs = 3000;
constexpr uint32_t kCameraHttpTimeoutMs = 350;
constexpr uint32_t kCameraCommandRetryMs = 250;
constexpr uint32_t kSensorWarmupMs = 8000;

constexpr size_t kNetworkQueueDepth = 10;
constexpr size_t kNetworkLineBufferSize = 192;
constexpr size_t kDeviceIdCapacity = 18;
constexpr size_t kStreamUrlCapacity = 64;
constexpr size_t kPortalSsidCapacity = 32;
constexpr size_t kPortalIpCapacity = 16;

constexpr uint16_t kDefaultCameraPanDegrees = 90;
constexpr uint16_t kCameraMinPanDegrees = 0;
constexpr uint16_t kCameraMaxPanDegrees = 180;
constexpr uint16_t kHeartRateMinBpm = 35;
constexpr uint16_t kHeartRateMaxBpm = 220;
constexpr uint8_t kSpo2MinPercent = 70;
constexpr uint8_t kSpo2MaxPercent = 100;

constexpr char kPortalApSsid[] = "XIAO-Surveillance";
constexpr char kPortalApPassword[] = "Monitor123";
constexpr char kPortalIpAddress[] = "192.168.4.1";
constexpr char kCameraIpAddress[] = "192.168.4.2";
constexpr uint16_t kCameraControlPort = 80;
constexpr uint16_t kCameraStreamPort = 81;

constexpr bool kSensorSimulationEnabled = APP_ENABLE_SENSOR_SIMULATION != 0;

}  // namespace config
}  // namespace app
