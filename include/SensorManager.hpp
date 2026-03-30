#pragma once

#include <Arduino.h>
#include <DFRobot_BloodOxygen_S.h>
#include <Wire.h>

#include "AppConfig.hpp"
#include "AppTypes.hpp"

namespace app {

class SensorManager {
 public:
  SensorManager();
  void begin(TwoWire& wire);
  TelemetryData sample(uint32_t nowMs);

 private:
  bool beginHardwareBackend();
  TelemetryData hardwareSample(uint32_t nowMs);
  bool probeDevice(uint8_t address);
  bool plausibleReading(int32_t heartRateBpm, int32_t spo2Percent) const;
  TelemetryData invalidSample(uint32_t nowMs) const;
  TelemetryData simulatedSample(uint32_t nowMs) const;
  TelemetryData smoothedSample(uint32_t nowMs, uint16_t heartRateBpm,
                               uint8_t spo2Percent);

  TwoWire* wire_{nullptr};
  DFRobot_BloodOxygen_S_I2C sensor_{&Wire, config::kPulseOxAddress};
  bool sensorDetected_{false};
  bool backendReady_{false};
  uint32_t backendStartMs_{0};
  uint16_t heartRateWindow_[4]{};
  uint8_t spo2Window_[4]{};
  size_t sampleWindowCount_{0};
  size_t sampleWindowCursor_{0};
};

}  // namespace app
