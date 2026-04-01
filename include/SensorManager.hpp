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
  void resetSignalState();
  TelemetryData invalidSample(uint32_t nowMs) const;
  TelemetryData simulatedSample(uint32_t nowMs) const;

  MAX30105 sensor_;
  TwoWire* wire_{nullptr};
  bool     sensorDetected_{false};
  bool     backendReady_{false};
  uint32_t backendStartMs_{0};

  // Beat detection (SparkFun heartRate library)
  // Window of 8 RR-interval BPM readings — larger window for stable averaging
  // and better outlier rejection.
  static constexpr uint8_t kHrWindowSize = 8U;
  uint32_t lastBeatMs_{0};
  uint16_t heartRateWindow_[kHrWindowSize]{};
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
  // EMA-smoothed SpO2 to reduce per-update jitter
  float    spO2Ema_{0.0f};
  bool     spO2EmaInit_{false};

  // Finger detection + debug
  uint32_t lastIrValue_{0};
  uint32_t lastRedValue_{0};
  uint32_t lastDebugPrintMs_{0};

  // Synthetic per-sample timestamp (25 Hz = 40 ms per sample).
  // Incremented by 40 ms for every FIFO sample so that beats detected
  // across multiple samples in one 100 ms drain have distinct timestamps.
  uint32_t lastSampleMs_{0};

  // Timestamp of the most recent FIFO sample received (not the synthetic clock).
  // Used by the self-recovery watchdog to detect a stalled FIFO.
  uint32_t lastFifoSampleMs_{0};
};

}  // namespace app
