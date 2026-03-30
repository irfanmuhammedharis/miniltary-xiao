#include "SensorManager.hpp"

#include "AppConfig.hpp"

namespace app {

SensorManager::SensorManager() = default;

void SensorManager::begin(TwoWire& wire) {
  wire_ = &wire;
  sensorDetected_ = probeDevice(config::kPulseOxAddress);
  backendReady_ = false;
  backendStartMs_ = millis();
  sampleWindowCount_ = 0;
  sampleWindowCursor_ = 0;

  if (!config::kSensorSimulationEnabled && sensorDetected_) {
    backendReady_ = beginHardwareBackend();
  }

  Serial.printf("[sensor] backend=%s detected=%s ready=%s addr=0x%02X\n",
                config::kSensorSimulationEnabled ? "simulation" : "dfrobot",
                sensorDetected_ ? "yes" : "no",
                backendReady_ ? "yes" : "no", config::kPulseOxAddress);
}

TelemetryData SensorManager::sample(const uint32_t nowMs) {
  if (config::kSensorSimulationEnabled) {
    return simulatedSample(nowMs);
  }

  return hardwareSample(nowMs);
}

bool SensorManager::beginHardwareBackend() {
  if (!sensor_.begin()) {
    return false;
  }

  sensor_.sensorStartCollect();
  backendStartMs_ = millis();
  return true;
}

TelemetryData SensorManager::hardwareSample(const uint32_t nowMs) {
  if (!sensorDetected_ || !backendReady_) {
    return invalidSample(nowMs);
  }

  sensor_.getHeartbeatSPO2();
  const int32_t heartRateBpm = sensor_._sHeartbeatSPO2.Heartbeat;
  const int32_t spo2Percent = sensor_._sHeartbeatSPO2.SPO2;
  const bool warmedUp = (nowMs - backendStartMs_) >= config::kSensorWarmupMs;

  if (!warmedUp || !plausibleReading(heartRateBpm, spo2Percent)) {
    return invalidSample(nowMs);
  }

  return smoothedSample(nowMs, static_cast<uint16_t>(heartRateBpm),
                        static_cast<uint8_t>(spo2Percent));
}

bool SensorManager::probeDevice(const uint8_t address) {
  if (wire_ == nullptr) {
    return false;
  }

  wire_->beginTransmission(address);
  return wire_->endTransmission() == 0;
}

bool SensorManager::plausibleReading(const int32_t heartRateBpm,
                                     const int32_t spo2Percent) const {
  return heartRateBpm >= static_cast<int32_t>(config::kHeartRateMinBpm) &&
         heartRateBpm <= static_cast<int32_t>(config::kHeartRateMaxBpm) &&
         spo2Percent >= static_cast<int32_t>(config::kSpo2MinPercent) &&
         spo2Percent <= static_cast<int32_t>(config::kSpo2MaxPercent);
}

TelemetryData SensorManager::invalidSample(const uint32_t nowMs) const {
  TelemetryData telemetry{};
  telemetry.timestampMs = nowMs;
  telemetry.sensorDetected = sensorDetected_;
  telemetry.valid = false;
  telemetry.simulated = false;
  return telemetry;
}

TelemetryData SensorManager::simulatedSample(const uint32_t nowMs) const {
  const uint32_t phase = (nowMs / 1000U) % 20U;
  const uint16_t heartRate = static_cast<uint16_t>(
      72U + (phase <= 10U ? phase : 20U - phase));
  const uint8_t spo2 = static_cast<uint8_t>(97U + ((nowMs / 3000U) % 2U));

  TelemetryData telemetry{};
  telemetry.timestampMs = nowMs;
  telemetry.heartRateBpm = heartRate;
  telemetry.spo2Percent = spo2;
  telemetry.valid = true;
  telemetry.simulated = true;
  telemetry.sensorDetected = sensorDetected_;
  return telemetry;
}

TelemetryData SensorManager::smoothedSample(const uint32_t nowMs,
                                            const uint16_t heartRateBpm,
                                            const uint8_t spo2Percent) {
  constexpr size_t kWindowLength =
      sizeof(heartRateWindow_) / sizeof(heartRateWindow_[0]);

  heartRateWindow_[sampleWindowCursor_] = heartRateBpm;
  spo2Window_[sampleWindowCursor_] = spo2Percent;
  sampleWindowCursor_ = (sampleWindowCursor_ + 1U) % kWindowLength;
  if (sampleWindowCount_ < kWindowLength) {
    sampleWindowCount_++;
  }

  uint32_t heartRateTotal = 0;
  uint32_t spo2Total = 0;
  for (size_t index = 0; index < sampleWindowCount_; ++index) {
    heartRateTotal += heartRateWindow_[index];
    spo2Total += spo2Window_[index];
  }

  TelemetryData telemetry{};
  telemetry.timestampMs = nowMs;
  telemetry.heartRateBpm =
      static_cast<uint16_t>(heartRateTotal / sampleWindowCount_);
  telemetry.spo2Percent =
      static_cast<uint8_t>(spo2Total / sampleWindowCount_);
  telemetry.valid = true;
  telemetry.simulated = false;
  telemetry.sensorDetected = true;
  return telemetry;
}

}  // namespace app
