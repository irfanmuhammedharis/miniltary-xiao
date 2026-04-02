#pragma once

#include <Arduino.h>

#ifndef APP_ENABLE_SENSOR_SIMULATION
#define APP_ENABLE_SENSOR_SIMULATION 0
#endif

namespace app::config {

constexpr uint32_t kUsbSerialBaud    = 115200;
constexpr uint32_t kHalowUartBaud   = 115200;
constexpr uint32_t kGpsUartBaud     = 9600;
constexpr uint32_t kI2cFrequencyHz  = 400000;

constexpr uint8_t kLedPin           = LED_BUILTIN;
constexpr uint8_t kUpButtonPin      = D0;   // Up   — scroll up / navigate
constexpr uint8_t kDownButtonPin    = D1;   // Down — scroll down / navigate
constexpr uint8_t kSelectButtonPin  = D8;   // Select — send selected command
constexpr uint8_t kGpsRxPin         = D2;   // GPIO3  — Neo-6M TX → XIAO RX
constexpr uint8_t kGpsTxPin         = D3;   // GPIO4  — XIAO TX  → Neo-6M RX (optional)
constexpr uint8_t kHalowTxPin    = D6;
constexpr uint8_t kHalowRxPin    = D7;
constexpr uint8_t kI2cSdaPin     = SDA;
constexpr uint8_t kI2cSclPin     = SCL;

constexpr uint8_t  kPulseOxAddress = 0x57;
constexpr uint8_t  kOledAddress    = 0x3C;
constexpr uint8_t  kOledWidth      = 128;
constexpr uint8_t  kOledHeight     = 32;

constexpr uint32_t kDebounceMs              = 35;
constexpr uint32_t kLongPressMs             = 1200;
constexpr uint32_t kInputTaskPeriodMs       = 20;
constexpr uint32_t kSensorReadPeriodMs      = 100;   // fast FIFO drain for MAX30102
constexpr uint32_t kSensorTaskPeriodMs      = 1000;  // telemetry reporting interval
constexpr uint32_t kUiTaskPeriodMs          = 250;
constexpr uint32_t kNetworkTaskPeriodMs     = 100;
constexpr uint32_t kPortalTaskPeriodMs      = 20;
constexpr uint32_t kCameraTaskPeriodMs      = 100;
constexpr uint32_t kGpsTaskPeriodMs         = 200;
constexpr uint32_t kDiagnosticsTaskPeriodMs = 5000;
constexpr uint32_t kHeartbeatIntervalMs     = 2000;
constexpr uint32_t kHeartbeatTimeoutMs      = 8000;

// HaLow module startup configuration
// Adjust to match your regulatory domain and module firmware.
// NRC7292 channel plan: US=916.5 MHz, EU=868.1 MHz, JP=923.5 MHz
constexpr uint32_t kHalowModuleBootMs       = 150;   // wait after UART open before first AT
constexpr uint32_t kHalowCmdTimeoutMs       = 600;   // max ms to wait for "OK" per command
constexpr uint8_t  kHalowMcs               = 0;     // MCS0 = ~150 kbps, maximum range
constexpr uint8_t  kHalowTxPowerDbm        = 20;    // dBm (cap at your regulatory limit)
constexpr char     kHalowCountry[]          = "US";  // regulatory domain: US / EU / JP
constexpr char     kHalowFreqMhz[]          = "916.5"; // channel centre frequency
constexpr uint32_t kCommandHoldMs           = 15000;
constexpr uint32_t kCameraPollMs            = 3000;
constexpr uint32_t kCameraHttpTimeoutMs     = 350;
constexpr uint32_t kCameraCommandRetryMs    = 250;
constexpr uint32_t kSensorWarmupMs          = 8000;

constexpr size_t kNetworkQueueDepth    = 10;
constexpr size_t kNetworkLineBufferSize = 256;  // larger for GPS coords in JSON
constexpr size_t kDeviceIdCapacity     = 18;
constexpr size_t kStreamUrlCapacity    = 64;
constexpr size_t kPortalSsidCapacity   = 32;
constexpr size_t kPortalIpCapacity     = 16;

constexpr uint8_t  kCommandCount          = 9;   // number of tactical commands (not counting None)
constexpr uint16_t kDefaultCameraPanDegrees = 90;
constexpr uint16_t kCameraMinPanDegrees   = 0;
constexpr uint16_t kCameraMaxPanDegrees   = 180;
constexpr uint16_t kHeartRateMinBpm       = 35;
constexpr uint16_t kHeartRateMaxBpm       = 220;
constexpr uint8_t  kSpo2MinPercent        = 70;
constexpr uint8_t  kSpo2MaxPercent        = 100;

constexpr char kPortalApSsid[]     = "MilSurveillance";
constexpr char kPortalApPassword[] = "Monitor123";
constexpr char kPortalIpAddress[]  = "192.168.4.1";
constexpr char kCameraIpAddress[]  = "192.168.4.2";
constexpr uint16_t kCameraControlPort = 80;
constexpr uint16_t kCameraStreamPort  = 81;

constexpr bool kSensorSimulationEnabled = APP_ENABLE_SENSOR_SIMULATION != 0;

}  // namespace app::config
