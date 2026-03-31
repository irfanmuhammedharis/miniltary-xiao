#pragma once

#include <Arduino.h>
#include <MAX30105.h>
#include <Wire.h>
#include <heartRate.h>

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
  void processSample(uint32_t ir, uint32_t red, uint32_t nowMs);
  TelemetryData invalidSample(uint32_t nowMs) const;
  TelemetryData simulatedSample(uint32_t nowMs) const;

  MAX30105 sensor_;
  TwoWire* wire_{nullptr};
  bool     sensorDetected_{false};
  bool     backendReady_{false};
  uint32_t backendStartMs_{0};

  // Beat detection (SparkFun heartRate library)
  uint32_t lastBeatMs_{0};
  uint16_t heartRateWindow_[4]{};
  uint8_t  hrWindowCount_{0};
  uint8_t  hrWindowCursor_{0};

  // SpO2 ratio estimation (exponential DC tracking + AC RMS)
  float    irDcEstimate_{0.0f};
  float    redDcEstimate_{0.0f};
  float    irAcSqSum_{0.0f};
  float    redAcSqSum_{0.0f};
  uint16_t ratioSampleCount_{0};
  uint8_t  lastSpO2_{0};
  bool     spO2Initialized_{false};

  // Finger detection + debug
  uint32_t lastIrValue_{0};
  uint32_t lastRedValue_{0};
  uint32_t lastDebugPrintMs_{0};
};

}  // namespace app
